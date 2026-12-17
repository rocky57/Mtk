#!/usr/bin/env python3
"""Execute shipped audio clock logic against MMIO doubles and check DT mapping.

The immutable v30.11 fixture is a builder input contract. Only unified.dts may
extend its MM2 clock range; all other register ranges/names must remain intact.
This test does not compile an ARM kernel or verify physical audio.
"""
import os
from pathlib import Path
import re
import shlex
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
PAYLOAD = HERE.parent


def clock_reg(text):
    blocks = re.findall(r"&pd10_clk\s*\{([^}]*)\}", text, re.S)
    mappings = [re.search(r"\breg\s*=\s*(.*?);", block, re.S) for block in blocks]
    mappings = [mapping for mapping in mappings if mapping]
    assert len(mappings) == 1, "exactly one clock register map is required"
    return [tuple(int(value, 0) for value in pair.split())
            for pair in re.findall(r"<([^>]*)>", mappings[0].group(1))]


def main():
    fixture = (PAYLOAD / "fixture/pd10-graphics-clocks.dtsi").read_text()
    unified = (PAYLOAD / "unified.dts").read_text()
    original = clock_reg(fixture)
    effective = clock_reg(unified)
    names = re.search(r"reg-names\s*=\s*(.*?);", fixture, re.S).group(1)
    names = re.findall(r'"([^"]+)"', names)
    assert len(original) == len(effective) == len(names)
    clean = re.sub(r"/\*.*?\*/|//[^\n]*", "", unified, flags=re.S)
    blocks = re.findall(r"&pd10_clk\s*\{([^}]*)\}", clean, re.S)
    assert blocks, "missing clock provider override"
    assert not any(re.search(r"\breg-names\s*=", b) for b in blocks), "clock provider names overridden"
    slot = names.index("mmsys2")
    assert original[slot] == (0xc20c0300, 0xc), "v30.11 fixture must stay immutable"
    assert effective[slot] == (0xc20c0300, 0x104), "MM2 mapping must cover MM2AXI"
    for index, pair in enumerate(original):
        if index != slot:
            assert effective[index] == pair, "non-audio clock resource changed"
    audio = re.search(r"audio-diag@c2071000\s*\{([^}]*)\}", unified, re.S).group(1)
    audio_ids = re.findall(r"<&pd10_clk\s+(\d+)>", audio)
    audio_names = re.search(r"\bclock-names\s*=\s*(.*?);", audio, re.S)
    assert audio_names, "missing audio clock names"
    assert audio_ids == ["160", "177", "178", "162", "176"], "incorrect audio/SYSRAM clock IDs or order"
    assert re.findall(r'"([^"]+)"', audio_names.group(1)) == [
        "larb3-full", "larb3-half", "audio-core", "gdc-share", "gdc-half"]
    audio_reg = re.search(r"\breg\s*=\s*(.*?);", audio, re.S)
    assert audio_reg, "missing audio register resources"
    assert [tuple(int(v, 0) for v in pair.split())
            for pair in re.findall(r"<([^>]*)>", audio_reg.group(1))] == [
        (0xc2071000, 0x3cc), (0xc2038000, 0x7800)]
    assert re.search(r'&twd\s*\{\s*status\s*=\s*"disabled"\s*;\s*\}', clean)
    irq = re.search(r"\binterrupts\s*=\s*<([^>]*)>\s*;", audio)
    assert irq and [int(v, 0) for v in irq.group(1).split()] == [0, 91, 8]

    cc = shlex.split(os.environ.get("HOSTCC", os.environ.get("HOST_CC", os.environ.get("CC", "cc"))))
    if not cc or not shutil.which(cc[0]):
        raise SystemExit("FAIL: a real host C compiler is required for audio clock tests")
    with tempfile.TemporaryDirectory(prefix="pd10-audio-clocks-") as temporary:
        work = Path(temporary)
        includes = work / "include/linux"
        includes.mkdir(parents=True)
        # The C harness supplies these external Linux APIs before including
        # the unmodified production header. errno uses the real host UAPI.
        for name in ("bits.h", "io.h", "iopoll.h", "ioport.h"):
            (includes / name).write_text("/* APIs supplied by the host MMIO harness. */\n")
        binary = work / "audio-clock-test"
        command = cc + ["-std=gnu11", "-O1", "-g", "-Wall", "-Wextra", "-Werror",
                        "-I", str(work / "include"), "-I", str(PAYLOAD / "module"),
                        f"-DPD10_TEST_MM2_BASE={effective[slot][0]}ULL",
                        f"-DPD10_TEST_MM2_BYTES={effective[slot][1]}ULL",
                        str(HERE / "tests/pd10-audio-clocks-test.c"), "-o", str(binary)]
        subprocess.run(command, check=True)
        subprocess.run([str(binary)], check=True)
    print("PASS: unified DT extends only MM2 range and validates five ordered audio/SYSRAM clocks and resources; fixture MM2 range remains 0xc")


if __name__ == "__main__":
    main()
