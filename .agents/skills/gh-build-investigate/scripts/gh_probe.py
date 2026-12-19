#!/usr/bin/env python3
"""Token-efficient GitHub Actions build investigator (no gh CLI required).

Fetches compact run/job/annotation summaries from the GitHub REST API (or parses
downloaded workflow log .zip files locally) with strict stdout line budgets.
"""
from __future__ import annotations
import argparse
from datetime import datetime
import io
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import urllib.error
import urllib.request
import zipfile

ERROR_LINE_RE = re.compile(
    r"(?:^|\b)(error:|fatal error:|undefined reference|collect2:|FAIL\b|FAILED|AssertionError|"
    r"Traceback|CalledProcessError|SyntaxError|ModuleNotFoundError|timeout|timed out|"
    r"##\[error\]|::error::|Process completed with exit code [1-9]|-Werror=|-Wformat-truncation|"
    r"No space left on device|killed|cannot find|not found)(?:\b|$)",
    re.I,
)
SECRET_RE = [
    (re.compile(r"(?i)(token|password|pass|secret|authorization)\s*[:=]\s*\S+"), r"\1=<REDACTED>"),
    (re.compile(r"gh[pousr]_[A-Za-z0-9_]{20,}"), "<REDACTED_GH_TOKEN>"),
]
NOISE_ANNOTATION_RE = re.compile(r"Node\.js 20 is deprecated", re.I)
TS_PREFIX_RE = re.compile(r"^\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}\.\d+Z\s*")


def sanitize(text: str) -> str:
    s = TS_PREFIX_RE.sub("", text.rstrip("\r\n"))
    for pat, repl in SECRET_RE:
        s = pat.sub(repl, s)
    return s[:220] + "..." if len(s) > 223 else s


def detect_repo() -> str:
    try:
        url = subprocess.check_output(["git", "remote", "get-url", "origin"], text=True, stderr=subprocess.DEVNULL).strip()
    except (OSError, subprocess.CalledProcessError):
        return ""
    m = re.search(r"github\.com[:/]([^/]+/[^/.]+?)(?:\.git)?$", url)
    return m.group(1) if m else ""


def duration_str(start: str | None, end: str | None) -> str:
    if not start or not end:
        return "?"
    try:
        dt = (datetime.fromisoformat(end.replace("Z", "+00:00")) - datetime.fromisoformat(start.replace("Z", "+00:00"))).total_seconds()
    except ValueError:
        return "?"
    sec = max(0, int(dt))
    return f"{sec // 60}m{sec % 60:02d}s" if sec >= 60 else f"{sec}s"


def gh_token() -> str:
    return os.environ.get("GITHUB_TOKEN") or os.environ.get("GH_TOKEN") or ""


def api_get(url: str, raw: bool = False):
    headers = {
        "Accept": "application/vnd.github+json",
        "User-Agent": "pd10-gh-build-investigate",
    }
    tok = gh_token()
    if tok:
        headers["Authorization"] = f"Bearer {tok}"
    req = urllib.request.Request(url, headers=headers)
    try:
        with urllib.request.urlopen(req, timeout=20) as resp:
            data = resp.read()
            return data if raw else json.loads(data.decode("utf-8", errors="replace"))
    except urllib.error.HTTPError as exc:
        body = exc.read().decode("utf-8", errors="replace")[:160]
        raise RuntimeError(f"HTTP {exc.code} for {url}: {body}") from exc
    except urllib.error.URLError as exc:
        raise RuntimeError(f"Network error for {url}: {exc.reason}") from exc


def list_runs(repo: str, limit: int, branch: str | None, sha: str | None, failed_only: bool) -> list[dict]:
    q = [f"per_page={min(max(limit * 2, 10), 50)}"]
    if branch:
        q.append(f"branch={branch}")
    if sha:
        q.append(f"head_sha={sha}")
    data = api_get(f"https://api.github.com/repos/{repo}/actions/runs?{'&'.join(q)}")
    runs = data.get("workflow_runs", [])
    if failed_only:
        runs = [r for r in runs if r.get("conclusion") in ("failure", "timed_out", "action_required")]
    return runs[:limit]


def print_runs(runs: list[dict]) -> None:
    if not runs:
        print("No matching workflow runs.")
        return
    print("RUN_ID | WORKFLOW | SHA | STATUS | DUR | TITLE")
    for r in runs:
        st = r.get("conclusion") or r.get("status") or "?"
        dur = duration_str(r.get("run_started_at"), r.get("updated_at"))
        title = sanitize(r.get("display_title", ""))[:60]
        print(f"{r['id']} | {r.get('name', '?')} | {r.get('head_sha', '?')[:7]} | {st} | {dur} | {title}")


def inspect_run(repo: str, run_id: int, max_lines: int) -> None:
    run = api_get(f"https://api.github.com/repos/{repo}/actions/runs/{run_id}")
    jobs = api_get(f"https://api.github.com/repos/{repo}/actions/runs/{run_id}/jobs?per_page=30").get("jobs", [])
    sha = run.get("head_sha", "?")[:7]
    wf_path = run.get("path", "?")
    print(f"=== RUN {run_id}: {run.get('name')} ({wf_path}) sha={sha} conclusion={run.get('conclusion') or run.get('status')} dur={duration_str(run.get('run_started_at'), run.get('updated_at'))} ===")
    emitted = 1
    for j in jobs:
        j_st = j.get("conclusion") or j.get("status")
        if j_st == "success" and len(jobs) > 1:
            continue
        print(f"JOB {j['id']} [{j_st}] {j.get('name')} ({duration_str(j.get('started_at'), j.get('completed_at'))})")
        emitted += 1
        for s in j.get("steps", []):
            if s.get("conclusion") in ("failure", "timed_out", "cancelled"):
                print(f"  STEP #{s.get('number')} [{s.get('conclusion')}] {s.get('name')} ({duration_str(s.get('started_at'), s.get('completed_at'))})")
                emitted += 1
        try:
            anns = api_get(f"https://api.github.com/repos/{repo}/check-runs/{j['id']}/annotations")
        except RuntimeError:
            anns = []
        for a in anns:
            msg = sanitize(a.get("message", ""))
            if NOISE_ANNOTATION_RE.search(msg):
                continue
            loc = f"{a.get('path', '')}:{a.get('start_line', '')}" if a.get("path") else ""
            print(f"  ANN [{a.get('annotation_level')}] {loc} {msg}")
            emitted += 1
            if emitted >= max_lines:
                print(f"... [capped at {max_lines} lines]")
                return
    try:
        arts = api_get(f"https://api.github.com/repos/{repo}/actions/runs/{run_id}/artifacts").get("artifacts", [])
    except RuntimeError:
        arts = []
    if arts and emitted < max_lines:
        names = ", ".join(f"{a['name']}({a.get('size_in_bytes', 0)//1024}KiB)" for a in arts[:6])
        print(f"ARTIFACTS: {names}")


def extract_zip_errors(raw_zip: bytes, label: str, max_lines: int) -> None:
    emitted = 0
    seen_files = 0
    with zipfile.ZipFile(io.BytesIO(raw_zip)) as zf:
        txt_names = [n for n in sorted(zf.namelist()) if n.endswith(".txt") and "/" in n] or [n for n in sorted(zf.namelist()) if n.endswith(".txt")]
        print(f"=== LOG ARCHIVE {label} ({len(txt_names)} files) ===")
        emitted += 1
        for name in txt_names:
            if emitted >= max_lines:
                break
            lines = zf.read(name).decode("utf-8", errors="replace").splitlines()
            hits = [i for i, l in enumerate(lines) if ERROR_LINE_RE.search(l)]
            if not hits:
                continue
            seen_files += 1
            print(f"--- {name} ({len(lines)}L, {len(hits)} error hits) ---")
            emitted += 1
            shown_idx: set[int] = set()
            blocks = 0
            for h in hits:
                if blocks >= 4 or emitted >= max_lines:
                    break
                start = max(0, h - 2)
                end = min(len(lines), h + 3)
                if any(k in shown_idx for k in range(start, end)):
                    continue
                blocks += 1
                for k in range(start, end):
                    shown_idx.add(k)
                    mark = ">" if k == h else " "
                    print(f"  {mark}L{k + 1}: {sanitize(lines[k])}")
                    emitted += 1
                    if emitted >= max_lines:
                        break
            if len(hits) > blocks and emitted < max_lines:
                print(f"  ... [+{len(hits) - blocks} more hits in {name}]")
                emitted += 1
    if seen_files == 0:
        print("No standard error patterns matched inside log archive.")
    elif emitted >= max_lines:
        print(f"... [capped at {max_lines} lines]")


def fetch_run_logs(repo: str, run_id: int, max_lines: int) -> int:
    if not gh_token():
        print("NOTE: GitHub Actions /logs endpoint requires GITHUB_TOKEN or GH_TOKEN. "
              "Set GITHUB_TOKEN, or download the log zip from GitHub UI and run with --zip <file.zip>.", file=sys.stderr)
        return 2
    raw = api_get(f"https://api.github.com/repos/{repo}/actions/runs/{run_id}/logs", raw=True)
    extract_zip_errors(raw, f"run-{run_id}.zip", max_lines)
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description="Low-token GitHub Actions build investigator.")
    ap.add_argument("--repo", default="", help="GitHub owner/repo (auto-detected from git origin)")
    ap.add_argument("--limit", type=int, default=8, help="Number of runs to list (default 8)")
    ap.add_argument("--branch", help="Filter runs by branch")
    ap.add_argument("--sha", help="Filter runs by commit SHA")
    ap.add_argument("--failed-only", action="store_true", help="Show only failed/timed-out runs")
    ap.add_argument("--latest-failed", action="store_true", help="Inspect failed runs for the latest commit")
    ap.add_argument("--run", type=int, help="Inspect specific workflow run ID")
    ap.add_argument("--logs", type=int, help="Download and filter error snippets from run ID (needs GITHUB_TOKEN)")
    ap.add_argument("--zip", type=Path, help="Locally parse a downloaded GitHub Actions log .zip archive")
    ap.add_argument("--max-lines", type=int, default=70, help="Hard stdout line budget (default 70)")
    args = ap.parse_args()

    if args.zip:
        if not args.zip.is_file():
            print(f"ERROR: zip file not found: {args.zip}", file=sys.stderr)
            return 2
        extract_zip_errors(args.zip.read_bytes(), args.zip.name, args.max_lines)
        return 0

    repo = args.repo or detect_repo()
    if not repo:
        print("ERROR: could not detect GitHub repo; pass --repo owner/repo", file=sys.stderr)
        return 2

    try:
        if args.logs:
            return fetch_run_logs(repo, args.logs, args.max_lines)
        if args.run:
            inspect_run(repo, args.run, args.max_lines)
            return 0
        if args.latest_failed:
            runs = list_runs(repo, limit=10, branch=args.branch, sha=args.sha, failed_only=False)
            if not runs:
                print("No workflow runs found.")
                return 0
            latest_sha = runs[0]["head_sha"]
            failed = [r for r in runs if r["head_sha"] == latest_sha and r.get("conclusion") in ("failure", "timed_out")]
            if not failed:
                print(f"Latest commit {latest_sha[:7]} has no failed runs:")
                print_runs([r for r in runs if r["head_sha"] == latest_sha])
                return 0
            print(f"Failed runs for latest commit {latest_sha[:7]} ({len(failed)}):")
            for r in failed[:4]:
                inspect_run(repo, r["id"], max_lines=max(20, args.max_lines // len(failed[:4])))
            return 0
        runs = list_runs(repo, args.limit, args.branch, args.sha, args.failed_only)
        print_runs(runs)
        return 0
    except RuntimeError as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
