"""List every place where a built card Port touches the stock firmware.

Reads only build outputs (z63_port.S and the port-*.o objects), so the list is
what was really compiled: route sites, stock functions called through absolute
stubs, preimage windows, and address constants in code or data. Each contact
keeps the source files that use it, so results can be grouped by feature.
"""
from __future__ import annotations

from pathlib import Path
import re
import struct

IMAGE_LOW = 0x40160000
IMAGE_HIGH = 0x46000000
RUNTIME_LOW = 0xa00000000
RUNTIME_HIGH = 0xa07000000
# Reserved for the Loader and the Port itself: not stock content.
OWN_RANGES = ((0x401a0000, 0x40200000),)

_QUAD = re.compile(r'\.quad (0x[0-9a-f]+)$')
_PREIMAGE = re.compile(r'\.section \.rodata\.(\w+)_preimages,')


def kind_of(address: int) -> str | None:
    if any(low <= address < high for low, high in OWN_RANGES):
        return None
    if IMAGE_LOW <= address < IMAGE_HIGH:
        return 'image'
    if RUNTIME_LOW <= address < RUNTIME_HIGH:
        return 'runtime'
    return None


def parse_port_source(text: str) -> list[dict]:
    """Routes, stock function stubs and preimage windows of a generated Port."""
    lines = text.splitlines()
    wrapped, contacts = {}, []
    for index, line in enumerate(lines):
        if line.startswith('z63_route_wrap_') and lines[index + 2].startswith('b '):
            wrapped[line[:-1]] = lines[index + 2][2:]
    window = None
    for index, line in enumerate(lines):
        section = _PREIMAGE.match(line)
        if section:
            window = section.group(1)
        elif line.startswith('.section'):
            window = None
        quad = _QUAD.match(line)
        if window and quad and index + 1 < len(lines) and lines[index + 1].startswith('.word '):
            size = int(lines[index + 1][6:].split(',')[0], 0)
            contacts.append(dict(kind='window', address=int(quad.group(1), 0), bytes=size,
                                 name=window, sources=['preimages/' + window]))
        if line == 'ldr x16,1f' and lines[index + 1] == 'br x16' and lines[index + 2].startswith('1: .quad '):
            contacts.append(dict(kind='function', address=int(lines[index + 2][9:], 0), bytes=4,
                                 name=lines[index - 1][:-1], sources=[]))
        if line.startswith('.quad ') and not quad and index + 1 < len(lines):
            row = lines[index + 1]
            if row.startswith('.word ') and row.count(',') == 3:
                site, before, link, owner = (int(x, 0) for x in row[6:].split(','))
                name = line[6:]
                contacts.append(dict(kind='route', address=site, bytes=4, word=before, link=link,
                                     name=wrapped.get(name, name), owner=owner, sources=[]))
    return contacts


def read_object(data: bytes) -> dict:
    """Minimal ELF64 little-endian relocatable reader."""
    if data[:6] != b'\x7fELF\x02\x01':
        raise ValueError('not a little-endian ELF64 object')
    table, = struct.unpack_from('<Q', data, 40)
    size, count, _ = struct.unpack_from('<3H', data, 58)
    sections = [struct.unpack_from('<IIQQQQIIQQ', data, table + i * size) for i in range(count)]
    result = dict(file=None, defined=set(), undefined=set(), code=[], data=[])
    for kind, flags, offset, length in ((s[1], s[2], s[4], s[5]) for s in sections):
        if kind == 1 and flags & 2:
            result['code' if flags & 4 else 'data'].append(data[offset:offset + length])
    for s in sections:
        if s[1] != 2:
            continue
        strings = sections[s[6]]
        blob = data[strings[4]:strings[4] + strings[5]]
        for at in range(s[4], s[4] + s[5], 24):
            name, info, _other, section = struct.unpack_from('<IBBH', data, at)
            text = blob[name:blob.index(b'\0', name)].decode()
            if info & 15 == 4:
                result['file'] = text
            elif text and not text.startswith(('$', '.')):
                result['undefined' if section == 0 else 'defined'].add(text)
    return result


def code_constants(code: bytes) -> set[int]:
    """Values built by MOVZ/MOVK runs, including every completed step."""
    values, regs = set(), {}
    for word, in struct.iter_unpack('<I', code[:len(code) & ~3]):
        top = word & 0x7f800000
        if top in (0x52800000, 0x72800000):
            reg, shift = word & 31, (word >> 21 & 3) * 16
            part = (word >> 5 & 0xffff) << shift
            if top == 0x52800000:
                regs[reg] = part
            elif reg in regs:
                regs[reg] = regs[reg] & ~(0xffff << shift) | part
            else:
                continue
            values.add(regs[reg])
        elif word & 0xfc000000 == 0x94000000 or word & 0xfffffc1f == 0xd63f0000:
            for reg in range(19):
                regs.pop(reg, None)
    return values


def data_constants(data: bytes) -> set[int]:
    end = len(data) & ~7
    values = {v for v, in struct.iter_unpack('<Q', data[:end])}
    return values


def source_literals(root: Path, folders) -> dict[int, set[str]]:
    """Names given to an address by a #define, for readable reports."""
    pattern = re.compile(r'#define\s+(\w+)\s+.*?(0x[0-9a-fA-F]{8,9})')
    names: dict[int, set[str]] = {}
    for folder in folders:
        for path in (root / folder).rglob('*.[ch]'):
            for line in path.read_text(encoding='utf-8', errors='replace').splitlines():
                match = pattern.match(line)
                if match:
                    names.setdefault(int(match.group(2), 16), set()).add(match.group(1))
    return names


def collect(build: Path, root: Path) -> list[dict]:
    contacts = parse_port_source((build / 'z63_port.S').read_text(encoding='ascii'))
    fn3 = build / 'fn3_sites.h'
    if fn3.is_file():
        for site, before in re.findall(r'\{(0x[0-9a-f]+)u, (0x[0-9a-f]+)u, 0x[0-9a-f]+u\}',
                                       fn3.read_text(encoding='ascii')):
            contacts.append(dict(kind='patch', address=int(site, 0), bytes=4, word=int(before, 0),
                                 name='fn3_sites', sources=['z63_fn3.c']))
    labels = {}
    for path in (*(root / 'src').glob('*.S'), *(root / 'src/platform/z63_c201').rglob('*.S')):
        for name in re.findall(r'^(\w+):', path.read_text(encoding='utf-8'), re.M):
            labels.setdefault(name, path.name)
    names = source_literals(root, ('src/platform', 'include', 'core', 'adapters'))
    users, owners, constants = {}, {}, {}
    for path in sorted(build.glob('port-*.o'), key=lambda p: int(p.stem[5:])):
        obj = read_object(path.read_bytes())
        source = obj['file']
        if source is None:
            source = next((labels[n] for n in sorted(obj['defined']) if n in labels and n != 'z63_port_gate'), 'z63_port.S')
        source = Path(source).name
        if source == 'z63_port.S':  # generated: already listed row by row
            continue
        for name in obj['undefined']:
            users.setdefault(name, set()).add(source)
        for name in obj['defined']:
            owners.setdefault(name, source)
        found = set().union(*map(code_constants, obj['code'])) if obj['code'] else set()
        for blob in (*obj['data'], *obj['code']):
            found |= data_constants(blob)
        for value in found:
            if kind_of(value):
                constants.setdefault(value, set()).add(source)
    for row in contacts:
        if row['kind'] == 'route':
            row['sources'] = [owners.get(row['name'], 'z63_port.S')]
        elif row['kind'] == 'function':
            row['sources'] = sorted(users.get(row['name'], ())) or ['z63_port.S']
    contacts = [r for r in contacts if kind_of(r['address'])]
    known = {(r['address'], s) for r in contacts for s in r['sources']}
    for value, sources in sorted(constants.items()):
        left = sorted(s for s in sources if (value, s) not in known)
        if left:
            contacts.append(dict(kind='constant', address=value, bytes=4,
                                 name=','.join(sorted(names.get(value, ()))) or f'{value:#x}', sources=left))
    return contacts
