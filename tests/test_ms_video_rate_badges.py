"""Replay the C2.01 file-page refresh with separate ProRes and H.265 tone slots."""
import os
import struct
import unittest

if __package__:
    from . import test_ms_video_rate_replay as replay
else:
    import test_ms_video_rate_replay as replay


class FileBadges(replay.RateReplay):
    @unittest.skipUnless(os.getenv('FENESTRA_VIDRATE_WLM'), 'needs a local portable vidrate build')
    def test_stock_refresh_and_cloned_rows(self):
        from unicorn import UC_HOOK_CODE
        rec = replay.rec
        u = self.cpu
        replay.RateConsumers.prepare_prores(self)
        self.load_plugin()
        self.tick(0)
        self.tick(4)
        self.assertEqual(self.menu_counts, (11, 0))
        for start, size in ((0x403ad000, 0x54000), (0x40403000, 4096), (0x4058f000, 0x3000),
                            (0x42bd1000, 4096), (0x43cb5000, 8192), (0x43ceb000, 0x3000),
                            (0xa028cb000, 4096), (0xa028f5000, 4096)):
            u.mem_map(start, size)
            source = start if start < 1 << 32 else 0x455018ac + start - 0xa02b148ac
            off = source - rec.build.BASE
            u.mem_write(start, self.image[off:off + size])

        settings = {0x06000f06: 3, 0x06000f3d: 0, 0x06000f3e: 2}
        slots, widgets, missing = {}, {}, {0x3184, 0x3185}

        def boundary(cpu, pc, _size, _arg):
            a, b, c = (cpu.reg_read(rec.X0 + i) for i in range(3))
            result = 1
            if pc == 0x403ffcd0:
                result = settings[a]
            elif pc == 0x4052c900:
                self.assertEqual(c, 0x4dc0)
                result = 0 if b in missing else b
            elif pc == 0x404066c8:
                self.assertEqual(c, 70)
                self.assertNotIn(b, slots)
                slots[b] = bytes(cpu.mem_read(a, 12)).split(b'\0')[0]
            elif pc == 0x40409f44:
                self.assertEqual(b, 3)
                self.assertIn(c, slots)
                self.assertNotIn(a, widgets)
                widgets[a] = c
            elif pc in (0x403ada94, 0x4040f0d8):
                result = 0  # no help widget or HLG variant
            cpu.reg_write(rec.X0, result)
            cpu.reg_write(rec.PC, cpu.reg_read(rec.LR))

        for pc in (0x403ffcd0, 0x403c0ffc, 0x403ada94, 0x4058fe68, 0x403c2f78, 0x403bf168,
                   0x4052c900, 0x404066c8, 0x40409f44, 0x4040a028, 0x404057c4, 0x4040f0d8):
            if not any(lo <= pc <= hi for lo, hi, _ in u.mem_regions()):
                u.mem_map(pc & ~4095, 4096)
            u.hook_add(UC_HOOK_CODE, boundary, begin=pc, end=pc)

        self.call('video_page', 0x116, 0, 0, 0, rec.STACK + 256, count=2500000)

        def pointer(at):
            return struct.unpack('<Q', u.mem_read(at, 8))[0]

        page = pointer(rec.STACK + 256)
        refresh = pointer(pointer(page + 40) + 4 * 8)
        for ft, pr, hv in ((3, 0, 2), (4, 2, 0), (2, 2, 1), (3, 2, 2)):
            with self.subTest(file_type=ft, prores=pr, h265=hv):
                settings.update({0x06000f06: ft, 0x06000f3d: pr, 0x06000f3e: hv})
                slots.clear()
                widgets.clear()
                u.reg_write(rec.X0, page)
                u.reg_write(rec.LR, rec.PIE + 0xf000)
                self.run_to(refresh, rec.PIE + 0xf000, 2500000)
                self.assertEqual(slots, {2: b'N-Log' if pr == 2 else b'SDR',
                                         3: (b'SDR', b'HLG', b'N-Log')[hv]})
                self.assertEqual(widgets, {0x31b9: 2, 11821: 2, 11822: 2, 11823: 2,
                                           0x31ba: 3, 0x7200: 3, 0x7201: 3, 0x7202: 3, 0x7203: 3})
