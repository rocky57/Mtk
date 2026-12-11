#!/usr/bin/env python3
"""Exercise the actual snapshot importer against local Git repositories."""
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import stat
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
SCRIPT = ROOT / "tools/import-source.py"
spec = importlib.util.spec_from_file_location("mtk_import", SCRIPT)
imp = importlib.util.module_from_spec(spec)
spec.loader.exec_module(imp)
BASE = imp.load_manifest(imp.BASE)
OLD_NOTE = "current/payload/CHANGES-v30.21.txt"


class ImportTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        self.source = self.root / "incoming"
        self.dest = self.root / "Mtk"
        self.source.mkdir()
        self.dest.mkdir()
        self.git("init", "-q")
        self.git("config", "user.name", "Import regression")
        self.git("config", "user.email", "import-test@example.invalid")

    def tearDown(self):
        self.tmp.cleanup()

    def git(self, *args):
        return subprocess.check_output(["git", "-C", str(self.dest), *args], stderr=subprocess.STDOUT)

    def put(self, root, name, data=b"source\n", mode=0o644):
        path = root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        path.chmod(mode)
        return path

    def run_import(self, ok=True):
        result = subprocess.run([sys.executable, str(SCRIPT), str(self.source), str(self.dest)],
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        if ok:
            self.assertEqual(result.returncode, 0, result.stderr)
        else:
            self.assertNotEqual(result.returncode, 0, result.stdout)
            self.assertIn("IMPORT REFUSED", result.stderr)
        return result

    def tree(self):
        state = {}
        for directory, dirs, names in os.walk(self.dest, followlinks=False):
            if Path(directory) == self.dest:
                dirs[:] = [name for name in dirs if name != ".git"]
            for name in names:
                path = Path(directory) / name
                rel = path.relative_to(self.dest).as_posix()
                st = path.lstat()
                if stat.S_ISLNK(st.st_mode):
                    state[rel] = ("link", os.readlink(path))
                else:
                    state[rel] = (path.read_bytes(), st.st_mode & 0o777, st.st_mtime_ns)
        return state

    def commit(self):
        self.git("add", "-A")
        self.git("commit", "-qm", "local fixture")

    def bootstrap(self):
        self.put(self.source, "alpha.txt", b"old alpha\n")
        self.put(self.source, "tools/task.sh", b"#!/bin/sh\nexit 0\n", 0o755)
        self.run_import()

    def baseline_bytes(self, name):
        # Source ZIP imports need not contain the author's local baseline Git
        # commit. The archived payload is included in every public snapshot.
        relative = name.removeprefix("current/payload/")
        original = ROOT / "history/Patch-PD10-v32.4.3-unified-Manjaro/payload" / relative
        data = original.read_bytes()
        self.assertEqual(hashlib.sha256(data).hexdigest(), BASE[name]["sha256"])
        return data

    def test_empty_repeat_and_executable(self):
        self.bootstrap()
        self.assertTrue((self.dest / "tools/task.sh").stat().st_mode & 0o111)
        files = imp.load_manifest(self.dest / imp.MANIFEST)
        self.assertEqual(set(files), {"alpha.txt", "tools/task.sh"})
        self.assertNotIn(imp.MANIFEST, files)
        before = self.tree()
        self.assertIn("no changes", self.run_import().stdout)
        self.assertEqual(before, self.tree())

    def test_update_removes_only_unchanged_old_and_keeps_user_files(self):
        self.bootstrap()
        self.put(self.dest, "personal/notes.md", b"my notes\n", 0o600)
        self.put(self.source, "alpha.txt", b"new alpha\n")
        (self.source / "tools/task.sh").unlink()
        self.put(self.source, "new/file.txt", b"new\n")
        notes = self.tree()["personal/notes.md"]
        self.run_import()
        self.assertEqual((self.dest / "alpha.txt").read_bytes(), b"new alpha\n")
        self.assertFalse((self.dest / "tools/task.sh").exists())
        self.assertEqual(self.tree()["personal/notes.md"], notes)
        self.assertEqual(set(imp.load_manifest(self.dest / imp.MANIFEST)),
                         {"alpha.txt", "new/file.txt"})

    def test_committed_edit_conflicts_before_any_change(self):
        self.bootstrap()
        self.put(self.dest, "alpha.txt", b"user commit\n")
        self.commit()
        self.put(self.source, "alpha.txt", b"next snapshot\n")
        self.put(self.source, "000-new.txt")
        (self.source / "tools/task.sh").unlink()
        before = self.tree()
        result = self.run_import(False)
        self.assertIn("alpha.txt", result.stderr)
        self.assertEqual(before, self.tree())
        self.assertEqual(self.git("status", "--porcelain"), b"")

    def test_committed_deleted_managed_file_is_not_resurrected(self):
        self.bootstrap()
        self.commit()
        self.git("rm", "-q", "alpha.txt")
        self.commit()
        self.put(self.source, "000-new.txt")
        before = self.tree()
        self.assertIn("locally deleted", self.run_import(False).stderr)
        self.assertEqual(before, self.tree())

    def test_user_deleted_obsolete_file_already_equals_new_absence(self):
        self.bootstrap()
        (self.source / "alpha.txt").unlink()
        (self.dest / "alpha.txt").unlink()
        self.run_import()
        self.assertNotIn("alpha.txt", imp.load_manifest(self.dest / imp.MANIFEST))

    def test_mode_change_is_a_user_change(self):
        self.bootstrap()
        (self.dest / "tools/task.sh").chmod(0o644)
        self.put(self.source, "000-new.txt")
        before = self.tree()
        self.run_import(False)
        self.assertEqual(before, self.tree())

    def test_current_equal_to_new_is_accepted(self):
        self.bootstrap()
        self.put(self.source, "alpha.txt", b"same new data\n")
        self.put(self.dest, "alpha.txt", b"same new data\n")
        mtime = (self.dest / "alpha.txt").stat().st_mtime_ns
        self.run_import()
        self.assertEqual((self.dest / "alpha.txt").stat().st_mtime_ns, mtime)

    def test_fallback_is_per_file_and_preserves_unrelated_changes(self):
        original = self.baseline_bytes(OLD_NOTE)
        self.put(self.dest, OLD_NOTE, original)
        self.put(self.dest, "personal.txt", b"committed user file\n")
        self.commit()
        self.put(self.source, OLD_NOTE, b"new project note\n")
        self.put(self.source, "new.txt")
        self.run_import()
        self.assertEqual((self.dest / "personal.txt").read_bytes(), b"committed user file\n")
        self.assertEqual((self.dest / OLD_NOTE).read_bytes(), b"new project note\n")

    def test_fallback_rejects_committed_edit(self):
        self.put(self.dest, "README.md", b"my edited README\n")
        self.commit()
        self.put(self.source, "README.md", b"new project readme\n")
        self.put(self.source, "000-new.txt")
        before = self.tree()
        self.run_import(False)
        self.assertEqual(before, self.tree())

    def test_fallback_rejects_committed_and_worktree_deletions(self):
        self.put(self.dest, OLD_NOTE, self.baseline_bytes(OLD_NOTE))
        self.commit()
        self.put(self.source, OLD_NOTE, b"new\n")
        self.put(self.source, "000-new.txt")
        (self.dest / OLD_NOTE).unlink()
        before = self.tree()
        self.assertIn("locally deleted", self.run_import(False).stderr)
        self.assertEqual(before, self.tree())
        self.commit()
        self.assertIn("locally deleted", self.run_import(False).stderr)
        self.assertEqual(before, self.tree())

    def test_fallback_removes_all_six_old_rescue_files(self):
        names = ["current/payload/emmc/" + name for name in
                 ("bootfix-init", "bootfix.py", "embedded-init", "embedfix.py",
                  "test-bootfix.py", "test-embedfix.py")]
        for name in names:
            self.assertIn(name, BASE)
            self.put(self.dest, name, self.baseline_bytes(name),
                     0o755 if BASE[name]["executable"] else 0o644)
        self.commit()
        self.put(self.dest, "notes.txt", b"keep\n")
        self.put(self.source, "new.txt")
        self.run_import()
        self.assertTrue(all(not (self.dest / name).exists() for name in names))
        self.assertEqual((self.dest / "notes.txt").read_bytes(), b"keep\n")

    def test_source_links_git_metadata_and_special_files_are_rejected(self):
        self.put(self.source, "good.txt")
        before = self.tree()
        bad = self.source / "bad"
        bad.symlink_to(self.root / "outside")
        self.run_import(False)
        bad.unlink()
        (self.source / ".git").mkdir()
        self.run_import(False)
        (self.source / ".git").rmdir()
        os.mkfifo(bad)
        self.run_import(False)
        self.assertEqual(before, self.tree())

    def test_managed_destination_symlink_is_rejected(self):
        self.put(self.source, "dir/file.txt")
        outside = self.root / "outside"
        outside.mkdir()
        self.put(outside, "file.txt", b"outside data\n")
        (self.dest / "dir").symlink_to(outside, target_is_directory=True)
        self.run_import(False)
        self.assertEqual((outside / "file.txt").read_bytes(), b"outside data\n")
        self.assertFalse((self.dest / imp.MANIFEST).exists())

    def test_manifest_traversal_git_and_self_references_are_rejected(self):
        self.put(self.source, "good.txt")
        for name in ("../outside", "/absolute", "dir/../outside", ".git/config", imp.MANIFEST):
            files = {name: {"sha256": hashlib.sha256(b"x").hexdigest(), "executable": False}}
            self.put(self.dest, imp.MANIFEST, imp.manifest_bytes(files))
            before = self.tree()
            self.run_import(False)
            self.assertEqual(before, self.tree())

    def test_io_failure_rolls_back_replacements_deletions_and_new_files(self):
        self.bootstrap()
        self.put(self.source, "alpha.txt", b"next\n")
        self.put(self.source, "new/file.txt")
        (self.source / "tools/task.sh").unlink()
        plan = imp.preflight(self.source, self.dest)
        before = self.tree()
        original = os.replace
        failed = False

        def inject(source, destination):
            nonlocal failed
            if Path(destination) == self.dest / imp.MANIFEST and not failed:
                failed = True
                raise OSError("injected write failure")
            return original(source, destination)

        with patch.object(imp.os, "replace", side_effect=inject):
            with self.assertRaisesRegex(OSError, "injected"):
                imp.apply(self.source, self.dest, plan)
        self.assertEqual(before, self.tree())
        self.assertFalse((self.dest / "new").exists())


if __name__ == "__main__":
    unittest.main(verbosity=2)
