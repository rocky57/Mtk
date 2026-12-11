#!/usr/bin/env python3
"""Import an Mtk source snapshot without overwriting local work.

Usage: python3 tools/import-source.py SOURCE_REPO DEST_REPO
Run this copy from the extracted source staging directory. No Git command here
writes the index, commits, branches or remote configuration. A complete preflight
precedes all destination changes; apply stages bytes and rolls back I/O failures.
Only regular files are imported. Unrelated destination files are left alone.
"""
from __future__ import annotations

import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import stat
import subprocess
import sys
import tempfile

FORMAT = "mtk-imported-sources-v1"
MANIFEST = "docs/imported-sources.json"
BASE = Path(__file__).with_name("import-base-v32.4.3.json")


class ImportProblem(Exception):
    pass


def path_key(name):
    if not isinstance(name, str) or not name or "\\" in name:
        raise ImportProblem("invalid manifest path: %r" % (name,))
    parts = name.split("/")
    if (PurePosixPath(name).is_absolute() or
            any(p in ("", ".", "..") or p.casefold() == ".git" for p in parts) or
            any(ord(c) < 32 or ord(c) == 127 for c in name)):
        raise ImportProblem("unsafe manifest path: %r" % name)
    return parts


def file_state(path):
    st = path.lstat()
    if not stat.S_ISREG(st.st_mode):
        raise ImportProblem("not a regular file: %s" % path)
    digest = hashlib.sha256()
    # O_NOFOLLOW also protects the final component if it changes after lstat.
    fd = os.open(path, os.O_RDONLY | os.O_NOFOLLOW)
    with os.fdopen(fd, "rb") as stream:
        opened = os.fstat(stream.fileno())
        if not stat.S_ISREG(opened.st_mode):
            raise ImportProblem("not a regular file: %s" % path)
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
        after = os.fstat(stream.fileno())
    if ((opened.st_dev, opened.st_ino, opened.st_size, opened.st_mtime_ns,
         opened.st_mode) !=
            (after.st_dev, after.st_ino, after.st_size, after.st_mtime_ns,
             after.st_mode)):
        raise ImportProblem("file changed while reading: %s" % path)
    return {"sha256": digest.hexdigest(), "executable": bool(opened.st_mode & 0o111)}


def current_state(root, name):
    """Inspect only managed paths; never walk through a destination symlink."""
    parts = path_key(name)
    node = root
    for i, part in enumerate(parts):
        node = node / part
        try:
            st = node.lstat()
        except FileNotFoundError:
            return None
        if stat.S_ISLNK(st.st_mode):
            raise ImportProblem("symlink in managed destination path: %s" % node)
        if i < len(parts) - 1:
            if not stat.S_ISDIR(st.st_mode):
                raise ImportProblem("managed parent is not a directory: %s" % node)
        elif not stat.S_ISREG(st.st_mode):
            raise ImportProblem("managed destination is not a regular file: %s" % node)
    return file_state(node)


def scan_source(root):
    result = {}

    def walk(directory):
        for child in sorted(directory.iterdir()):
            name = child.relative_to(root).as_posix()
            path_key(name)  # Reject .git anywhere, including directories.
            st = child.lstat()
            if stat.S_ISLNK(st.st_mode):
                raise ImportProblem("symlink in source snapshot: %s" % child)
            if stat.S_ISDIR(st.st_mode):
                walk(child)
            elif stat.S_ISREG(st.st_mode):
                if name != MANIFEST:
                    result[name] = file_state(child)
            else:
                raise ImportProblem("special file in source snapshot: %s" % child)

    walk(root)
    if not result:
        raise ImportProblem("source snapshot contains no regular source files")
    return result


def snapshot_hash(files):
    wire = json.dumps(files, sort_keys=True, separators=(",", ":"), ensure_ascii=True)
    return hashlib.sha256(wire.encode("ascii")).hexdigest()


def manifest_bytes(files):
    return (json.dumps({"format": FORMAT, "snapshot_sha256": snapshot_hash(files),
                        "files": files}, sort_keys=True, indent=2) + "\n").encode("utf-8")


def unique_object(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ImportProblem("duplicate JSON manifest key: %r" % key)
        result[key] = value
    return result


def load_manifest(path):
    try:
        doc = json.loads(path.read_text(encoding="utf-8"), object_pairs_hook=unique_object)
    except (ValueError, UnicodeError) as exc:
        raise ImportProblem("invalid import manifest %s: %s" % (path, exc)) from exc
    if not isinstance(doc, dict) or doc.get("format") != FORMAT:
        raise ImportProblem("unsupported import manifest: %s" % path)
    files = doc.get("files")
    if not isinstance(files, dict):
        raise ImportProblem("missing file map in %s" % path)
    for name, value in files.items():
        parts = path_key(name)
        if name == MANIFEST:
            raise ImportProblem("import manifest must not hash itself")
        if any("/".join(parts[:i]) in files for i in range(1, len(parts))):
            raise ImportProblem("file/directory collision in manifest: %s" % name)
        if (not isinstance(value, dict) or set(value) != {"sha256", "executable"} or
                not isinstance(value["sha256"], str) or
                not re.fullmatch(r"[0-9a-f]{64}", value["sha256"]) or
                type(value["executable"]) is not bool):
            raise ImportProblem("invalid file hash/mode in manifest: %s" % name)
    if doc.get("snapshot_sha256") != snapshot_hash(files):
        raise ImportProblem("import manifest checksum mismatch: %s" % path)
    return files


def git_known_paths(root):
    """Missing baseline files tracked/deleted in Git are user deletions.

    This lets a first import populate an empty or partial repo without requiring
    its entire tree to equal v32.4.3, while preserving committed deletions too.
    The import manifest is stricter once one has been written.
    """
    metadata = root / ".git"
    try:
        st = metadata.lstat()
    except FileNotFoundError:
        return set()
    if stat.S_ISLNK(st.st_mode) or not (stat.S_ISDIR(st.st_mode) or stat.S_ISREG(st.st_mode)):
        raise ImportProblem("unsafe destination Git metadata")
    command = ["git", "-C", str(root), "-c", "core.fsmonitor=false"]
    env = dict(os.environ, GIT_OPTIONAL_LOCKS="0")

    def run(args):
        p = subprocess.run(command + args, stdout=subprocess.PIPE,
                           stderr=subprocess.PIPE, env=env)
        if p.returncode:
            raise ImportProblem("cannot inspect destination Git history: " +
                                p.stderr.decode("utf-8", "replace").strip())
        return p.stdout

    top = run(["rev-parse", "--show-toplevel"]).decode("utf-8").rstrip("\n")
    if Path(top).resolve() != root:
        raise ImportProblem("destination is not the Git worktree root")
    known = {x.decode("utf-8", "surrogateescape")
             for x in run(["ls-files", "--cached", "-z"]).split(b"\0") if x}
    deleted = run(["log", "--all", "--diff-filter=D", "--no-renames",
                   "--format=", "--name-status", "-z"]).split(b"\0")
    i = 0
    while i < len(deleted):
        status = deleted[i].strip(b"\n")
        i += 1
        if not status:
            continue
        if status != b"D" or i >= len(deleted):
            raise ImportProblem("unexpected Git deletion record")
        known.add(deleted[i].decode("utf-8", "surrogateescape"))
        i += 1
    return known


def preflight(source, destination):
    incoming = scan_source(source)
    manifest_state = current_state(destination, MANIFEST)
    explicit = manifest_state is not None
    previous = load_manifest(destination / MANIFEST if explicit else BASE)
    known = set() if explicit else git_known_paths(destination)
    writes, removals, observed, conflicts = [], [], {}, []
    for name in sorted(set(previous) | set(incoming)):
        old, new = previous.get(name), incoming.get(name)
        try:
            current = current_state(destination, name)
        except (ImportProblem, OSError) as exc:
            conflicts.append(str(exc))
            continue
        observed[name] = current
        if current == new:
            continue
        if current is None:
            # A missing tracked/previously imported file is not permission to
            # recreate it. Missing never-imported files are safe additions.
            if old is not None and (explicit or name in known):
                conflicts.append("locally deleted managed file: %s" % name)
            elif new is not None:
                writes.append(name)
        elif old is not None and current == old:
            (writes if new is not None else removals).append(name)
        else:
            conflicts.append("locally changed or unrelated destination file: %s" % name)
    if conflicts:
        raise ImportProblem("preflight conflict; destination unchanged:\n  " + "\n  ".join(conflicts))
    return {"incoming": incoming, "writes": writes, "removals": removals,
            "observed": observed, "manifest_state": manifest_state}


def ensure_directories(path, created):
    missing = []
    while not path.exists():
        missing.append(path)
        path = path.parent
    if not path.is_dir() or path.is_symlink():
        raise ImportProblem("unsafe import directory: %s" % path)
    for directory in reversed(missing):
        directory.mkdir()
        created.append(directory)


def copy_regular(source, destination):
    """Never turn a source symlink race into a copied link or chmod target."""
    fd = os.open(source, os.O_RDONLY | os.O_NOFOLLOW)
    with os.fdopen(fd, "rb") as src:
        st = os.fstat(src.fileno())
        if not stat.S_ISREG(st.st_mode):
            raise ImportProblem("source stopped being a regular file: %s" % source)
        out = os.open(destination, os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW, 0o600)
        with os.fdopen(out, "wb") as dst:
            shutil.copyfileobj(src, dst, 1024 * 1024)
            os.fchmod(dst.fileno(), stat.S_IMODE(st.st_mode))
    os.utime(destination, ns=(st.st_atime_ns, st.st_mtime_ns), follow_symlinks=False)


def apply(source, destination, plan):
    desired_manifest = manifest_bytes(plan["incoming"])
    old_manifest = ((destination / MANIFEST).read_bytes()
                    if plan["manifest_state"] is not None else None)
    update_manifest = old_manifest != desired_manifest
    if not plan["writes"] and not plan["removals"] and not update_manifest:
        return False
    parent = destination.parent
    while not parent.exists():
        parent = parent.parent
    # Staging is outside the destination, including for a new repository.
    with tempfile.TemporaryDirectory(prefix="mtk-import-", dir=parent) as temp:
        temp = Path(temp)
        for name in plan["writes"]:
            staged = temp / "new" / name
            staged.parent.mkdir(parents=True, exist_ok=True)
            copy_regular(source / name, staged)
            staged.chmod(0o755 if plan["incoming"][name]["executable"] else 0o644)
            if file_state(staged) != plan["incoming"][name]:
                raise ImportProblem("source changed after preflight: %s" % name)
        staged_manifest = temp / "manifest.json"
        staged_manifest.write_bytes(desired_manifest)
        staged_manifest.chmod(0o644)
        # A concurrent local edit detected before apply is also a no-write
        # conflict. The caller must not run other worktree writers during apply.
        for name, expected in plan["observed"].items():
            if current_state(destination, name) != expected:
                raise ImportProblem("destination changed after preflight: %s" % name)
        if current_state(destination, MANIFEST) != plan["manifest_state"]:
            raise ImportProblem("import manifest changed after preflight")
        actions = [(name, None) for name in plan["removals"]]
        actions += [(name, temp / "new" / name) for name in plan["writes"]]
        if update_manifest:
            actions.append((MANIFEST, staged_manifest))
        backups = {}
        for name, _ in actions:
            if current_state(destination, name) is not None:
                backup = temp / "old" / name
                backup.parent.mkdir(parents=True, exist_ok=True)
                copy_regular(destination / name, backup)
                expected = plan["manifest_state"] if name == MANIFEST else plan["observed"][name]
                if file_state(backup) != expected:
                    raise ImportProblem("destination changed while backing up: %s" % name)
                backups[name] = backup
        applied, created = [], []
        try:
            for name, staged in actions:
                target = destination / name
                ensure_directories(target.parent, created)
                if staged is None:
                    target.unlink()
                else:
                    os.replace(staged, target)
                applied.append(name)
        except BaseException:
            for name in reversed(applied):
                if name in backups:
                    os.replace(backups[name], destination / name)
                else:
                    (destination / name).unlink()
            for directory in reversed(created):
                directory.rmdir()
            raise
    return True


def roots(source, destination):
    source, destination = Path(source).expanduser(), Path(destination).expanduser()
    if source.is_symlink() or destination.is_symlink():
        raise ImportProblem("source/destination root must not be a symlink")
    source, destination = source.resolve(), destination.resolve()
    if not source.is_dir():
        raise ImportProblem("source repository is not a directory")
    if destination.exists() and not destination.is_dir():
        raise ImportProblem("destination repository is not a directory")
    if source == destination or source in destination.parents or destination in source.parents:
        raise ImportProblem("source and destination repositories must be separate trees")
    return source, destination


def main(argv):
    if len(argv) != 3:
        print(__doc__, file=sys.stderr)
        return 2
    try:
        source, destination = roots(argv[1], argv[2])
        plan = preflight(source, destination)
        changed = apply(source, destination, plan)
    except (ImportProblem, OSError, UnicodeError) as exc:
        print("IMPORT REFUSED: %s" % exc, file=sys.stderr)
        return 1
    if changed:
        print("Imported source snapshot: %d files added/updated, %d obsolete files removed; unrelated files preserved." %
              (len(plan["writes"]), len(plan["removals"])))
    else:
        print("Source snapshot already imported; no changes.")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
