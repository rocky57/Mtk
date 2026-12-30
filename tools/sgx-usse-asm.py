#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""SGX531 (PD10 / MT6575) USSE + PDS assembler, disassembler and shader builder.

Self-contained host toolchain covering every verified instruction encoding from:
  - current/payload/module/pd10-sgx-policy.h
  - current/payload/module/pd10-sgx-stage6.h
  - current/payload/gpu/sgx-ta.h

Zero external dependencies. Suitable for Faza 1 regression checks and building
minimal vertex/pixel shader payloads before integrating Mesa NIR -> USSE.
"""

from __future__ import annotations

import argparse
import sys
from typing import Iterable, List, Sequence, Tuple

U32_MASK = 0xFFFFFFFF

# Verified USSE 64-bit fixed encodings (lo, hi)
USE_NOP_END = (0x00000000, 0xF8040140)
USE_PTOFF_END = (0x00000000, 0xF8348000)
USE_IDF_DRC0 = (0x00000000, 0xF8200000)
USE_WDF_DRC0 = (0x00000000, 0xF9200000)
USE_STR_EVT_R0 = (0x2000004B, 0xFE290000)
USE_EMITPIX1 = (0x04210280, 0xFB200000)
USE_EMITPIX2_BGRA8_END = (0x01218380, 0xFB240040)
USE_EMITPIX2_RGB565_END = (0x00218380 | (3 << 22), 0xFB240040)
USE_SOP2_BLEND_O0_R0_O0 = (0x10000000, 0x80848ADD)
USE_SOP2_BLEND_O0_PA0_O0 = (0x90000000, 0x80848ADD)
USE_TEX_PASS_O0_PA0 = (0xA0000000, 0x50841009)

# USSE register banks (verified from SOP2 r0/o0 and OR pa0/o0 in pd10-sgx-stage6.h)
USE_BANK_TEMP = 0  # r0..r127
USE_BANK_OUT = 1   # o0..o127
USE_BANK_PA = 2    # pa0..pa127
USE_BANK_SA = 3    # sa0..sa127
USE_BANK_NAMES = ("r", "o", "pa", "sa")

# Verified vertex/TA USSE programs (sgx-ta.h, libGLESv2_mtk.so)
USE_VS_POS_ONLY = (
    (0xA0000000, 0x28A13001),  # MOV o0, pa0 (repeat 4)
    (0xA0200000, 0xFB275000),  # EMIT vertex
)
USE_VS_FLUSH = (USE_NOP_END,)
USE_VS_END = (
    (0xA0000000, 0x28A11001),  # MOV o0, pa0 (repeat 2)
    (0xA0200100, 0xFB2F4000),  # EMIT end
)
USE_VS_STATE = (
    (0xA0000000, 0x28A1A001),  # MOV o0, pa0 (repeat 11)
    (0xA0200580, 0xFB2F4000),  # EMIT state
)

# Verified PDS 32-bit encodings
PDS_INST_DOUTU = 0x07000305
PDS_INST_DOUTI = 0x07040002
PDS_INST_DOUTT = 0x07080384
PDS_INST_HALT = 0xAF000000
PDS_INST_TSTZ_P0 = 0x8700C100
PDS_INST_BRA_BASE = 0x90000000
PDS_INST_AND_BASE = 0xCF000070

# DS0/DS1 source encodings from pd10-sgx-stage6.h
PDS_SRC_IN0 = 0x80
PDS_SRC_IN1 = 0x82
PDS_SRC_DS0_0 = 0x00


def _check_u(name: str, val: int, lo: int, hi: int) -> int:
    if not isinstance(val, int) or isinstance(val, bool) or val < lo or val > hi:
        raise ValueError(f"{name}={val!r} out of range [{lo}, {hi}]")
    return val


def pds_data_word(bank: int, reg: int) -> int:
    """Interleaved DS0/DS1 word index matching pd10_sgx_pds_word()."""
    bank = _check_u("bank", bank, 0, 1)
    reg = _check_u("reg", reg, 0, 127)
    return (reg // 2) * 4 + bank * 2 + (reg % 2)


def pack_pds_banks(ds0: Sequence[int], ds1: Sequence[int]) -> List[int]:
    """Pack logical DS0/DS1 data words into SGX531 interleaved layout."""
    n = max(len(ds0), len(ds1))
    out = [0] * (((n + 1) // 2) * 4)
    for i, val in enumerate(ds0):
        out[pds_data_word(0, i)] = _check_u("ds0", val, 0, U32_MASK)
    for i, val in enumerate(ds1):
        out[pds_data_word(1, i)] = _check_u("ds1", val, 0, U32_MASK)
    return out


# ---------------------------------------------------------------------------
# USSE 64-bit encoders
# ---------------------------------------------------------------------------

def use_limm(reg: int, imm32: int, *, flags_hi: int = 0x00800000) -> Tuple[int, int]:
    """Encode USSE LIMM reg, imm32 matching pd10_sgx_use_limm_lo/hi()."""
    reg = _check_u("reg", reg, 0, 127)
    imm32 = _check_u("imm32", imm32, 0, U32_MASK)
    flags_hi = _check_u("flags_hi", flags_hi, 0, 0x00FFFFFF)
    lo = ((reg & 0x7F) << 21) | (imm32 & 0x001FFFFF)
    hi = 0xFC200000 | (((imm32 >> 26) & 0x3F) << 12) | (((imm32 >> 21) & 0x1F) << 4)
    hi |= flags_hi
    return (lo, hi)


def use_limm_out_end(imm32: int) -> Tuple[int, int]:
    """Encode LIMM o0, imm32 [skipinv end] (Stage 6 solid fragment shader)."""
    return use_limm(0, imm32, flags_hi=0x00840001)


def use_st(base_reg: int, dword_off: int, data_reg: int) -> Tuple[int, int]:
    """Encode ST [rBase+off*4], rData matching pd10_sgx_use_st_lo/hi()."""
    base_reg = _check_u("base_reg", base_reg, 0, 127)
    dword_off = _check_u("dword_off", dword_off, 0, 127)
    data_reg = _check_u("data_reg", data_reg, 0, 127)
    lo = 0x80000000 | (base_reg << 14) | (dword_off << 7) | data_reg
    hi = 0xF02A0000
    return (lo, hi)


def use_mov_o0_pa0_repeat(count: int) -> Tuple[int, int]:
    """Encode vertex MOV o0, pa0 with repeat count (1..16)."""
    count = _check_u("count", count, 1, 16)
    return (0xA0000000, 0x28A10001 | ((count - 1) << 12))


def _use_bitwise(
    subop: int,
    dst_bank: int,
    dst_reg: int,
    src1_bank: int,
    src1_reg: int,
    src2_bank: int,
    src2_reg: int,
    *,
    end: bool = False,
) -> Tuple[int, int]:
    """Encode USSE bitwise ALU (0=AND, 1=OR, 2=XOR) matching 0x5080x008 layout."""
    subop = _check_u("subop", subop, 0, 2)
    dst_bank = _check_u("dst_bank", dst_bank, 0, 3)
    dst_reg = _check_u("dst_reg", dst_reg, 0, 127)
    src1_bank = _check_u("src1_bank", src1_bank, 0, 3)
    src1_reg = _check_u("src1_reg", src1_reg, 0, 127)
    src2_bank = _check_u("src2_bank", src2_bank, 0, 3)
    src2_reg = _check_u("src2_reg", src2_reg, 0, 127)
    lo = (src1_bank << 30) | (src2_bank << 28) | (dst_reg << 21) | (src1_reg << 7) | src2_reg
    hi = 0x50800008 | (subop << 12) | (0x00040000 if end else 0) | dst_bank
    return (lo, hi)


def use_and(
    dst_bank: int,
    dst_reg: int,
    src1_bank: int,
    src1_reg: int,
    src2_bank: int,
    src2_reg: int,
    *,
    end: bool = False,
) -> Tuple[int, int]:
    """Encode USSE bitwise AND dst, src1, src2."""
    return _use_bitwise(0, dst_bank, dst_reg, src1_bank, src1_reg, src2_bank, src2_reg, end=end)


def use_or(
    dst_bank: int,
    dst_reg: int,
    src1_bank: int,
    src1_reg: int,
    src2_bank: int,
    src2_reg: int,
    *,
    end: bool = False,
) -> Tuple[int, int]:
    """Encode USSE bitwise OR dst, src1, src2 (generalized from verified 0xa0000000/0x50841009)."""
    return _use_bitwise(1, dst_bank, dst_reg, src1_bank, src1_reg, src2_bank, src2_reg, end=end)


def use_xor(
    dst_bank: int,
    dst_reg: int,
    src1_bank: int,
    src1_reg: int,
    src2_bank: int,
    src2_reg: int,
    *,
    end: bool = False,
) -> Tuple[int, int]:
    """Encode USSE bitwise XOR dst, src1, src2."""
    return _use_bitwise(2, dst_bank, dst_reg, src1_bank, src1_reg, src2_bank, src2_reg, end=end)


def use_mov(
    dst_bank: int,
    dst_reg: int,
    src_bank: int,
    src_reg: int,
    *,
    end: bool = False,
) -> Tuple[int, int]:
    """Encode USSE register move across any bank using verified OR dst, src, src."""
    return use_or(dst_bank, dst_reg, src_bank, src_reg, src_bank, src_reg, end=end)


def use_sop2(
    dst_bank: int,
    dst_reg: int,
    src1_bank: int,
    src1_reg: int,
    src2_bank: int,
    src2_reg: int,
    *,
    end: bool = True,
) -> Tuple[int, int]:
    """Encode USSE SOP2 SRC_ALPHA/ONE_MINUS_SRC_ALPHA blend (generalized from verified 0x10000000/0x80848add)."""
    dst_bank = _check_u("dst_bank", dst_bank, 0, 3)
    dst_reg = _check_u("dst_reg", dst_reg, 0, 127)
    src1_bank = _check_u("src1_bank", src1_bank, 0, 3)
    src1_reg = _check_u("src1_reg", src1_reg, 0, 127)
    src2_bank = _check_u("src2_bank", src2_bank, 0, 3)
    src2_reg = _check_u("src2_reg", src2_reg, 0, 127)
    lo = (src1_bank << 30) | (src2_bank << 28) | (dst_reg << 21) | (src1_reg << 7) | src2_reg
    hi = 0x80808ADC | (0x00040000 if end else 0) | dst_bank
    return (lo, hi)


def use_fmul(
    dst_bank: int,
    dst_reg: int,
    src1_bank: int,
    src1_reg: int,
    src2_bank: int,
    src2_reg: int,
    *,
    end: bool = False,
) -> Tuple[int, int]:
    """Encode SGX530/531 USSE FP32 FMUL dst, src1, src2 (op=0x01)."""
    dst_bank = _check_u("dst_bank", dst_bank, 0, 3)
    dst_reg = _check_u("dst_reg", dst_reg, 0, 127)
    src1_bank = _check_u("src1_bank", src1_bank, 0, 3)
    src1_reg = _check_u("src1_reg", src1_reg, 0, 127)
    src2_bank = _check_u("src2_bank", src2_bank, 0, 3)
    src2_reg = _check_u("src2_reg", src2_reg, 0, 127)
    lo = (src1_bank << 30) | (src2_bank << 28) | (dst_reg << 21) | (src1_reg << 7) | src2_reg
    hi = 0x08800000 | (0x00040000 if end else 0) | dst_bank
    return (lo, hi)


def use_fadd(
    dst_bank: int,
    dst_reg: int,
    src1_bank: int,
    src1_reg: int,
    src2_bank: int,
    src2_reg: int,
    *,
    end: bool = False,
) -> Tuple[int, int]:
    """Encode SGX530/531 USSE FP32 FADD dst, src1, src2 (op=0x02)."""
    dst_bank = _check_u("dst_bank", dst_bank, 0, 3)
    dst_reg = _check_u("dst_reg", dst_reg, 0, 127)
    src1_bank = _check_u("src1_bank", src1_bank, 0, 3)
    src1_reg = _check_u("src1_reg", src1_reg, 0, 127)
    src2_bank = _check_u("src2_bank", src2_bank, 0, 3)
    src2_reg = _check_u("src2_reg", src2_reg, 0, 127)
    lo = (src1_bank << 30) | (src2_bank << 28) | (dst_reg << 21) | (src1_reg << 7) | src2_reg
    hi = 0x10800000 | (0x00040000 if end else 0) | dst_bank
    return (lo, hi)


def use_fmad(
    dst_bank: int,
    dst_reg: int,
    src0_bank: int,
    src0_reg: int,
    src1_bank: int,
    src1_reg: int,
    src2_bank: int,
    src2_reg: int,
    *,
    end: bool = False,
) -> Tuple[int, int]:
    """Encode SGX530/531 USSE FP32 FMAD dst, src0, src1, src2 (op=0x00)."""
    dst_bank = _check_u("dst_bank", dst_bank, 0, 3)
    dst_reg = _check_u("dst_reg", dst_reg, 0, 127)
    src0_bank = _check_u("src0_bank", src0_bank, 0, 3)
    src0_reg = _check_u("src0_reg", src0_reg, 0, 127)
    src1_bank = _check_u("src1_bank", src1_bank, 0, 3)
    src1_reg = _check_u("src1_reg", src1_reg, 0, 127)
    src2_bank = _check_u("src2_bank", src2_bank, 0, 3)
    src2_reg = _check_u("src2_reg", src2_reg, 0, 127)
    lo = (
        (src1_bank << 30)
        | (src2_bank << 28)
        | (dst_reg << 21)
        | (src0_reg << 14)
        | (src1_reg << 7)
        | src2_reg
    )
    hi = 0x00800000 | (0x00040000 if end else 0) | (src0_bank << 4) | dst_bank
    return (lo, hi)


def tag_state_words(
    width: int,
    height: int,
    *,
    fmt: str = "BGRA8888",
    bilinear: bool = False,
) -> Tuple[int, int]:
    """Encode verified SGX531 TAG sampler state words (word0, word1) matching pd10-sgx-stage6.h."""
    width = _check_u("width", width, 1, 2048)
    height = _check_u("height", height, 1, 2048)
    fmt_map = {"BGRA8888": 0x6C000000, "RGB565": 0x65000000}
    if fmt not in fmt_map:
        raise ValueError(f"Unsupported SGX531 TAG texture format: {fmt!r}")
    w0 = 0x001E0090 | (0x00001400 if bilinear else 0)
    w1 = fmt_map[fmt] | ((width - 1) << 12) | (height - 1)
    return (w0, w1)


def use_code_base(va: int, dm_bits: int = 0) -> int:
    """Encode EUR_CR_USE_CODE_BASE matching pd10_sgx_use_code_base()."""
    if va == 0 or (va & 0xFF) != 0 or va >= 0x10000000:
        raise ValueError(f"USE code base VA 0x{va:x} must be nonzero, 256B-aligned and <256MiB")
    return ((va >> 8) & 0x00FFFFFF) | (dm_bits & 0x03000000)


# ---------------------------------------------------------------------------
# PDS 32-bit encoders
# ---------------------------------------------------------------------------

def pds_doutu(ds0_pair: int = 0) -> int:
    """Encode DOUTU selecting DS0[2*ds0_pair:2*ds0_pair+1] and DS1[0]."""
    ds0_pair = _check_u("ds0_pair", ds0_pair, 0, 63)
    return PDS_INST_DOUTU | (ds0_pair << 18)


def pds_and_ds1(src1_enc: int, ds1_word: int, dst_word: int = 0x30) -> int:
    """Encode AND src1, DS1[ds1_word], DS1[dst_word]."""
    src1_enc = _check_u("src1_enc", src1_enc, 0, 0xFF)
    ds1_word = _check_u("ds1_word", ds1_word, 0, 0x3F)
    dst_word = _check_u("dst_word", dst_word, 0, 0x7F)
    # Match pd10-sgx-stage6.h:
    #   0xcf820870 -> src1=0x82 (in1), ds1[2] (mask 4 -> 0x0800), dst=0x30 (0x0000)
    #   0xcf820c70 -> src1=0x82 (in1), ds1[3] (mask 6 -> 0x0c00)
    #   0xcf821070 -> src1=0x82 (in1), ds1[4]
    #   0xcf821470 -> src1=0x82 (in1), ds1[5]
    if dst_word != 0x30:
        raise ValueError("only verified destination DS1[0x30] is supported")
    return PDS_INST_AND_BASE | (src1_enc << 16) | ((ds1_word * 2) << 9)


def pds_bra(target_idx: int) -> int:
    """Encode BRA p0, target_idx."""
    target_idx = _check_u("target_idx", target_idx, 0, 0xFFF)
    return PDS_INST_BRA_BASE | target_idx


def ta_doutu_word(offset: int) -> int:
    """Encode TA DOUTU word for vertex heap base reg 10 (sgx-ta.h)."""
    offset = _check_u("offset", offset, 0, 0x7FFFF)
    return 10 | ((offset << 4) & 0x7FF00) | ((offset >> 11) & 0xF0)


# ---------------------------------------------------------------------------
# Shader & program builders
# ---------------------------------------------------------------------------

def flatten_use(insts: Sequence[Tuple[int, int]]) -> List[int]:
    out: List[int] = []
    for lo, hi in insts:
        out.append(lo)
        out.append(hi)
    return out


def build_ps_solid(colour: int) -> List[Tuple[int, int]]:
    """Minimal solid-color fragment shader (Stage 6-8)."""
    return [use_limm_out_end(colour)]


def build_ps_blend(rgba: int) -> List[Tuple[int, int]]:
    """Minimal alpha-blended solid fragment shader (pd10_material)."""
    return [use_limm(0, rgba), USE_SOP2_BLEND_O0_R0_O0]


def build_ps_texture() -> List[Tuple[int, int]]:
    """Minimal texture passthrough fragment shader (pd10_material)."""
    return [USE_TEX_PASS_O0_PA0]


def build_ps_tex_blend() -> List[Tuple[int, int]]:
    """Hardware alpha-blended texture fragment shader (stock libsrv_um.so 0x21dbc)."""
    return [use_sop2(USE_BANK_OUT, 0, USE_BANK_PA, 0, USE_BANK_OUT, 0, end=True)]


def build_eot_program(
    pitch: int,
    extent: int,
    target_va: int,
    *,
    rgb565: bool = False,
    probe_marker_va: int | None = None,
    probe_marker: int = 0x53475845,
) -> List[Tuple[int, int]]:
    """End-of-tile PBE emit program matching pd10_sgx_stage6_use()."""
    prog: List[Tuple[int, int]] = []
    if probe_marker_va is not None:
        prog.extend([
            use_limm(1, probe_marker_va),
            use_limm(2, probe_marker),
            use_st(1, 0, 2),
            USE_IDF_DRC0,
            USE_WDF_DRC0,
        ])
    regs = (0, 4, 5, 6, 7)
    vals = (pitch, 0, extent, 0x8000, target_va)
    for r, v in zip(regs, vals):
        prog.append(use_limm(r, v))
    prog.append(USE_EMITPIX1)
    prog.append(USE_EMITPIX2_RGB565_END if rgb565 else USE_EMITPIX2_BGRA8_END)
    return prog


def build_pds_stage6_event() -> Tuple[List[int], List[int]]:
    """Return (packed_data_words, instructions) for Stage 6 pixel-event PDS."""
    use_ptoff = 0x100
    use_eot = 0x080
    ds0 = [
        0x01000000 | (use_ptoff << 4), 0x00800000,
        0x01000000 | (use_ptoff << 4), 0x00C00000,
        0x07F7F800, 0x08000000, 0, 0,
    ]
    ds1 = [
        0x02000000 | (use_eot << 4), 0, 8, 2,
        0, 0, 0x10000000, 0,
    ]
    insts = [
        pds_and_ds1(PDS_SRC_IN1, 2), PDS_INST_TSTZ_P0, pds_bra(5),
        pds_doutu(0), PDS_INST_HALT,
        pds_and_ds1(PDS_SRC_IN1, 3), PDS_INST_TSTZ_P0, pds_bra(22),
        pds_and_ds1(PDS_SRC_IN1, 5), PDS_INST_TSTZ_P0, pds_bra(13),
        pds_doutu(1), PDS_INST_HALT,
        0x07840606, 0xF7800B70, 0xCF08C030, 0xC7601830,
        0xF7811970, 0xCF0AC070, 0xC760C030, 0x07601605,
        PDS_INST_HALT,
        pds_and_ds1(PDS_SRC_IN1, 4), PDS_INST_TSTZ_P0, pds_bra(27),
        pds_doutu(1), PDS_INST_HALT, PDS_INST_HALT,
    ]
    return pack_pds_banks(ds0, ds1), insts


def build_pds_route_probe() -> List[int]:
    """Return instructions for pd10_sgx_stage6_route_probe()."""
    return [
        pds_and_ds1(PDS_SRC_IN1, 2), PDS_INST_TSTZ_P0, pds_bra(5),
        pds_doutu(0), PDS_INST_HALT,
        pds_and_ds1(PDS_SRC_IN1, 3), PDS_INST_TSTZ_P0, pds_bra(10),
        pds_doutu(1), PDS_INST_HALT,
        pds_doutu(2), PDS_INST_HALT,
    ]


def build_pds_bit_probe(want_set: bool) -> List[int]:
    """Return instructions for pd10_sgx_stage6_bit_probe()."""
    return [
        pds_and_ds1(PDS_SRC_IN1, 2),
        PDS_INST_TSTZ_P0,
        pds_bra(4),
        pds_doutu(0) if want_set else PDS_INST_HALT,
        PDS_INST_HALT if want_set else pds_doutu(0),
        PDS_INST_HALT,
    ]


# ---------------------------------------------------------------------------
# Disassemblers
# ---------------------------------------------------------------------------

def disasm_use_inst(lo: int, hi: int) -> str:
    pair = (lo & U32_MASK, hi & U32_MASK)
    if pair == USE_NOP_END:
        return "NOP [end]"
    if pair == USE_PTOFF_END:
        return "PTOFF [end]"
    if pair == USE_IDF_DRC0:
        return "IDF drc0"
    if pair == USE_WDF_DRC0:
        return "WDF drc0"
    if pair == USE_STR_EVT_R0:
        return "STR [0x012c], r0"
    if pair == USE_EMITPIX1:
        return "EMITPIX1"
    if pair == USE_EMITPIX2_BGRA8_END:
        return "EMITPIX2 BGRA8888 [end]"
    if pair == USE_EMITPIX2_RGB565_END:
        return "EMITPIX2 RGB565 [end]"
    if pair == USE_SOP2_BLEND_O0_R0_O0:
        return "SOP2 o0, r0, o0"
    if (hi & 0xFFFBFFFC) == 0x80808ADC:
        db = hi & 3
        s1b = (lo >> 30) & 3
        s2b = (lo >> 28) & 3
        dr = (lo >> 21) & 0x7F
        s1r = (lo >> 7) & 0x7F
        s2r = lo & 0x7F
        end_s = " [end]" if (hi & 0x00040000) else ""
        return (
            f"SOP2 {USE_BANK_NAMES[db]}{dr}, "
            f"{USE_BANK_NAMES[s1b]}{s1r}, "
            f"{USE_BANK_NAMES[s2b]}{s2r}{end_s}"
        )
    if pair == USE_TEX_PASS_O0_PA0:
        return "OR o0, pa0, pa0"
    if (hi & 0xFFFBCFFC) == 0x50800008 and ((hi >> 12) & 3) <= 2:
        op_name = ("AND", "OR", "XOR")[(hi >> 12) & 3]
        db = hi & 3
        s1b = (lo >> 30) & 3
        s2b = (lo >> 28) & 3
        dr = (lo >> 21) & 0x7F
        s1r = (lo >> 7) & 0x7F
        s2r = lo & 0x7F
        end_s = " [end]" if (hi & 0x00040000) else ""
        return (
            f"{op_name} {USE_BANK_NAMES[db]}{dr}, "
            f"{USE_BANK_NAMES[s1b]}{s1r}, "
            f"{USE_BANK_NAMES[s2b]}{s2r}{end_s}"
        )
    if (hi & 0xFFFBFFFC) in (0x08800000, 0x10800000):
        op_name = "FMUL" if (hi & 0xFF000000) == 0x08000000 else "FADD"
        db = hi & 3
        s1b = (lo >> 30) & 3
        s2b = (lo >> 28) & 3
        dr = (lo >> 21) & 0x7F
        s1r = (lo >> 7) & 0x7F
        s2r = lo & 0x7F
        end_s = " [end]" if (hi & 0x00040000) else ""
        return (
            f"{op_name} {USE_BANK_NAMES[db]}{dr}, "
            f"{USE_BANK_NAMES[s1b]}{s1r}, "
            f"{USE_BANK_NAMES[s2b]}{s2r}{end_s}"
        )
    if (hi & 0xFFFBFFCC) == 0x00800000:
        db = hi & 3
        s0b = (hi >> 4) & 3
        s1b = (lo >> 30) & 3
        s2b = (lo >> 28) & 3
        dr = (lo >> 21) & 0x7F
        s0r = (lo >> 14) & 0x7F
        s1r = (lo >> 7) & 0x7F
        s2r = lo & 0x7F
        end_s = " [end]" if (hi & 0x00040000) else ""
        return (
            f"FMAD {USE_BANK_NAMES[db]}{dr}, "
            f"{USE_BANK_NAMES[s0b]}{s0r}, "
            f"{USE_BANK_NAMES[s1b]}{s1r}, "
            f"{USE_BANK_NAMES[s2b]}{s2r}{end_s}"
        )
    if (hi & 0xFF000000) == 0xFC000000:
        reg = (lo >> 21) & 0x7F
        imm = (lo & 0x001FFFFF) | (((hi >> 4) & 0x1F) << 21) | (((hi >> 12) & 0x3F) << 26)
        flags = hi & 0x00FFFFFF
        extra = ""
        if (flags & 0x00040001) == 0x00040001:
            extra = " [skipinv end]"
            dst = f"o{reg}"
        else:
            dst = f"r{reg}"
        return f"LIMM {dst}, 0x{imm:08x}{extra}"
    if (hi & 0xFFFF0000) == 0xF02A0000 and (lo & 0x80000000):
        base = (lo >> 14) & 0x7F
        off = (lo >> 7) & 0x7F
        data = lo & 0x7F
        return f"ST [r{base}+{off}*4], r{data}"
    if lo == 0xA0000000 and (hi & 0xFFFF0FFF) == 0x28A10001:
        cnt = ((hi >> 12) & 0xF) + 1
        return f"MOV o0, pa0 (repeat={cnt})"
    if pair == (0xA0200000, 0xFB275000):
        return "EMIT vertex"
    if pair == (0xA0200100, 0xFB2F4000):
        return "EMIT end"
    if pair == (0xA0200580, 0xFB2F4000):
        return "EMIT state"
    return f"RAW 0x{lo:08x} 0x{hi:08x}"


def disasm_use(words: Sequence[int]) -> List[str]:
    if len(words) % 2 != 0:
        raise ValueError("USSE word stream must have even length")
    return [
        f"{i // 2:02d}: 0x{words[i]:08x} 0x{words[i + 1]:08x}  {disasm_use_inst(words[i], words[i + 1])}"
        for i in range(0, len(words), 2)
    ]


def disasm_pds_inst(word: int) -> str:
    word &= U32_MASK
    if word == PDS_INST_HALT:
        return "HALT"
    if word == PDS_INST_TSTZ_P0:
        return "TSTZ DS1[0x30], p0"
    if word == PDS_INST_DOUTI:
        return "DOUTI"
    if word == PDS_INST_DOUTT:
        return "DOUTT"
    if (word & 0xFF03FFFF) == PDS_INST_DOUTU:
        pair = (word >> 18) & 0x3F
        return f"DOUTU DS0[{2 * pair}:{2 * pair + 1}], DS1[0]"
    if (word & 0xFFFFF000) == PDS_INST_BRA_BASE:
        return f"BRA p0, #{word & 0xFFF}"
    if (word & 0xFF0001FF) == PDS_INST_AND_BASE:
        src = (word >> 16) & 0xFF
        w = ((word >> 9) & 0x7F) // 2
        sname = {PDS_SRC_IN0: "in0", PDS_SRC_IN1: "in1", PDS_SRC_DS0_0: "ds0[0]"}.get(
            src, f"src(0x{src:02x})"
        )
        return f"AND {sname}, DS1[{w}], DS1[0x30]"
    return f"RAW 0x{word:08x}"


def disasm_pds(words: Sequence[int]) -> List[str]:
    return [f"{i:02d}: 0x{w:08x}  {disasm_pds_inst(w)}" for i, w in enumerate(words)]


def _dump_shaders() -> None:
    sections: Iterable[Tuple[str, List[Tuple[int, int]]]] = (
        ("vs_pos_only (TA vertex)", list(USE_VS_POS_ONLY)),
        ("vs_flush (TA flush)", list(USE_VS_FLUSH)),
        ("vs_end (TA end)", list(USE_VS_END)),
        ("vs_state (TA state)", list(USE_VS_STATE)),
        ("ps_solid (red)", build_ps_solid(0xFFFF0000)),
        ("ps_blend (50% green)", build_ps_blend(0x8000FF00)),
        ("ps_texture (passthrough)", build_ps_texture()),
        ("eot_64x64_bgra8", build_eot_program(31, 0x0003F03F, 0x00402000)),
    )
    for title, insts in sections:
        print(f"=== {title} ===")
        for line in disasm_use(flatten_use(insts)):
            print(" ", line)
    print("=== pds_stage6_event ===")
    _, insts = build_pds_stage6_event()
    for line in disasm_pds(insts):
        print(" ", line)


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="SGX531 USSE/PDS assembler & disassembler")
    parser.add_argument("--dump-shaders", action="store_true", help="Print minimal VS/PS/EOT/PDS programs")
    parser.add_argument("--disasm-use", nargs=2, metavar=("LO", "HI"), help="Disassemble one 64-bit USSE pair (hex)")
    parser.add_argument("--disasm-pds", metavar="WORD", help="Disassemble one 32-bit PDS word (hex)")
    args = parser.parse_args(argv)

    if args.disasm_use:
        lo = int(args.disasm_use[0], 0)
        hi = int(args.disasm_use[1], 0)
        print(disasm_use_inst(lo, hi))
        return 0
    if args.disasm_pds:
        w = int(args.disasm_pds, 0)
        print(disasm_pds_inst(w))
        return 0
    if args.dump_shaders or len(sys.argv) == 1:
        _dump_shaders()
        return 0
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
