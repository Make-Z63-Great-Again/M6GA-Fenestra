"""Build the shared PIE DDR Fenestra Core (BOOT.BIN) and separate PIE DDR model Ports (SL-04 / SL-33)."""
import hashlib
import json
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import zlib

from build_card_loader import LOADER, RESERVATION_END, branch, native_inputs
from card_payload import ADDRESS, PIE_MAX_BYTES, pack_pie, parse_header
from card_port_inputs import LINK_ROOT, SYMBOL
from core_sources import CORE_SHARED_SOURCES as SHARED, HOT_CORE_SOURCES
from file_io import prepare_output_dir, sha
import z63_port_services
from platform_profiles import (
    BASE,
    PROFILES as TARGETS,
    ROOT,
    boot_filename,
    firmware_tag,
    load,
    port_target_tag,
    target_build_descriptor,
)

PAGE = 4096
PORT_MAGIC = 0x31504e46
PORT_ABI = 3
R_AARCH64_RELATIVE = 1027
SAFE_SYMBOL = re.compile(SYMBOL)
# FxCorePort v3 (144 B): 4I + 32s + 32s + 8I + 4Q (install, attach, dispatch, services)
HEADER = struct.Struct('<4I32s32s8I4Q')
PROFILES = (
    'fx_port_services',
    'fx_native_display_profile',
    'fx_native_linux_profile',
    'fx_native_ptp_profile',
    'fx_native_rtos_profile',
    'fx_native_ui_dispatch_profile',
)
FEATURES = ('FX_PLATFORM_PROFILE=1', 'FX_NATIVE_SCENE=1', 'FX_NATIVE_TASKS=1', 'FX_NATIVE_UI_INPUT=1')
CORE_INTERNAL_SKIP = frozenset({
    'fx_native_hooks',
    'fx_native_module_fault',
    'fx_native_apps_domain',
    'fx_native_mappings',
    'fx_native_module_loaded',
    'fx_native_module_bus',
    'fx_native_ui_dispatch_domain',
    'fx_native_apps_flush_native',
    'fx_native_ui_flush_owner',
    'fx_universal_core_start',
    'fx_core_exports',
    'fx_core_export_count',
    'fx_core_abi_descriptor',
    'fx_active_port',
    'fx_native_ui_dispatch_metadata',
    'fx_native_font_index_metadata',
})


def symbol_hash64(name: str) -> int:
    """Deterministic 64-bit truncated SHA-256 hash for dynamic Core->Port IAT binding."""
    return int.from_bytes(hashlib.sha256(b'FXSYM:' + name.encode('ascii')).digest()[:8], 'little')


def new_output(path, *, overwrite=False):
    return prepare_output_dir(path, root=ROOT, overwrite=overwrite, create=True)


def run(command, *args, timeout=180):
    executable = shutil.which(str(command))
    if not executable:
        raise RuntimeError(f'{command} is required')
    return subprocess.check_output([executable, *map(str, args)], cwd=ROOT, text=True, timeout=timeout)


def symbols(path):
    rows = dict()
    for line in run('llvm-nm', '--defined-only', '--print-size', path).splitlines():
        fields = line.split()
        if len(fields) == 4:
            address, size, kind, name = fields
            rows[name] = (int(address, 16), int(size, 16), kind)
        elif len(fields) == 3:
            address, kind, name = fields
            rows[name] = (int(address, 16), 0, kind)
    return rows


def undefined_symbols(objects):
    undef = set()
    for obj in objects:
        for line in run('llvm-nm', '--undefined-only', obj).splitlines():
            parts = line.split()
            if len(parts) == 2 and parts[0] == 'U':
                undef.add(parts[1])
    return undef


def defined_object_functions(objects):
    """Collect externally-visible function symbols ('T') defined across object files."""
    funcs = set()
    for obj in objects:
        for line in run('llvm-nm', '--defined-only', '--extern-only', obj).splitlines():
            parts = line.split()
            if len(parts) == 3 and parts[1] == 'T':
                name = parts[2]
                if name not in CORE_INTERNAL_SKIP and not name.startswith('fxi_') and SAFE_SYMBOL.fullmatch(name):
                    funcs.add(name)
    return sorted(funcs)


def extract_pie_image(elf_path: Path, table: dict) -> dict:
    """Extract clean PIE RX+RW bytes and compact R_AARCH64_RELATIVE relocation table from an ELF64."""
    raw = elf_path.read_bytes()
    if raw[:4] != b'\x7fELF' or raw[4] != 2 or raw[5] != 1:
        raise ValueError('expected 64-bit little-endian ELF')
    e_machine = struct.unpack_from('<H', raw, 18)[0]
    if e_machine != 183:
        raise ValueError(f'expected EM_AARCH64 (183), got {e_machine}')
    e_shoff = struct.unpack_from('<Q', raw, 40)[0]
    e_shentsize, e_shnum, e_shstrndx = struct.unpack_from('<HHH', raw, 58)
    if not e_shoff or not e_shnum:
        raise ValueError('ELF missing section headers')

    sections = []
    for idx in range(e_shnum):
        off = e_shoff + idx * e_shentsize
        sh_name, sh_type, sh_flags, sh_addr, sh_offset, sh_size, sh_link, sh_info, sh_addralign, sh_entsize = (
            struct.unpack_from('<IIQQQQIIQQ', raw, off)
        )
        sections.append(dict(
            sh_name=sh_name, sh_type=sh_type, sh_flags=sh_flags, sh_addr=sh_addr,
            sh_offset=sh_offset, sh_size=sh_size, sh_entsize=sh_entsize,
        ))
    shstr = sections[e_shstrndx]
    strtab = raw[shstr['sh_offset']:shstr['sh_offset'] + shstr['sh_size']]
    for sec in sections:
        end = strtab.find(b'\0', sec['sh_name'])
        sec['name'] = strtab[sec['sh_name']:end].decode('ascii', errors='replace')

    rx_bytes = table['__fx_pie_rx_end'][0]
    rw_file_end = table['__fx_pie_rw_file_end'][0]
    mem_end = table['__fx_pie_mem_end'][0]
    if rx_bytes < PAGE or (rx_bytes % PAGE) or rw_file_end < rx_bytes or (rw_file_end % 4) or mem_end < rw_file_end:
        raise ValueError(f'invalid PIE layout rx={rx_bytes:#x} rw_end={rw_file_end:#x} mem_end={mem_end:#x}')
    rw_file_bytes = rw_file_end - rx_bytes
    rw_mem_bytes = mem_end - rx_bytes
    total_mem = (mem_end + PAGE - 1) & ~(PAGE - 1)
    if total_mem > PIE_MAX_BYTES:
        raise ValueError(f'PIE image memory {total_mem:#x} exceeds {PIE_MAX_BYTES:#x}')

    buf = bytearray(rw_file_end)
    SHT_PROGBITS, SHT_RELA, SHT_REL, SHF_ALLOC = 1, 4, 9, 2
    META_SKIP = {'.dynamic', '.dynsym', '.dynstr', '.hash', '.gnu.hash', '.rela.dyn', '.rela.plt'}
    dynamic_ranges = []
    for sec in sections:
        if sec['name'] in META_SKIP:
            if sec['sh_size']:
                dynamic_ranges.append((sec['sh_addr'], sec['sh_addr'] + sec['sh_size']))
            continue
        if (sec['sh_flags'] & SHF_ALLOC) and sec['sh_type'] == SHT_PROGBITS and sec['sh_size']:
            addr, size = sec['sh_addr'], sec['sh_size']
            if addr + size > rw_file_end:
                raise ValueError(f'loaded PROGBITS section {sec["name"]} ({addr:#x}+{size:#x}) exceeds rw_file_end {rw_file_end:#x}')
            buf[addr:addr + size] = raw[sec['sh_offset']:sec['sh_offset'] + size]

    reloc_map = {}
    for sec in sections:
        if sec['sh_type'] == SHT_REL and sec['sh_size']:
            raise ValueError(f'unsupported SHT_REL section {sec["name"]}')
        if sec['sh_type'] == SHT_RELA and sec['sh_size']:
            if sec['name'] == '.rela.plt':
                raise ValueError('unexpected .rela.plt entries in PIE binary')
            entsize = sec['sh_entsize'] or 24
            if entsize != 24 or (sec['sh_size'] % 24):
                raise ValueError(f'invalid RELA entsize {entsize}')
            for off in range(sec['sh_offset'], sec['sh_offset'] + sec['sh_size'], 24):
                r_offset, r_info, r_addend = struct.unpack_from('<QQq', raw, off)
                r_type = r_info & 0xffffffff
                if r_type != R_AARCH64_RELATIVE:
                    raise ValueError(f'unsupported dynamic relocation type {r_type} at {r_offset:#x} in {sec["name"]}')
                if r_offset >= rw_file_end:
                    if any(a <= r_offset < b for a, b in dynamic_ranges):
                        continue
                    raise ValueError(f'R_AARCH64_RELATIVE at {r_offset:#x} targets .bss or outside loaded image')
                if (r_offset % 8) or r_offset > rw_file_end - 8:
                    raise ValueError(f'unaligned or out-of-bounds R_AARCH64_RELATIVE at {r_offset:#x}')
                if not 0 <= r_addend <= total_mem:
                    raise ValueError(f'R_AARCH64_RELATIVE addend {r_addend:#x} at {r_offset:#x} out of PIE bounds')
                if r_offset in reloc_map:
                    raise ValueError(f'duplicate relocation at {r_offset:#x}')
                reloc_map[r_offset] = r_addend
                struct.pack_into('<Q', buf, r_offset, r_addend)

    relocs = sorted(reloc_map.keys())
    return dict(
        image=bytes(buf),
        rx_bytes=rx_bytes,
        rw_file_bytes=rw_file_bytes,
        rw_mem_bytes=rw_mem_bytes,
        total_mem_bytes=total_mem,
        relocs=relocs,
    )


def compile_pie_sources(out, name, sources, *, defines=(), includes=(), timeout=180):
    inputs = []
    for i, source in enumerate(sources):
        obj = out / f'{name}-{i}.o'
        path = source if isinstance(source, Path) else (ROOT / source)
        rel = path.relative_to(ROOT).as_posix() if path.is_relative_to(ROOT) else path.name
        opt_flags = ['-O2', '-fno-unroll-loops'] if rel in HOT_CORE_SOURCES or rel == 'src/platform/z63_c201/module_services/core/record_sound_dsp.c' else ['-Oz']
        if path.suffix == '.c':
            no_fp = () if path.name == 'record_sound_dsp.c' else ('-mgeneral-regs-only',)
            args = [
                '-std=c11', *opt_flags, '-fpie', '-fvisibility=hidden',
                '-Wall', '-Wextra', '-Werror', '-Wconversion', '-Wshadow',
                '-DFX_FREESTANDING=1', '-ffreestanding', '-fno-builtin', *no_fp,
                '-mstrict-align', '-fno-stack-protector', '-fno-unwind-tables',
                '-fno-asynchronous-unwind-tables', '-ffunction-sections', '-fdata-sections',
            ]
        else:
            args = []
        inc_args = []
        for inc in includes:
            inc_args.extend(('-I', inc))
        run('clang', '--target=aarch64-none-elf', *args, *['-D' + value for value in defines],
            '-I', ROOT / 'include', '-I', ROOT / 'src', '-I', ROOT / 'src/platform/common',
            '-I', out, *inc_args, '-c', path, '-o', obj, timeout=timeout)
        inputs.append(obj)
    return inputs


def link_pie(out, name, objects, entry, *, flags=(), tail_rx='', timeout=180):
    script = out / f'{name}.ld'
    script.write_text(f'''ENTRY({entry})
SECTIONS {{
  . = 0x0;
  .blob : {{ KEEP(*(.fx_card_header)) }}
  .text : {{ *(.text*) }}
  .rodata : {{ *(.rodata*) *(.data.rel.ro*) *(.got*) }}
  {tail_rx}
  . = ALIGN(4096);
  __fx_pie_rx_end = .;
  .data : {{ *(.data*) }}
  . = ALIGN(4);
  __fx_pie_rw_file_end = .;
  .bss : {{ *(.bss*) *(COMMON) }}
  __fx_pie_mem_end = .;
  .dynamic : {{ *(.dynamic) }}
  .rela.dyn : {{ *(.rela.dyn) *(.rela.*) }}
  .dynsym : {{ *(.dynsym) }}
  .dynstr : {{ *(.dynstr) }}
  .hash : {{ *(.hash) }}
  .gnu.hash : {{ *(.gnu.hash) }}
  ASSERT(__fx_pie_mem_end <= {PIE_MAX_BYTES:#x}, "PIE image exceeds 16 MiB capacity")
  /DISCARD/ : {{ *(.comment) *(.eh_frame*) *(.note*) }}
}}
''', encoding='ascii')
    elf, response = out / f'{name}.elf', out / f'{name}.rsp'
    options = ('-m', 'aarch64elf', '-pie', '-Bsymbolic', '--gc-sections', '--no-undefined',
               '-z', 'nocopyreloc', '-z', 'norelro', '-T', script, *flags, *objects, '-o', elf)
    response.write_text('\n'.join('"' + (a.as_posix() if isinstance(a, Path) else a) + '"' for a in options),
                        encoding='utf-8')
    run('ld.lld', '@' + str(response), timeout=timeout)
    table = symbols(elf)
    pie = extract_pie_image(elf, table)
    if not 0 <= table[entry][0] < pie['rx_bytes']:
        raise ValueError(f'entry {entry} outside PIE RX region')
    return elf, pie, table


def build_core(destination, *, overwrite=False, timeout=180):
    out = new_output(destination, overwrite=overwrite)
    core_sources = (*SHARED, 'src/core_port.c', 'src/card_payload.c')
    objs = compile_pie_sources(out, 'main', core_sources, defines=(*FEATURES, 'FX_UNIVERSAL_CORE=1'), timeout=timeout)

    # Collect all Core exported functions and build sorted (hash64, addr) table (SL-33).
    export_names = defined_object_functions(objs)
    export_rows = sorted(((symbol_hash64(n), n) for n in export_names), key=lambda r: r[0])
    for i in range(1, len(export_rows)):
        if export_rows[i][0] == export_rows[i - 1][0]:
            raise ValueError(f'64-bit Core export hash collision: {export_rows[i - 1][1]} vs {export_rows[i][1]}')

    lines = [
        '.section .data.rel.ro.fx_core_exports,"aw",%progbits',
        '.p2align 3',
        '.global fx_core_exports',
        'fx_core_exports:',
        *(f'.quad {h:#018x}, {n}' for h, n in export_rows),
        '.section .rodata.fx_core_export_count,"a",%progbits',
        '.p2align 2',
        '.global fx_core_export_count',
        'fx_core_export_count:',
        f'.word {len(export_rows)}',
    ]
    export_src = out / 'core_exports_table.S'
    export_src.write_text('\n'.join(lines) + '\n', encoding='ascii')
    export_obj = compile_pie_sources(out, 'exports', (export_src,), defines=(*FEATURES, 'FX_UNIVERSAL_CORE=1'), timeout=timeout)

    elf, pie, table = link_pie(out, 'main', (*objs, *export_obj), 'fx_universal_core_start', timeout=timeout)
    entry = table['fx_universal_core_start'][0]

    # Compute canonical semantic Core<->Port ABI SHA-256 directly from Core's compiled descriptor (SL-33).
    desc_addr, desc_size, _ = table['fx_core_abi_descriptor']
    if desc_size < 40 or (desc_size % 4) != 0 or desc_addr + desc_size > pie['rx_bytes']:
        raise ValueError('invalid fx_core_abi_descriptor in Core ELF')
    desc_bytes = pie['image'][desc_addr:desc_addr + desc_size]
    core_abi_sha = hashlib.sha256(b'FXPORT-ABI-v3:' + desc_bytes).hexdigest()

    (out / 'main.bin').write_bytes(pie['image'])
    payload = pack_pie(pie['image'], pie['rx_bytes'], pie['rw_file_bytes'], pie['rw_mem_bytes'],
                       pie['relocs'], entry)
    card = out / 'FENESTRA'
    card.mkdir()
    (card / 'BOOT.BIN').write_bytes(payload)

    report = dict(
        abi=PORT_ABI,
        pie=True,
        core_sha256=sha(pie['image']),
        core_abi_sha256=core_abi_sha,
        core_bytes=len(pie['image']),
        port_bundle='FPB1',
        boot_bytes=len(payload),
        rx_bytes=pie['rx_bytes'],
        rw_file_bytes=pie['rw_file_bytes'],
        rw_mem_bytes=pie['rw_mem_bytes'],
        total_mem_bytes=pie['total_mem_bytes'],
        reloc_count=len(pie['relocs']),
        export_count=len(export_rows),
        entry=entry,
        exports={name: f'{h:016x}' for h, name in export_rows},
    )
    (out / 'core.json').write_text(json.dumps(report, indent=2) + '\n', encoding='ascii')
    return {key: value for key, value in report.items() if key != 'exports'}


def read_core(out):
    core = json.loads((out / 'core.json').read_bytes())
    payload = (out / 'FENESTRA/BOOT.BIN').read_bytes()
    image = (out / 'main.bin').read_bytes()
    parsed = parse_header(payload)
    if (core['abi'] != PORT_ABI or not core.get('pie') or
        core['core_bytes'] != len(image) or core['core_sha256'] != sha(image) or
        not parsed['pie'] or parsed['entry_offset'] != core['entry'] or
        parsed['pie']['rx_bytes'] != core['rx_bytes'] or
        parsed['pie']['rw_file_bytes'] != core['rw_file_bytes'] or
        parsed['pie']['rw_mem_bytes'] != core['rw_mem_bytes'] or
        parsed['pie']['reloc_count'] != core['reloc_count']):
        raise ValueError('Core receipt and PIE boot image differ')
    table = symbols(out / 'main.elf')
    pie = extract_pie_image(out / 'main.elf', table)
    if sha(image) != sha(pie['image']) or core['entry'] != table['fx_universal_core_start'][0]:
        raise ValueError('Core ELF does not match main.bin')
    desc_addr, desc_size, _ = table['fx_core_abi_descriptor']
    if desc_size < 40 or (desc_size % 4) != 0 or desc_addr + desc_size > pie['rx_bytes']:
        raise ValueError('invalid fx_core_abi_descriptor in Core ELF')
    want_abi = hashlib.sha256(b'FXPORT-ABI-v3:' + pie['image'][desc_addr:desc_addr + desc_size]).hexdigest()
    if core['core_abi_sha256'] != want_abi:
        raise ValueError('Core semantic ABI hash mismatch')
    for name, hex_hash in core['exports'].items():
        if name not in table or int(hex_hash, 16) != symbol_hash64(name) or not SAFE_SYMBOL.fullmatch(name):
            raise ValueError('Core export table integrity failure: ' + name)
    return core, payload


def native_link(target, firmware, out, *, native_capture=True, sensor_trace=False, event_trace=False,
                application_identity=None, port_defines=(), timeout=180):
    desc = target_build_descriptor(target)
    features = []
    if desc['supports_native_capture'] and native_capture:
        features.append('--native-capture')
    if desc['supports_trace_hooks']:
        if sensor_trace:
            features.append('--sensor-trace')
        if event_trace:
            features.append('--event-trace')
    if application_identity:
        features.extend(('--application-identity', application_identity))
    for d in port_defines:
        features.extend(('--port-define', d))
    run(sys.executable, '-B', ROOT / 'host' / desc['builder'], '--firmware', firmware, '--output-dir', out,
        '--card-port-inputs', '--timeout', str(timeout), *features, timeout=max(180, timeout * 4))
    return json.loads((out / 'port-inputs.json').read_bytes())


def native_objects(out, plan):
    objects = []
    for row in plan['objects']:
        if row['source'] in SHARED:
            continue
        image = (out / row['name']).resolve(strict=True)
        if image.parent != out or image.suffix != '.o' or image in objects or sha(image.read_bytes()) != row['sha256']:
            raise ValueError('invalid or duplicate native link input')
        objects.append(image)
    if not objects or not all(LINK_ROOT.fullmatch(flag) for flag in plan['roots']):
        raise ValueError('invalid native linker roots')
    return objects


def original_flow_pie(instruction, label):
    """Relocate one displaced stock instruction for a PIE DDR Port (64-bit PC-relative literal jumps)."""
    site, kind, args = instruction.address, instruction.mnemonic, instruction.op_str
    next_addr = site + 4
    if kind == 'b':
        target = int(args.removeprefix('#'), 0)
        return [f'ldr x16,{label}_tgt', 'br x16', '.balign 8', f'{label}_tgt: .quad {target:#x}']
    if kind == 'bl':
        target = int(args.removeprefix('#'), 0)
        return [
            f'ldr x30,{label}_ret', f'ldr x16,{label}_tgt', 'br x16',
            '.balign 8', f'{label}_ret: .quad {next_addr:#x}', f'{label}_tgt: .quad {target:#x}',
        ]
    if kind == 'blr' and args not in ('x30', 'lr'):
        return [f'ldr x30,{label}_ret', f'br {args}', '.balign 8', f'{label}_ret: .quad {next_addr:#x}']
    if kind.startswith('b.') or kind in ('cbz', 'cbnz', 'tbz', 'tbnz'):
        prefix, _, target_str = args.rpartition('#')
        target = int(target_str, 0)
        return [
            f'{kind} {prefix}{label}_taken',
            f'ldr x16,{label}_ret', 'br x16',
            f'{label}_taken:',
            f'ldr x16,{label}_tgt', 'br x16',
            '.balign 8', f'{label}_ret: .quad {next_addr:#x}', f'{label}_tgt: .quad {target:#x}',
        ]
    if kind not in {'add', 'and', 'br', 'cmp', 'ldr', 'ldp', 'ldrb', 'lsl', 'lsr', 'mov', 'movk',
                    'orr', 'ret', 'sub', 'subs', 'str', 'stp', 'strb'} or (kind == 'ldr' and '[' not in args):
        raise ValueError(f'unsupported displaced instruction at {site:#x}: {kind}')
    return [
        f'.inst {int.from_bytes(instruction.bytes, "little"):#x}',
        f'ldr x16,{label}_ret', 'br x16', '.balign 8', f'{label}_ret: .quad {next_addr:#x}',
    ]


def _u32_le(hex_word: str) -> str:
    return hex(int.from_bytes(bytes.fromhex(hex_word), 'little'))


def _load_z63_module_service_routes(original):
    spec = json.loads((ROOT / 'targets/z63-c201-module-services.json').read_text(encoding='utf-8'))
    out = []
    for row in spec['routes']:
        site = int(row['site'], 0)
        expect = int(row['before'], 0).to_bytes(4, 'little')
        actual = original[site - BASE:site - BASE + 4]
        if actual != expect:
            raise ValueError(f'Z6III module_service preimage mismatch at {site:#x}: {actual.hex()} != {expect.hex()}')
        out.append(dict(site=site, symbol=row['symbol'], link=bool(row['link']), before=expect.hex(), call_gate=bool(row.get('call_gate', False))))
    return out


def _inspect_port_tables(plan, original, services=()):
    from inspect_nor_resource import verify_nor_resource
    from inspect_nor_cpu import merge_byte_ranges, verify_nor_cpu
    from inspect_nor_layout import decode_layout
    from inspect_card_format import inspect_card_format
    from inspect_nvm_guard import inspect_nvm_guard
    from displaced import SITES as DISPLACED_SITES
    target = plan['target']
    resource = verify_nor_resource(target, original)
    nor_cpu = verify_nor_cpu(target, original)
    card_fmt = inspect_card_format(target, original)
    nvm_guard = inspect_nvm_guard(target, original)
    nor_layout = decode_layout(original, TARGETS[target]['nor_layout_offset'], BASE)
    [code_end] = [row['mapped_end'] for row in nor_layout if row['name'] == 'SOLID']
    nor_end = nor_layout[-1]['mapped_end']
    desc = target_build_descriptor(target)
    displaced_16 = set(DISPLACED_SITES[target].values())
    if desc['capture_trampolines_module']:
        import importlib
        cap_mod = importlib.import_module(desc['capture_trampolines_module'])
        displaced_16.update(addr for addr, _ in (*cap_mod.HOOKS.values(), *cap_mod.RUNTIME_HOOKS.values()))
    extra_routes = [
        dict(site=resource['site'], symbol='fx_card_nor_pointer_gate', link=False, before=resource['before']),
        dict(site=resource['site2'], symbol='fx_card_nor_pointer_gate', link=False, before=resource['before2']),
        dict(site=resource['site3'], symbol='fx_card_nor_rom_pointer_gate', link=False, before=resource['before3']),
        dict(site=resource['copy_submit'], symbol='fx_card_nor_copy_submit_gate', link=False, before=resource['copy_submit_before']),
        dict(site=nor_cpu['callback_wrapper'], symbol='fx_card_nor_callback_gate', link=False, before=nor_cpu['callback_wrapper_before']),
        dict(site=nor_cpu['mmu_unmap'], symbol='fx_card_nor_mmu_unmap_gate', link=False, before=nor_cpu['mmu_unmap_before']),
        dict(site=nor_cpu['mmu_map'], symbol='fx_card_nor_mmu_map_gate', link=False, before=nor_cpu['mmu_map_before']),
        dict(site=nor_cpu['mmu_protect'], symbol='fx_card_nor_mmu_protect_gate', link=False, before=nor_cpu['mmu_protect_before']),
        dict(site=nvm_guard['write_schema_site'], symbol='fx_card_nvm_write_schema_gate', link=False, before=nvm_guard['write_schema_before']),
        dict(site=nvm_guard['read_schema_site'], symbol='fx_card_nvm_read_schema_gate', link=False, before=nvm_guard['read_schema_before']),
        dict(site=nvm_guard['write_block_site'], symbol='fx_card_nvm_write_block_gate', link=False, before=nvm_guard['write_block_before']),
        dict(site=nvm_guard['read_block_site'], symbol='fx_card_nvm_read_block_gate', link=False, before=nvm_guard['read_block_before']),
        dict(site=nvm_guard['erase_block_site'], symbol='fx_card_nvm_erase_block_gate', link=False, before=nvm_guard['erase_block_before']),
    ]
    if target == 'z63-c201':
        from z63_fn3_layout import input_route
        import z63_safe_format_preimages
        extra_routes.extend(z63_safe_format_preimages.routes(original, card_fmt, TARGETS[target]['port']))
        extra_routes.extend(_load_z63_module_service_routes(original))
        extra_routes.append(input_route(original))
        extra_routes.extend(z63_port_services.checked_routes(services, [*plan['routes'], *extra_routes], displaced_16))
    else:
        extra_routes.extend([
            dict(site=card_fmt['format_site'], symbol='fx_card_safe_format_gate', link=False, before=card_fmt['format_before']),
            dict(site=card_fmt['format_mbr_site'], symbol='fx_card_safe_format_mbr_gate', link=False, before=card_fmt['format_mbr_before']),
        ])
    routes = sorted([*plan['routes'], *extra_routes], key=lambda row: row['site'])
    route_ranges = [(row['site'], row['site'] + (16 if row['site'] in displaced_16 else 4)) for row in routes]
    resource_ranges = [
        (resource['getter'], resource['getter'] + 20), (resource['getter2'], resource['getter2'] + 0x44),
        (resource['inner'], resource['inner'] + 40), (resource['describe'], resource['describe'] + 128),
        (resource['describe_inner'], resource['describe_inner'] + 236), (resource['descriptor'], resource['descriptor'] + 56),
        (resource['group'], resource['group'] + 64), (resource['bank_select'], resource['bank_select'] + 128),
        (resource['copy_submit'], resource['copy_submit'] + 0x108), (resource['copy_xlate'], resource['copy_xlate'] + 0x80),
        (resource['copy_wait'], resource['copy_wait'] + 0x80), (resource['copy_event_wait'], resource['copy_event_wait'] + 0x40),
    ]
    protected = merge_byte_ranges([*nor_cpu['protected_ranges'], *resource_ranges, *route_ranges])
    return dict(
        target=target, resource=resource, nor_cpu=nor_cpu, card_fmt=card_fmt,
        nvm_guard=nvm_guard, code_end=code_end, nor_end=nor_end, routes=routes, protected=protected,
    )


def _write_card_port_headers(out, plan, info, *, application_identity=None):
    target, card_fmt, nvm_guard, nor_cpu = info['target'], info['card_fmt'], info['nvm_guard'], info['nor_cpu']
    if target == 'z63-c201':
        from z63_fn3_layout import write_header
        [fn3] = [r for r in info['routes'] if r['symbol'] == 'fx_z63_fn3_report']
        write_header(out / 'fn3_sites.h', fn3, port=True)
    port_cfg = TARGETS[target]['port']
    boot_drive = TARGETS[target].get('boot_drive', 'A')
    media_dirs = [
        (boot_drive + d[1:]) if (len(d) >= 2 and d[1] == ':') else f'{boot_drive}:\\{d.lstrip(chr(92) + "/")}'
        for d in card_fmt['media_dirs']
    ]
    media_literals = ', '.join(json.dumps(d) for d in media_dirs)
    nvm_masks = ', '.join(f'UINT64_C({w:#018x})' for w in nvm_guard['masks'])
    replay_rows = ', '.join(f'{{{bid:#x}u, {sz:#x}u, (uintptr_t)UINT64_C({ram:#x})}}' for bid, ram, sz in nvm_guard['replay_blocks'])
    app_id = application_identity or plan['application_sha256']
    app_sha = ', '.join(str(b) for b in bytes.fromhex(app_id))
    ram_lo, ram_hi = nor_cpu['ram_range']
    defs = [
        f'#define FX_PORT_SF_ALLOC UINT64_C({port_cfg["HEAP_ALLOCATE"]:#x})',
        f'#define FX_PORT_SF_RELEASE UINT64_C({port_cfg["HEAP_RELEASE"]:#x})',
        f'#define FX_PORT_SF_DIR_OPEN UINT64_C({port_cfg["CARD_DIR_OPEN"]:#x})',
        f'#define FX_PORT_SF_DIR_NEXT UINT64_C({port_cfg["CARD_DIR_NEXT"]:#x})',
        f'#define FX_PORT_SF_DIR_CLOSE UINT64_C({port_cfg["CARD_DIR_CLOSE"]:#x})',
        f'#define FX_PORT_SF_UNLINK UINT64_C({port_cfg["CARD_UNLINK"]:#x})',
        f'#define FX_PORT_SF_RMDIR UINT64_C({card_fmt["rmdir"]:#x})',
        f'#define FX_PORT_SF_MKDIR UINT64_C({card_fmt["mkdir"]:#x})',
        f'#define FX_PORT_SF_SETATTR UINT64_C({card_fmt["setattr"]:#x})',
        f'#define FX_PORT_SF_MEDIA_DIRS {{{media_literals}}}',
        f"#define FX_PORT_SF_BOOT_DRIVE '{boot_drive}'",
        f'#define FX_PORT_NVM_MASKS {{{nvm_masks}}}',
        f'#define FX_PORT_NVM_REPLAY_SPECS {{{replay_rows}}}',
        f'#define FX_PORT_NVM_RAM_LO UINT64_C({ram_lo:#x})',
        f'#define FX_PORT_NVM_RAM_HI UINT64_C({ram_hi:#x})',
        f'#define FX_PORT_NVM_ALLOC UINT64_C({port_cfg["HEAP_ALLOCATE"]:#x})',
        f'#define FX_PORT_NVM_RELEASE UINT64_C({port_cfg["HEAP_RELEASE"]:#x})',
        f'#define FX_PORT_NVM_OPEN UINT64_C({port_cfg["CARD_OPEN"]:#x})',
        f'#define FX_PORT_NVM_READ UINT64_C({port_cfg["CARD_READ"]:#x})',
        f'#define FX_PORT_NVM_WRITE UINT64_C({port_cfg["CARD_WRITE"]:#x})',
        f'#define FX_PORT_NVM_CLOSE UINT64_C({port_cfg["CARD_CLOSE"]:#x})',
        f'#define FX_PORT_NVM_UNLINK UINT64_C({port_cfg["CARD_UNLINK"]:#x})',
        f'#define FX_PORT_NVM_MKDIR UINT64_C({card_fmt["mkdir"]:#x})',
        f'#define FX_PORT_NVM_TASK_DELAY UINT64_C({port_cfg["TASK_DELAY"]:#x})',
        f"#define FX_PORT_NVM_BOOT_DRIVE '{boot_drive}'",
        f'#define FX_PORT_NVM_TAG6 "{firmware_tag(app_id)}"',
        f'#define FX_PORT_NVM_TARGET_SHA {{{app_sha}}}',
    ]
    if target == 'z63-c201':
        from z63_safe_format_preimages import definitions
        defs.extend(definitions())
    (out / 'card_port_generated_data.h').write_text('\n'.join(defs) + '\n', encoding='ascii')


def _format_gates(target, fmt):
    if target == 'z63-c201':
        return []
    return [
        f'FX_CARD_SAFE_FORMAT_GATE fx_card_safe_format_gate,{_u32_le(fmt["format_before"])},{fmt["format_site"] + 4:#x}',
        f'FX_CARD_SAFE_FORMAT_GATE fx_card_safe_format_mbr_gate,{_u32_le(fmt["format_mbr_before"])},{fmt["format_mbr_site"] + 4:#x}',
    ]


def make_port_source(out, plan, core, original, boot_site, info=None, *, application_identity=None, services=()):
    from capstone import Cs, CS_ARCH_ARM64, CS_MODE_ARM
    decode, info = Cs(CS_ARCH_ARM64, CS_MODE_ARM), (_inspect_port_tables(plan, original, services) if info is None else info)
    _write_card_port_headers(out, plan, info, application_identity=application_identity)
    app_id = application_identity or plan['application_sha256']
    target, routes = info['target'], info['routes']
    res, ncpu, fmt, nvm = info['resource'], info['nor_cpu'], info['card_fmt'], info['nvm_guard']
    fns, tbls = TARGETS[target]['functions'], TARGETS[target]['tables']
    [dispatch] = [row['symbol'] for row in routes if row['site'] == boot_site]
    ram_args = ','.join(hex(x) for x in (*res['copy_ram'], *res['copy_alt_ram']))
    cpu_ptrs = (
        f'{tbls["rtos.mmu.context"][0]:#x}', f'{ncpu["mmu_translate"]:#x}', f'{ncpu["mmu_attributes"]:#x}',
        'fx_card_nor_mmu_map_original', 'fx_card_nor_mmu_unmap_original', f'{ncpu["mmu_invalidate"]:#x}',
        f'{ncpu["spin_init"]:#x}', f'{ncpu["spin_try"]:#x}', f'{ncpu["spin_unlock"]:#x}',
        f'{ncpu["mutex"]:#x}', f'{ncpu["event"]:#x}', f'{ncpu["callback"]:#x}',
        f'{ncpu["mutex_lock"]:#x}', f'{ncpu["mutex_try_lock"]:#x}', f'{ncpu["mutex_unlock"]:#x}',
        f'{ncpu["post"]:#x}', f'{ncpu["clear"]:#x}', f'{ncpu["event_wait"]:#x}',
    )
    asm = [
        '#include "port_card_gates.inc"',
        f'FX_CARD_PORT_HEADER_BEGIN {PORT_MAGIC:#x},{PORT_ABI},{HEADER.size}',
        '.byte ' + ','.join(str(v) for v in bytes.fromhex(app_id + core['core_abi_sha256'])),
        f'FX_CARD_PORT_HEADER_TAIL {dispatch}',
        'FX_CARD_PORT_U64_ITEM fx_port_services',
        'FX_CARD_PORT_PHASE_AND_TEXT',
        f'FX_CARD_NOR_POINTER_GATE fx_card_nor_pointer_gate,{res["inner"]:#x}',
        f'FX_CARD_NOR_POINTER_GATE fx_card_nor_rom_pointer_gate,{res["getter2_rom"]:#x}',
        f'FX_CARD_NOR_COPY_SUBMIT_GATE {_u32_le(res["copy_submit_before"])},{res["copy_submit"] + 4:#x},'
        f'{fns["rtos.memory.allocate"]:#x},{fns["rtos.memory.release"]:#x},{ram_args},'
        f'{ncpu["code_begin"]:#x},{info["nor_end"]:#x},{res["copy_xlate"]:#x}',
        'FX_CARD_NOR_CALLBACK_GATE',
        *(f'FX_CARD_NOR_MMU_GATE {k},{_u32_le(ncpu[f"mmu_{k}_before"])},{ncpu[f"mmu_{k}"] + 4:#x}' for k in ('unmap', 'map', 'protect')),
        *_format_gates(target, fmt),
        *(f'FX_CARD_NVM_WRITE_GATE fx_card_nvm_{k}_gate,fx_card_port_nvm_{k},{_u32_le(nvm[f"{k}_before"])},{nvm[f"{k}_site"] + 4:#x}'
          for k in ('write_schema', 'write_block', 'erase_block')),
        f'FX_CARD_NVM_READ_SCHEMA_GATE {_u32_le(nvm["read_schema_before"])},{nvm["read_schema_site"] + 4:#x}',
        f'FX_CARD_NVM_READ_BLOCK_GATE {_u32_le(nvm["read_block_before"])},{nvm["read_block_site"] + 4:#x}',
        'FX_CARD_NOR_CPU_PROTECTED_BEGIN',
        *(f'FX_CARD_NOR_CPU_PROTECTED_PAIR {a:#x},{b:#x}' for a, b in info['protected']),
        'FX_CARD_NOR_CPU_PROFILE_BEGIN',
        *(f'FX_CARD_PORT_U64_ITEM {p}' for p in cpu_ptrs),
        f'FX_CARD_NOR_CPU_PROFILE_END {ncpu["ram_range"][0]:#x},{ncpu["ram_range"][1]:#x},'
        f'{ncpu["code_begin"]:#x},{info["code_end"]:#x},{len(info["protected"])}',
    ]
    rows, observed = [], set()
    for index, row in enumerate(routes):
        site, extension, link, before = row['site'], row['symbol'], row['link'], bytes.fromhex(row['before'])
        if (not SAFE_SYMBOL.fullmatch(extension) or type(link) is not bool or site % 4 or site in observed or
            not BASE <= site <= BASE + (len(original) - 4 if original is not None else 0x8000000) or (ADDRESS <= site < RESERVATION_END) or
            (original is not None and before != original[site - BASE:site - BASE + 4])):
            raise ValueError('native route differs from the pinned application')
        observed.add(site)
        label = f'fx_card_port_gate_{index}'
        [instruction] = decode.disasm(before, site)
        if link and instruction.mnemonic not in ('bl', 'blr') and not row.get('call_gate'):
            raise ValueError(f'original native call differs at {site:#x}')
        asm.append(f'FX_CARD_ROUTE_GATE_PREFIX {label},{extension}')
        if site == boot_site:
            if link:
                raise ValueError('boot dispatch must be a tail branch')
            before = branch(site, LOADER)
            asm.append(f'FX_CARD_ROUTE_BOOT_FALLBACK {label},{LOADER:#x}' + (',fx_z63_off_dispatch' if target == 'z63-c201' else ''))
        else:
            asm.extend(original_flow_pie(instruction, label))
        rows.append(f'FX_CARD_ROUTE_ROW {label},{site:#x},{int.from_bytes(before, "little"):#x},{int(link)}')
    asm.extend(('FX_CARD_ROUTE_TABLE_BEGIN', *rows))
    source = out / 'card_port.S'
    source.write_text('\n'.join(asm) + '\n', encoding='ascii')
    (out / 'card_port_routes.h').write_text(f'extern const FxPortRoute fx_card_port_routes[{len(rows)}];\n', encoding='ascii')
    return source, dispatch, len(rows)


def build_port_iat_source(out, core_exports: dict, port_objects):
    """Build dynamic IAT + 12-byte call stubs for every Core function imported by this Port (SL-33)."""
    defined_in_port = set()
    for obj in port_objects:
        for line in run('llvm-nm', '--defined-only', obj).splitlines():
            parts = line.split()
            if len(parts) >= 3:
                defined_in_port.add(parts[-1])
    undef = undefined_symbols(port_objects) - defined_in_port
    # Symbols provided via linker --defsym or linker script stay excluded.
    needed = sorted(sym for sym in undef if sym in core_exports)
    lines = [
        '.section .rodata.fx_core_import_hashes,"a",%progbits', '.p2align 3',
        '.global fx_core_import_hashes', 'fx_core_import_hashes:',
    ]
    for sym in needed:
        lines.append(f'.quad 0x{core_exports[sym]}')
    lines.extend((
        '.section .bss.fx_core_iat,"aw",%nobits', '.p2align 3',
        '.global fx_core_iat', 'fx_core_iat:',
        f'.space {len(needed) * 8}',
        '.section .text.fx_core_iat_stubs,"ax",%progbits',
    ))
    for i, sym in enumerate(needed):
        off = i * 8
        lines.extend((
            '.p2align 2', f'.global {sym}', f'.type {sym},%function', f'{sym}:',
            f'adrp x16,fx_core_iat+{off}',
            f'ldr  x16,[x16,:lo12:(fx_core_iat+{off})]',
            'br   x16',
            f'.size {sym},.-{sym}',
        ))
    iat_src = out / 'port_core_iat.S'
    iat_src.write_text('\n'.join(lines) + '\n', encoding='ascii')
    return iat_src, needed


def _m6ga_body_sha256(original: bytes) -> str:
    from binascii import crc_hqx
    if len(original) <= 2 or crc_hqx(original, 0) != 0:
        raise ValueError('--m6ga-body-identity requires a CRC-16-suffixed EG member')
    return hashlib.sha256(original[:-2]).hexdigest()


def developer_card_mask(target, file):
    """Opt-in test builds match a checked switch record, never a USB command."""
    if file is None:
        return None
    if target != 'z63-c201' or file.is_symlink() or not file.is_file() or file.stat().st_size != 24:
        raise ValueError('expected a Z63 C2.01 test card with an FXGT6 switch record')
    raw = file.read_bytes()
    magic, master, mask, crc = struct.unpack('<8sIQI', raw)
    if (magic != b'FXGT6' + bytes(3) or master != 1 or zlib.crc32(raw[:20]) != crc
            or not mask & (1 << 41) or mask & ((1 << 21) | (1 << 30)) or mask >> 54):
        raise ValueError('require valid active FXGT6, bridge selected, no transient permission bits')
    return mask


def build_port(target, firmware, core_dir, destination, *, native_capture=True, sensor_trace=False, event_trace=False,
               overwrite=False, timeout=180, m6ga_body_identity=False, port_version=None, developer_card=None):
    firmware = firmware.resolve(strict=True)
    profile, original = load(target, firmware)
    app_id = _m6ga_body_sha256(original) if m6ga_body_identity else profile['sha256']
    port_defines = ['FX_CORE_PORT_DYNAMIC_DRIVE=1']
    test_mask = developer_card_mask(target, developer_card)
    if test_mask is not None:
        port_defines.append(f'FX_Z63_TEST_CARD_MASK=0x{test_mask:016x}ULL')
    services = z63_port_services.discover(original) if target == 'z63-c201' else []
    if services:
        port_defines.append(f'FX_Z63_SERVICE_COUNT={len(services)}u')
    if target == 'z63-c201':
        port_defines.append('FX_Z63_SHUTDOWN_CLEANUP=1')
    if port_version:
        from module_header import parse_port_version
        parse_port_version(port_version)
        port_defines.append(f'FX_PORT_VERSION_STR={json.dumps(port_version)}')
    core, payload = read_core(core_dir.resolve(strict=True))
    if target == 'z63-c201' and 'fx_core_boot_timing' in core['exports']:
        port_defines.append('FX_CORE_BOOT_TIMING=1')
    out = new_output(destination, overwrite=overwrite)
    # Use the loader's exact original dispatch preimage and verified native ABI.
    site, _ = native_inputs(target, profile, original, out)
    native = out / 'native'
    plan = native_link(target, firmware, native, native_capture=native_capture,
                       sensor_trace=sensor_trace, event_trace=event_trace,
                       application_identity=app_id if m6ga_body_identity else None,
                       port_defines=tuple(port_defines), timeout=timeout)
    if (plan['target'] != target or plan['application_sha256'] != profile['sha256']
        or not 0 < len(plan['routes']) <= 256):
        raise ValueError('native link receipt differs from the requested target')
    objects = native_objects(native, plan)
    source, dispatch, route_count = make_port_source(out, plan, core, original, site,
                                                     application_identity=app_id, services=services)
    desc = target_build_descriptor(target)
    z63_ms_sources = (
        'src/platform/z63_c201/z63_media.c',
        'src/platform/z63_c201/module_services/services.c',
        'src/platform/z63_c201/module_services/gates.S',
        'src/platform/z63_c201/module_services/language.c',
        'src/platform/z63_c201/module_services/core/language.c',
        'src/platform/z63_c201/module_services/grid.c',
        'src/platform/z63_c201/module_services/core/grid.c',
        'src/platform/z63_c201/module_services/shutter_sound.c',
        'src/platform/z63_c201/module_services/core/shutter_sound.c',
        'src/platform/z63_c201/module_services/orientation.c',
        'src/platform/z63_c201/module_services/core/video_orientation.c',
        'src/platform/z63_c201/module_services/power_status.c',
        'src/platform/z63_c201/module_services/core/power_status.c',
        'src/platform/z63_c201/module_services/highlight_metering.c',
        'src/platform/z63_c201/module_services/core/highlight_metering.c',
        'src/platform/z63_c201/module_services/af_subjects.c',
        'src/platform/z63_c201/module_services/core/af_subjects.c',
        'src/platform/z63_c201/module_services/subject_prefer.c',
        'src/platform/z63_c201/module_services/core/subject_prefer.c',
        'src/platform/z63_c201/module_services/ui_theme.c',
        'src/platform/z63_c201/module_services/core/ui_theme.c',
        'src/platform/z63_c201/module_services/core/ui_theme_assets.c',
        'src/platform/z63_c201/module_services/record_sound.c',
        'src/platform/z63_c201/module_services/core/record_sound.c',
        'src/platform/z63_c201/module_services/core/record_sound_dsp.c',
        'src/platform/z63_c201/module_services/photo_finish.c',
        'src/platform/z63_c201/module_services/core/photo_finish.c',
        'src/platform/z63_c201/module_services/display_scene.c',
        'src/platform/z63_c201/module_services/display_scene_gates.S',
        'src/platform/z63_c201/module_services/core/display_scene.c',
        'src/platform/z63_c201/module_services/stabilizer_guide.c',
        'src/platform/z63_c201/module_services/stabilizer_guide_gates.S',
        'src/platform/z63_c201/module_services/core/stabilizer_guide.c',
        'src/platform/z63_c201/module_services/core/stabilizer_guide_draw.c',
        'src/platform/z63_c201/module_services/recording_state.c',
        'src/platform/z63_c201/module_services/recording_state_gates.S',
        'src/platform/z63_c201/module_services/rewrite_port.c',
        'src/platform/z63_c201/module_services/video_rates.c',
        'src/platform/z63_c201/module_services/module_memory.c',
        'src/platform/z63_c201/module_services/core/module_memory.c',
        'src/platform/z63_c201/module_services/rewrite/h265_quality/src/h265_quality_port.c',
        'src/platform/z63_c201/module_services/rewrite/h265_quality/src/h265_quality_rule.c',
        'src/platform/z63_c201/module_services/rewrite/h265_quality/src/h265_quality_state.c',
        'src/platform/z63_c201/module_services/rewrite/h265_quality/src/h265_quality_gates.S',
        'src/platform/z63_c201/module_services/rewrite/prores_grades/src/prores_grades_writer.c',
        'src/platform/z63_c201/module_services/rewrite/prores_grades/src/prores_grades_description.c',
        'src/platform/z63_c201/module_services/rewrite/prores_grades/src/prores_grades_rate.c',
        'src/platform/z63_c201/module_services/rewrite/prores_grades/src/prores_grades_start_stub.S',
        'src/platform/z63_c201/module_services/audio_capture_filter.c',
        'src/platform/z63_c201/module_services/audio_capture_filter_gates.S',
        'src/platform/z63_c201/module_services/burst_c40_svc.c',
        'src/platform/z63_c201/module_services/burst_c40_gates.S',
        'src/platform/z63_c201/module_services/ai_model.c',
        'src/platform/z63_c201/module_services/gyro.c',
        'src/platform/z63_c201/module_services/gyro_hooks.c',
        'src/platform/z63_c201/module_services/gyro_ops.c',
        'src/platform/z63_c201/module_services/gyro_gates.S',
        'src/platform/z63_c201/module_services/nlog_nr.c',
        'src/platform/z63_c201/module_services/nlog_nr_gates.S',
        'src/platform/z63_c201/module_services/desqueeze.c',
        'src/platform/z63_c201/module_services/desqueeze_ops.c',
        'src/platform/z63_c201/module_services/desqueeze_gates.S',
        'src/platform/z63_c201/module_services/blacklevel.c',
        'src/platform/z63_c201/module_services/blacklevel_gates.S',
        'src/platform/z63_c201/module_services/raw_precapture.c',
        'src/platform/z63_c201/module_services/raw_precapture_ops.c',
        'src/platform/z63_c201/module_services/raw_precapture_gates.S',
        'src/platform/z63_c201/module_services/nraw_tier.c',
        'src/platform/z63_c201/module_services/nraw_tier_ops.c',
        'src/platform/z63_c201/module_services/nraw_tier_gates.S',
        'src/platform/z63_c201/module_services/r3d_ne.c',
        'src/platform/z63_c201/module_services/r3d_ne_writer.c',
        'src/platform/z63_c201/module_services/r3d_ne_gates.S',
        'src/platform/z63_c201/module_services/photo_enhance.c',
        'src/platform/z63_c201/module_services/photo_enhance_gates.S',
        'src/platform/z63_c201/module_services/photo_tools_svc.c',
        'src/platform/z63_c201/module_services/photo_tools_ops.c',
        'src/platform/z63_c201/module_services/photo_tools_hooks.c',
        'src/platform/z63_c201/module_services/photo_sdr_frame.c',
        'src/platform/z63_c201/module_services/photo_sdr_frame_gates.S',
        'src/platform/z63_c201/module_services/photo_sdr_codec.c',
        'src/platform/z63_c201/module_services/photo_sdr_codec_gates.S',
        'src/platform/z63_c201/module_services/photo_tools_gates.S',
        'src/platform/z63_c201/module_services/photo_nef_writer.c',
        'src/platform/z63_c201/module_services/af_overlay.c',
        'src/platform/z63_c201/module_services/fn3_svc.c',
        'src/platform/z63_c201/module_services/fn3_ops.c',
        'src/platform/z63_c201/module_services/fn3_settings.c',
        'src/platform/z63_c201/module_services/fn3_gates.S',
        'src/platform/z63_c201/module_services/video_color_svc.c',
        'src/platform/z63_c201/module_services/video_color_curves.c',
        'src/platform/z63_c201/module_services/video_color_pipe.c',
        'src/platform/z63_c201/module_services/video_color_gates.S',
        'src/platform/z63_c201/module_services/video_tone_svc.c',
        'src/platform/z63_c201/module_services/video_log_display_svc.c',
        'src/platform/z63_c201/module_services/opengate_svc.c',
        'src/platform/z63_c201/module_services/opengate_glue.c',
        'src/platform/z63_c201/module_services/opengate_ops.c',
        'src/platform/z63_c201/module_services/opengate_nraw.c',
        'src/platform/z63_c201/module_services/opengate_hooks.c',
        'src/platform/z63_c201/module_services/opengate_af.c',
        'src/platform/z63_c201/module_services/opengate_gates.S',
        'src/platform/z63_c201/native_menus/native_page_override.c',
        'src/platform/z63_c201/native_menus/menu3_registry.c',
        'src/platform/z63_c201/native_menus/menu3_ops.c',
        'src/platform/z63_c201/native_menus/menu3_query.c',
        'src/platform/z63_c201/native_menus/menu3_projection.c',
        'src/platform/z63_c201/native_menus/menu3_stock_ui.c',
        'src/platform/z63_c201/native_menus/video_native_pages.c',
        'src/platform/z63_c201/native_menus/video_native_pages_build.c',
        'src/platform/z63_c201/native_menus/imenu_strip.c',
        'src/platform/z63_c201/native_menus/imenu_strip_tables.c',
        'src/platform/z63_c201/native_menus/imenu_strip_gates.S',
        'src/platform/z63_c201/native_menus/photo_native_pages.c',
        'src/platform/z63_c201/native_menus/photo_native_pages_layout.c',
        'src/platform/z63_c201/native_menus/monitor_native_pages.c',
        'src/platform/z63_c201/native_menus/monitor_native_pages_layout.c',
        'src/platform/z63_c201/native_menus/ai_native_pages.c',
        'src/platform/z63_c201/native_menus/ai_native_pages_build.c',
        'src/platform/z63_c201/native_menus/ai_model_bridge.c',
    ) if target == 'z63-c201' else ()
    z63_ms_includes = (
        native / 'bindings',
        ROOT / 'src/platform/z63_c201/native_menus',
        ROOT / 'src/platform/z63_c201/module_services',
        ROOT / 'src/platform/z63_c201/module_services/port_abi',
        ROOT / 'src/platform/z63_c201/module_services/core',
        ROOT / 'src/platform/z63_c201/module_services/rewrite/common',
        ROOT / 'src/platform/z63_c201/module_services/rewrite/h265_quality',
        ROOT / 'src/platform/z63_c201/module_services/rewrite/h265_quality/src',
        ROOT / 'src/platform/z63_c201/module_services/rewrite/prores_grades',
        ROOT / 'src/platform/z63_c201/module_services/rewrite/prores_grades/src',
    ) if target == 'z63-c201' else ()
    port_c_sources = (
        source, 'src/card_boot_native.c', 'src/card_port_install.c',
        'src/card_safe_format.c',
        'src/platform/z63_c201/safe_format.c' if target == 'z63-c201' else 'src/platform/common/port_safe_format_glue.c',
        'src/nvm_guard.c', 'src/platform/common/port_nvm_guard_glue.c',
        *(('src/platform/z63_c201/z63_page_undo.c',) if target == 'z63-c201' else ()),
        *z63_ms_sources,
    )
    defines = (f'FX_CARD_PORT_ATTACH={desc["card_port_attach"]}', 'FX_CARD_PORT_INPUTS=1', *port_defines)
    port_c_objs = compile_pie_sources(out, 'port', port_c_sources, defines=defines,
                                      includes=z63_ms_includes, timeout=timeout)
    for service in services:
        service_objs = compile_pie_sources(
            out, 'service-' + service.name, service.sources,
            defines=(*defines, f'FX_Z63_SERVICE_BINDING="{service.binding}"', f'FX_Z63_SERVICE_VERSION={service.version}u'),
            includes=z63_ms_includes, timeout=timeout,
        )
        if service.routes:
            gates = symbols(service_objs[-1])
            for row in service.routes:
                symbol = row['symbol']
                if symbol not in gates or gates[symbol][2] != 'T':
                    raise ValueError(f'{service.name}: gates.S must define {symbol}')
        port_c_objs.extend(service_objs)
    all_port_objs = [*port_c_objs, *objects]
    iat_src, imported_core_syms = build_port_iat_source(out, core['exports'], all_port_objs)
    iat_obj = compile_pie_sources(out, 'iat', (iat_src,), timeout=timeout)

    # Pass --undefined on IAT symbols and keep Port routes/entries alive.
    elf, pie, table = link_pie(
        out, 'port', (*all_port_objs, *iat_obj), 'fx_card_port_install',
        flags=(*plan['roots'], '--undefined=fx_core_import_hashes', '--undefined=fx_core_iat'),
        tail_rx=(z63_port_services.REGISTRY if services else '') +
                '__fx_core_code_begin = 0; __fx_core_code_end = .; __fx_c110_code_end = .;',
        timeout=timeout,
    )
    if services:
        catalog = z63_port_services.verify_registry(services, pie, table)

    hashes_off = table['fx_core_import_hashes'][0] if imported_core_syms else 0
    iat_off = table['fx_core_iat'][0] if imported_core_syms else 0
    reloc_bytes = b''.join(struct.pack('<I', off) for off in pie['relocs'])
    patched = bytearray(pie['image']) + bytearray(reloc_bytes)
    # Stamp FxCorePort v2 PIE metadata fields at offset 80..112 before CRC-32!
    struct.pack_into(
        '<8I', patched, 80,
        pie['rx_bytes'], pie['rw_file_bytes'], pie['rw_mem_bytes'],
        len(pie['image']), len(pie['relocs']),
        len(imported_core_syms), hashes_off, iat_off,
    )
    port_crc = zlib.crc32(patched[16:], zlib.crc32(patched[:12])) & 0xffffffff
    struct.pack_into('<I', patched, 12, port_crc)
    image = bytes(patched)

    entries = tuple(table[name][0] for name in ('fx_card_port_install', 'fx_card_port_attach', dispatch, 'fx_port_services'))
    expected = (
        PORT_MAGIC, PORT_ABI, HEADER.size, port_crc,
        bytes.fromhex(app_id), bytes.fromhex(core['core_abi_sha256']),
        pie['rx_bytes'], pie['rw_file_bytes'], pie['rw_mem_bytes'],
        len(pie['image']), len(pie['relocs']),
        len(imported_core_syms), hashes_off, iat_off,
        *entries,
    )
    if HEADER.unpack_from(image) != expected or any(
        pc % 4 or not HEADER.size <= pc <= pie['rx_bytes'] - 4 for pc in entries
    ):
        raise ValueError('linked Port v3 entry table or identity differs')
    for name in PROFILES:
        address, size, kind = table[name]
        # Under -fpie, const profiles with function pointers live in .data.rel.ro
        # (nm kind 'D') inside [0..rx_bytes), which protect_rx locks read-only.
        if kind.upper() not in ('R', 'D') or address % 8 or not size or address + size > pie['rx_bytes']:
            raise ValueError('invalid read-only Port profile ' + name)

    tag = firmware_tag(app_id)
    card = out / 'FENESTRA'
    boot_path = card / boot_filename(app_id)
    path = card / 'PORTS' / (port_target_tag(target, app_id) + '.BIN')
    path.parent.mkdir(parents=True)
    boot_path.write_bytes(payload)
    path.write_bytes(image)
    report = dict(
        target=target,
        firmware_tag=tag,
        port_abi=PORT_ABI,
        pie=True,
        m6ga_body_identity=m6ga_body_identity,
        port_version=port_version,
        developer_card_mask=None if test_mask is None else hex(test_mask),
        core_sha256=core['core_sha256'],
        core_abi_sha256=core['core_abi_sha256'],
        boot_sha256=sha(payload),
        boot_file=boot_path.relative_to(out).as_posix(),
        application_sha256=app_id,
        port_sha256=sha(image),
        port_crc32=port_crc,
        port_bytes=len(image),
        port_rx_bytes=pie['rx_bytes'],
        port_rw_file_bytes=pie['rw_file_bytes'],
        port_rw_mem_bytes=pie['rw_mem_bytes'],
        port_total_mem_bytes=pie['total_mem_bytes'],
        port_reloc_count=len(pie['relocs']),
        port_core_imports=len(imported_core_syms),
        port_capacity=PIE_MAX_BYTES,
        port_file=path.relative_to(out).as_posix(),
        routes=route_count,
        veneer_island_bytes=route_count * 24,
        nor_pointer_redirect=True,
        nor_copy_redirect=True,
        nor_cpu_xip=True,
        nor_global_solid=True,
        safe_format_protection=True,
        nvm_persistence_guard=True,
        nvm_virtual_persistence=True,
    )
    if services:
        report['plugin_catalog'] = catalog
        report['port_services'] = [dict(name=s.name, binding=s.binding, version=s.version, routes=len(s.routes))
                                   for s in services]
    (out / 'build.json').write_text(json.dumps(report, indent=2) + '\n', encoding='ascii')
    return report
