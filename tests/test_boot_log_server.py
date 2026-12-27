import importlib.util
from pathlib import Path
import tempfile
import unittest
import zipfile


spec = importlib.util.spec_from_file_location("boot_log_server", Path(__file__).resolve().parents[1] / "tools" / "boot_log_server.py")
boot = importlib.util.module_from_spec(spec)
spec.loader.exec_module(boot)

HEADER = "v0.4.0-alpha.5 cold cycle=0 loader_start_uptime_ms=2720 source=BOOTPKG.BIN\n"
RAW = {
    "loadtime": HEADER + "report_after_loader_ms=1976 pre_load_ms=991 load_ms=674\n",
    "bootrec": HEADER + "count=2\n#1 dbgbrdg load=0/ok worker=2 rc=0/ok\n#2 rawprec load=0/ok worker=2 rc=0/ok\n",
    "bootdiag": HEADER + "font=1 font_rc=0/ok\n",
}


class BootLogTests(unittest.TestCase):
    def test_parse_and_reject_mixed_boot(self):
        result = boot.parse_logs(RAW)
        self.assertEqual(result["metrics"]["report_uptime_ms"], 4696)
        self.assertEqual(result["cycle"], "cold 0")
        self.assertEqual(len(result["plugins"]), 2)
        self.assertTrue(all(p["ok"] for p in result["plugins"]))
        wrong = dict(RAW, bootdiag=RAW["bootdiag"].replace("2720", "2721"))
        with self.assertRaises(ValueError):
            boot.parse_logs(wrong)

    def test_installer_archive_and_persistent_summary(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            with zipfile.ZipFile(root / "z6iii-logs-test.zip", "w") as archive:
                for key, name in boot.FILES.items():
                    archive.writestr("FENESTRA/" + name, RAW[key])
            raw, log_time, _ = boot.read_installer(root)
            self.assertIsNone(log_time)
            parsed = boot.parse_logs(raw)
            parsed.update(log_time=None, observed_at="test", raw=raw)
            store = boot.Store(root / "data" / "records.sqlite3")
            first = store.save("ICF", "installer", "", parsed)
            with self.assertRaises(ValueError):
                store.save("other label", "installer", "", parsed)
            parsed["metrics"]["loader_start_uptime_ms"] = 3000
            parsed["log_time"] = "next boot"
            store.save("ICF", "installer", "", parsed)
            self.assertEqual(store.records()["summary"][0]["median_start"], 2860)
            self.assertEqual(store.delete(first), 1)
            self.assertEqual(len(boot.Store(store.path).records()["records"]), 1)


if __name__ == "__main__":
    unittest.main()
