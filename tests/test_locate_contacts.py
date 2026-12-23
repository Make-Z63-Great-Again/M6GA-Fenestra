"""Carrying addresses between images, on synthetic code only (no firmware)."""
from hashlib import sha256
from pathlib import Path
import random
import struct
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / 'host'), str(ROOT / 'tools')]

from firmware_match import BASE, RET, Image, Matcher, align, branch_target, normalise
from locate_contacts import feature, group, summary
from port_contacts import code_constants, parse_port_source
from retarget_experiment import Retarget

GAP = 0x50000
DATA = 0x100000                 # file offset of the data block


def bl(pc, target):
    return 0x94000000 | (target - pc) // 4 & 0x03ffffff


def mov64(value, reg):
    return [(0xd2800000 if lane == 0 else 0xf2800000) | lane << 21 | (value >> 16 * lane & 0xffff) << 5 | reg
            for lane in range(3)]


def make(functions, tables, *, pad=0, rename=None):
    """Link functions [(name, items)] and tables; items are words or symbols."""
    addresses, at = {}, BASE + 0x100 + pad
    for name, items in functions:
        addresses[name] = at
        at += 4 * (1 + sum(3 if isinstance(i, tuple) and i[0] == 'data' else 1 for i in items))
    end, place = at, BASE + DATA + pad * 2
    for name, words in tables:
        addresses[name] = place
        place += 8 * len(words)
    image = bytearray(DATA + 0x20000)
    for name, items in functions:
        words = []
        for item in items:
            pc = addresses[name] + 4 * len(words)
            if isinstance(item, int):
                words.append(rename(item) if rename else item)
            elif item[0] == 'call':
                words.append(bl(pc, addresses[item[1]]))
            else:
                words += mov64(addresses[item[1]], 9)
        words.append(RET)
        struct.pack_into(f'<{len(words)}I', image, addresses[name] - BASE, *words)
    for name, words in tables:
        values = [addresses[w] if isinstance(w, str) else w for w in words]
        struct.pack_into(f'<{len(values)}Q', image, addresses[name] - BASE, *values)
    return bytes(image), addresses, end


def body(rng, count):
    """Loads, adds, moves and compares with ordinary immediates."""
    words = []
    for _ in range(count):
        rd, rn = rng.randrange(8), rng.randrange(8)
        words.append(rng.choice((
            0xb9400000 | rng.randrange(1, 900) << 10 | rn << 5 | rd,
            0x91000000 | rng.randrange(1, 4000) << 10 | rn << 5 | rd,
            0x52800000 | rng.randrange(1, 0xffff) << 5 | rd,
            0x7100001f | rng.randrange(1, 4000) << 10 | rn << 5)))
    return words


def program(seed=7, count=60):
    rng = random.Random(seed)
    functions = []
    for number in range(count):
        items = body(rng, rng.randrange(14, 40))
        for _ in range(rng.randrange(1, 4)):
            items.insert(rng.randrange(len(items)), ('call', f'f{rng.randrange(count)}'))
        if number % 5 == 0:
            items.insert(3, ('data', f't{number // 5 % 6}'))
        functions.append((f'f{number}', items))
    tables = [(f't{n}', [rng.getrandbits(40) | 1 << 50 for _ in range(8)] +
               ([f't{n + 6}'] if n < 6 else []) + [rng.getrandbits(40) | 1 << 50 for _ in range(4)]) for n in range(12)]
    return functions, tables


class CarryTests(unittest.TestCase):
    def match(self, first, second):
        images = Image(first[0], code_end=first[2]), Image(second[0], code_end=second[2])
        return Matcher(*images)

    def test_relink_finds_every_place(self):
        functions, tables = program()
        old = make(functions, tables)
        extra = ('new', [0xa9bf7bfd, *body(random.Random(1), 30)])     # opens a frame
        new = make([*functions[:20], extra, *functions[20:]], tables, pad=0x40)
        matcher = self.match(old, new)
        for name, _items in functions:
            for step in (0, 12):
                row = matcher.carry(old[1][name] + step)
                self.assertEqual((row['status'], row['address']), ('found', new[1][name] + step), name)
        for number in range(12):
            row = matcher.carry(old[1][f't{number}'], 32)
            self.assertIn(row['status'], ('found', 'likely'))
            self.assertEqual(row['address'], new[1][f't{number}'])

    def test_code_end_is_the_last_gap(self):
        functions, tables = program()
        image, _addresses, end = make(functions, tables)
        self.assertEqual(Image(image).code_end, end)

    def test_changed_constant_is_reported(self):
        functions, tables = program()
        changed = [(n, list(i)) for n, i in functions]
        items = changed[7][1]
        index = next(i for i, w in enumerate(items) if isinstance(w, int) and w >> 24 == 0x91)
        items[index] ^= 2 << 10
        old, new = make(functions, tables), make(changed, tables, pad=0x20)
        row = self.match(old, new).carry(old[1]['f7'])
        self.assertEqual(row['address'], new[1]['f7'])
        self.assertEqual(row['constants_changed'], 1)

    def test_descriptor_without_references_is_followed(self):
        """A descriptor that only its contents identify leads to its two tables."""
        functions, tables = program()
        rng = random.Random(9)
        lists = [('rows', [2] * 12), ('events', [2] * 12)]              # nothing to recognise
        head = [rng.getrandbits(40) | 1 << 50 for _ in range(6)]
        old = make(functions, [*tables, *lists, ('descriptor', [*head, 'rows', 'events', *head])])
        new = make(functions, [*tables, ('added', [7] * 9), *lists,
                               ('descriptor', [*head, 'rows', 'events', *head])], pad=0x40)
        matcher = self.match(old, new)
        self.assertNotEqual(matcher.carry(old[1]['rows'])['status'], 'found')
        matcher.follow([old[1]['descriptor']])
        for name in ('rows', 'events'):
            row = matcher.carry(old[1][name])
            self.assertEqual((row['status'], row['address']), ('likely', new[1][name]), name)

    def test_twins_and_removed_code_are_not_guessed(self):
        functions, tables = program()
        twin = body(random.Random(3), 20)
        old = make([*functions, ('gone', body(random.Random(4), 25))], tables)
        self.assertEqual(self.match(old, make(functions, tables)).carry(old[1]['gone'])['status'], 'missing')
        # Nobody calls the twins and their number differs: no answer is right.
        old = make([('a', twin), *functions], tables)
        new = make([*functions, ('a', twin), ('b', twin)], tables)
        self.assertEqual(self.match(old, new).carry(old[1]['a'])['status'], 'missing')

    def test_other_registers_still_match_but_say_so(self):
        functions, tables = program()

        def rename(word):
            """Use x0-x7 for x10-x17, as another compiler might."""
            top = word >> 24
            if top != 0x71:                      # a compare has no destination
                word = word & ~31 | (word & 31) + 10
            if top != 0x52:                      # a constant has no base
                word = word & ~0x3e0 | (word >> 5 & 31) + 10 << 5
            return word
        old, new = make(functions, tables), make(functions, tables, pad=0x80, rename=rename)
        matcher = self.match(old, new)
        self.assertTrue(matcher.loose)
        good = 0
        for name, _items in functions:
            row = matcher.carry(old[1][name])
            if 'address' in row:
                self.assertEqual(row['address'], new[1][name])
                self.assertTrue(row['other_compiler'])
                good += 1
        self.assertGreater(good, len(functions) * 0.9)


class RetargetTests(unittest.TestCase):
    """Text rules of tools/retarget_experiment.py."""

    def setUp(self):
        functions, tables = program()
        self.old, self.new = make(functions, tables), make(functions, tables, pad=0x40)
        self.work = Retarget(self.old[0], self.new[0])

    def test_address_word_digest_and_pair(self):
        a, b = self.old[1]['f9'], self.new[1]['f9']
        size = 24

        def digest(image, at):
            return sha256(image[at - BASE:at - BASE + size]).hexdigest()

        def word(image, at):
            return struct.unpack_from('<I', image, at - BASE)[0]
        source = '("x", {0:#x}, {1:#x}, "{2}"),\n({0:#x}, 0x{3:08x})\nmovz x9, #{4:#x}\n    movk x9, #{5:#x}, lsl #16\n"movz x3,#{4:#x}",\n  "movk x3,#{5:#x},lsl #16"\n'
        text = source.format(a, size, digest(self.old[0], a), word(self.old[0], a), a & 0xffff, a >> 16)
        want = source.format(b, size, digest(self.new[0], b), word(self.new[0], b), b & 0xffff, b >> 16)
        self.assertEqual(self.work.text('x.py', text, None), want)
        self.assertEqual(self.work.stale, [])

    def test_unknown_digest_is_reported_and_ids_need_a_rule(self):
        text = 'id = 0x3109; size = 0x3000; hash = "' + '5' * 64 + '"'
        self.assertEqual(self.work.text('menu.c', text, None), text)
        self.assertEqual(len(self.work.stale), 1)
        rule = (0x2988, 0x5000, -2, r'^menu')
        self.assertEqual(self.work.text('menu.c', text, rule), text.replace('0x3109', '0x3107'))
        self.assertEqual(self.work.text('other.c', text, rule), text)


class PartTests(unittest.TestCase):
    def test_branch_and_address_fields_are_masked(self):
        self.assertEqual(branch_target(BASE, bl(BASE, BASE - 64)), BASE - 64)
        one = normalise(mov64(0xa03420d50, 8) + [RET], BASE)
        two = normalise(mov64(0xa03401b88, 8) + [RET], BASE)
        self.assertEqual(one[0], two[0])
        self.assertEqual(list(one[2].values()), [0xa03420d50])
        page = normalise([0x90000008, 0x91004108, RET], BASE)       # adrp + add
        self.assertEqual(page[2], {1: BASE + 0x10})

    def test_align_keeps_places_around_an_insertion(self):
        a = list(range(100, 141))
        b = a[:20] + [1, 2, 3] + a[20:]
        rows = align(a, b)
        self.assertEqual([rows[0], rows[19], rows[20], rows[40]], [0, 19, 23, 43])

    def test_contacts_of_a_port_source(self):
        text = '\n'.join((
            '.section .rodata.z63_demo_preimages,"a",%progbits', '.quad 0x40400000', '.word 0x40,0x3', '.byte 1,2',
            '.section .text.z63_port_gate,"ax",%progbits',
            '.p2align 3', '.global stock_call', 'stock_call:', 'ldr x16,1f', 'br x16', '1: .quad 0x40400100',
            'z63_route_wrap_0:', 'ldp x16,x17,[sp],#16', 'b fx_z63_demo_gate',
            '.section .data.rel.ro.card_port_routes,"aw",%progbits', 'fx_card_port_routes:',
            '.quad z63_route_wrap_0', '.word 0x40400010,0x94000001,1,0'))
        rows = parse_port_source(text)
        self.assertEqual([(r['kind'], r['address'], r['name']) for r in rows], [
            ('window', 0x40400000, 'z63_demo'), ('function', 0x40400100, 'stock_call'),
            ('route', 0x40400010, 'fx_z63_demo_gate')])
        self.assertIn(0x40400123, code_constants(struct.pack('<2I', 0x52802468, 0x72a80808)))

    def test_feature_table(self):
        rows = [dict(kind='route', address=0x40400000, bytes=4, name='g', sources=['nraw_hook.c'],
                     result=dict(status='found')),
                dict(kind='window', address=0x403ffff0, bytes=64, name='z63_item51',
                     sources=['preimages/z63_item51'], result=dict(status='missing'))]
        group(rows)
        self.assertEqual(rows[1]['features'], ['N-RAW tiers'])
        [line] = summary(rows)
        self.assertEqual((line['places'], line['found'], line['missing']), (2, 1, 1))
        self.assertEqual(feature(['z63_wav_shutter.c']), 'shutter sound')


if __name__ == '__main__':
    unittest.main()
