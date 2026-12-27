"""Run against the external Alpha 5 joint.py fixture and an explicit WLM/Port pair."""
import gc
import os
from pathlib import Path
import sys


def exercise(r, phase, change, guest):
    r.boot_plugin()
    if phase in ('ready', 'paused'):
        r.on()
        if phase == 'paused':
            r.settings[0x2100] = 2
            r.step(100)
            assert 'HEIF' in r.label() and not r.armval()
    else:
        r.click('sdr')
        if phase != 'queued':
            for _ in range(100):
                r.step(1)
                m = r.trace[-1]
                if phase == 'event' and m[2] == 'z63.menu' and m[4] == 0x204 and m[9] == (3, 1, 1, 0):
                    break
                if phase == 'write' and m[2] == 'camera.photo.tools' and m[4] == 2 and not m[7]:
                    break
            else:
                raise AssertionError(f'missing {phase}')

    # No WLM tick between losing eligibility and returning to compressed SDR.
    if change == 'gate':
        for value in (0, 1):
            assert r.call('fx_z63_gate_set_feature', guest.S, 21, value) == 0
    elif change == 'off':
        r.click('gate')
    else:
        key = guest.QUALITY if change.endswith('raw') else guest.TONE
        saved = r.settings[key]
        if change.startswith('setter'):
            for value in (1, saved):
                assert r.call('fx_z63_photo_exposure_filter', key, value) == value
        else:
            r.settings[key] = 1
            r.capture(int(key == guest.TONE), 80)
            r.settings[key] = saved
    r.settings[0x2100] = 0
    r.stock_sdr()
    for _ in range(160):
        r.step(1)
        r.stock_sdr()
    r.capture(0, 81)


if __name__ == '__main__':
    if not __debug__ or len(sys.argv) != 2:
        raise SystemExit('Run python -B tests/replay_photo_sdr_transitions.py <joint fixture directory>')
    sys.path.insert(0, str(Path(sys.argv[1]).resolve(strict=True)))
    import joint

    for name, path in [('JOINT_SDK', joint.ROOT), ('JOINT_WLM', joint.WLM), ('JOINT_PORT', joint.BUILD)]:
        assert path.resolve(strict=True) == Path(os.environ[name]).resolve(strict=True)
        print(name, path)
    for phase in ('queued', 'event', 'write', 'ready', 'paused'):
        for change in ('gate', 'off', 'shot-raw', 'shot-hlg', 'setter-raw', 'setter-hlg'):
            print('CASE', phase, change, flush=True)
            exercise(joint.Replay(), phase, change, joint)
            gc.collect()
            print('PASS', phase, change)
