"""Directory-local C2.01 services for the card Port only."""
from dataclasses import dataclass
import json
from pathlib import Path
import re
import struct

from card_port_inputs import SYMBOL
from platform_profiles import BASE, ROOT

SERVICES = ROOT / 'src/platform/z63_c201/services'
SDK_MENU, SDK_BINDING = 1 << 20, 1 << 21  # fenestra_services.h
REGISTRY = '''.fx_z63_services ALIGN(8) : {
    fx_z63_service_registry = .;
    KEEP(*(.fx_z63_services))
    fx_z63_service_registry_end = .;
  }
'''


@dataclass(frozen=True)
class Service:
    name: str
    binding: str
    version: int
    sources: tuple[Path, ...]
    routes: list[dict]


def _unique_fields(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError(f'duplicate service field {key}')
        result[key] = value
    return result


def _route(row, name, original):
    keys = {'site', 'symbol', 'before', 'link'}
    if (not isinstance(row, dict) or not keys <= row.keys() <= keys | {'call_gate'} or
            not isinstance(row['symbol'], str) or not re.fullmatch(SYMBOL, row['symbol'], re.ASCII) or
            type(row['link']) is not bool or type(row.get('call_gate', False)) is not bool or
            any(not isinstance(row[k], str) or not re.fullmatch(r'0x[0-9a-fA-F]{1,8}', row[k])
                for k in ('site', 'before'))):
        raise ValueError(f'{name}: invalid service route {row!r}')
    site = int(row['site'], 16)
    before = int(row['before'], 16).to_bytes(4, 'little')
    if site % 4 or not BASE <= site <= BASE + len(original) - 4:
        raise ValueError(f'{name}: invalid service site {site:#x}')
    if original[site - BASE:site - BASE + 4] != before:
        raise ValueError(f'{name}: service preimage mismatch at {site:#x}')
    return dict(row, site=site, before=before.hex())


def discover(original):
    services, bindings = [], {}
    for manifest in sorted(SERVICES.glob('*/service.json')):
        folder, name = manifest.parent, manifest.parent.name
        if (not re.fullmatch(r'[a-z][a-z0-9_]*', name) or folder.resolve() != folder.absolute() or
                manifest.is_symlink() or not manifest.is_file()):
            raise ValueError(f'invalid service directory or manifest: {name}')
        spec = json.loads(manifest.read_text(encoding='utf-8'), object_pairs_hook=_unique_fields)
        if (not isinstance(spec, dict) or spec.get('schema') != 'm6ga.z63.service/v1' or
                spec.keys() - {'schema', 'binding', 'version', 'routes'} or
                not isinstance(spec.get('binding'), str) or len(spec['binding']) > 63 or
                not re.fullmatch(r'[a-z][a-z0-9_]*(?:[.][a-z0-9_]+)+', spec['binding']) or
                type(spec.get('version')) is not int or not 1 <= spec['version'] <= 0xffffffff or
                not isinstance(spec.get('routes', []), list)):
            raise ValueError(f'{name}: invalid service.json')
        binding = spec['binding']
        if binding in bindings:
            raise ValueError(f'{name}: binding {binding} already claimed by {bindings[binding]}')
        bindings[binding] = name
        routes = [_route(row, name, original) for row in spec.get('routes', [])]
        sources = sorted(folder.glob('*.c'))
        required = {folder / 'service.c', *sources}
        if routes:
            sources.append(folder / 'gates.S')
            required.update((folder / 'addrs.h', folder / 'gates.S'))
        for path in required:
            if path.is_symlink() or not path.is_file():
                raise ValueError(f'{name}: missing or non-local {path.name}')
        services.append(Service(name, binding, spec['version'], tuple(sources), routes))
    return services


def checked_routes(services, existing, displaced_16):
    occupied = {row['site']: row['symbol'] for row in existing}
    for site in displaced_16:
        for address in range(site, site + 16, 4):
            occupied.setdefault(address, f'displaced window at {site:#x}')
    owners = {row['symbol']: 'built-in route' for row in existing}
    for service in services:
        for row in service.routes:
            site, symbol = row['site'], row['symbol']
            if site in occupied:
                raise ValueError(f'{service.name}: route {site:#x} conflicts with {occupied[site]}')
            if owners.setdefault(symbol, service.name) != service.name:
                raise ValueError(f'{service.name}: gate {symbol} belongs to {owners[symbol]}')
            occupied[site] = service.name
            yield row


def verify_registry(services, pie, table):
    """Check the relocated RX records before publishing any Port, including the compiler's actual bindings."""
    image, rx, relocs = pie['image'], pie['rx_bytes'], set(pie['relocs'])
    start = table['fx_z63_service_registry'][0]
    end = table['fx_z63_service_registry_end'][0]
    record = struct.Struct('<QI4xQQ')  # FxZ63ServiceRegistration
    if start % 8 or end > rx or end - start != len(services) * record.size:
        raise ValueError('expected one linked FX_Z63_REGISTER_SERVICE record per service.json')

    def read_name(pointer):
        nul = image.find(b'\0', pointer, min(pointer + 64, rx))
        if nul <= pointer:
            raise ValueError('invalid linked binding name')
        return image[pointer:nul].decode('ascii')

    names, capabilities = {}, {}
    # FxNamedBinding and the compact name/version/id table both start with a name pointer.
    for label, stride in (('fx_target_bindings', 56), ('fx_z63_abi_bindings', 56), ('fx_z63_builtin_bindings', 16)):
        addr, size, _ = table.get(label, (0, 0, None))
        if not size or size % stride or addr + size > rx:
            raise ValueError(f'invalid linked binding table: {label}')
        for pos in range(addr, addr + size, stride):
            name = read_name(struct.unpack_from('<Q', image, pos)[0])
            names[name] = struct.unpack_from('<I', image, pos + (16 if stride == 56 else 8))[0]
            if stride == 56:
                capabilities[name] = struct.unpack_from('<I', image, pos + 24)[0]
            else:  # add_service_binding() replaces the base display binding.
                capabilities[name] = SDK_BINDING | (SDK_MENU if name == 'camera.display.scene' else 0)
    if len(names) + len(services) > 256:  # Z63_MAX_MERGED_BINDINGS
        raise ValueError('merged Z63 bindings exceed capacity')
    for index, service in enumerate(services):
        pos = start + index * record.size
        name, version, impl, tick = record.unpack_from(image, pos)
        if (read_name(name), version) != (service.binding, service.version):
            raise ValueError(f'{service.name}: linked service differs from service.json')
        if service.binding in names:
            raise ValueError(f'{service.name}: binding {service.binding} already exists')
        if not impl or impl % 8 or impl + 24 > rx or pos not in relocs or pos + 16 not in relocs:
            raise ValueError(f'{service.name}: invalid service implementation')
        call, stop, shared = struct.unpack_from('<QQQ', image, impl)
        callbacks = ((impl, call), (impl + 8, stop), (impl + 16, shared), (pos + 24, tick))
        if (bool(call) == bool(shared) or not stop or
                any(fn % 4 or fn >= rx or bool(fn) != (slot in relocs) for slot, fn in callbacks)):
            raise ValueError(f'{service.name}: invalid service callbacks')
        names[service.binding] = version
        capabilities[service.binding] = SDK_BINDING

    # Use the linked tables, so a packager can check the exact Port being deployed.
    def records(label, layout):
        addr, size, _ = table.get(label, (0, 0, None))
        if not size or size % struct.calcsize(layout) or addr + size > rx:
            raise ValueError(f'invalid linked switch table: {label}')
        return struct.iter_unpack(layout, image[addr:addr + size])

    switches = {stem.rstrip(bytes(1)).decode('ascii'): gate.rstrip(bytes(1)).decode('ascii')
                for stem, gate in records('fx_z63_boot_switches', '<9s21sx')}
    reserved = [read_name(ptr) for ptr, in records('fx_z63_gate_catalog', '<8xQ')]
    addr, size, _ = table.get('fx_z63_portable_policy', (0, 0, None))
    if size < 24 or addr + size > rx:
        raise ValueError('invalid portable plugin policy')
    caps, slots, places, count = struct.unpack_from('<4I', image, addr)
    if size != 16 + 8 * count or not 0 < slots <= 64:
        raise ValueError('invalid portable plugin limits')
    portable = [read_name(ptr) for ptr in struct.unpack_from(f'<{count}Q', image, addr + 16)]
    menu, = records('fx_z63_menu3_caps', '<12I')
    if menu[:2] != (3, 48):
        raise ValueError('invalid linked menu v3 capabilities')
    masks = dict(zip(('ops_mask', 'cond_mask', 'list_targets_mask', 'context_mask', 'key_mask', 'imenu_page_mask'),
                     menu[2:5] + menu[9:]))
    return dict(bindings=names, binding_caps=capabilities, switches=switches, reserved=reserved,
                portable_bindings=portable, portable_caps=caps, portable_slots=slots, places=places, menu3=masks)
