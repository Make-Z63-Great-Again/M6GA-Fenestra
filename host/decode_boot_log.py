"""Decode the Z6III C2.01 Loader's card boot record."""
import argparse
import json
import struct
from pathlib import Path


RECORD = struct.Struct('<4s4I')
PHASES = ('idle', 'started', 'skipped', 'handed_off', 'ready')
STAGES = ('none', 'loader_read', 'core_entered', 'port_read', 'port_validate',
          'port_copy', 'port_install', 'port_attach', 'complete', 'attach_deferred')


def decode(data):
    if len(data) != RECORD.size or data[:4] != b'FBL1':
        raise ValueError('expected a complete 20-byte FBL1 record')
    _, phase, gate, stage, result = RECORD.unpack(data)
    return dict(phase=phase, phase_name=PHASES[phase] if phase < len(PHASES) else 'unknown',
                gate=hex(gate), stage=stage, stage_name=STAGES[stage] if stage < len(STAGES) else 'unknown',
                result=result)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    args = parser.parse_args()
    try:
        print(json.dumps(decode(args.log.read_bytes()), indent=2))
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
