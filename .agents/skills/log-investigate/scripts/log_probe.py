#!/usr/bin/env python3
"""Token-efficient log investigator for PD10 kernel, runtime, and CI logs.

Runs locally (zero LLM tokens for scanning) and outputs a bounded, deduplicated
summary with exact line numbers, severity buckets, subsystem tags, or diffs.
"""
from __future__ import annotations
import argparse
import collections
import os
from pathlib import Path
import re
import sys

# Redact accidental secrets before anything reaches stdout/context.
SECRET_PATTERNS = [
    (re.compile(r"(?i)(pass(?:word)?|token|secret|authorization|cookie)\s*[:=]\s*\S+"), r"\1=<REDACTED>"),
    (re.compile(r"(https://calendar\.google\.com/calendar/ical/)\S+"), r"\1<REDACTED>"),
]

NOISE_RE = re.compile(r"error -EPROBE_DEFER|\bFAILED=0\b|\bLAST_ERROR=none\b", re.I)

SEV_RULES = [
    ("CRIT", re.compile(r"\b(kernel panic|unable to handle|internal error|oops|bug:|call trace|segfault|watchdog\s+(?:reset|bark|bite|timeout|expired|trigger)|soft lockup|hard lockup|axi hang|out of memory|oom-killer)\b", re.I)),
    ("ERR", re.compile(r"\b(error|failed|fail\b|fatal|timeout|timed out|ebusy|eio|enodev|eperm|etimedout|killed|traceback|assertionerror|assertion failed|cannot |refused|denied|mismatch|invalid)\b", re.I)),
    ("WARN", re.compile(r"\b(warn(?:ing)?|retry|skip(?:ped)?|fallback|degraded|unverified|stale|missing|unavailable|throttl)\b", re.I)),
]

SUBSYSTEMS = {
    "gpu": re.compile(r"\b(sgx|gpu|mmsys2|larb3|gdc|g2d|pvr|c2060000|c20c0|ap706c|ck504)\b", re.I),
    "audio": re.compile(r"\b(audio|afe|pcm|alsa|dl1|src2|speaker|amp|mp3|pd10-media)\b", re.I),
    "wifi": re.compile(r"\b(wlan|wifi|mt6620|wmt|stp|sdio|wpa_supplicant|dhcp|c1240000)\b", re.I),
    "power": re.compile(r"\b(ncp1851|pmic|mt6329|battery|charger|vbat|vbus|auxadc|power_supply)\b", re.I),
    "storage": re.compile(r"\b(mmc|msdc|emmc|sdcard|c1220000|c1230000|usb-storage|gadget|udc|lun)\b", re.I),
    "net/smb": re.compile(r"\b(smb|samba|nanonet|nano-net|mdns|ntlm|spotify|cast|ntp|rtc)\b", re.I),
    "build/ci": re.compile(r"\b(gcc|clang|werror|format-truncation|pytest|unittest|preflight|exit code)\b", re.I),
}

NORM_TS = re.compile(r"^\[\s*\d+\.\d+\](?:\[\s*[A-Z]\d+\])?\s*")
NORM_NUM = re.compile(r"\b(?:0x[0-9a-fA-F]+|\d{2,})\b")


def sanitize(line: str) -> str:
    s = line.rstrip("\r\n")
    for pat, repl in SECRET_PATTERNS:
        s = pat.sub(repl, s)
    if len(s) > 220:
        s = s[:217] + "..."
    return s


def fingerprint(line: str) -> str:
    s = NORM_TS.sub("", line.strip())
    s = NORM_NUM.sub("#", s)
    return re.sub(r"\s+", " ", s)[:140]


def classify(line: str) -> str:
    if NOISE_RE.search(line):
        return ""
    for name, pat in SEV_RULES:
        if pat.search(line):
            return name
    return ""


def iter_files(target: Path, max_files: int = 30) -> list[Path]:
    if target.is_symlink():
        return []
    if target.is_file():
        return [target]
    if not target.is_dir():
        return []
    files = []
    for p in sorted(target.iterdir()):
        if p.is_symlink() or not p.is_file():
            continue
        if p.name.endswith((".secret", ".key", ".pem")) or "secret" in p.name.lower() or "token" in p.name.lower():
            continue
        files.append(p)
        if len(files) >= max_files:
            break
    return files


def read_lines(path: Path, max_bytes: int = 4 * 1024 * 1024) -> tuple[list[str], bool]:
    size = path.stat().st_size
    truncated = size > max_bytes
    with path.open("rb") as fh:
        raw = fh.read(max_bytes)
    text = raw.decode("utf-8", errors="replace")
    return text.splitlines(), truncated


def cmd_summary(paths: list[Path], max_lines: int) -> None:
    emitted = 0

    def out(s: str) -> bool:
        nonlocal emitted
        if emitted >= max_lines:
            return False
        print(s)
        emitted += 1
        return True

    for path in paths:
        lines, trunc = read_lines(path)
        counts = collections.Counter()
        subs = collections.Counter()
        buckets: dict[str, dict[str, list]] = {k: {} for k, _ in SEV_RULES}

        for idx, raw in enumerate(lines, 1):
            clean = sanitize(raw)
            sev = classify(clean)
            if sev:
                counts[sev] += 1
                fp = fingerprint(clean)
                entry = buckets[sev].get(fp)
                if entry is None:
                    buckets[sev][fp] = [idx, idx, 1, clean]
                else:
                    entry[1] = idx
                    entry[2] += 1
            for sname, spat in SUBSYSTEMS.items():
                if spat.search(clean):
                    subs[sname] += 1

        size_kb = path.stat().st_size / 1024.0
        sub_str = ", ".join(f"{k}:{v}" for k, v in subs.most_common(5)) or "none"
        trunc_note = " [TRUNC>4MiB]" if trunc else ""
        if not out(f"=== {path} ({len(lines)}L, {size_kb:.1f}KiB{trunc_note}) CRIT={counts['CRIT']} ERR={counts['ERR']} WARN={counts['WARN']} | subs: {sub_str} ==="):
            break

        for sev in ("CRIT", "ERR", "WARN"):
            items = list(buckets[sev].values())
            if not items:
                continue
            limit = 12 if sev == "CRIT" else (14 if sev == "ERR" else 6)
            for first, last, cnt, sample in items[:limit]:
                rep = f" (x{cnt}, L{first}..L{last})" if cnt > 1 else f" (L{first})"
                if not out(f"  [{sev}]{rep} {sample}"):
                    break
            if len(items) > limit:
                if not out(f"  [{sev}] ... +{len(items) - limit} more unique patterns"):
                    break

        if counts["CRIT"] == 0 and counts["ERR"] == 0:
            # No errors: show compact head + tail markers so caller sees boot/status facts.
            tail = lines[-5:] if len(lines) > 5 else lines
            start_no = max(1, len(lines) - len(tail) + 1)
            out("  [TAIL]")
            for off, raw in enumerate(tail):
                if not out(f"    L{start_no + off}: {sanitize(raw)}"):
                    break

    if emitted >= max_lines:
        print(f"... [output capped at {max_lines} lines; narrow with --query or --around]")


def cmd_query(paths: list[Path], query: str, ctx: int, max_blocks: int, max_lines: int) -> None:
    pat = re.compile(query, re.I)
    emitted = 0
    for path in paths:
        lines, _ = read_lines(path)
        hits = [i for i, l in enumerate(lines) if pat.search(l)]
        if not hits:
            continue
        print(f"=== {path}: {len(hits)} hits for /{query}/ ===")
        emitted += 1
        blocks = 0
        last_end = -1
        for h in hits:
            if blocks >= max_blocks or emitted >= max_lines:
                break
            start = max(0, h - ctx)
            end = min(len(lines), h + ctx + 1)
            if start <= last_end:
                continue
            last_end = end - 1
            blocks += 1
            if blocks > 1:
                print("---")
                emitted += 1
            for i in range(start, end):
                mark = ">" if i == h else " "
                print(f"{mark}L{i + 1}: {sanitize(lines[i])}")
                emitted += 1
                if emitted >= max_lines:
                    break
        if len(hits) > blocks:
            print(f"... [{len(hits)} total hits; showed {blocks} blocks]")


def cmd_around(path: Path, line_no: int, ctx: int) -> None:
    lines, _ = read_lines(path)
    start = max(0, line_no - 1 - ctx)
    end = min(len(lines), line_no + ctx)
    print(f"=== {path} L{start + 1}..L{end} (total {len(lines)}L) ===")
    for i in range(start, end):
        mark = ">" if i + 1 == line_no else " "
        print(f"{mark}L{i + 1}: {sanitize(lines[i])}")


def cmd_diff(path_a: Path, path_b: Path, max_lines: int) -> None:
    def sig_map(p: Path) -> dict[str, tuple[str, int, str]]:
        lines, _ = read_lines(p)
        m: dict[str, tuple[str, int, str]] = {}
        for idx, raw in enumerate(lines, 1):
            clean = sanitize(raw)
            sev = classify(clean)
            if not sev:
                continue
            fp = fingerprint(clean)
            if fp not in m:
                m[fp] = (sev, idx, clean)
        return m

    ma, mb = sig_map(path_a), sig_map(path_b)
    added = [mb[k] for k in mb if k not in ma]
    gone = [ma[k] for k in ma if k not in mb]
    print(f"=== DIFF {path_a.name} -> {path_b.name}: +{len(added)} new issues, -{len(gone)} resolved ===")
    shown = 0
    for sev, idx, sample in added[: max_lines // 2]:
        print(f"  +[{sev} L{idx}] {sample}")
        shown += 1
    for sev, idx, sample in gone[: max_lines - shown]:
        print(f"  -[{sev} L{idx}] {sample}")


def main() -> int:
    ap = argparse.ArgumentParser(description="Low-token log triage and slicing tool.")
    ap.add_argument("path", type=Path, help="Log file or directory of logs")
    ap.add_argument("--query", "-q", help="Regex filter with bounded context blocks")
    ap.add_argument("--around", "-a", type=int, help="Inspect specific 1-based line number")
    ap.add_argument("--diff", type=Path, help="Compare against a second (newer) log file")
    ap.add_argument("--context", "-C", type=int, default=3, help="Context lines for --query/--around (default 3)")
    ap.add_argument("--max-blocks", type=int, default=6, help="Max match blocks for --query (default 6)")
    ap.add_argument("--max-lines", type=int, default=70, help="Hard stdout line budget (default 70)")
    args = ap.parse_args()

    if args.diff:
        if not args.path.is_file() or not args.diff.is_file():
            print("ERROR: --diff requires two regular files", file=sys.stderr)
            return 2
        cmd_diff(args.path, args.diff, args.max_lines)
        return 0

    if args.around is not None:
        if not args.path.is_file():
            print("ERROR: --around requires a single file", file=sys.stderr)
            return 2
        cmd_around(args.path, args.around, args.context)
        return 0

    files = iter_files(args.path)
    if not files:
        print(f"ERROR: no readable non-secret regular files at {args.path}", file=sys.stderr)
        return 1

    if args.query:
        cmd_query(files, args.query, args.context, args.max_blocks, args.max_lines)
    else:
        cmd_summary(files, args.max_lines)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
