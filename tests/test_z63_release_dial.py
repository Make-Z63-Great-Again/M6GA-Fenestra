"""Replay the C2.01 title hooks shared by release mode and movie frame rates."""
import struct

if __package__:
    from . import test_ms_recording_state as rec
else:
    import test_ms_recording_state as rec


class ReleaseTitles(rec.RecorderReplay):
    @classmethod
    def extra_hooks(cls, out):
        menus = rec.MS.parent / 'native_menus'
        objects = rec.build.compile_pie_sources(
            out, 'strip', [menus / 'imenu_strip.c', menus / 'imenu_strip_tables.c', rec.ROOT / 'src/memory.c'],
            includes=(rec.MS, rec.MS / 'port_abi'))
        return objects, ['fx_z63_imenu_bind0', 'fx_z63_imenu_bind1',
                         'fx_z63_imenu_set_callbacks', 'fx_z63_imenu_init']

    def setUp(self):
        super().setUp()
        import unicorn
        cpu = self.cpu
        cpu.mem_map(0xa03480000, 0x4000)
        cpu.mem_map(0x40405000, 0x5000)
        cpu.mem_map(0x40486000, 0x1000)
        self.calls = []
        self.clear, self.change, self.bind = 0x40405598, 0x40409f44, 0x404054fc
        self.available, self.file_type = rec.STACK + 0x400, rec.STACK + 0x410

        def record(vm, pc, size, data):
            self.calls.append(pc)
            vm.reg_write(rec.X0, 6 if pc == self.file_type else 1)
            vm.reg_write(rec.PC, vm.reg_read(rec.LR))

        for addr in (self.clear, self.change, self.bind, self.available, self.file_type, 0x404066c8):
            cpu.hook_add(unicorn.UC_HOOK_CODE, record, begin=addr, end=addr)
        hooks = {r['site']: r for r in rec.build._load_z63_module_service_routes(self.image)}
        self.sites = (0x40486a04, 0x40486a98)
        for i, site in enumerate(self.sites):
            hook = hooks[site]
            self.assertTrue(hook['link'])
            self.assertEqual(hook['symbol'], f'fx_z63_imenu_bind{i}')
            self.assertEqual(self.image[site - rec.build.BASE:site - rec.build.BASE + 4],
                             rec.build.branch(site, self.bind, True))
            cpu.mem_write(site, rec.build.branch(site, rec.PIE + self.symbols[hook['symbol']][0], True))

    def check_titles(self, labels, label, kind, slot, expected):
        cpu = self.cpu
        widget = rec.STACK + 0x100
        cpu.mem_write(0xa03483cb8, struct.pack('<Q', labels))
        for i, site in enumerate(self.sites):
            with self.subTest(site=hex(site), labels=hex(labels), kind=kind):
                self.calls.clear()
                cpu.mem_write(widget, struct.pack('<4I', 0x900 + i, 0, slot, kind))
                cpu.reg_write(rec.X0, widget)
                cpu.reg_write(rec.X0 + 1, label)
                self.run_to(site, site + 4)
                self.assertEqual(self.calls, expected)
                self.assertEqual(cpu.reg_read(rec.X0), 1)
                self.assertEqual(cpu.reg_read(rec.SP), rec.STACK)

    def test_release_titles_do_not_clear_foreign_slots(self):
        # The same text slot must still be cleaned up on the movie list after detach.
        self.check_titles(0xa028bee04, 2434, 3, 286, [self.bind])
        self.check_titles(0xa028c00f0, 2238, 3, 286, [self.clear, self.change, self.bind])

    def test_release_titles_skip_ready_movie_callbacks(self):
        # Prepare the movie strip with a synthetic N-RAW lease and stock label sentinels.
        cpu = self.cpu
        cpu.mem_map(0xa028c0000, 0x1000)
        cpu.mem_map(0x43ac8000, 0x1000)
        cpu.mem_write(0xa028c00f0, struct.pack('<17I', *range(2238, 2255)))
        callbacks = rec.STACK + 0x200
        cpu.mem_write(callbacks, struct.pack('<10Q', self.available, 0, self.file_type,
                                              self.available, 0, 0, 0, 0, 0, 0))
        cpu.reg_write(rec.X0, callbacks)
        for name in ('fx_z63_imenu_set_callbacks', 'fx_z63_imenu_init'):
            cpu.reg_write(rec.LR, rec.STACK + 0x500)
            self.run_to(rec.PIE + self.symbols[name][0], rec.STACK + 0x500, count=5000)
        self.assertEqual(self.calls.count(0x404066c8), 8)  # OG text slots prepared
        self.check_titles(0xa028bee04, 2434, 2, 1525, [self.bind])
