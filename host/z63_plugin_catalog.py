"""Validate FXMC02 rows against the service and switch tables of one linked Port."""
import hashlib
import json
import re

from module_header import compare_port_version, parse_port_version
from z63_port_services import SDK_BINDING


def load_catalog(port, report):
    automatic = report is None
    if automatic:
        if port is None or port.parent.name.upper() != 'PORTS':
            return None
        report = port.parent.parent.parent / 'build.json'
        if not report.is_file():
            return None  # Legacy packaging from a standalone Port or application identity.
    data = json.loads(report.read_text(encoding='utf-8-sig'))
    if not isinstance(data, dict) or data.get('target') != 'z63-c201':
        raise ValueError('expected a C2.01 Port build report')
    if not port or hashlib.sha256(port.read_bytes()).hexdigest() != data.get('port_sha256'):
        raise ValueError('Port SHA-256 does not match build report')
    if automatic and 'plugin_catalog' not in data:
        return None  # Matching older builds predate the catalog.
    cat = data.get('plugin_catalog')
    if (not isinstance(cat, dict) or
            not all(isinstance(cat.get(k), dict) for k in ('bindings', 'binding_caps', 'menu3', 'switches')) or
            not all(isinstance(cat.get(k), list) for k in ('reserved', 'portable_bindings')) or
            not all(type(cat.get(k)) is int for k in ('portable_caps', 'portable_slots', 'places'))):
        raise ValueError('missing or invalid plugin_catalog in Port build report')
    return dict(cat, port_version=data.get('port_version'))


def check_entry(catalog, doc, header, entry, seen, places):
    stem, gate = entry['mod_id'], entry['menu']['id']
    pid, feature = doc['package_id'], entry['feature_id']
    switches = catalog['switches']
    ordinary = stem not in switches
    caps = header['required'] | header['optional']
    if ordinary:
        reserved = set(switches) | set(switches.values()) | set(catalog['reserved'])
        reserved.update(('dev_mode', 'burstc40', 'noise_filter', 'af_overlay'))
        if ({stem, gate} & reserved or gate != pid or feature != 'org.m6ga.' + gate or len(gate) > 22
                or entry['always_keep'] or entry['menu']['place'] == 19 or 'lifecycle' in doc):
            raise ValueError('invalid or reserved ordinary plugin identity, placement or lifecycle')
        if caps & ~catalog['portable_caps'] or doc.get('nor_overlays') or doc.get('provides_services'):
            raise ValueError('unsupported ordinary plugin capabilities')
        if len(seen) >= catalog['portable_slots']:
            raise ValueError('too many ordinary plugins')
        if any({stem, gate} & pair for pair in seen):
            raise ValueError('ordinary plugin stem and switch.id collision')
        seen.append({stem, gate})
    else:
        expected = switches[stem]
        identity = ('af_overlay', expected) if stem == 'afoverly' else (expected, 'org.m6ga.' + expected)
        if (pid, feature) != identity or gate != expected:
            raise ValueError('reviewed switch identity mismatch')
    for minimum in (header['min_port_version'], parse_port_version(doc['min_port_version'])
                    if 'min_port_version' in doc else 0):
        version = catalog['port_version']
        if minimum and (not version or compare_port_version(parse_port_version(version), minimum) < 0):
            raise ValueError('Port is older than min_port_version')
    for req in doc.get('requires', []):
        name = req.get('service')
        if not name:
            continue
        version = req.get('version', 0)
        if type(version) is not int or not 0 <= version <= 0xffffffff:
            raise ValueError(f'invalid service version for {name}')
        supported = catalog['bindings'].get(name)
        masks = req.get('menu3', {})
        if 'menu3' in req and (name != 'z63.menu' or not isinstance(masks, dict)):
            raise ValueError('menu3 requires a z63.menu service requirement')
        for key, value in masks.items():
            if key not in catalog['menu3'] or type(value) is not int or not 0 <= value <= 0xffffffff:
                raise ValueError(f'invalid menu3 requirement {key}')
        if req.get('optional'):
            continue
        if (not supported or (version and version != supported) or (SDK_BINDING | catalog['binding_caps'][name]) & ~caps
                or (ordinary and name not in catalog['portable_bindings'])):
            raise ValueError(f'unavailable service {name} version {version} or insufficient capabilities')
        for key, value in masks.items():
            if value & ~catalog['menu3'][key]:
                raise ValueError(f'unsupported menu3 {key}')
    native = doc['menus'].get('native_menus', [])
    if not isinstance(native, list):
        raise ValueError('native_menus must be a list')
    for menu in native:
        place = menu['place']
        if isinstance(place, str) and place in catalog['bindings'] and not ordinary:
            continue  # Some reviewed services own their stock row directly.
        if isinstance(place, str) and re.fullmatch(r'native_page:(?:[1-9]|1[0-5]):0x[0-9a-fA-F]{1,4}', place):
            if int(place.rsplit(':', 1)[1], 16):
                continue  # Availability of the stock page is checked at runtime.
        code = places.get(place) if isinstance(place, str) else place
        if type(code) is not int or not 0 < code < 32 or not catalog['places'] & (1 << code) or code in (12, 19):
            raise ValueError(f'unsupported native menu place {place!r}')
