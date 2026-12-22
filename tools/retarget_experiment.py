"""Write a copy of the source tree with its Z6III C2.01 addresses moved to another image.

EXPERIMENT ONLY. It answers "how far is a Port for this firmware?", it does not
make a supported target. Addresses are carried by host/firmware_match.py; stock
words and digests are replaced only where the old value is proven against the
reference image. Every address without a sure answer is listed in RETARGET.json,
and values that are not addresses (structure offsets, menu ids, register use)
are not touched unless --shift-ids says so. Keep the copy out of the repository:
it contains data derived from firmware.
"""
from __future__ import annotations

import argparse
from hashlib import sha256
import json
from pathlib import Path
import re
import shutil
import struct
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'host'))

from firmware_match import BASE, Image, Matcher
from locate_profile import normalize_locate_firmware
from port_contacts import kind_of

FOLDERS = ('host', 'src/platform/z63_c201', 'include', 'core', 'adapters')
SUFFIXES = {'.py', '.c', '.h', '.S', '.inc', '.json'}
NUMBER = re.compile(r'(?<![0-9A-Za-z_])0[xX]([0-9a-fA-F]{8,10})(?![0-9a-fA-F])')
DIGEST = re.compile(r"(?<![0-9a-f])[0-9a-f]{64}(?![0-9a-f])")
INTEGER = re.compile(r'(?<![0-9A-Za-z_])(0[xX][0-9a-fA-F]+|[1-9][0-9]*)(?![0-9A-Za-z])')
ID = re.compile(r'(?<![0-9A-Za-z_])0[xX]([0-9a-fA-F]{4})([uU]?)(?![0-9A-Za-z])')


# The two instructions can also stand in two Python strings of a source generator.
GAP = r"""["',\s]+"""
PAIR = re.compile(r'(movz?\s+(x\d+),\s*#)(\w+)(' + GAP + r'movk\s+\2,\s*#)(\w+)(,\s*lsl #16)'
                  r'(?:(' + GAP + r'movk\s+\2,\s*#)(\w+)(,\s*lsl #32))?')


class Retarget:
    def __init__(self, reference, target):
        self.old, self.new = reference, target
        self.matcher = Matcher(Image(reference), Image(target))
        self.answers, self.stale, self.displaced = {}, [], {}
        # The menu and settings tables name the start of the initialised data block.
        self.block = {image: image.runtime_delta() for image in (self.matcher.source, self.matcher.target)}

    def carry(self, address):
        if address not in self.answers:
            self.answers[address] = self.matcher.carry(address)
        return self.answers[address].get('address', address)

    def bytes_at(self, data, image, address, size):
        offset = image.offset(address)
        return None if offset is None else data[offset:offset + size]

    def text(self, name, text, shift):
        """Digests first, while the old addresses still stand beside them."""
        numbers = [(m.start(), int(m.group(1), 0)) for m in INTEGER.finditer(text)]

        def digest(match):
            near = [v for at, v in numbers if match.start() - 400 < at < match.start()][-16:]
            addresses = [v for v in near if kind_of(v)]
            for address in reversed(addresses):
                for size in {v for v in near if 0 < v <= 0x8000} | {4, 16}:
                    blob = self.bytes_at(self.old, self.matcher.source, address, size)
                    if blob and sha256(blob).hexdigest() == match.group(0):
                        moved = self.bytes_at(self.new, self.matcher.target, self.carry(address), size)
                        if moved:
                            return sha256(moved).hexdigest()
            self.stale.append(f'{name}: digest at {match.start()} kept')
            return match.group(0)

        def word(match):
            """A stock instruction right after its own address."""
            value = int(match.group(2), 16)
            address = int(match.group(1), 16)
            if kind_of(address) != 'image':
                return match.group(0)
            blob = self.bytes_at(self.old, self.matcher.source, address, 4)
            if len(blob) == 4 and struct.unpack('<I', blob)[0] == value:
                moved, = struct.unpack('<I', self.bytes_at(self.new, self.matcher.target, self.carry(address), 4))
                # Branches and ADRP change with every link. Another changed word is
                # an instruction that a handler may repeat with the old number.
                if moved != value and value & 0x7c000000 != 0x14000000 and value & 0x9f000000 != 0x90000000:
                    self.displaced[f'{address:#x}'] = [f'{value:08x}', f'{moved:08x}']
                return match.group(0)[:match.start(2) - match.start()] + f'{moved:08x}' + \
                    match.group(0)[match.end(2) - match.start():]
            return match.group(0)

        def number(match):
            value = int(match.group(1), 16)
            return match.group(0) if not kind_of(value) else f'{self.carry(value):#x}'
        starts = {v - self.block[self.matcher.source] for _at, v in numbers if kind_of(v) == 'runtime'} \
            if self.block[self.matcher.source] else set()

        def block(match):
            """DATA_OFFSET, RAM_OFFSET: file offset of a runtime address in the same file."""
            offset = int(match.group(2), 16)
            if offset not in starts:
                return match.group(0)
            moved = offset + self.block[self.matcher.source] - self.block[self.matcher.target]
            return f'{match.group(1)}{moved:#x}'
        def pair(match):
            """An address loaded by MOVZ and MOVK in assembly source."""
            parts = [int(match.group(i) or '0', 0) for i in (3, 5, 8)]
            value = parts[0] | parts[1] << 16 | parts[2] << 32
            if not kind_of(value):
                return match.group(0)
            moved = self.carry(value)
            text = f'{match[1]}{moved & 0xffff:#x}{match[4]}{moved >> 16 & 0xffff:#x}{match[6]}'
            return text + (f'{match[7]}{moved >> 32:#x}{match[9]}' if match[7] else '')
        text = DIGEST.sub(digest, text)
        text = PAIR.sub(pair, text)
        text = re.sub(r'(OFFSET = )(0[xX][0-9a-fA-F]+)', block, text)
        text = re.sub(r"0[xX]([0-9a-fA-F]{8})[uUlL)]*,\s*0[xX]([0-9a-fA-F]{1,8})(?![0-9a-fA-F])", word, text)
        text = NUMBER.sub(number, text)
        if shift:
            low, high, delta, files = shift
            if re.search(files, Path(name).name):
                text = ID.sub(lambda m: f'{int(m.group(1), 16) + delta:#06x}{m.group(2)}'
                              if low <= int(m.group(1), 16) < high and not m.group(1).endswith('00')
                              else m.group(0), text)
        return text


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--reference', type=Path, required=True, help='Z6III C2.01 MAIN image')
    parser.add_argument('--firmware', type=Path, required=True, help='MAIN image of the experiment')
    parser.add_argument('--output', type=Path, required=True, help='new folder outside the repository')
    parser.add_argument('--target', required=True, help='name of the experimental target, for example z63-c200x')
    parser.add_argument('--shift-ids', help='LOW,HIGH,DELTA,FILE_REGEX for a renumbered id range')
    parser.add_argument('--fix', action='append', default=[], metavar='OLD=NEW',
                        help='answer checked by hand for one address the search could not settle')
    parser.add_argument('--manifest', type=Path, action='append', default=[],
                        help='plugin hook manifest to move as well (written to manifests/<owner>.json)')
    args = parser.parse_args(argv)
    out = args.output.resolve()
    if out.is_relative_to(ROOT) or out.exists():
        parser.error('--output must be a new folder outside the repository')
    shift = None
    if args.shift_ids:
        low, high, delta, files = args.shift_ids.split(',', 3)
        shift = int(low, 0), int(high, 0), int(delta, 0), files
    images = [normalize_locate_firmware(p.resolve(strict=True).read_bytes()) for p in (args.reference, args.firmware)]
    work = Retarget(*images)
    wanted = set()
    for folder in FOLDERS:
        for path in (ROOT / folder).rglob('*'):
            if path.suffix in SUFFIXES:
                wanted |= {int(m.group(1), 16) for m in NUMBER.finditer(path.read_text(encoding='utf-8'))}
    work.matcher.follow(sorted(v for v in wanted if kind_of(v)))
    for old, new in (pair.split('=') for pair in args.fix):
        work.answers[int(old, 0)] = dict(status='found', address=int(new, 0), how='given on the command line')
    shutil.copytree(ROOT, out, ignore=shutil.ignore_patterns('.git', '__pycache__', 'build'))
    for folder in FOLDERS:
        for path in (out / folder).rglob('*'):
            if path.suffix in SUFFIXES and path.is_file():
                before = path.read_text(encoding='utf-8')
                after = work.text(path.relative_to(out).as_posix(), before, shift).replace('z63-c201', args.target)
                if after != before:
                    path.write_text(after, encoding='utf-8', newline='\n')
    for path in args.manifest:
        manifest = json.loads(path.read_text(encoding='utf-8'))
        for row in manifest['routes']:
            site = int(row['site'], 0)
            old, = struct.unpack('<I', work.bytes_at(work.old, work.matcher.source, site, 4))
            if old != int(row['before'], 0):
                raise ValueError(f'{path}: {row["site"]} does not match the reference image')
            moved, = struct.unpack('<I', work.bytes_at(work.new, work.matcher.target, work.carry(site), 4))
            row.update(site=f'{work.carry(site):#x}', before=f'{moved:#010x}')
            if 'target' in row:
                row['target'] = f'{work.carry(int(row["target"], 0)):#x}'
        manifest['stock'] = {name: f'{work.carry(int(value, 0)):#x}' for name, value in manifest.get('stock', {}).items()}
        (out / 'manifests').mkdir(exist_ok=True)
        (out / 'manifests' / f'{manifest["owner"]}.json').write_text(json.dumps(manifest, indent=2) + '\n', encoding='utf-8')
    unsure = {f'{a:#x}': {k: hex(v) if k in ('address', 'function') else v for k, v in r.items()}
              for a, r in sorted(work.answers.items()) if r['status'] in ('ambiguous', 'missing')}
    (out / 'RETARGET.json').write_text(json.dumps(dict(
        target=args.target, status='experiment, not a supported target', addresses=len(work.answers),
        base=hex(BASE), unsure=unsure, stale=work.stale,
        displaced_words_changed=work.displaced), indent=1) + '\n', encoding='utf-8')
    print(len(work.answers), 'addresses,', len(unsure), 'unsure,', len(work.stale), 'digests kept')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
