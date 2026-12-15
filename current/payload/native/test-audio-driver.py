#!/usr/bin/env python3
"""Compile and execute the shipped driver with deterministic hardware doubles.

This is not a kernel build or a hardware test.  The production translation unit
is copied byte for byte, and only its external Linux/ALSA/I2C/MMIO APIs are
substituted.  A capture-parser fixture is explicitly synthetic and temporary;
it is never accepted as a device profile or copied into a release payload.
"""
import os
from pathlib import Path
import re
import shlex
import shutil
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
MODULE = HERE.parent / "module"


def main():
    cc = shlex.split(os.environ.get("HOSTCC", os.environ.get("HOST_CC", os.environ.get("CC", "cc"))))
    if not cc or not shutil.which(cc[0]):
        raise SystemExit("FAIL: a real host C compiler is required for the audio-driver tests")
    with tempfile.TemporaryDirectory(prefix="pd10-audio-driver-") as temporary:
        work = Path(temporary)
        module = work / "module"
        includes = work / "include"
        module.mkdir()
        includes.mkdir()
        for source in MODULE.glob("pd10-audio*.h"):
            shutil.copyfile(source, module / source.name)
        for name in ("pd10-audio-native.c", "pd10-spk-policy.h"):
            shutil.copyfile(MODULE / name, module / name)
        for source in (HERE / "tests").glob("pd10-audio-host*"):
            shutil.copyfile(source, work / source.name)
        # Reuse the parser's labelled synthetic fixture only for host control-
        # path tests.  The driver itself is identical to the release source.
        subprocess.run([sys.executable, str(HERE / "test-audio-profile.py"), str(module)],
                       check=True, stdout=subprocess.PIPE, text=True)
        capture_header = (module / "pd10-audio-profile.h").read_text()
        source = (module / "pd10-audio-native.c").read_text()
        for header in re.findall(r"^\s*#\s*include\s*<(linux/[^>]+|sound/[^>]+)>", source, re.M):
            path = includes / header
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text('#include "pd10-audio-host.h"\n')
        for mode, header in (
            ("capture-fixture", capture_header),
            ("source-profile", "/* Actual source profile, host execution only. */\n"
             "#define PD10_AUDIO_PROFILE_READY 1\n#define PD10_AUDIO_PROFILE_SOURCE 1\n"
             "#define PD10_AUDIO_RATE 48000\n"),
        ):
            (module / "pd10-audio-profile.h").write_text(header)
            binary = work / ("audio-driver-test-" + mode)
            command = cc + ["-std=gnu11", "-O1", "-g", "-Wall", "-Wextra", "-Werror",
                            "-Wno-unused-parameter", "-Wno-unused-function", "-Wno-unused-variable",
                            "-I", str(work), "-I", str(includes), "-I", str(module),
                            str(work / "pd10-audio-host-test.c"), "-o", str(binary)]
            print("RUN: production audio driver " + mode, flush=True)
            subprocess.run(command, check=True)
            subprocess.run([str(binary)], check=True)


if __name__ == "__main__":
    main()
