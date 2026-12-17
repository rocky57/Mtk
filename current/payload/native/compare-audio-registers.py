#!/usr/bin/env python3
"""Compare a validated stock playback capture with a PD10 audio matrix log."""
import argparse
from importlib.util import module_from_spec, spec_from_file_location
import re
from pathlib import Path

REGISTER_NAMES = {
    "DAC0": ("AFE_DAC_CON0", 0x3),
    "DAC1": ("AFE_DAC_CON1", 0xffffffff),
    **{f"CONN{i}": (f"AFE_CONN{i}", 0xffffffff) for i in range(5)},
    "SRC2": ("AFE_DL_SRC2_1", 0xffffffff),
    "SRC2_GAIN": ("AFE_DL_SRC2_2", 0xffffffff),
    "SDM_CON": ("AFE_DL_SDM_CON0", 0xffffffff),
    "SDM_GAIN": ("AFE_SDM_GAIN_STAGE", 0xff),
}


def fields(line):
    return dict(re.findall(r"\b([A-Z][A-Z_0-9]*)=([^\s]+)", line))


def compare(rate, stock, matrix):
    stage = None
    compared = 0
    print("Device\tSignal\tField\tAndroid\tLinux 5.19\tResult")
    for line in matrix.splitlines():
        if line.startswith("MATRIX_BEGIN "):
            stage = {"test": fields(line)}
        if stage is None:
            continue
        if line.startswith("LAST_ACTIVE_VALID="):
            stage["active"] = fields(line)
        if line.startswith("LAST_ACTIVE_REGS "):
            stage["registers"] = fields(line)
        if line.startswith("LAST_ACTIVE_DMA "):
            stage["dma"] = fields(line)
        if not line.startswith("MATRIX_RESULT "):
            continue
        result = fields(line)
        active = stage.get("active", {})
        registers = stage.get("registers", {})
        dma = stage.get("dma", {})
        if (result.get("RC") == "0" and result.get("DEVICE") == stage["test"].get("DEVICE")
                and result.get("SIGNAL") == stage["test"].get("SIGNAL")
                and active.get("LAST_ACTIVE_VALID") == "1" and active.get("MODE") == "PCM"
                and result.get("DEVICE") == "D" + active.get("PCM_VARIANT", "")
                and active.get("RATE_HZ") == str(rate) and REGISTER_NAMES.keys() <= registers.keys()
                and {"BASE", "CUR", "END"} <= dma.keys()):
            device, signal = result["DEVICE"], result["SIGNAL"]
            for key, (name, mask) in REGISTER_NAMES.items():
                left, right = stock[name] & mask, int(registers[key], 16) & mask
                state = "equal" if left == right else "different"
                print(f"{device}\t{signal}\t{name}\t{left:08x}\t{right:08x}\t{state}")
            old_size = stock["AFE_DL1_END"] - stock["AFE_DL1_BASE"] + 1
            base, cur, end = (int(dma[key], 16) for key in ("BASE", "CUR", "END"))
            print(f"{device}\t{signal}\tDL1 ring bytes\t{old_size}\t{end-base+1}\tconfigured")
            offset = stock["AFE_DL1_CUR"] - stock["AFE_DL1_BASE"]
            state = "in-ring" if base <= cur <= end else "out-of-ring"
            print(f"{device}\t{signal}\tDL1 offset bytes\t{offset}\t{cur-base}\t{state}")
            compared += 1
        stage = None
    return compared


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("stock_capture", type=Path)
    parser.add_argument("matrix_log", type=Path)
    args = parser.parse_args()
    spec = spec_from_file_location("audio_profile", Path(__file__).with_name("audio-profile.py"))
    stock_profile = module_from_spec(spec)
    spec.loader.exec_module(stock_profile)
    try:
        model, board, version = (args.stock_capture / "device.txt").read_text().splitlines()
        if "yecon" not in (model + board).lower() or not version.startswith("3.0.13"):
            raise ValueError("Stock capture must identify a yecon PD10 running Linux 3.0.13.")
        rate, stock = stock_profile.validate(
            [path.read_text(errors="replace") for path in sorted(args.stock_capture.glob("audio-playing-*.txt"))],
            (args.stock_capture / "audio-flinger.txt").read_text(errors="replace"),
        )
        if not compare(rate, stock, args.matrix_log.read_text(errors="replace")):
            parser.exit(2, "No complete PCM stage at the stock sample rate.\n")
    except (OSError, ValueError) as error:
        parser.exit(2, f"{error}\n")


if __name__ == "__main__":
    main()
