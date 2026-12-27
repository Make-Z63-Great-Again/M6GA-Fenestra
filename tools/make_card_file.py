#!/usr/bin/env python3
"""Cross-platform builder for Fenestra Core, Port, and SD/CFexpress card_file/ staging."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import zipfile

ROOT = Path(__file__).resolve().parents[1]
LLVM_TOOLS = ("clang", "ld.lld", "llvm-nm", "llvm-objcopy", "llvm-readelf")
SEARCH_DIRS = (
    Path("/opt/homebrew/opt/llvm/bin"),
    Path("/opt/homebrew/bin"),
    Path("/usr/local/opt/llvm/bin"),
    Path("/usr/local/bin"),
)
DEFAULT_TESTS = (
    "tests.test_architecture_boundaries",
    "tests.test_z63_port",
    "tests.test_zplugin",
    "tests.test_locate_profile",
    "tests.test_wave1_soft_limits.Wave1SoftLimitsTests.test_sl04_pie_ddr_veneer_and_iat_unicorn_execution",
    "tests.test_wave1_soft_limits.Wave1SoftLimitsTests.test_sl33_core_port_semantic_abi_decoupling",
)


def _find_tool(name: str, extra_dirs: list[Path]) -> Path | None:
    exe_names = (name, f"{name}.exe") if os.name == "nt" else (name,)
    for d in extra_dirs:
        for exe in exe_names:
            cand = d / exe
            if cand.is_file():
                return cand.resolve()
    hit = shutil.which(name)
    if hit:
        return Path(hit).resolve()
    return None


def resolve_llvm_env(build_dir: Path, hook_manifests: str | None) -> dict[str, str]:
    env = dict(os.environ)
    env["PYTHONUTF8"] = "1"
    env.setdefault("PYTHONIOENCODING", "utf-8")
    if hook_manifests:
        env["FENESTRA_Z63_HOOK_MANIFESTS"] = hook_manifests
    else:
        env.pop("FENESTRA_Z63_HOOK_MANIFESTS", None)

    configured = env.get("FENESTRA_LLVM_BIN", "").strip()
    extra_dirs: list[Path] = []
    if configured:
        extra_dirs.append(Path(configured))
    extra_dirs.extend(SEARCH_DIRS)

    found: dict[str, Path] = {}
    for tool in LLVM_TOOLS:
        path = _find_tool(tool, extra_dirs)
        if path is not None:
            found[tool] = path

    missing_required = [t for t in ("clang", "ld.lld", "llvm-nm", "llvm-objcopy") if t not in found]
    if missing_required:
        raise RuntimeError(
            "Missing LLVM tools: " + ", ".join(missing_required)
            + ". Install LLVM or set FENESTRA_LLVM_BIN."
        )

    parents = {p.parent for p in found.values()}
    if len(parents) == 1:
        llvm_bin = next(iter(parents))
    else:
        llvm_bin = build_dir.resolve() / ".llvm-bin"
        llvm_bin.mkdir(parents=True, exist_ok=True)
        for tool, target in found.items():
            link_name = f"{tool}.exe" if os.name == "nt" and not tool.endswith(".exe") else tool
            link = llvm_bin / link_name
            if link.is_symlink() or link.exists():
                if link.is_symlink() and link.resolve() == target:
                    continue
                link.unlink()
            try:
                link.symlink_to(target)
            except OSError:
                shutil.copy2(target, link)

    env["FENESTRA_LLVM_BIN"] = str(llvm_bin)
    env["PATH"] = str(llvm_bin) + os.pathsep + env.get("PATH", "")
    return env


def run(cmd: list[str], *, cwd: Path, env: dict[str, str]) -> None:
    print("+", " ".join(cmd), flush=True)
    subprocess.run(cmd, cwd=cwd, env=env, check=True)


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def parse_plugin_list(raw: list[str]) -> list[str]:
    out: list[str] = []
    for item in raw:
        for part in item.replace(",", " ").split():
            name = part.strip()
            if name and name not in out:
                out.append(name)
    return out


def safe_replace_dir(stage: Path, dest: Path) -> None:
    dest_abs = dest.resolve()
    root_abs = ROOT.resolve()
    if dest_abs == Path(dest_abs.anchor) or dest_abs == root_abs:
        raise ValueError(f"Refusing to replace unsafe directory: {dest_abs}")
    if dest_abs.exists():
        shutil.rmtree(dest_abs)
    dest_abs.parent.mkdir(parents=True, exist_ok=True)
    stage.rename(dest_abs)


def write_and_verify_sha256sums(card_dir: Path) -> list[tuple[str, str]]:
    fen_dir = card_dir / "FENESTRA"
    entries: list[tuple[str, str]] = []
    for path in sorted(p for p in fen_dir.rglob("*") if p.is_file() and p.name != ".DS_Store"):
        rel = path.relative_to(card_dir).as_posix()
        entries.append((sha256_file(path), rel))
    sums_path = card_dir / "SHA256SUMS.txt"
    sums_path.write_text("".join(f"{digest}  {rel}\n" for digest, rel in entries), encoding="utf-8", newline="\n")
    for digest, rel in entries:
        actual = sha256_file(card_dir / rel)
        if actual != digest:
            raise RuntimeError(f"SHA-256 verification failed for {rel}")
    return entries


def create_release_zip(card_dir: Path, zip_path: Path) -> None:
    zip_path.parent.mkdir(parents=True, exist_ok=True)
    if zip_path.exists():
        zip_path.unlink()
    with zipfile.ZipFile(zip_path, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=6) as zf:
        for path in sorted(p for p in card_dir.rglob("*") if p.name != ".DS_Store"):
            if path.is_dir():
                if not any(c.name != ".DS_Store" for c in path.iterdir()):
                    arcname = path.relative_to(card_dir).as_posix().rstrip("/") + "/"
                    zf.writestr(arcname, b"")
                continue
            arcname = path.relative_to(card_dir).as_posix()
            zf.write(path, arcname=arcname)
    print(f"Zip: {zip_path} ({zip_path.stat().st_size} bytes)")


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--version", default="v0.4.0-alpha.5", help="Release/build label and embedded Port version")
    ap.add_argument("--target", default="z63-c201")
    ap.add_argument("--firmware", default="", help="Stock EG/MAIN image (or set Z63_STOCK_EG_201)")
    ap.add_argument("--build-dir", type=Path, default=ROOT / "build")
    ap.add_argument("--card-dir", type=Path, default=ROOT / "card_file")
    ap.add_argument("--boot-only", action="store_true", help="Build FENESTRA/BOOT.BIN only (no firmware)")
    ap.add_argument("--port-only", action="store_true", help="Build Core + Port into build dir without replacing card_dir")
    ap.add_argument("--plugins-dir", type=Path, default=None, help="Optional M6GA-Plugins checkout directory")
    ap.add_argument("--plugins", nargs="*", default=[], help="Plugin IDs to build and include when --plugins-dir is set")
    ap.add_argument("--sounds-dir", type=Path, default=None, help="Optional directory containing .wav files")
    ap.add_argument("--font", type=Path, default=None, help="Optional HIF font to embed in the Z63 boot package")
    ap.add_argument("--hook-manifests", default=None, help="Optional FENESTRA_Z63_HOOK_MANIFESTS override")
    ap.add_argument("--no-bootpkg", action="store_true", help="Skip generating FENESTRA/BOOTPKG.BIN")
    ap.add_argument("--skip-plugins", action="store_true", help="Ignore plugins-dir for thin smoke packages")
    ap.add_argument("--zip", type=Path, default=None, help="Optional output zip path")
    ap.add_argument("--run-tests", action="store_true", help="Run default unittest suite with resolved LLVM env")
    args = ap.parse_args(argv)

    build_dir = args.build_dir.resolve()
    build_dir.mkdir(parents=True, exist_ok=True)
    env = resolve_llvm_env(build_dir, args.hook_manifests)

    fw_raw = (args.firmware or env.get("Z63_STOCK_EG_201") or env.get("FENESTRA_Z63_ORIGINAL") or "").strip()
    if fw_raw:
        env["Z63_STOCK_EG_201"] = str(Path(fw_raw).resolve())

    if args.run_tests:
        run([sys.executable, "-B", "-m", "unittest", *DEFAULT_TESTS], cwd=ROOT, env=env)
        return 0

    core_dir = build_dir / "core"
    run(
        [sys.executable, "-B", str(ROOT / "fenestra.py"), "card-core", "--output", str(core_dir), "--overwrite"],
        cwd=ROOT,
        env=env,
    )
    core_meta = json.loads((core_dir / "core.json").read_text(encoding="utf-8"))
    boot_bin = core_dir / "FENESTRA" / "BOOT.BIN"
    print(f"Core [{args.version}]: {boot_bin} ({boot_bin.stat().st_size} B, sha256={sha256_file(boot_bin)})")
    if args.boot_only:
        return 0

    if not fw_raw:
        print(
            "Error: firmware image required for port/card build. "
            "Pass FIRMWARE=/path/to/eg2010_0201i0.bi (or set Z63_STOCK_EG_201).",
            file=sys.stderr,
        )
        return 2
    firmware = Path(fw_raw).resolve()
    if not firmware.is_file():
        print(f"Error: firmware file not found: {firmware}", file=sys.stderr)
        return 2

    port_dir = build_dir / "port"
    port_cmd = [
        sys.executable, "-B", str(ROOT / "fenestra.py"), "card-port",
        "--target", args.target,
        "--firmware", str(firmware),
        "--core", str(core_dir),
        "--port-version", args.version,
        "--output", str(port_dir),
        "--overwrite",
    ]
    if args.target == "z63-c201":
        port_cmd.append("--m6ga-body-identity")
    run(port_cmd, cwd=ROOT, env=env)
    port_meta = json.loads((port_dir / "build.json").read_text(encoding="utf-8"))
    if port_meta.get("core_sha256") != core_meta.get("core_sha256"):
        raise RuntimeError("Port core_sha256 does not match Core core_sha256")
    port_rel = Path(port_meta["port_file"])
    port_bin = port_dir / port_rel
    print(
        f"Port [{args.version}]: {port_bin} ({port_bin.stat().st_size} B, "
        f"routes={port_meta.get('routes')}, hook_routes={port_meta.get('hook_routes')}, "
        f"sha256={sha256_file(port_bin)})"
    )
    if args.port_only:
        return 0

    stage = build_dir / ".card_stage"
    if stage.exists():
        shutil.rmtree(stage)
    fen_stage = stage / "FENESTRA"
    (fen_stage / "PORTS").mkdir(parents=True, exist_ok=True)
    (fen_stage / "PLUGINS").mkdir(parents=True, exist_ok=True)
    (fen_stage / "SHUTTER_SOUND").mkdir(parents=True, exist_ok=True)
    shutil.copy2(boot_bin, fen_stage / "BOOT.BIN")
    staged_port = fen_stage / "PORTS" / port_rel.name
    shutil.copy2(port_bin, staged_port)

    plugin_ids = parse_plugin_list(args.plugins)
    embed_font = (args.font is not None and args.target == "z63-c201" and not args.no_bootpkg
                  and args.plugins_dir is not None and bool(plugin_ids))
    if args.plugins_dir is not None and plugin_ids:
        plugins_dir = args.plugins_dir.resolve()
        builder = plugins_dir / "scripts" / "build_plugin.py"
        if not builder.is_file():
            raise FileNotFoundError(f"M6GA-Plugins builder not found: {builder}")
        plug_env = dict(env)
        plug_env["FENESTRA_SDK_DIR"] = str(ROOT)
        with tempfile.TemporaryDirectory(prefix="fx-bootpkg-", dir=build_dir) as tmp:
            bp_dir = Path(tmp)
            for pid in plugin_ids:
                out_dir = plugins_dir / "build" / pid
                if out_dir.exists():
                    shutil.rmtree(out_dir)
                run([sys.executable, "-B", str(builder), pid, "--compile"], cwd=plugins_dir, env=plug_env)
                wlm = out_dir / f"{pid}.wlm"
                manifest = out_dir / f"{pid}.manifest.json"
                if not wlm.is_file():
                    raise FileNotFoundError(f"Expected plugin output missing: {wlm}")
                shutil.copy2(wlm, fen_stage / "PLUGINS" / wlm.name)
                shutil.copy2(wlm, bp_dir / wlm.name)
                if manifest.is_file():
                    shutil.copy2(manifest, bp_dir / manifest.name)
            if not args.no_bootpkg:
                run(
                    [
                        sys.executable, "-B", str(ROOT / "tools" / "make-boot-package.py"),
                        "--dir", str(bp_dir),
                        "--port", str(staged_port),
                        *(["--font", str(args.font.resolve())] if embed_font else []),
                        "--out", str(fen_stage / "BOOTPKG.BIN"),
                    ],
                    cwd=ROOT,
                    env=env,
                )

    if args.sounds_dir is not None:
        sounds_dir = args.sounds_dir.resolve()
        wavs = sorted(p for p in sounds_dir.iterdir() if p.is_file() and p.suffix.lower() == ".wav")
        if wavs:
            dst_sounds = fen_stage / "SHUTTER_SOUND"
            dst_sounds.mkdir(parents=True, exist_ok=True)
            for wav in wavs:
                target = dst_sounds / wav.name
                shutil.copy2(wav, target)
                os.chmod(target, 0o644)
    elif args.plugins_dir is not None:
        default_wav = args.plugins_dir.resolve() / "plugins" / "shutter" / "assets" / "HAJIMI.WAV"
        if default_wav.is_file():
            dst_sounds = fen_stage / "SHUTTER_SOUND"
            dst_sounds.mkdir(parents=True, exist_ok=True)
            target = dst_sounds / "HAJIMI.WAV"
            shutil.copy2(default_wav, target)
            os.chmod(target, 0o644)

    if args.font is not None and not embed_font:
        font_path = args.font.resolve()
        if not font_path.is_file():
            raise FileNotFoundError(f"Font file not found: {font_path}")
        dst_fonts = fen_stage / "FONTS"
        dst_fonts.mkdir(parents=True, exist_ok=True)
        shutil.copy2(font_path, dst_fonts / "ZH_CN.HIF")

    entries = write_and_verify_sha256sums(stage)
    card_dir = args.card_dir.resolve()
    safe_replace_dir(stage, card_dir)
    print(f"Card export [{args.version}]: {card_dir} ({len(entries)} files)")
    for digest, rel in entries:
        print(f"  {digest}  {rel}")

    if args.zip is not None:
        create_release_zip(card_dir, args.zip.resolve())
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
