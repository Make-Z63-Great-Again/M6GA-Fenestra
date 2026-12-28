"""Replay both C2.01 remaining-time calls across 422, ProRes RAW and N-RAW."""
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
        return objects, symbols + ['rwpr_display_rate_gate']

    def test_only_prores_422_scales(self):
        replay.RateConsumers.prepare_prores(self)
        u = self.cpu
        for page in (0x40d20000, 0x42b72000):
            offset = page - replay.rec.build.BASE
            u.mem_map(page, 4096)
            u.mem_write(page, self.image[offset:offset + 4096])
        sites = [r['site'] for r in replay.rec.build._load_z63_module_service_routes(self.image)
                 if r['symbol'] == 'rwpr_display_rate_gate']
        self.assertCountEqual(sites, [0x40d20c20, 0x40d20cd0])

        def display(site, descriptor):
            u.mem_write(replay.STACK + 4096, struct.pack('<4I', *descriptor))
            u.reg_write(replay.X0, replay.STACK + 4096)
            self.run_to(site, site + 4, 20000)
            self.assertEqual(u.reg_read(replay.rec.SP), replay.STACK)
            return u.reg_read(replay.X0)

        formats = ((0, 5, 4, 0), (1, 0, 4, 0), (2, 0, 4, 0), (2, 0, 4, 1))
        stock = [display(sites[0], f) for f in formats]
        self.assertTrue(all(stock))
        for site in sites:
            target = replay.PIE + self.symbols['rwpr_display_rate_gate'][0]
            u.mem_write(site, replay.rec.build.branch(site, target, True))
        policy = struct.pack('<IHHI', 0x33505250, 3, 192, 15)
        for grade, (code, name) in enumerate(replay.GRADES):
            policy += struct.pack('<I4sI32p', grade, code, 4 - grade, name)
        u.mem_write(replay.STACK + 8192, policy + struct.pack('<I', zlib.crc32(policy)))
        for grade in (1, 2, 3, 0):
            self.call('rwpr_writer_enable', replay.STACK + 8192, grade)
            for site in sites:
                for f, rate in zip(formats, stock):
                    with self.subTest(grade=grade, site=hex(site), descriptor=f):
                        expected = rate if f[0] else (rate * (4 - grade) + 2) // 4
                        self.assertEqual(display(site, f), expected)
