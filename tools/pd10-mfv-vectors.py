#!/usr/bin/env python3
"""Check a captured PD10 32x32 I420 deblocking vector and compare replays."""
import argparse
import hashlib
import json
from pathlib import Path

PLANES = (("Y", 32, 32), ("U", 16, 16), ("V", 16, 16))
IMAGE_BYTES = sum(width * height for _, width, height in PLANES)
MB_BYTES = 272
MB_COUNT = 4
ACTIVE_BYTES = MB_COUNT * MB_BYTES
ALLOC_BYTES = (MB_COUNT + 8) * MB_BYTES


def read_exact(path, sizes):
    with path.open("rb") as source:
        data = source.read(max(sizes) + 1)
    if len(data) not in sizes:
        raise ValueError(f"{path}: expected {' or '.join(map(str, sizes))} bytes")
    return data


def differences(reference, actual):
    offset = 0
    result = {}
    for plane, width, height in PLANES:
        changed = 0
        maximum = 0
        first = None
        for pos in range(width * height):
            expected = reference[offset + pos]
            value = actual[offset + pos]
            if expected != value:
                changed += 1
                maximum = max(maximum, abs(expected - value))
                if first is None:
                    first = [pos % width, pos // width, expected, value]
        result[plane] = {"changed": changed, "max_delta": maximum, "first_difference": first}
        offset += width * height
    return result


def signed_byte(value):
    return int.from_bytes(bytes([value]), "little", signed=True)


def inspect_records(records):
    result = []
    for index in range(MB_COUNT):
        mb = records[index * MB_BYTES:(index + 1) * MB_BYTES]
        qp = mb[0x77]
        deblocking_idc = mb[0x79]
        alpha, beta = map(signed_byte, mb[0x7a:0x7c])
        if qp > 51 or deblocking_idc > 2 or any(
            value < -12 or value > 12 or value % 2 for value in (alpha, beta)
        ):
            raise ValueError(f"record {index}: unexpected 8-bit H.264 deblocking parameters")
        result.append({
            "mb": index,
            "type_raw": int.from_bytes(mb[:4], "little"),
            "qp_y": qp,
            "disable_deblocking_filter_idc": deblocking_idc,
            "alpha_offset": alpha,
            "beta_offset": beta,
        })
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path, help="directory with mb.bin, before.i420 and stock.i420")
    parser.add_argument("replays", type=Path, nargs="*", help="I420 outputs from independent runs")
    args = parser.parse_args()
    try:
        records = read_exact(args.capture / "mb.bin", (ACTIVE_BYTES, ALLOC_BYTES))
        before = read_exact(args.capture / "before.i420", (IMAGE_BYTES,))
        stock = read_exact(args.capture / "stock.i420", (IMAGE_BYTES,))
        fields = inspect_records(records)
        replays = [(p, read_exact(p, (IMAGE_BYTES,))) for p in args.replays]
    except (OSError, ValueError) as error:
        parser.error(str(error))

    # An unchanged stock vector cannot establish that the hardware filtered pixels.
    if before == stock:
        status = "STOCK_NO_PIXEL_CHANGE"
    elif len(replays) < 2:
        status = "AWAITING_REPEATED_REPLAY"
    elif any(data != stock for _, data in replays):
        status = "PIXEL_MISMATCH"
    else:
        status = "STOCK_PIXELS_MATCH"
    print(json.dumps({
        "result": status,
        "records": fields,
        "stock_sha256": hashlib.sha256(stock).hexdigest(),
        "stock_delta": differences(before, stock),
        "replays": [{"path": str(path), "sha256": hashlib.sha256(data).hexdigest(),
                     "stock_delta": differences(stock, data)} for path, data in replays],
    }, indent=2))
    return 0 if status == "STOCK_PIXELS_MATCH" else 1


if __name__ == "__main__":
    raise SystemExit(main())
