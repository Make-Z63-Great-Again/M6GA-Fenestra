"""Exercise actual portable EL0 packages at the initial service boundary."""
from pathlib import Path
import struct
import sys
import unittest

from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_LITTLE_ENDIAN
from unicorn.arm64_const import UC_ARM64_REG_LR, UC_ARM64_REG_X0, UC_ARM64_REG_PC, UC_ARM64_REG_SP

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'host'))
import module_header

CARD = ROOT / 'build/c201-integrated/card/FENESTRA'
OPEN = 1
CLIENTS = ('compose', 'false_color', 'photo_presets', 'raw_quality')


def replay(path, result, limit=8000):
    data = path.read_bytes()
    h = module_header.validate_package(data, module_header.PORTABLE_IDENTITY, capabilities=0x370000)
    cpu = Uc(UC_ARCH_ARM64, UC_MODE_LITTLE_ENDIAN)
    base, api, exchange, stop = 0x100000, 0x8000000, 0x8001000, 0x8002000
    cpu.mem_map(base, (h['image_bytes']+4095) & ~4095)
    cpu.mem_map(api, 0x20000)
    pos = h['header_bytes']
    for _ in range(h['segments']):
        start, offset, size = struct.unpack_from('<3I', data, pos)
        cpu.mem_write(base+start, data[offset:offset+size])
        pos += 24
    for _ in range(h['relocations']):
        at, kind, value = struct.unpack_from('<IIQ', data, pos)
        assert kind == 1
        cpu.mem_write(base+at, struct.pack('<Q', base+value))
        pos += 16

    def invoke(ms):
        cpu.mem_write(api, struct.pack('<IIQQ4IQQII', 1,64,0,0,1,1,1,h['required'],ms,exchange,0,0))
        for reg, value in [(UC_ARM64_REG_X0, api), (UC_ARM64_REG_SP, api+0x20000), (UC_ARM64_REG_LR, stop)]:
            cpu.reg_write(reg, value)
        cpu.emu_start(base+h['entry_offset'], stop, count=100000)
        assert cpu.reg_read(UC_ARM64_REG_PC) == stop
        return cpu.reg_read(UC_ARM64_REG_X0), struct.unpack('<4IQ', cpu.mem_read(exchange, 24))

    # Three of the modules also run a menu switch and ask for the feature gate
    # first. That is denied here, so only the camera binding decides the result.
    opens, answered, gate = [], 0, 'z63.gate'
    for ms in range(10, limit, 50):
        rc, request = invoke(ms)
        if rc:
            return opens, rc, request
        if request[0] == answered:
            continue
        answered = request[0]
        if request[4] != OPEN:
            return opens, rc, request
        name = bytes(cpu.mem_read(exchange+48, 64)).split(bytes(1))[0].decode()
        code = 3 if name == gate else result
        if name != gate:
            opens.append((name, ms))
            if len(opens) > 1:
                code = 0
        cpu.mem_write(exchange+816, struct.pack('<4IQ', answered, code, 0, 0, 0 if code else 71))
    return opens, rc, None


@unittest.skipUnless(CARD.is_dir(), "requires built C2.01 card payload")
class HiddenBindingTest(unittest.TestCase):
    def test_denial_waits_five_seconds_then_retries(self):
        for name in CLIENTS:
            with self.subTest(name=name):
                opens, rc, request = replay(CARD / (name+'.wlm'), 3)
                self.assertEqual(rc, 0)
                self.assertEqual(len(opens), 2, opens)
                self.assertEqual(opens[0][0], opens[1][0])
                self.assertTrue(opens[0][0].startswith('camera.'), opens)
                self.assertGreaterEqual(opens[1][1] - opens[0][1], 5000)
                self.assertLess(opens[1][1] - opens[0][1], 5200)
                self.assertIsNotNone(request, 'no call after the binding opened')

    def test_success_and_integrity_error(self):
        for name in CLIENTS:
            with self.subTest(name=name):
                path = CARD / (name+'.wlm')
                opens, rc, request = replay(path, 0)
                self.assertEqual((len(opens), rc), (1, 0))
                self.assertIsNotNone(request)
                self.assertNotEqual(replay(path, 10)[1], 0)


if __name__ == '__main__':
    unittest.main()
