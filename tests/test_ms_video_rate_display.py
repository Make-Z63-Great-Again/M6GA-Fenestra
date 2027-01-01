"""Compare C2.01 standby time and admission across 422, ProRes RAW and N-RAW."""
import struct
import zlib

if __package__:
    from . import test_ms_video_rate_replay as replay
else:
    import test_ms_video_rate_replay as replay


class DisplayRates(replay.RateReplay):
    @classmethod
    def extra_hooks(cls, out):
        objects, symbols = super().extra_hooks(out)
        return objects, symbols + ['rwpr_standby_time_gate']

    def test_standby_preserves_stock_no_space(self):
        # The caller tests the returned duration for zero before admitting REC.
        replay.RateConsumers.prepare_prores(self)
        u = self.cpu
        for page in (0x40d20000, 0x42b72000):
            offset = page - replay.rec.build.BASE
            u.mem_map(page, 4096)
            u.mem_write(page, self.image[offset:offset + 4096])
        request, result = replay.STACK + 4096, replay.STACK + 4224
        done = replay.PIE + self.pie_extent - 4096

        def duration(descriptor, available, count, audio):
            kind, a, b, c = descriptor
            block = struct.pack('<Q8I', available, 32768, count, a, b, c, kind, 0, audio)
            u.mem_write(request, block)
            u.mem_write(result, bytes([255]) * 8)
            u.reg_write(replay.X0, request)
            u.reg_write(replay.X0 + 1, result)
            u.reg_write(replay.rec.LR, done)
            self.run_to(0x40d20bc4, done, 20000)
            self.assertEqual(u.reg_read(replay.rec.SP), replay.STACK)
            self.assertEqual(u.mem_read(request, len(block)), block)
            self.assertEqual(u.mem_read(result + 4, 4), bytes([255]) * 4)
            return int.from_bytes(u.mem_read(result, 4), 'little')

        def boundary(f, count, audio):
            lo, hi = 0, 1 << 35
            while lo + 1 < hi:
                mid = (lo + hi) // 2
                if duration(f, mid, count, audio):
                    hi = mid
                else:
                    lo = mid
            self.assertEqual(duration(f, hi, count, audio), 1000)
            return hi

        samples = []
        video = boundary((0, 5, 4, 0), 0, 0) // 2
        for fmt in ((0, 5, 4, 0), (1, 0, 4, 0), (2, 0, 4, 0), (2, 0, 4, 1)):
            for count, audio in ((0, 0), (1, 1), (2, 2)):
                cut = boundary(fmt, count, audio)
                for space in (0, cut - 1, cut, cut + 1, 1 << 35):
                    samples.append((fmt, space, count, audio, cut, duration(fmt, space, count, audio)))

        routes = replay.rec.build._load_z63_module_service_routes(self.image)
        # Both stock rate queries remain untouched, including time-to-bytes.
        hooks = [r for r in routes if 0x40d20bc4 <= r['site'] < 0x40d20d14]
        self.assertEqual(len(hooks), 1)
        site = hooks[0]['site']
        self.assertEqual((site, hooks[0]['symbol'], hooks[0]['link']),
                         (0x40d20c48, 'rwpr_standby_time_gate', True))
        target = replay.PIE + self.symbols[hooks[0]['symbol']][0]
        u.mem_write(site, replay.rec.build.branch(site, target, True))
        policy = struct.pack('<IHHI', 0x33505250, 3, 192, 15)
        for grade, (code, name) in enumerate(replay.GRADES):
            policy += struct.pack('<I4sI32p', grade, code, 4 - grade, name)
        u.mem_write(replay.STACK + 8192, policy + struct.pack('<I', zlib.crc32(policy)))
        for grade in (1, 2, 3, 0):
            self.call('rwpr_writer_enable', replay.STACK + 8192, grade)
            for fmt, space, count, audio, cut, expected in samples:
                value = duration(fmt, space, count, audio)
                with self.subTest(grade=grade, fmt=fmt, space=space, count=count, audio=audio):
                    if fmt[0] or not grade or not expected:
                        self.assertEqual(value, expected)
                    else:
                        # Derive the audio component from the untouched firmware boundary.
                        reserved = count * 3 * (1 << 25)
                        sound = (cut - reserved) // 2 - video
                        selected = (video * (4 - grade) + 2) // 4
                        seconds = (space - reserved) // (selected + sound) - 1
                        self.assertEqual(value, seconds * 1000)
