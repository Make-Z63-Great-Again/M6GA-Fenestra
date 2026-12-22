"""Carry the firmware contacts of a built Port to another MAIN image.

Give the image the Port was built for, its build folder, and the new image. The
result says for every contact where it is in the new image, how that was proven,
and how sure it is; and per feature how many places are ready. Addresses only:
a found place still needs its structures, ids and register use checked.
"""
from __future__ import annotations

import argparse
from collections import Counter
import json
from pathlib import Path
import re

from firmware_match import Image, Matcher
from locate_profile import locate_parts, normalize_locate_firmware
from port_contacts import collect

ROOT = Path(__file__).resolve().parents[1]
STATES = ('found', 'likely', 'ambiguous', 'missing')

# Feature: pattern over source file names, preimage groups and gate names.
FEATURES = (
    ('boot and files', r'card_boot|card_port_install|boot_|hot_resume|startup|^task|^port\.c|preimage\.c|module_|z63_file|z63_gate|z63_port_gate|stock_ry_'),
    ('settings write guard', r'nvm|data_service'),
    ('USB and debug bridge', r'ptp|debug_'),
    ('safe format', r'safe_format'),
    ('AF overlay', r'af_overlay|z63_af_gate'),
    ('black level', r'blacklevel'),
    ('H.265 quality', r'h265'),
    ('shutter sound', r'wav_'),
    ('RAW precapture', r'raw_precapture|_pc_'),
    ('AI models', r'z63_c6|z63_ai'),
    ('desqueeze', r'desqueeze|z63_c24'),
    ('dehaze', r'dehaze'),
    ('Fn3 key', r'fn3'),
    ('ProRes', r'prores'),
    ('R3D NE', r'r3d'),
    ('N-RAW tiers', r'nraw'),
    ('N-Log noise reduction', r'nlog_nr'),
    ('view assist and LUT', r'view_assist|lut3d'),
    ('Log curve and colour', r'log_|photo_log|z63_tone'),
    ('Open Gate', r'opengate|imenu'),
    ('video menu controls', r'video_controls'),
    ('recording and card trace', r'record_|movie_trace|audio_capture'),
    ('gyro', r'gyro'),
    ('photo tools', r'photo_|pixel_shift'),
    ('menu and texts', r'menu|sdk|resources|z63_(page|text|font|navigate)_|z63_callbacks'),
    ('shared checks', r'item51'),
)


def feature(names) -> str:
    text = ' '.join(names)
    return next((title for title, pattern in FEATURES if re.search(pattern, text)), 'other')


def group(contacts) -> None:
    """Attach a feature; a shared preimage window goes to who uses its places."""
    for row in contacts:
        names = [s for s in row['sources'] if s != 'z63_port.S'] or [row['name']]
        row['features'] = sorted({feature([name]) for name in names})
    placed = [r for r in contacts if r['kind'] != 'window']
    for row in contacts:
        if row['kind'] == 'window' and row['features'] == ['shared checks']:
            users = {f for r in placed if row['address'] <= r['address'] < row['address'] + row['bytes']
                     for f in r['features']}
            row['features'] = sorted(users) or row['features']


def summary(rows) -> list[dict]:
    table = {}
    for row in rows:
        for name in row['features']:
            line = table.setdefault(name, dict(feature=name, places=set(), **{s: 0 for s in STATES}))
            if row['address'] in line['places']:
                continue
            line['places'].add(row['address'])
            line[row['result']['status']] += 1
    for line in table.values():
        line['places'] = len(line['places'])
    return sorted(table.values(), key=lambda r: (-(r['found'] + r['likely']) / r['places'], r['feature']))


def markdown(title, rows) -> str:
    lines = [f'| {title} | places | ' + ' | '.join(STATES) + ' | found + likely |',
             '|---' * 7 + '|']
    for r in rows:
        ready = (r['found'] + r['likely']) * 100 // r['places']
        lines.append(f"| {r['feature']} | {r['places']} | " + ' | '.join(str(r[s]) for s in STATES) + f' | {ready}% |')
    return '\n'.join(lines) + '\n'


def cross_check(matcher: Matcher) -> list[dict]:
    """Compare with the structural locator, which does not use the reference image.

    Only answers that both images give are compared. A difference is a question
    for a person, not a verdict: either side can be wrong.
    """
    def leaves(value, path=''):
        if isinstance(value, dict):
            for key, item in value.items():
                yield from leaves(item, f'{path}.{key}' if path else key)
        elif isinstance(value, (list, tuple)):
            for index, item in enumerate(value):
                yield from leaves(item, f'{path}[{index}]')
        elif isinstance(value, int) and not isinstance(value, bool):
            yield path, value
    skip = ('nor_layout', 'native_pages')
    sides = [dict(leaves({k: v for k, v in locate_parts(image.data, image.base)[0].items() if k not in skip}))
             for image in (matcher.source, matcher.target)]
    rows = []
    for name, value in sides[0].items():
        if value >= matcher.source.base and name in sides[1]:
            result = matcher.carry(value)
            rows.append(dict(name=name, reference=value, structural=sides[1][name],
                             carried=result.get('address'), status=result['status'],
                             agrees=result.get('address') == sides[1][name]))
    return rows


def locate(reference: bytes, target: bytes, contacts: list[dict]) -> dict:
    matcher = Matcher(Image(reference), Image(target))
    group(contacts)
    matcher.follow(sorted({row['address'] for row in contacts}))
    cache = {}
    for row in contacts:
        key = row['address'], row['bytes'] if row['kind'] == 'window' else 0
        if key not in cache:
            cache[key] = matcher.carry(*key)
        row['result'] = cache[key]
    how = Counter(method for _b, method in matcher.pairs.values())
    return dict(schema='fenestra.carried-contacts/v1',
                functions=dict(reference=len(matcher.source.starts), target=len(matcher.target.starts),
                               matched=len(matcher.pairs), methods=dict(how), other_compiler=matcher.loose),
                structural=cross_check(matcher), features=summary(contacts), contacts=contacts)


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--reference', type=Path, required=True, help='MAIN image the Port was built for')
    parser.add_argument('--port-build', type=Path, required=True, help='output folder of card-port for that image')
    parser.add_argument('--firmware', type=Path, required=True, help='MAIN image to search')
    parser.add_argument('--output', type=Path, required=True, help='JSON report; a .md table is written beside it')
    args = parser.parse_args(argv)
    images = [normalize_locate_firmware(p.resolve(strict=True).read_bytes()) for p in (args.reference, args.firmware)]
    report = locate(*images, collect(args.port_build.resolve(strict=True), ROOT))

    def plain(value):
        if isinstance(value, dict):
            return {k: plain(v) for k, v in value.items()}
        if isinstance(value, list):
            return [plain(v) for v in value]
        return hex(value) if type(value) is int and value >= 0x10000 else value
    args.output.write_text(json.dumps(plain(report), indent=1) + '\n', encoding='utf-8')
    table = markdown('feature', report['features'])
    args.output.with_suffix('.md').write_text(table, encoding='utf-8')
    print(table)
    checks = Counter((r['status'], r['agrees']) for r in report['structural'])
    print('functions:', report['functions'])
    print('structural cross-check (status, agrees):', dict(checks))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
