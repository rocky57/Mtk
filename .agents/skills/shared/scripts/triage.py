#!/usr/bin/env python3
from __future__ import annotations
import argparse
import re
import subprocess
from pathlib import Path

BASE_RE = r"error|fail|warn|panic|oops|call trace|mt6575|clk|pinctrl|irq"


def run_cmd(cmd: list[str]) -> str:
    try:
        res = subprocess.run(cmd, capture_output=True, text=True, check=False)
        return (res.stdout or "") + (res.stderr or "")
    except OSError as exc:
        return f"[cmd error: {exc}]"


def load_module_keywords(mod_dir: Path, mod_name: str) -> re.Pattern[str]:
    extra: list[str] = [re.escape(mod_name)]
    kw_file = mod_dir / "keywords.txt"
    if kw_file.exists():
        raw = kw_file.read_text(encoding="utf-8", errors="replace")
        for token in re.split(r"[,\n;]+", raw):
            token = token.strip()
            if token:
                extra.append(re.escape(token))
    pattern = f"({BASE_RE}|{'|'.join(dict.fromkeys(extra))})"
    return re.compile(pattern, re.IGNORECASE)


def extract_snippets(log_path: Path, pattern: re.Pattern[str], context: int = 8, max_blocks: int = 10) -> str:
    if not log_path.exists() or log_path.stat().st_size == 0:
        return f"[Brak lub pusty log: {log_path}]"

    lines = log_path.read_text(encoding="utf-8", errors="replace").splitlines()
    hits = [i for i, line in enumerate(lines) if pattern.search(line)]
    if not hits:
        return "[Brak dopasowan w logu dla slow kluczowych modulu]"

    blocks: list[str] = []
    used: set[int] = set()
    for idx in hits:
        start = max(0, idx - context)
        end = min(len(lines), idx + context + 1)
        if any(r in used for r in range(start, end)):
            continue
        for r in range(start, end):
            used.add(r)
        blocks.append("\n".join(f"{r + 1}: {lines[r]}" for r in range(start, end)))
        if len(blocks) >= max_blocks:
            break

    return "\n---\n".join(blocks)


def read_head(path: Path, max_lines: int = 25) -> str:
    if not path.exists():
        return f"[Brak pliku: {path}]"
    return "\n".join(path.read_text(encoding="utf-8", errors="replace").splitlines()[:max_lines])


def find_latest_smb_boot(smb_dir: Path) -> Path | None:
    try:
        boots = [
            p for p in smb_dir.glob("boot-*")
            if p.is_dir() and not p.is_symlink() and (p / "kernel-boot.log").is_file()
        ]
    except OSError:
        return None
    if not boots:
        return None
    return max(boots, key=lambda p: (p / "kernel-boot.log").stat().st_mtime)


def find_latest_usb_log(downloads_dir: Path) -> Path | None:
    try:
        candidates = [
            p for p in downloads_dir.glob("PD10-USB-*.log")
            if p.is_file() and not p.is_symlink() and p.stat().st_size > 0
        ]
    except OSError:
        return None
    if not candidates:
        return None
    return max(candidates, key=lambda p: p.stat().st_mtime)


def pick_latest_log(mod_dir: Path, mod_name: str, smb_dir: Path, downloads_dir: Path) -> tuple[Path, str, Path | None]:
    smb_boot = find_latest_smb_boot(smb_dir)
    usb_log = find_latest_usb_log(downloads_dir)
    smb_log = (smb_boot / "kernel-boot.log") if smb_boot is not None else None
    smb_mtime = smb_log.stat().st_mtime if smb_log is not None else -1.0
    usb_mtime = usb_log.stat().st_mtime if usb_log is not None else -1.0
    if smb_log is not None and smb_mtime >= usb_mtime:
        extra = (smb_boot / "sgx-probe.txt") if mod_name == "gpu" and (smb_boot / "sgx-probe.txt").is_file() else None
        return smb_log, f"{smb_log} (najnowszy SMB {smb_boot.name})", extra
    if usb_log is not None:
        return usb_log, f"{usb_log} (najnowszy PD10-USB-*.log)", None
    fallback = mod_dir / "boot.log"
    return fallback, f"{fallback} (fallback; brak dostepu do {smb_dir} i {downloads_dir}/PD10-USB-*.log)", None


def main() -> None:
    parser = argparse.ArgumentParser(description="Uniwersalny triaz dla dowolnego modulu kernela.")
    parser.add_argument("--module", required=True, help="Nazwa modulu, np. audio, gpu, gps, wifi")
    parser.add_argument("--log", type=Path, help="Opcjonalna sciezka do logu (domyslnie najnowszy z /Volumes/Dane/PD10/Logs/boot-* lub ~/Downloads/PD10-USB-*.log)")
    parser.add_argument("--smb-dir", type=Path, default=Path("/Volumes/Dane/PD10/Logs"), help="Katalog udzialu sieciowego SMB z podkatalogami boot-*")
    parser.add_argument("--downloads-dir", type=Path, default=Path.home() / "Downloads", help="Katalog z logami PD10-USB-*.log")
    parser.add_argument("--symptom", type=str, default="", help="Krotki objaw (np. dzwiek, brak fixu GPS, artefakty)")
    parser.add_argument("--max-diff-lines", type=int, default=120, help="Maks. liczba linii git diff")
    args = parser.parse_args()

    mod_dir = Path(".port/modules") / args.module
    extra_probe: Path | None = None
    if args.log:
        log_path = args.log
        log_source = str(log_path)
    else:
        log_path, log_source, extra_probe = pick_latest_log(mod_dir, args.module, args.smb_dir, args.downloads_dir)
    pattern = load_module_keywords(mod_dir, args.module)

    last_commit = run_cmd(["git", "log", "-n", "1", "--oneline"]).strip()
    diff_lines = run_cmd(["git", "diff", "-U3"]).splitlines()
    if len(diff_lines) > args.max_diff_lines:
        diff_text = "\n".join(diff_lines[: args.max_diff_lines]) + f"\n... [ucieto {len(diff_lines) - args.max_diff_lines} linii]"
    else:
        diff_text = "\n".join(diff_lines) if diff_lines else "[Brak zmian w git diff]"

    print(f"=== MODUL: {args.module} ===")
    print("Ostatni commit:", last_commit or "[brak]")
    if args.symptom:
        print(f"\n=== OBJAW ===\n{args.symptom}")
    print(f"\n=== STATUS ({mod_dir}/STATUS.md) ===\n{read_head(mod_dir / 'STATUS.md', 20)}")
    print(f"\n=== PLAN KROKU ({mod_dir}/PLAN_KROKU.md) ===\n{read_head(mod_dir / 'PLAN_KROKU.md', 20)}")
    if extra_probe is not None:
        print(f"\n=== PROBE ({extra_probe}) ===\n{read_head(extra_probe, 25)}")
    print(f"\n=== WYCIETE LOGI ({log_source}) ===\n{extract_snippets(log_path, pattern)}")
    print(f"\n=== GIT DIFF ===\n{diff_text}")


if __name__ == "__main__":
    main()
