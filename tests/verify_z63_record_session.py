"""Verify the C2.01 Open Gate recording-session contract.

Checks the pinned stock preimages, the generated Port route table, and a QEMU
readback of the simulated legal session. It does not touch a camera or card.
"""
import argparse
import hashlib
import json
import os
import struct
from pathlib import Path

BASE = 0x40160000
STOCK_SHA256 = os.environ.get('FENESTRA_C201_IMAGE_SHA256', '').strip().lower()

ROUTES = {
    0x40e705bc: ('fx_z63_record_resv_gate', 0x9407592c, 1),
    0x40e709f0: ('fx_z63_record_release_gate', 0x9407586c, 1),
    0x40e7eb10: ('fx_z63_record_pair_gate', 0x94076ef7, 1),
    0x4104452c: ('fx_z63_record_pair_gate', 0x94005870, 1),
    0x41058bcc: ('fx_z63_record_pair_gate', 0x940006c8, 1),
    0x41058e20: ('fx_z63_record_pair_gate', 0x94000633, 1),
    0x4105a338: ('fx_z63_record_pair_gate', 0x940000ed, 1),
    0x4105ee5c: ('fx_z63_record_pair_gate', 0x97ffee24, 1),
    0x4105f1e4: ('fx_z63_record_pair_gate', 0x97ffed42, 1),
    0x40412770: ('fx_z63_record_pair_gate', 0x14311fdf, 0),
    0x40cc56a0: ('fx_z63_record_reg_gate', 0x97feb1f2, 1),
    0x40cc4e60: ('fx_z63_record_bld_gate', 0x97feb402, 1),
    0x40e5ad54: ('fx_z63_record_stop_gate', 0x97f9a6fa, 1),
    0x41054498: ('fx_z63_record_ead0_gate', 0x9400298e, 1),
    0x41054e68: ('fx_z63_record_ead0_gate', 0x9400271a, 1),
    0x41054f50: ('fx_z63_record_ead0_gate', 0x940026e0, 1),
    0x41055374: ('fx_z63_record_ead0_gate', 0x940025d7, 1),
    0x410555f8: ('fx_z63_record_ead0_gate', 0x94002536, 1),
    0x41054d38: ('fx_z63_record_eb14_gate', 0x94002777, 1),
    0x41054e20: ('fx_z63_record_eb14_gate', 0x9400273d, 1),
    0x402fcd78: ('fx_z63_record_rate_gate', 0x97fffc3b, 1),
    0x402fd5ac: ('fx_z63_record_rate_gate', 0x97fffa2e, 1),
    0x402ffe0c: ('fx_z63_record_rate_gate', 0x97fff016, 1),
    0x402fb934: ('fx_z63_record_rate_gate', 0x1400014c, 0),
    0x4105d738: ('fx_z63_record_geom_d738', 0x1400016a, 0),
    0x4105dcf0: ('fx_z63_record_geom_dcf0', 0x14000126, 0),
    0x4105df5c: ('fx_z63_record_geom_df5c', 0x14000085, 0),
}

VALUES = {
    0x4105d720: 0x5281ad14,
    0x4105dce8: 0x52810e0c,
    0x4105df4c: 0x5281ad14,
    0x4105e17c: 0x52810e0c,
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('stock', type=Path)
    parser.add_argument('route_source', type=Path, help='generated z63_port.S')
    parser.add_argument('control', type=Path, help='QEMU control.json')
    args = parser.parse_args()

    stock = args.stock.read_bytes()
    digest = hashlib.sha256(stock).hexdigest()
    if STOCK_SHA256 and digest != STOCK_SHA256:
        raise SystemExit(f'stock EG SHA-256 {digest} != {STOCK_SHA256}')
    for site, (_, before, _) in ROUTES.items():
        assert struct.unpack_from('<I', stock, site - BASE)[0] == before, hex(site)
    for site, before in VALUES.items():
        assert struct.unpack_from('<I', stock, site - BASE)[0] == before, hex(site)

    words = []
    for line in args.route_source.read_text(encoding='ascii').splitlines():
        if line.strip().startswith('.word ') and line.count(',') == 3:
            fields = [field.strip() for field in line.replace('.word', '').split(',')]
            try:
                words.append((int(fields[0], 0), int(fields[1], 0), int(fields[2], 0), fields[3]))
            except ValueError:
                continue
    table = {(site, before, link, gate) for site, before, link, gate in words}
    for site, (gate, before, link) in ROUTES.items():
        assert (site, before, link, gate) in table, hex(site)

    control = json.loads(args.control.read_text(encoding='utf-8'))
    record = control['record_session']
    assert control['core_return']['stage'] == 8 and control['core_return']['result'] == 0
    assert record['attach_a'] == '0x0' and record['attach_b'] == '0x0'
    assert record['cookie_a'] == '0x51000100000001'
    assert record['cookie_b'] == '0x52000100000001'
    assert record['begin'] == '0x0'
    assert record['armed'][0] == '0x1'
    assert record['armed'][3] == '0x9f3400' and record['armed'][4] == '0x5'
    assert record['reserve'] == '0x1'
    assert record['active'][0] == '0x2'
    assert record['active'][3] == '0xbb5600' and record['active'][4] == '0x4'
    assert record['active_node'][4] == '0x2ed5800'
    assert record['active_node'][6] == '0xbb5600' and record['active_node'][7] == '0x4'
    assert record['nonowner_stop'] == '0x6'
    assert record['owner_stop'] == '0x0'
    assert record['stopped'][0] == '0x0'
    assert record['stop_flag'] == 0 and record['stop_handle'] == 0
    assert record['truncated_op'] == '0x1'
    assert record['detach'] == '0x0' and record['detach_cookie'] == '0x0'
    assert record['detach_state']['phase'] == 2 and record['detach_state']['bound'] == 0
    assert record['detach_flag'] == 1 and record['detach_handle'] != 0
    assert record['detach_release'] == '0x1'
    assert record['detach_cleared']['phase'] == 0 and record['detach_cleared']['bound'] == 0
    assert record['detach_cleared_flag'] == 0
    assert record['panic'] == '0x0' and record['panic_cookie'] == '0x51000100000001'
    assert record['panic_state']['phase'] == 2 and record['panic_state']['bound'] == 0
    assert record['panic_flag'] == 1
    assert record['panic_release'] == '0x1'
    assert record['panic_cleared']['phase'] == 0 and record['panic_cleared_flag'] == 0
    print('stock preimages: %d routes, %d values' % (len(ROUTES), len(VALUES)))
    print('route table: %d record routes' % len(ROUTES))
    print('QEMU: owner BEGIN -> 4 x 0xbb5600 -> owner STOP -> non-owner STALE')
    print('QEMU: truncated op ARGUMENT; DETACH/PANIC keep recording until stock release')


if __name__ == '__main__':
    main()
