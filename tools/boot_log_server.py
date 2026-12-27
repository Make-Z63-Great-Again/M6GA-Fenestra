"""Local viewer for Fenestra startup logs. The camera card is read-only."""

import argparse
from contextlib import contextmanager
import datetime as dt
import json
import os
from pathlib import Path
import re
import secrets
import sqlite3
import statistics
import threading
import webbrowser
import zipfile
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlsplit

FILES = {"loadtime": "LOADTIME.TXT", "bootrec": "BOOTREC.TXT", "bootdiag": "BOOTDIAG.TXT"}
MAX_LOG = 1024 * 1024
NUMBER = re.compile(r"\b([a-z][a-z0-9_]*)=([0-9]+)\b")
HEADER = re.compile(r"^(\S+)\s+(cold|warm)\s+cycle=(\d+).*?loader_start_uptime_ms=(\d+)", re.M)
PLUGIN = re.compile(r"^#\d+\s+(\S+)\s+load=(\d+)/\S+\s+worker=(\d+)\s+rc=(\d+)/", re.M)


def parse_logs(raw):
    """Parse supported logs and reject snapshots from different boots."""
    load = raw.get("loadtime", "")
    header = HEADER.search(load)
    if not header:
        raise ValueError("LOADTIME.TXT 缺少可识别的启动时间，请检查文件是否完整。")
    version, cycle_type, cycle, start = header.groups()
    warnings = []
    for key in ("bootrec", "bootdiag"):
        if not raw.get(key):
            warnings.append(FILES[key] + " 缺失，部分状态无法确认。")
            continue
        other = HEADER.search(raw[key])
        if not other or other.groups()[1:] != header.groups()[1:]:
            raise ValueError(FILES[key] + " 与 LOADTIME.TXT 不属于同一启动记录，请重新读取。")
    metrics = {name: int(value) for name, value in NUMBER.findall(load)}
    if "report_after_loader_ms" in metrics:
        metrics["report_uptime_ms"] = int(start) + metrics["report_after_loader_ms"]
    plugins = [{"name": name, "ok": load_rc == "0" and worker == "2" and rc == "0"}
               for name, load_rc, worker, rc in PLUGIN.findall(raw.get("bootrec", ""))]
    expected = re.search(r"^count=(\d+)", raw.get("bootrec", ""), re.M)
    if expected and len(plugins) != int(expected.group(1)):
        warnings.append("插件记录不完整，请查看原始日志。")
    diag = {name: int(value) for name, value in NUMBER.findall(raw.get("bootdiag", ""))}
    gate = {name: diag[name] for name in ("master", "setup", "font", "startup", "phase", "loader_rc") if name in diag}
    return {"cycle": f"{cycle_type} {cycle}", "port_version": version,
            "metrics": metrics, "plugins": plugins, "gate": gate, "warnings": warnings}


def read_card(root):
    folder = root / "FENESTRA"
    raw, times = {}, {}
    for key, name in FILES.items():
        path = folder / name
        try:
            before = path.stat()
            if before.st_size > MAX_LOG:
                raise ValueError(name + " 过大，已停止读取。")
            data = path.read_bytes()
            after = path.stat()
            if (before.st_size, before.st_mtime_ns) != (after.st_size, after.st_mtime_ns):
                raise ValueError(name + " 读取期间发生变化，请重试。")
            raw[key] = data.decode("utf-8-sig", "replace")
            times[key] = dt.datetime.fromtimestamp(after.st_mtime).astimezone().isoformat(timespec="seconds")
        except FileNotFoundError:
            if key == "loadtime":
                raise FileNotFoundError(f"找不到 {path}，请检查卡是否连接。")
    return raw, times.get("loadtime"), str(folder)


def read_installer(folder):
    archives = list(folder.glob("z6iii-logs-*.zip"))
    if not archives:
        raise FileNotFoundError(f"{folder} 中没有 Installer 导出的日志包。")
    archive = max(archives, key=lambda item: item.stat().st_mtime_ns)
    raw = {}
    with zipfile.ZipFile(archive) as zipped:
        entries = {item.filename.replace("\\", "/").upper(): item for item in zipped.infolist()}
        for key, name in FILES.items():
            item = entries.get("FENESTRA/" + name)
            if item:
                if item.file_size > MAX_LOG:
                    raise ValueError(name + " 过大，已停止读取。")
                raw[key] = zipped.read(item).decode("utf-8-sig", "replace")
    if "loadtime" not in raw:
        raise ValueError("最新的 Installer 日志包没有 LOADTIME.TXT。")
    # The archive file time is export time, not the camera's log timestamp.
    return raw, None, str(archive)


class Store:
    def __init__(self, path):
        self.path = path
        path.parent.mkdir(parents=True, exist_ok=True)
        with self.connect() as db:
            db.execute("CREATE TABLE IF NOT EXISTS records (id INTEGER PRIMARY KEY, loader TEXT NOT NULL, source TEXT NOT NULL, log_time TEXT, observed_at TEXT NOT NULL, cycle TEXT NOT NULL, notes TEXT NOT NULL, data TEXT NOT NULL)")

    @contextmanager
    def connect(self):
        db = sqlite3.connect(self.path, timeout=10)
        db.row_factory = sqlite3.Row
        try:
            with db:
                yield db
        finally:
            db.close()

    def save(self, loader, source, notes, snapshot):
        with self.connect() as db:
            db.execute("BEGIN IMMEDIATE")
            for row in db.execute("SELECT log_time, data FROM records WHERE source=?", (source,)):
                previous = json.loads(row["data"])
                if (row["log_time"] == snapshot["log_time"] and
                        previous.get("location") == snapshot.get("location") and
                        previous.get("raw") == snapshot.get("raw")):
                    raise ValueError("这份日志已经保存，请等待新的启动记录。")
            cursor = db.execute("INSERT INTO records (loader,source,log_time,observed_at,cycle,notes,data) VALUES (?,?,?,?,?,?,?)",
                                (loader, source, snapshot["log_time"], snapshot["observed_at"], snapshot["cycle"], notes, json.dumps(snapshot, ensure_ascii=False)))
            return cursor.lastrowid

    def delete(self, record_id):
        with self.connect() as db:
            return db.execute("DELETE FROM records WHERE id=?", (record_id,)).rowcount

    def records(self):
        with self.connect() as db:
            rows = db.execute("SELECT * FROM records ORDER BY id DESC").fetchall()
        records, groups = [], {}
        for row in rows:
            data = json.loads(row["data"])
            record = {key: row[key] for key in ("id", "loader", "source", "log_time", "observed_at", "cycle", "notes")}
            record.update(metrics=data["metrics"], plugins=data["plugins"], warnings=data["warnings"])
            records.append(record)
            groups.setdefault((row["loader"], row["cycle"].split()[0]), []).append(data["metrics"])
        summary = []
        for (loader, cycle_type), metrics in groups.items():
            starts = [m["loader_start_uptime_ms"] for m in metrics if "loader_start_uptime_ms" in m]
            reports = [m["report_uptime_ms"] for m in metrics if "report_uptime_ms" in m]
            summary.append({"loader": loader, "cycle_type": cycle_type, "count": len(metrics),
                            "median_start": statistics.median(starts) if starts else None,
                            "median_report": statistics.median(reports) if reports else None})
        return {"records": records, "summary": summary}


def main():
    parser = argparse.ArgumentParser(description="Local Fenestra startup log viewer")
    parser.add_argument("--card", type=Path, default=Path("E:/"), help="card root")
    parser.add_argument("--installer-logs", type=Path, default=Path(os.environ.get("APPDATA", Path.home())) / "com.m6ga.installer" / "camera-logs")
    parser.add_argument("--data", type=Path, default=Path(os.environ.get("LOCALAPPDATA", Path.home())) / "M6GA-boot-analysis" / "records.sqlite3")
    parser.add_argument("--port", type=int, default=0, help="local port, 0 selects an available port")
    parser.add_argument("--no-browser", action="store_true")
    args = parser.parse_args()
    store = Store(args.data)
    token = secrets.token_urlsafe(24)
    page = (Path(__file__).with_name("boot_log_ui.html")).read_text(encoding="utf-8")

    def snapshot(source):
        if source == "card":
            raw, log_time, location = read_card(args.card)
        elif source == "installer":
            raw, log_time, location = read_installer(args.installer_logs)
        else:
            raise ValueError("请选择有效的日志来源。")
        result = parse_logs(raw)
        result.update(source=source, location=location, log_time=log_time,
                      observed_at=dt.datetime.now().astimezone().isoformat(timespec="seconds"), raw=raw)
        if source == "installer":
            result["warnings"].append("导出包未提供可靠的日志时间，此处显示采集时间。")
        return result

    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *unused):
            pass

        def send_json(self, status, value):
            body = json.dumps(value, ensure_ascii=False).encode("utf-8")
            self.send_response(status)
            self.send_header("Content-Type", "application/json; charset=utf-8")
            self.send_header("Cache-Control", "no-store")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def do_GET(self):
            url = urlsplit(self.path)
            try:
                if url.path == "/":
                    body = page.replace("__LOCAL_TOKEN__", token).encode("utf-8")
                    self.send_response(200)
                    self.send_header("Content-Type", "text/html; charset=utf-8")
                    self.send_header("Cache-Control", "no-store")
                    self.send_header("Content-Length", str(len(body)))
                    self.end_headers()
                    self.wfile.write(body)
                elif url.path == "/api/preview":
                    self.send_json(200, snapshot(parse_qs(url.query).get("source", ["card"])[0]))
                elif url.path == "/api/records":
                    self.send_json(200, store.records())
                else:
                    self.send_json(404, {"error": "页面不存在。"})
            except (OSError, ValueError, zipfile.BadZipFile) as exc:
                self.send_json(400, {"error": str(exc)})

        def do_POST(self):
            try:
                if self.headers.get("X-Local-Token") != token:
                    self.send_json(403, {"error": "请求验证失败，请刷新页面。"})
                    return
                length = int(self.headers.get("Content-Length", "0"))
                if not 0 < length <= 3 * MAX_LOG + 16384:
                    raise ValueError("请求长度无效。")
                data = json.loads(self.rfile.read(length))
                if self.path == "/api/records":
                    loader = str(data.get("loader", "")).strip()
                    notes = str(data.get("notes", "")).strip()
                    source = data.get("source")
                    if not loader or len(loader) > 100 or len(notes) > 1000:
                        raise ValueError("请填写 Loader 名称，名称最多 100 字，备注最多 1000 字。")
                    sample = snapshot(source)
                    if data.get("expected_raw") != sample["raw"] or data.get("expected_log_time") != sample["log_time"]:
                        raise ValueError("日志已变化，请刷新预览后重新保存。")
                    record_id = store.save(loader, source, notes, sample)
                    self.send_json(200, {"id": record_id, "snapshot": sample})
                elif self.path == "/api/records/delete":
                    deleted = store.delete(int(data["id"]))
                    self.send_json(200, {"deleted": deleted})
                else:
                    self.send_json(404, {"error": "接口不存在。"})
            except (KeyError, TypeError, ValueError, OSError, zipfile.BadZipFile) as exc:
                self.send_json(400, {"error": str(exc)})

    server = ThreadingHTTPServer(("127.0.0.1", args.port), Handler)
    address = f"http://127.0.0.1:{server.server_port}/"
    print(f"启动日志分析页面 {address}", flush=True)
    print(f"记录保存在 {args.data}", flush=True)
    if not args.no_browser:
        threading.Timer(0.4, lambda: webbrowser.open(address)).start()
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()


if __name__ == "__main__":
    main()
