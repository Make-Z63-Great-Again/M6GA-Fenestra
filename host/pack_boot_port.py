"""Opt in to a single-target BOOT.BIN without changing the standalone Core or Port."""
import argparse
from pathlib import Path
import struct
import zlib

from build_card_fenestra import HEADER, PAGE, PORT_ABI, PORT_MAGIC, read_core
from card_payload import FLAG_PIE, PIE_HEADER, PIE_MAX_BYTES, pack_pie, parse_header
from file_io import atomic_new, read_bounded, sha


def bundle(core, payload, port):
    boot = parse_header(payload)
    pie = boot['pie']
    if (core.get('port_bundle') != 'FPB1' or boot['flags'] != FLAG_PIE or
            len(boot['extra_header']) != PIE_HEADER.size):
        raise ValueError('expected a standalone FPB1-capable Core')
    if sha(boot['image'][:pie['reloc_offset']]) != core['core_sha256']:
        raise ValueError('Core image differs from its build receipt')
    if not HEADER.size + 8 <= len(port) <= PIE_MAX_BYTES:
        raise ValueError('invalid Port size')
    magic, abi, size, crc, _, digest, rx, rw, mem, end, count, imports, hashes, *_ = HEADER.unpack_from(port)
    if ((magic, abi, size) != (PORT_MAGIC, PORT_ABI, HEADER.size) or
            digest.hex() != core['core_abi_sha256'] or crc != zlib.crc32(port[16:], zlib.crc32(port[:12]))):
        raise ValueError('Port identity, ABI or CRC mismatch')
    if (not rx or rx % PAGE or rw % 4 or rw > mem or end != rx + rw or end + count * 4 != len(port)
            or imports > 65536 or hashes + imports * 8 > rx):
        raise ValueError('invalid Port layout')
    available = {int(h, 16) for h in core['exports'].values()}
    if not available.issuperset(struct.unpack_from(f'<{imports}Q', port, hashes)):
        raise ValueError('Port imports unavailable in this Core')
    # Leave the original Core BSS zeroed. Port relocations are consumed before its BSS is cleared.
    start = pie['total_mem_bytes']
    data = boot['image'][:pie['reloc_offset']].ljust(start, b'\0') + port
    relocs = struct.unpack_from(f"<{pie['reloc_count']}I", boot['image'], pie['reloc_offset'])
    if any(off + 8 > pie['reloc_offset'] for off in relocs):
        raise ValueError('Core relocation outside the original image')
    image = pack_pie(data, pie['rx_bytes'], len(data) - pie['rx_bytes'],
                     start - pie['rx_bytes'] + max(rx + mem, len(port)), relocs,
                     boot['entry_offset'], trailing_extra=b'FPB1')
    if len(image) > PIE_MAX_BYTES:
        raise ValueError('combined file exceeds Loader read limit')
    return image


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--core', type=Path, required=True, help='card-core output directory')
    parser.add_argument('--port', type=Path, required=True, help='validated standalone Port binary')
    parser.add_argument('--output', type=Path, required=True, help='new BOOT.BIN path')
    args = parser.parse_args()
    image = bundle(*read_core(args.core), read_bounded(args.port, PIE_MAX_BYTES))
    atomic_new(args.output, image)
