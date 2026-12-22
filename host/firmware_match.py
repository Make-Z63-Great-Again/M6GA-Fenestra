"""Match functions and data of one EXPEED 7 MAIN image to another by structure.

Nothing here knows a camera. Code is compared after the fields that a relink
changes (branch targets, page addresses, address halves) are masked. A match is
accepted only when it is unique, or when callers or neighbours that are already
matched point at it and the two bodies agree. Everything else stays unmatched:
the caller gets a reason, never a guess.
"""
from __future__ import annotations

from array import array
from bisect import bisect_left, bisect_right
from collections import Counter, defaultdict
import struct
import sys

BASE = 0x40160000
CODE_GAP = 0x40000          # a zero run this long ends the code region
MIN_STRICT = 6              # words; shorter bodies need context
MIN_LOOSE = 12
MAX_FUNCTION = 1 << 14      # words
RET = 0xd65f03c0


def branch_target(pc: int, word: int) -> int:
    offset = word & 0x03ffffff
    return pc + ((offset ^ 0x02000000) - 0x02000000) * 4


def normalise(words, base: int):
    """Return (strict keys, loose keys, references) of one function.

    strict keeps ordinary immediates and masks only address fields; loose masks
    every immediate but keeps registers. A reference is (index, address).
    """
    strict, loose, refs = [], [], {}
    pages, halves = {}, {}
    for index, w in enumerate(words):
        top = w >> 24
        if w & 0x7c000000 == 0x14000000:
            s = l = w & 0xfc000000
            if w >> 31:
                for reg in range(19):
                    pages.pop(reg, None)
                    halves.pop(reg, None)
        elif top == 0x54:
            s = l = w & 0xff00001f
        elif top & 0x7e == 0x34:
            s = l = w & 0xff00001f
        elif top & 0x7e == 0x36:
            s = l = w & 0xfff8001f
        elif top & 0x1f == 0x10:
            s = l = w & 0x9f00001f
            imm = (w >> 5 & 0x7ffff) << 2 | w >> 29 & 3
            imm = (imm ^ 0x100000) - 0x100000
            pc = base + index * 4
            if w >> 31:
                pages[w & 31] = (pc & ~0xfff) + (imm << 12)
            else:
                refs[index] = pc + imm
            halves.pop(w & 31, None)
        elif top & 0x7f == 0x11 and not w & 0x00800000:
            l = w & ~0x003ffc00
            s = w
            rn = w >> 5 & 31
            if rn in pages:
                refs[index] = pages[rn] + (w >> 10 & 0xfff)
                s = l
            if w & 31 != 31:
                pages.pop(w & 31, None)
                halves.pop(w & 31, None)
        elif top & 0x3b == 0x39:
            l = w & ~0x003ffc00
            s = w
            rn = w >> 5 & 31
            if rn in pages:
                scale = w >> 30
                if top & 4 and w & 0x00800000:
                    scale = 4
                refs[index] = pages[rn] + ((w >> 10 & 0xfff) << scale)
                s = l
            if not top & 4 and w & 0x00c00000:
                pages.pop(w & 31, None)
                halves.pop(w & 31, None)
        elif top & 0x3b == 0x18:
            s = l = w & 0xff00001f
            imm = w >> 5 & 0x7ffff
            refs[index] = base + index * 4 + ((imm ^ 0x40000) - 0x40000) * 4
        elif top & 0x1f == 0x12 and w & 0x00800000:
            l = w & ~0x001fffe0
            s = w
            reg = w & 31
            shift = (w >> 21 & 3) * 16
            part = (w >> 5 & 0xffff) << shift
            kind = w >> 29 & 3
            if kind == 2:
                halves[reg] = (part, index)
            elif kind == 3 and reg in halves:
                value, last = halves[reg]
                refs.pop(last, None)
                strict[last] = loose[last]
                value = value & ~(0xffff << shift) | part
                halves[reg] = (value, index)
                refs[index] = value
                s = l
            else:
                halves.pop(reg, None)
            pages.pop(reg, None)
        elif top & 0x3a == 0x28:       # ldp/stp
            s, l = w, w & ~0x003f8000
        elif top & 0x3b == 0x38:       # ldur/stur, pre/post index
            s, l = w, w & ~0x001ff000 if not w & 0x00200000 else w
        else:
            s = l = w
            if top & 0x1f in (0x0a, 0x0b, 0x1a, 0x1b, 0x13):
                pages.pop(w & 31, None)
                halves.pop(w & 31, None)
        strict.append(s)
        loose.append(l)
    return strict, loose, refs


def shape(word: int) -> int:
    """An instruction without its registers, for code from another compiler."""
    top = word >> 24
    if word & 0x7c000000 == 0x14000000:
        return word & 0xfc000000
    if top == 0x54:
        return word & 0xff00000e            # a condition and its inverse are one
    if top & 0x7e == 0x34:
        return 0x34000000
    if top & 0x7e == 0x36:
        return word & 0xfef80000
    if top & 0x1f == 0x10 or top & 0x3b == 0x18:
        return top & 0x9f
    if top & 0x1f == 0x12 and word & 0x00800000:
        return word & 0xffffffe0
    if top & 0x1f in (0x11, 0x12, 0x13) or top & 0x3b == 0x39:
        return word & 0xfffffc00
    if top & 0x3a == 0x28:
        return word & 0xffff8000
    if top & 0x3b == 0x38 and not word & 0x00200000:
        return word & 0xfffffc00
    if top & 0x1f == 0x1b:
        return word & 0xffe08000
    return word & 0xffe0fc00


def features(words, refs, describe) -> Counter:
    """What a function does, independent of scheduling and register choice."""
    bag, halves = Counter(), {}
    touched = set(refs)
    for index, w in enumerate(words):
        top, rn = w >> 24, w >> 5 & 31
        if index in touched:
            bag[describe(refs[index])] += 1
            halves.pop(w & 31, None)
        elif top & 0x1f == 0x12 and w & 0x00800000:
            shift = (w >> 21 & 3) * 16
            part = (w >> 5 & 0xffff) << shift
            if w >> 29 & 3 == 3 and w & 31 in halves:
                bag[halves[w & 31]] -= 1
                part |= halves[w & 31][1] & ~(0xffff << shift)
            token = ('value', part, w >> 29 & 3 == 0)
            halves[w & 31] = token
            bag[token] += 1
        elif w & 0x7fe0ffe0 == 0x2a0003e0 or top & 0x1f == 0x10 or w == 0xd503201f:
            continue                        # register moves, page halves, nop
        elif rn == 31 and (top & 0x3a == 0x28 or top & 0x3b in (0x38, 0x39) or top & 0x1f == 0x11):
            continue                        # stack frame
        else:
            bag[shape(w)] += 1
    return +bag


def likeness(a: Counter, b: Counter) -> float:
    total = sum(a.values()) + sum(b.values())
    if not total:
        return 1.0
    if len(a) > len(b):
        a, b = b, a
    return 2 * sum(min(n, b[k]) for k, n in a.items() if k in b) / total


def align(a, b):
    """Pairs of equal positions: unique 3-gram anchors in order, then growth.

    Equal-length gaps between two anchors are paired position by position, so an
    instruction whose key changed still has a partner; the caller compares keys.
    """
    if len(a) == len(b) and sum(map(int.__eq__, a, b)) * 10 >= len(a) * 8:
        return list(range(len(a)))
    result = [None] * len(a)

    def grams(keys):
        seen = {}
        for i in range(len(keys) - 2):
            key = (keys[i], keys[i + 1], keys[i + 2])
            seen[key] = -1 if key in seen else i
        return seen
    ga, gb = grams(a), grams(b)
    pairs = sorted((i, gb[k]) for k, i in ga.items() if i >= 0 and gb.get(k, -1) >= 0)
    tails, links, last = [], {}, []
    for number, (_i, j) in enumerate(pairs):     # longest increasing run
        at = bisect_left(tails, j)
        if at == len(tails):
            tails.append(j)
            last.append(number)
        else:
            tails[at], last[at] = j, number
        links[number] = last[at - 1] if at else None
    chain, node = [], last[-1] if last else None
    while node is not None:
        chain.append(pairs[node])
        node = links[node]
    chain.reverse()
    pi = pj = -1
    for i, j in (*chain, (len(a), len(b))):
        while pi + 1 < i and pj + 1 < j and a[pi + 1] == b[pj + 1]:
            pi, pj = pi + 1, pj + 1
            result[pi] = pj
        hi, hj = i, j
        while hi - 1 > pi and hj - 1 > pj and a[hi - 1] == b[hj - 1]:
            hi, hj = hi - 1, hj - 1
            result[hi] = hj
        if hi - pi == hj - pj:
            for step in range(1, hi - pi):
                result[pi + step] = pj + step
        if i < len(a):
            result[i] = j
            pi, pj = i, j
    return result


class Image:
    """One MAIN image cut into functions."""

    def __init__(self, data: bytes, base: int = BASE, code_end: int | None = None):
        self.data, self.base = data, base
        self.code_end = code_end or self._code_end()
        self.words = array('I', data[:(self.code_end - base) & ~3])
        if sys.byteorder != 'little':
            self.words.byteswap()
        self.starts = self._starts()
        self._cache, self._bags = {}, {}
        self._delta = None

    def _code_end(self) -> int:
        """Start of the first long zero run that no more code follows.

        Runs also separate code segments, so what follows is tested for returns.
        """
        at = 0
        ret = struct.pack('<I', RET)
        while True:
            at = self.data.find(bytes(CODE_GAP), at)
            if at < 0:
                return self.base + len(self.data)
            end = at + CODE_GAP
            while end < len(self.data) and not self.data[end]:
                end += 1
            if self.data.count(ret, end, end + 0x40000) < 200:
                return self.base + at
            at = end

    def _starts(self) -> list[int]:
        base, end, words = self.base, self.code_end, self.words
        starts = set()
        for index, w in enumerate(words):
            if w >> 26 == 0x25:
                target = branch_target(base + index * 4, w)
                if base <= target < end:
                    starts.add(target)
        limit = len(self.data) & ~7
        for value, in struct.iter_unpack('<Q', memoryview(self.data)[(end - base + 7) & ~7:limit]):
            if base <= value < end and not value & 3:
                starts.add(value)
        # After a return, a body that opens a stack frame is a function too.
        for index in range(1, len(words)):
            w = words[index]
            if words[index - 1] == RET or words[index - 1] >> 26 == 5:
                if (w & 0xffc07fff == 0xa9807bfd or w & 0xffc003ff == 0xd10003ff or
                        w & 0xffe00fe0 == 0xf8000fe0 or w & 0xffc003e0 == 0xa98003e0):
                    starts.add(base + index * 4)
        return sorted(starts)

    def function(self, address: int):
        """(start, end) of the function that holds an address, or None."""
        if not self.base <= address < self.code_end:
            return None
        at = bisect_right(self.starts, address)
        if not at:
            return None
        end = self.starts[at] if at < len(self.starts) else self.code_end
        return self.starts[at - 1], min(end, self.starts[at - 1] + MAX_FUNCTION * 4)

    def runtime_delta(self) -> int | None:
        """runtime address minus file offset of the initialised data block."""
        if self._delta is None:
            from inspect_nor_layout import decode_layout
            from locate_profile import locate_nor_layout
            try:
                layout = locate_nor_layout(self.data, self.base)
                rows = decode_layout(self.data, layout['nor_layout_offset'], self.base)
                name = rows[0]['name_runtime_address']
                labels = b'\0'.join(row['name'].encode() for row in rows) + b'\0'
                at = self.data.find(labels)
                unique = at >= 0 and self.data.find(labels, at + 1) < 0
                self._delta = name - at if unique else 0
            except (ValueError, KeyError):
                self._delta = 0
        return self._delta or None

    def offset(self, address: int) -> int | None:
        """File offset of a data address, or None for memory without contents."""
        if self.base <= address < self.base + len(self.data):
            return address - self.base
        delta = self.runtime_delta()
        if delta and address >> 32 and self.code_end - self.base <= address - delta < len(self.data):
            return address - delta
        return None

    def body(self, start: int):
        row = self._cache.get(start)
        if row is None:
            first, end = self.function(start)
            words = self.words[(first - self.base) // 4:(end - self.base) // 4]
            while len(words) > 1 and words[-1] in (0, 0xd503201f):
                words.pop()
            row = self._cache[start] = (*normalise(words, first), words)
        return row

    def describe(self, address: int):
        """A string by its text, anything else only as a reference."""
        offset = self.offset(address)
        if offset is not None and not self.base <= address < self.code_end:
            text = self.data[offset:offset + 48].split(b'\0')[0]
            if len(text) >= 5 and text.isascii() and text.decode('ascii').isprintable():
                return ('text', text)
        return 'reference'

    def features(self, start: int) -> Counter:
        row = self._bags.get(start)
        if row is None:
            body = self.body(start)
            row = self._bags[start] = features(body[3], body[2], self.describe)
        return row

    def shapes(self, start: int):
        return [shape(w) for w in self.body(start)[3]]

    def calls(self, start: int):
        for index, w in enumerate(self.body(start)[3]):
            if w >> 26 == 0x25:
                target = branch_target(start + index * 4, w)
                if self.function(target):
                    yield index, target
            elif w >> 26 == 5:
                target = branch_target(start + index * 4, w)
                if self.function(target) and self.function(target)[0] == target != start:
                    yield index, target


class Matcher:
    def __init__(self, source: Image, target: Image):
        self.source, self.target = source, target
        self.pairs: dict[int, tuple[int, str]] = {}
        self.back: dict[int, int] = {}
        self._align = {}
        self.loose = False
        self.refused = set()
        self._graph = None
        self._like = {}
        self._linked = self._places = None
        self._seeds = []
        self._by_hash(0, MIN_STRICT, 'signature')
        self._by_hash(1, MIN_LOOSE, 'signature-loose')
        self._grow()
        # What is left may come from another compiler: same source, other
        # registers and order. Compare what the functions do instead.
        if len(self.pairs) < 0.8 * min(len(source.starts), len(target.starts)):
            self.loose = True
            self._by_features()
            self._grow()
            self._by_rare()
            self._grow()
            self._drop_contradicted()
            self._grow()
        self._data = None

    def _grow(self):
        for _round in range(12):
            if not self._by_calls() + self._by_order():
                break

    def graph(self):
        """Callees and callers of every function: (source, target) maps."""
        if self._graph is None:
            self._graph = []
            for image in (self.source, self.target):
                down, up = {}, defaultdict(set)
                for start in image.starts:
                    down[start] = {c for _i, c in image.calls(start)}
                    for callee in down[start]:
                        up[callee].add(start)
                self._graph.append((down, up))
        return self._graph

    def agreement(self, a):
        """(agreeing, known) callers and callees of a pair that are matched too."""
        b = self.pairs[a][0]
        agree = known = 0
        for ours, theirs in zip(*self.graph()):
            expected = {self.pairs[c][0] for c in ours.get(a, ()) if c in self.pairs}
            known += len(expected)
            agree += len(expected & set(theirs.get(b, ())))
        return agree, known

    def _drop_contradicted(self):
        wrong = []
        for a in self.pairs:
            agree, known = self.agreement(a)
            if known >= 2 and agree * 3 < known:
                wrong.append(a)
        for a in wrong:
            b = self.pairs.pop(a)[0]
            self.back.pop(b)
            self._align.pop(a, None)
            self.refused.add((a, b))

    def _accept(self, a, b, how):
        if a in self.pairs or b in self.back or (a, b) in self.refused:
            return 0
        self.pairs[a], self.back[b] = (b, how), a
        return 1

    def _by_hash(self, level, minimum, how):
        def table(image, taken):
            rows = defaultdict(list)
            for start in image.starts:
                if start not in taken:
                    keys = image.body(start)[level]
                    if len(keys) >= minimum:
                        rows[hash(tuple(keys))].append(start)
            return rows
        ours, theirs = table(self.source, self.pairs), table(self.target, self.back)
        for key, rows in ours.items():
            other = theirs.get(key, ())
            if len(rows) == len(other) == 1:
                if self.source.body(rows[0])[level] == self.target.body(other[0])[level]:
                    self._accept(rows[0], other[0], how)

    def alignment(self, a):
        """(positions, similarity 0..1) of a matched function."""
        b = self.pairs[a][0]
        if a not in self._align:
            self._align[a] = self.compare(a, b)
        return self._align[a]

    def compare(self, a, b):
        la, lb = self.source.body(a)[1], self.target.body(b)[1]
        rows = align(la, lb)
        same = sum(1 for i, j in enumerate(rows) if j is not None and la[i] == lb[j])
        return rows, 2 * same / (len(la) + len(lb))

    def like(self, a, b):
        """Similarity of two bodies, 0..1."""
        key = a, b, self.loose
        same = self._like.get(key)
        if same is None:
            sizes = len(self.source.body(a)[3]), len(self.target.body(b)[3])
            same = 0.0
            if max(sizes) <= 3 * min(sizes):
                if not self.loose:
                    same = self.compare(a, b)[1]
                else:
                    same = likeness(self.source.features(a), self.target.features(b))
                    if 0.4 < same < 0.9:
                        same = max(same, self.compare(a, b)[1])
            self._like[key] = same
        return same

    def _by_features(self):
        def table(image, taken):
            rows = defaultdict(list)
            for start in image.starts:
                if start not in taken:
                    bag = image.features(start)
                    if sum(bag.values()) >= 12 and len(bag) >= 8:
                        rows[hash(frozenset(bag.items()))].append(start)
            return rows
        ours, theirs = table(self.source, self.pairs), table(self.target, self.back)
        for key, rows in ours.items():
            other = theirs.get(key, ())
            if len(rows) == len(other) == 1 and self.source.features(rows[0]) == self.target.features(other[0]):
                self._accept(rows[0], other[0], 'behaviour')

    def _by_rare(self):
        """Candidates share a text or value that few functions have."""
        def table(image, taken):
            rows = defaultdict(set)
            for start in image.starts:
                if start not in taken:
                    for token in image.features(start):
                        if isinstance(token, tuple):
                            rows[token].add(start)
            return rows
        ours, theirs = table(self.source, self.pairs), table(self.target, self.back)
        wanted, back = defaultdict(set), defaultdict(set)
        for token, rows in ours.items():
            other = theirs.get(token, ())
            if 0 < len(other) <= 6 and len(rows) <= 6:
                for a in rows:
                    wanted[a] |= other
                for b in other:
                    back[b] |= rows
        def best(a, rows, score):
            ranked = sorted(((score(r), r) for r in rows), reverse=True)
            if ranked[0][0] >= 0.75 and (len(ranked) == 1 or ranked[0][0] - ranked[1][0] >= 0.15):
                return ranked[0][1]
            return None
        for a, rows in wanted.items():
            if sum(self.source.features(a).values()) < 12:
                continue
            b = best(a, rows, lambda r: self.like(a, r))
            if b is not None and best(b, back[b], lambda r: self.like(r, b)) == a:
                self._accept(a, b, 'rare text or value')

    def call_pairs(self, a):
        """Pairs of ((index, callee), (index, callee)) of a matched function."""
        b = self.pairs[a][0]
        ours, theirs = list(self.source.calls(a)), list(self.target.calls(b))
        rows, same = self.alignment(a)
        if same >= 0.7:
            places = dict(theirs)
            return [((i, c), (rows[i], places[rows[i]])) for i, c in ours if rows[i] in places]
        # Other order of instructions: calls keep their order. Callees that are
        # already matched split the lists; equal-length pieces are paired.
        keys = [self.pairs[c][0] if c in self.pairs else None for _i, c in ours]
        other = [c for _i, c in theirs]
        result, left, right = [], 0, 0
        for i in range(len(ours) + 1):
            if i < len(ours):
                if keys[i] is None or keys[i] not in other[right:]:
                    continue
                j = other.index(keys[i], right)
            else:
                j = len(other)
            if i - left == j - right:
                result.extend((ours[left + n], theirs[right + n]) for n in range(i - left))
            if i < len(ours):
                result.append((ours[i], theirs[j]))
            left, right = i + 1, j + 1
        return result

    def _by_calls(self):
        votes = defaultdict(Counter)
        for a in list(self.pairs):
            for (_i, callee), (_j, other) in self.call_pairs(a):
                if callee not in self.pairs and other not in self.back:
                    votes[callee][other] += 1
        added = 0
        for callee, count in votes.items():
            (best, number), *rest = count.most_common(2)
            if rest and rest[0][1] * 3 > number:
                continue
            same = self.like(callee, best)
            short = len(self.source.body(callee)[3]) < 6
            if same >= (0.95 if short and number < 2 else 0.7 if number < 2 else 0.6 if number < 4 else 0.5):
                added += self._accept(callee, best, 'callers')
        return added

    def _by_order(self):
        """Pair the functions between two matched neighbours, in link order."""
        added = 0
        ours, theirs = self.source.starts, self.target.starts
        place = {b: i for i, b in enumerate(theirs)}
        known = [(i, place[self.pairs[a][0]]) for i, a in enumerate(ours) if a in self.pairs]
        for (i, j), (ni, nj) in zip(known, known[1:]):
            if not 1 < ni - i < 200 or not 1 < nj - j < 200:
                continue
            left = ours[i + 1:ni]
            right = [s for s in theirs[j + 1:nj] if s not in self.back]
            if len(left) == len(right):
                for a, b in zip(left, right):
                    if self.like(a, b) >= (0.7 if len(self.source.body(a)[3]) >= 6 else 0.95):
                        added += self._accept(a, b, 'neighbours')
            elif len(left) * len(right) <= 400:
                scores = {(a, b): self.like(a, b) for a in left for b in right}
                for a in left:
                    b = max(right, key=lambda r: scores[a, r], default=None)
                    if b is None or scores[a, b] < 0.85 or len(self.source.body(a)[3]) < 6:
                        continue
                    rivals = [scores[a, r] for r in right if r != b] + [scores[l, b] for l in left if l != a]
                    if not rivals or max(rivals) < scores[a, b] - 0.1:
                        added += self._accept(a, b, 'neighbours')
        return added

    # ---- addresses -------------------------------------------------------

    def code(self, address: int) -> dict:
        """Carry one code address over."""
        place = self.source.function(address)
        if not place:
            return dict(status='missing', why='not inside a known function')
        start = place[0]
        if start not in self.pairs:
            return dict(status='missing', why='its function has no unique counterpart')
        other, how = self.pairs[start]
        rows, same = self.alignment(start)
        index = (address - start) // 4
        if same < 0.7:
            return self._code_other(start, index)
        if index >= len(rows) or rows[index] is None:
            return dict(status='missing', why='the function changed at this place',
                        function=other, similarity=round(same, 3))
        at = rows[index]
        ours, theirs = self.source.body(start), self.target.body(other)
        near = range(max(0, index - 4), min(len(rows), index + 5))
        agree = sum(1 for i in near if rows[i] is not None and rows[i] - at == i - index
                    and ours[1][i] == theirs[1][rows[i]]) / len(near)
        equal = ours[1][index] == theirs[1][at]
        if equal and same >= 0.9 and agree == 1:
            status = 'found'
        elif equal and same >= 0.7 and agree >= 0.6:
            status = 'likely'
        else:
            status = 'ambiguous'
        return dict(status=status, address=other + at * 4, how=how, similarity=round(same, 3),
                    word_same=ours[3][index] == theirs[3][at],
                    constants_changed=self.drift(start))

    def _code_other(self, start, index) -> dict:
        """A place in a function that another compiler laid out differently."""
        other, how = self.pairs[start]
        ours, theirs = self.source.body(start)[3], self.target.body(other)[3]
        same = self.like(start, other)
        row = dict(how=how, similarity=round(same, 3), other_compiler=True)
        agree, known = self.agreement(start)
        row['graph'] = f'{agree}/{known}'
        # Two independent proofs are needed: the bodies and the call graph.
        firm = agree >= 2 and agree * 5 >= known * 3
        fair = agree >= 1 and agree * 2 >= known
        if index == 0:
            return dict(row, status='found' if firm and same >= 0.75 else 'likely' if fair else 'ambiguous',
                        address=other, word_same=ours[0] == theirs[0])
        if index >= len(ours):
            return dict(row, status='missing', why='outside the function body', function=other)
        for (i, callee), (j, reached) in self.call_pairs(start):
            if i == index:
                sure = self.pairs.get(callee, (None,))[0] == reached
                return dict(row, status='found' if sure and firm else 'likely' if sure and fair else 'ambiguous',
                            address=other + j * 4, word_same=False)
        a, b = [shape(w) for w in ours], [shape(w) for w in theirs]
        rows = align(a, b)
        at = rows[index] if index < len(rows) else None
        if at is None or a[index] != b[at]:
            return dict(row, status='missing', why='the function was compiled differently here', function=other)
        near = range(max(0, index - 3), min(len(a), index + 4))
        near_same = sum(1 for i in near if rows[i] is not None and a[i] == b[rows[i]]) / len(near)
        return dict(row, status='likely' if fair and near_same >= 0.8 and same >= 0.7 else 'ambiguous',
                    address=other + at * 4, word_same=ours[index] == theirs[at])

    def drift(self, start: int) -> int:
        """Ordinary immediates (offsets, ids, sizes) that differ in the function."""
        rows, _same = self.alignment(start)
        a, b = self.source.body(start), self.target.body(self.pairs[start][0])
        return sum(1 for i, j in enumerate(rows) if j is not None
                   and a[1][i] == b[1][j] and a[0][i] != b[0][j])

    def _references(self):
        if self._data is None:
            votes, self._firm = defaultdict(Counter), Counter()
            for a, (b, _how) in self.pairs.items():
                refs = self.source.body(a)[2]
                if not refs:
                    continue
                rows, same = self.alignment(a)
                others = self.target.body(b)[2]
                if same < 0.7:
                    for x, y in self._reference_order(refs, others):
                        votes[x][y] += 1
                    continue
                for index, value in refs.items():
                    if rows[index] is not None and rows[index] in others:
                        votes[value][others[rows[index]]] += 1
                        self._firm[value] += 1
            self._data = votes, sorted(votes)
        return self._data

    def _reference_order(self, ours, theirs):
        """Pair the references of a function that another compiler laid out."""
        def sort(image, address):
            return 'image' if not address >> 32 else 'initialised' if image.offset(address) is not None else 'memory'
        for group in ('image', 'initialised', 'memory'):
            lists = []
            for image, refs in ((self.source, ours), (self.target, theirs)):
                seen = dict.fromkeys(v for _i, v in sorted(refs.items()) if sort(image, v) == group)
                lists.append([v for v in seen if image.describe(v) == 'reference'])
            if len(lists[0]) == len(lists[1]):
                yield from zip(*lists)

    def _voted(self, address):
        count = self._references()[0].get(address)
        if not count:
            return None
        (best, number), *rest = count.most_common(2)
        rival = rest[0][1] if rest else 0
        return best, number, rival

    def _walk_tables(self):
        """Pair the pointers of tables that matched code already refers to."""
        if self._linked is None:
            known, order = self._references()
            self._linked = links = defaultdict(Counter)
            ours, theirs = self.source, self.target
            queue, seen = list(self._seeds), set()
            cells = set()                       # walks can overlap: one pointer, one vote
            for address in order:
                best, number, rival = self._voted(address)
                if rival * 4 <= number:
                    queue.append((address, best))
            while queue:
                a, b = queue.pop()
                if (a, b) in seen:
                    continue
                seen.add((a, b))
                at, to = ours.offset(a), theirs.offset(b)
                if at is None or to is None or a & 7 or b & 7 or ours.base <= a < ours.code_end:
                    continue
                strange = 0
                for step in range(0, 8192, 8):
                    if step and a + step in known or max(at, to) + step + 8 > min(len(ours.data), len(theirs.data)):
                        break
                    x, = struct.unpack_from('<Q', ours.data, at + step)
                    y, = struct.unpack_from('<Q', theirs.data, to + step)
                    if x == y and not self._is_data(ours, x):
                        continue
                    if self._is_data(ours, x) and self._is_data(theirs, y):
                        if (at + step, to + step) not in cells:
                            cells.add((at + step, to + step))
                            links[x][y] += 1
                            queue.append((x, y))
                    elif not (ours.base <= x < ours.code_end and theirs.base <= y < theirs.code_end):
                        strange += 1
                        if strange * 6 > step // 8 + 6:
                            break
        return self._linked

    def follow(self, addresses) -> None:
        """Also follow the pointers inside data places that are already resolved.

        A menu descriptor, for example, is found by its contents while nothing in
        matched code refers to it; its rows and handlers hang on its pointers.
        """
        for address in addresses:
            if not self.source.base <= address < self.source.code_end:
                row = self.data_address(address)
                if row['status'] in ('found', 'likely'):
                    self._seeds.append((address, row['address']))
        self._linked = self._places = None

    @staticmethod
    def _is_data(image, value):
        return image.code_end <= value < image.base + len(image.data) or 0xa00000000 <= value < 0xa07000000

    def _shift_near(self, address, reach=0x10000):
        """Shifts of the nearest resolved places on both sides: (shift, distance)."""
        if self._places is None:
            places = {}
            for table in (self._walk_tables(), self._references()[0]):
                for ours, count in table.items():
                    (best, number), *rest = count.most_common(2)
                    if not rest or rest[0][1] * 4 <= number:
                        places[ours] = best
            self._places = places, sorted(places)
        places, order = self._places
        at = bisect_left(order, address)
        sides = []
        for i in (at - 1, at):
            if 0 <= i < len(order) and abs(order[i] - address) <= reach:
                sides.append((places[order[i]] - order[i], abs(order[i] - address)))
        return sides

    def data_address(self, address: int, size: int = 0) -> dict:
        """Carry one data address over: references, contents, tables, neighbours."""
        vote = self._voted(address)
        if vote:
            best, number, rival = vote
            if rival * 4 <= number:
                # Order alone (another compiler) needs three functions that agree.
                firm = number > 1 if self._firm[address] else number > 2
                return dict(status='found' if firm else 'likely', address=best,
                            how='references', votes=number, rival_votes=rival)
            return dict(status='ambiguous', address=best, how='references', votes=number, rival_votes=rival)
        found = self._content(address, size)
        if found:
            return found
        linked = self._walk_tables().get(address)
        if linked:
            (best, number), *rest = linked.most_common(2)
            rival = rest[0][1] if rest else 0
            if rival * 4 <= number:
                return dict(status='found' if number > 1 and not self.loose else 'likely', address=best,
                            how='pointer in a matched table', votes=number, rival_votes=rival)
        found = self._table(address)
        rivals = found.pop('rivals') if found else ()
        if found and found['status'] != 'ambiguous':
            return found
        sides = self._shift_near(address)
        # Rows of one array look alike; the shift of a neighbour can decide.
        shifts = {s[0] for s in sides}
        chosen = [place for place in rivals if place - address in shifts]
        if len(chosen) == 1:
            return dict(status='likely', address=chosen[0], how='same table and shift of a neighbour')
        if len(sides) == 2 and sides[0][0] == sides[1][0]:
            place = address + sides[0][0]
            close = max(sides[0][1], sides[1][1]) <= 0x1000
            score = self._place_score(address, place)
            if score is None and close or score is not None and score >= 0.8:
                return dict(status='likely', address=place, how='same shift as both neighbours',
                            **({} if score is None else dict(similarity=round(score, 3))))
        if found:
            return found
        sides = [s for s in sides if s[1] <= 0x1000]
        if sides:
            near = min(sides, key=lambda s: s[1])
            return dict(status='ambiguous', address=address + near[0], how='one reference nearby')
        return dict(status='missing', why='no matched code or table leads to it')

    def _place_score(self, address, place):
        a, b = self.source.offset(address), self.target.offset(place)
        if a is None or b is None:
            return None
        return self._score(self._words(self.source, a - 96, 64), b - 96)

    def _content(self, address, size):
        offset = self.source.offset(address)
        if offset is None:
            return None
        size = max(size, 32)
        ours, theirs = self.source.data, self.target.data
        blob = ours[offset:offset + size]
        if not any(blob):
            # An unused area: it has no content to follow, only the same place.
            other = self.target.offset(address)
            if address >> 32 or other is None or any(theirs[other:other + size]):
                return None
            return dict(status='ambiguous', address=address, how='empty in both', bytes=size)
        if len(set(blob)) < 6:
            return None
        at = theirs.find(blob, self.target.code_end - self.target.base)
        if at < 0 or theirs.find(blob, at + 1) >= 0:
            return None
        if ours.find(blob, self.source.code_end - self.source.base) != offset or ours.find(blob, offset + 1) >= 0:
            return None
        return dict(status='found', address=self._space(address, at), how='same content', bytes=size)

    def _space(self, address, offset):
        """Target address of a file offset, in the same address space."""
        return offset + (self.target.runtime_delta() if address >> 32 else self.target.base)

    def _table(self, address):
        """Find a table by its contents with pointers compared by meaning.

        Literal runs around the address give candidate places; each candidate is
        scored word by word. Function pointers must lead to the matched function.
        """
        offset = self.source.offset(address)
        if offset is None or address >> 32 and not self.target.runtime_delta():
            return None
        before, after = 24, 40
        ours = self._words(self.source, offset - before * 4, before + after)
        runs, run = [], []
        for index, (kind, _value) in enumerate((*ours, ('pointer', 0))):
            if kind == 'word':
                run.append(index)
                if len(run) < 12:
                    continue
            if len(run) >= 3:
                blob = struct.pack(f'<{len(run)}I', *(ours[i][1] for i in run))
                runs.append((len(set(blob)), run[0], blob))
            run = []
        seen, low = {}, self.target.code_end - self.target.base
        for variety, first, blob in sorted(runs, reverse=True)[:6]:
            if variety < 4:
                break
            at, hits = self.target.data.find(blob, low), 0
            while at >= 0 and hits < 64:
                place = at + (before - first) * 4
                if place not in seen and place - before * 4 >= low:
                    seen[place] = self._score(ours, place - before * 4)
                at, hits = self.target.data.find(blob, at + 4), hits + 1
        if not seen:
            return None
        ranked = sorted(seen, key=seen.get, reverse=True)
        best, rival = seen[ranked[0]], seen[ranked[1]] if len(ranked) > 1 else 0
        if best < 0.75:
            return None
        clear = best - rival >= 0.08
        return dict(status='ambiguous' if not clear else 'found' if best >= 0.95 else 'likely',
                    address=self._space(address, ranked[0]), how='same table',
                    similarity=round(best, 3), rival=round(rival, 3),
                    rivals=[self._space(address, place) for place in ranked
                            if seen[place] >= max(0.9, best - 0.08)])

    @staticmethod
    def _words(image, offset, count):
        raw = struct.unpack_from(f'<{count + 1}I', image.data, offset)
        result = []
        for index in range(count):
            low, high = raw[index], raw[index + 1]
            if high == 0 and image.base <= low < image.base + len(image.data):
                result.append(('code' if low < image.code_end else 'pointer', low))
            elif high == 0xa and low < 0x07000000:
                result.append(('pointer', low))
            else:
                result.append(('word', low))
        return result

    def _score(self, ours, offset):
        if offset + (len(ours) + 1) * 4 > len(self.target.data):
            return 0
        good = 0.0
        for (kind, a), (other, b) in zip(ours, self._words(self.target, offset, len(ours))):
            if kind != other:
                continue
            if kind == 'word':
                good += a == b
            elif kind == 'code':
                pair = self.pairs.get(a)
                good += 0.5 if pair is None else pair[0] == b
            else:
                vote = self._voted(a if a >= self.source.base else a | 0xa << 32)
                same = vote is None or vote[0] & 0xffffffff == b
                good += 1 if same else 0
        return good / len(ours)

    def carry(self, address: int, size: int = 0) -> dict:
        if self.source.base <= address < self.source.code_end:
            return self.code(address)
        return self.data_address(address, size)
