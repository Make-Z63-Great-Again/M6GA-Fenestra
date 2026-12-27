"""Exercise the linked input filter with stock report and edge handlers in Unicorn."""
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "host"))
import z63_fn3_layout as layout

BASE = layout.BASE
# Emulator-only link address. The Port owns relocation and dispatch on device.
VENEER = 0x416F6000
GATE = 0x31000000
FILTER = GATE + 0x1000
SITE = layout.HOOK
STOCK = layout.HOOK_STOCK
REPORT = 0x40D2BD84
CONSUME = 0x40D2B658
BUILD_EDGES = 0x40D2A994
MAILBOX = 0xA0336BDAC
STATE = 0x30000000
PHASE = STATE + 8
INPUT = STATE + 0x100
RETURN = STATE + 0x200
EDGES = STATE + 0x300
STACK = STATE + 0x10000
FN = 0x4000
FN3 = 0x2000


def assemble_filter(llvm_tools, work, *, gate=False):
    source = ROOT / "src" / "platform" / "z63_c201" / "module_services" / "fn3_gates.S"
    obj, binary = work / "report.o", work / "report.bin"
    if gate:
        # Use the production phase switch, including its displaced stock path.
        from build_card_fenestra import original_flow_pie
        from capstone import Cs, CS_ARCH_ARM64, CS_MODE_ARM
        [ins] = Cs(CS_ARCH_ARM64, CS_MODE_ARM).disasm(struct.pack("<I", STOCK), SITE)
        source = work / "route.S"
        lines = ['#include "port_card_gates.inc"', '.text',
                 'FX_CARD_ROUTE_GATE_PREFIX entry,fx_z63_fn3_report',
                 *original_flow_pie(ins, 'entry')]
        source.write_text("\n".join(lines) + "\n", encoding="ascii")
    subprocess.run([llvm_tools / "clang", "--target=aarch64-none-elf", "-c", str(source),
                    "-I", str(ROOT / "src/platform/common"),
                    "-o", str(obj)], check=True)
    linked = work / "report.elf"
    args = (["--defsym=fx_card_port_phase=" + hex(PHASE), "--defsym=fx_z63_fn3_report=" + hex(FILTER),
             "-e", "entry"] if gate else ["--defsym=fx_z63_fn3_report_slot_ram=" + hex(STATE),
                                       "-e", "fx_z63_fn3_report"])
    subprocess.run([llvm_tools / "ld.lld", "-flavor", "gnu", "-m", "aarch64elf",
                    "-Ttext=" + hex(GATE if gate else FILTER), *args, str(obj), "-o", str(linked)], check=True)
    subprocess.run([llvm_tools / "llvm-objcopy", "-I", "elf64-little", "-O", "binary",
                    "-j", ".text", str(linked), str(binary)], check=True)
    return binary.read_bytes()


def verify_filter(eg, blob, gate):
    from unicorn import UC_ARCH_ARM64, UC_MODE_ARM, Uc
    from unicorn.arm64_const import (
        UC_ARM64_REG_CPACR_EL1, UC_ARM64_REG_LR, UC_ARM64_REG_PC, UC_ARM64_REG_SP,
        UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2,
    )

    def words(addr, count):
        return struct.unpack_from(f"<{count}I", eg, addr - BASE)

    assert words(SITE - 4, 2) == (0xF9400400, STOCK)
    assert struct.unpack("<Q", blob[-8:]) == (CONSUME,)
    # Stock Fn3 key records: key code 0x2000 bound to the f2/g2 Fn3 settings.
    assert words(0x45218578 - 8, 3) == (FN3, 1, 0x020015BF)
    assert words(0x4521A7E0 - 8, 3) == (FN3, 1, 0x020015CA)
    assert words(0x42BE2D38, 1) == (0x0200182D,)

    uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    xip_size = (VENEER - BASE + 24 + 0xFFF) & ~0xFFF
    uc.mem_map(BASE, xip_size)
    uc.mem_write(BASE, eg[:xip_size])
    uc.mem_map(MAILBOX & ~0xFFF, 0x1000)
    uc.mem_map(STATE, STACK - STATE)
    uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
    uc.mem_write(MAILBOX + 0x34, struct.pack("<I", 1))
    uc.mem_map(GATE, 0x2000)
    uc.mem_write(GATE, gate)
    uc.mem_write(FILTER, blob)
    uc.mem_write(VENEER, struct.pack("<4IQ", 0xA9BF47F0, 0x58000070, 0xD61F0200, 0xD503201F, GATE))
    uc.mem_write(SITE, struct.pack("<I", 0x14000000 | ((VENEER - SITE) >> 2)))

    def call(pc, x0, x1=0, x2=0):
        for reg, val in ((UC_ARM64_REG_X0, x0), (UC_ARM64_REG_X1, x1),
                         (UC_ARM64_REG_X2, x2), (UC_ARM64_REG_LR, RETURN),
                         (UC_ARM64_REG_SP, STACK)):
            uc.reg_write(reg, val)
        uc.emu_start(pc, RETURN, count=1000)
        assert uc.reg_read(UC_ARM64_REG_PC) == RETURN
        assert uc.reg_read(UC_ARM64_REG_SP) == STACK

    previous = (0, 0)

    def report(fn1, fn2, want1, want2, *, enable=True, physical_fn3=0):
        nonlocal previous
        tail = struct.pack("<10I", *range(1, 11))
        packet = struct.pack("<III", fn1 | 0x80, 0x100, fn2 | physical_fn3 | 0x10) + tail
        uc.mem_write(STATE, struct.pack("<I", enable))
        uc.mem_write(INPUT, struct.pack("<QQ", 0, INPUT + 16) + packet)
        call(REPORT, INPUT)
        assert bytes(uc.mem_read(INPUT + 16, len(packet))) == packet
        assert bytes(uc.mem_read(MAILBOX, len(packet))) == (
            struct.pack("<III", want1 | 0x80, 0x100, want2 | 0x10) + tail
        )
        current = (want1, want2)
        for now, old in zip(current, previous):
            call(BUILD_EDGES, EDGES, now, old)
            assert struct.unpack("<5I", uc.mem_read(EDGES, 20)) == (
                now, old, now ^ old, now & ~old, old & ~now
            )
        previous = current

    report(FN, FN, FN, FN)  # A closed Port phase always follows stock.
    report(0, 0, 0, 0)
    uc.mem_write(PHASE, struct.pack("<I", 1))
    for fn1, fn2 in ((FN, 0), (0, FN)):
        report(fn1, fn2, fn1, fn2)
        report(0, 0, 0, 0)
    report(FN, FN, 0, FN3)
    report(FN, FN, 0, FN3)
    report(FN, 0, 0, 0)
    report(FN, FN, 0, 0)
    report(0, 0, 0, 0)
    report(FN, 0, FN, 0)
    report(FN, FN, 0, FN3)
    report(0, FN, 0, 0)
    report(0, 0, 0, 0)
    report(0, FN, 0, FN)
    report(FN, FN, 0, FN3)
    report(0, FN, 0, 0, enable=False)
    report(FN, FN, 0, 0, enable=False)
    report(0, 0, 0, 0, enable=False)
    report(FN, FN, FN, FN, enable=False)
    report(0, 0, 0, FN3, physical_fn3=FN3)
    report(0, 0, 0, 0)
    return len(blob)


@unittest.skipUnless(os.environ.get("FENESTRA_Z63_ORIGINAL"), "local C2.01 fixture required")
class InputRoute(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.eg = Path(os.environ["FENESTRA_Z63_ORIGINAL"]).read_bytes()
        layout.input_route(cls.eg)

    def test_native_assignment_roles(self):
        # Each native role table maps a mode-specific role to a value and label.
        tables = (
            (0x42BC18DC, [(131, 0x3390, 0, "无"), (32, 0x336C, 4, "AE/AF锁定"),
                          (18, 0x3365, 9, "AF-ON"), (74, 0x337B, 18, "虚拟水平"),
                          (112, 0x36F7, 34, "白平衡"), (113, 0x3385, 39, "设定优化校准")]),
            (0x42BC2B64, [(34, 0x33E2, 0, "无"), (1, 0x33E3, 24, "保护")]),
            (0x42BC31A8, [(101, 0x33BA, 0, "无"), (45, 0x33A2, 18, "虚拟水平"),
                          (91, 0x36D1, 34, "白平衡")]),
        )
        for start, roles in tables:
            for index, role, value, label in roles:
                rid, code, text = struct.unpack_from("<3I", self.eg, start - BASE + 16 * index)
                self.assertEqual((rid, code), (role, value))
                a, b = struct.unpack_from("<II", self.eg, 0x43366D20 - BASE + 4 * text)
                base = 0x435A80E0 - BASE
                self.assertEqual(self.eg[base + a:base + b].decode("utf-16-le"), label)

    def test_pinned_route(self):
        import build_card_fenestra as builder
        route = layout.input_route(self.eg)
        self.assertEqual(route["site"], SITE)
        self.assertFalse(route["link"])
        self.assertEqual(route["symbol"], "fx_z63_fn3_report")
        info = builder._inspect_port_tables({"target": "z63-c201", "routes": []}, self.eg)
        sites = [r["site"] for r in info["routes"]]
        self.assertEqual(sites, sorted(set(sites)))  # fw_installed_route uses binary search
        self.assertEqual([r for r in info["routes"] if r["site"] == SITE], [route])
        bad = bytearray(self.eg)
        bad[-10] ^= 1
        with self.assertRaises(ValueError):
            layout.input_route(bad)
        bad[-10] ^= 1
        bad[SITE - BASE] ^= 1
        with self.assertRaises(ValueError):
            layout.input_route(bad)

    def write_profile(self, work, *, with_sites=True):
        from tests.test_z63_milestone2_host import STUB_PROFILE
        from tests.test_z63_menu_paging import GUI_STUBS
        if with_sites:
            layout.write_header(work / "fn3_sites.h", layout.input_route(self.eg), port=True)
        (work / "platform_port_profile.h").write_text(STUB_PROFILE + GUI_STUBS, encoding="ascii")
        (work / "card_port_routes.h").write_text(
            "extern const FxPortRoute fx_card_port_routes[1];\n", encoding="ascii")

    def test_mismatched_route_contract(self):
        from tests.test_ms_fn3_debug import MS, MS_INCLUDES
        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp)
            sites = work / "fn3_sites.h"
            self.write_profile(work)
            cmd = ["clang", "-std=c11", "-fsyntax-only", "-DFX_CARD_PORT_INPUTS",
                   *(f"-I{p}" for p in [work, *MS_INCLUDES, ROOT / "src/platform/common"]),
                   MS / "fn3_svc.c"]
            subprocess.run(cmd, check=True)
            original = sites.read_text(encoding="ascii")
            for field in ("FN3_INPUT_ROUTE_ID", "FN3_INPUT_KEY_1", "FN3_INPUT_STOCK"):
                with self.subTest(field=field):
                    sites.write_text(original + f"#undef {field}\n#define {field} 1u\n", encoding="ascii")
                    result = subprocess.run(cmd, capture_output=True)
                    self.assertNotEqual(result.returncode, 0)
                    self.assertIn(b"mismatched C2.01 input route", result.stderr)

    def test_stock_report(self):
        with tempfile.TemporaryDirectory() as tmp:
            blob = assemble_filter(Path(os.environ["FENESTRA_LLVM_BIN"]), Path(tmp))
            gate = assemble_filter(Path(os.environ["FENESTRA_LLVM_BIN"]), Path(tmp), gate=True)
        self.assertTrue(16 <= verify_filter(self.eg, blob, gate) <= 256)

    @unittest.skipUnless(os.environ.get("M6GA_PLUGINS_DIR"), "paired Fn3 plugin required")
    def test_plugin_port_stack(self):
        self.run_stack()

    @unittest.skipUnless(os.environ.get("M6GA_PLUGINS_DIR") and os.environ.get("FENESTRA_FN3_WLM"),
                         "set FENESTRA_FN3_WLM to the standard fn3 --compile package")
    def test_standard_wlm(self):
        self.run_stack(Path(os.environ["FENESTRA_FN3_WLM"]))

    @unittest.skipUnless(os.environ.get("M6GA_PLUGINS_DIR"), "paired Fn3 plugin required")
    def test_missing_port_sites(self):
        package = os.environ.get("FENESTRA_FN3_WLM")
        self.run_stack(Path(package) if package else None, with_sites=False)

    def run_stack(self, package=None, *, with_sites=True):
        from tests.test_ms_fn3_debug import MS, MS_INCLUDES
        plugin = Path(os.environ["M6GA_PLUGINS_DIR"]) / "fn3"
        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp)
            self.write_profile(work, with_sites=with_sites)
            # Link the actual compiled AArch64 filter as read-only data. The
            # separate Unicorn test executes it with the original consumer.
            blob = assemble_filter(Path(os.environ["FENESTRA_LLVM_BIN"]), work)
            (work / "blob.S").write_text(
                ".text\n.global fx_z63_fn3_report,fx_z63_fn3_report_end\nfx_z63_fn3_report:\n.byte "
                + ",".join(map(str, blob)) + "\nfx_z63_fn3_report_end:\n", encoding="ascii")
            (work / "bridge.c").write_text('''#include "services.h"
FxResult invoke(FxPlatformOwner *o, const FxServiceRequest *q, FxServiceReply *a) {
    return fx_z63_fn3_service.call(o, (uint32_t)q->arg[2], q, a);
}
void stop(void) { fx_z63_fn3_service.stop(); }
''', encoding="ascii")
            exe = work / "stack.exe"
            cmd = ["clang", "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror",
                   "-DFX_CARD_PORT_INPUTS", "-DFX_Z63_SHUTDOWN_CLEANUP",
                   f"-I{ROOT}",
                   *(f"-I{p}" for p in [work, *MS_INCLUDES, ROOT / "src/platform/common", plugin / "include"]),
                   ROOT / "tests/fn3_stack.c", ROOT / "tests/fn3_menu_fixture.c", work / "bridge.c", work / "blob.S",
                   ROOT / "src/native_menu.c", MS.parent / "native_menus/native_page_override.c",
                   MS.parent / "native_menus/menu2_projection.c",
                   MS.parent / "native_menus/menu3_registry.c", MS.parent / "native_menus/menu3_ops.c",
                   MS.parent / "native_menus/menu3_query.c",
                   ROOT / "src/memory.c", ROOT / "src/card_payload.c", MS.parent / "z63_core_svcs.c", MS / "fn3_svc.c",
                   MS.parent / "z63_ext_gate.c", MS.parent / "z63_menu_svc.c", MS.parent / "z63_menu_ui.c",
                   MS.parent / "z63_plugin_catalog.c",
                   MS / "fn3_ops.c", MS / "fn3_settings.c", plugin / "src/module.c", plugin / "src/fn3_policy.c", "-o", exe]
            if not with_sites:
                cmd.append("-DFN3_TEST_NO_SITES")
            subprocess.run(cmd, check=True)
            if package is None:
                subprocess.run([exe], timeout=10, check=True)
                subprocess.run([exe, "--restored"], timeout=10, check=True)
            else:
                trace = work / "stack.trace"
                data = package.read_bytes()
                for extra in ([[], ["--mixed"]] if with_sites else [[]]):
                    with self.subTest(extra=extra):
                        subprocess.run([exe, trace, *extra], timeout=10, check=True)
                        self.replay_wlm(data, trace.read_bytes())

    def replay_wlm(self, data, trace):
        """Feed real Port responses to the packaged AArch64 entry, checking every request."""
        from module_header import PORTABLE_IDENTITY, validate_package
        from unicorn import UC_ARCH_ARM64, UC_MODE_ARM, Uc
        from unicorn.arm64_const import (
            UC_ARM64_REG_LR, UC_ARM64_REG_PC, UC_ARM64_REG_SP, UC_ARM64_REG_X0,
        )
        info = validate_package(data, PORTABLE_IDENTITY)
        self.assertEqual((info["entry_abi"], info["init_array_count"]), (1, 0))
        image, api, exchange, stack = 0x100000, 0x200000, 0x201000, 0x300000
        uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
        uc.mem_map(image, (info["image_bytes"] + 4095) & ~4095)
        segments = [struct.unpack_from("<6I", data, info["header_bytes"] + 24 * i)
                    for i in range(info["segments"])]
        for addr, offset, size, _, _, _ in segments:
            if size:
                uc.mem_write(image + addr, data[offset:offset + size])
        # validate_package checks each target, addend, alignment and ordering.
        # Match load_inspected_body: relocate before applying page permissions.
        reloc = info["header_bytes"] + 24 * len(segments)
        for i in range(info["relocations"]):
            target, kind, addend = struct.unpack_from("<IIQ", data, reloc + 16 * i)
            self.assertEqual(kind, 1)
            uc.mem_write(image + target, struct.pack("<Q", image + addend))
        for addr, _, _, memory, flags, _ in segments:
            start = addr & ~4095
            uc.mem_protect(image + start, (addr + memory - start + 4095) & ~4095, flags & 7)
        uc.mem_map(api, 8192)
        uc.mem_map(stack - info["user_stack_bytes"], info["user_stack_bytes"])
        # FxServiceModule base, service ABI, owner, generation, capabilities,
        # clock, exchange, event. Only the package's requested caps are granted.
        module = struct.Struct("<IIQQIIIIQQII")
        wire = struct.Struct("<Q816s816s")
        self.assertTrue(trace)
        for now, request, reply in wire.iter_unpack(trace):
            uc.mem_write(api, module.pack(1, module.size, 0, 0, 1, 1, 1, info["required"],
                                          now, exchange, 0, 0))
            uc.mem_write(exchange + len(request), reply)
            uc.reg_write(UC_ARM64_REG_X0, api)
            uc.reg_write(UC_ARM64_REG_SP, stack)
            uc.reg_write(UC_ARM64_REG_LR, api)
            uc.emu_start(image + info["entry_offset"], api, count=100000)
            self.assertEqual(uc.reg_read(UC_ARM64_REG_PC), api)
            self.assertEqual(uc.reg_read(UC_ARM64_REG_SP), stack)
            self.assertEqual(uc.reg_read(UC_ARM64_REG_X0), 0)
            self.assertEqual(bytes(uc.mem_read(exchange, len(request))), request,
                             f"package request differs from host at {now} ms")
