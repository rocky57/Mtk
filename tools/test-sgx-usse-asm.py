#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Host regression suite for tools/sgx-usse-asm.py.

Verifies bit-for-bit agreement with the real SGX531 C headers in this repo:
  - current/payload/module/pd10-sgx-policy.h
  - current/payload/module/pd10-sgx-stage6.h
  - current/payload/gpu/sgx-ta.h
"""

from __future__ import annotations

import importlib.util
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
ASM_PATH = ROOT / "tools" / "sgx-usse-asm.py"

spec = importlib.util.spec_from_file_location("sgx_usse_asm", ASM_PATH)
assert spec and spec.loader
asm = importlib.util.module_from_spec(spec)
spec.loader.exec_module(asm)


def read_text(rel: str) -> str:
    return (ROOT / rel).read_text(encoding="utf-8")


def parse_define_u32(src: str, name: str) -> int:
    m = re.search(rf"#define\s+{re.escape(name)}\s+(0x[0-9a-fA-F]+)U?\b", src)
    assert m, f"missing #define {name}"
    return int(m.group(1), 16)


def parse_u32_array(src: str, var_name: str) -> list[int]:
    m = re.search(
        rf"(?:static\s+)?const\s+u(?:int32_t|32)\s+{re.escape(var_name)}\[\]\s*=\s*\{{([^}}]+)\}}",
        src,
        re.S,
    )
    assert m, f"missing array {var_name}"
    return [int(x, 16) for x in re.findall(r"0x[0-9a-fA-F]+", m.group(1))]


def test_policy_header_constants() -> None:
    policy = read_text("current/payload/module/pd10-sgx-policy.h")
    assert asm.PDS_INST_DOUTU == parse_define_u32(policy, "PD10_SGX_PDS_INST_DOUTU")
    assert asm.PDS_INST_HALT == parse_define_u32(policy, "PD10_SGX_PDS_INST_HALT")
    assert asm.USE_NOP_END == (
        parse_define_u32(policy, "PD10_SGX_USE_NOP_END_LO"),
        parse_define_u32(policy, "PD10_SGX_USE_NOP_END_HI"),
    )
    assert asm.USE_IDF_DRC0 == (
        parse_define_u32(policy, "PD10_SGX_USE_IDF_LO"),
        parse_define_u32(policy, "PD10_SGX_USE_IDF_HI"),
    )
    assert asm.USE_WDF_DRC0 == (
        parse_define_u32(policy, "PD10_SGX_USE_WDF_LO"),
        parse_define_u32(policy, "PD10_SGX_USE_WDF_HI"),
    )
    assert asm.USE_STR_EVT_R0 == (
        parse_define_u32(policy, "PD10_SGX_USE_STR_EVT_LO"),
        parse_define_u32(policy, "PD10_SGX_USE_STR_EVT_HI"),
    )
    # Verify LIMM matches stock libsrv_init.so SW event LIMM r0, #0x4000
    assert asm.use_limm(0, 0x4000, flags_hi=0) == (
        parse_define_u32(policy, "PD10_SGX_USE_LIMM_SW_LO"),
        parse_define_u32(policy, "PD10_SGX_USE_LIMM_SW_HI"),
    )
    # Verify ST opcode high word
    _, st_hi = asm.use_st(1, 0, 2)
    assert st_hi == parse_define_u32(policy, "PD10_SGX_USE_ST_HI")
    # Verify USE code base encoder
    assert asm.use_code_base(0x00101000, 0x03000000) == 0x03001010
    assert asm.use_code_base(0x00401000, 0) == 0x00004010


def test_stage6_pds_bit_exact() -> None:
    stage6 = read_text("current/payload/module/pd10-sgx-stage6.h")
    expected_insts = parse_u32_array(stage6, "instructions")
    expected_route = parse_u32_array(stage6, "code")

    data, insts = asm.build_pds_stage6_event()
    assert insts == expected_insts, f"stage6 PDS mismatch:\n  got:  {[hex(x) for x in insts]}\n  want: {[hex(x) for x in expected_insts]}"
    assert len(data) == 16
    assert data[asm.pds_data_word(0, 0)] == (0x01000000 | (0x100 << 4))
    assert data[asm.pds_data_word(1, 0)] == (0x02000000 | (0x080 << 4))

    route = asm.build_pds_route_probe()
    assert route == expected_route, f"route probe mismatch: {route} != {expected_route}"

    # Bit probe both polarities
    bp_set = asm.build_pds_bit_probe(True)
    bp_clr = asm.build_pds_bit_probe(False)
    assert bp_set[:3] == [0xCF820870, 0x8700C100, 0x90000004]
    assert bp_set[3:] == [asm.PDS_INST_DOUTU, asm.PDS_INST_HALT, asm.PDS_INST_HALT]
    assert bp_clr[3:] == [asm.PDS_INST_HALT, asm.PDS_INST_DOUTU, asm.PDS_INST_HALT]

    # Interleaved bank check
    assert asm.pds_data_word(0, 0) == 0
    assert asm.pds_data_word(0, 1) == 1
    assert asm.pds_data_word(1, 0) == 2
    assert asm.pds_data_word(1, 1) == 3
    assert asm.pds_data_word(0, 2) == 4
    assert asm.pds_data_word(1, 2) == 6


def test_stage6_use_and_eot_bit_exact() -> None:
    # Solid fragment shader
    colour = 0xFFFF0000
    ps = asm.build_ps_solid(colour)
    assert len(ps) == 1
    assert asm.disasm_use_inst(*ps[0]) == "LIMM o0, 0xffff0000 [skipinv end]"

    # Blend shader (pd10_material)
    blend = asm.build_ps_blend(0x8000FF00)
    assert blend[1] == (0x10000000, 0x80848ADD)
    assert asm.disasm_use_inst(*blend[1]) == "SOP2 o0, r0, o0"

    # Texture passthrough & textured alpha blend shaders (pd10_material / libsrv_um.so 0x21dbc)
    tex = asm.build_ps_texture()
    assert tex == [(0xA0000000, 0x50841009)]
    assert asm.disasm_use_inst(*tex[0]) == "OR o0, pa0, pa0"
    tex_blend = asm.build_ps_tex_blend()
    assert tex_blend == [(0x90000000, 0x80848ADD)]
    assert asm.disasm_use_inst(*tex_blend[0]) == "SOP2 o0, pa0, o0 [end]"
    assert asm.use_sop2(asm.USE_BANK_OUT, 0, asm.USE_BANK_TEMP, 0, asm.USE_BANK_OUT, 0, end=True) == asm.USE_SOP2_BLEND_O0_R0_O0
    assert asm.disasm_use_inst(*asm.use_and(asm.USE_BANK_OUT, 0, asm.USE_BANK_TEMP, 0, asm.USE_BANK_TEMP, 1, end=True)) == "AND o0, r0, r1 [end]"
    assert asm.disasm_use_inst(*asm.use_xor(asm.USE_BANK_TEMP, 2, asm.USE_BANK_TEMP, 0, asm.USE_BANK_TEMP, 1)) == "XOR r2, r0, r1"
    assert asm.disasm_use_inst(*asm.use_fmul(asm.USE_BANK_TEMP, 0, asm.USE_BANK_SA, 0, asm.USE_BANK_PA, 0)) == "FMUL r0, sa0, pa0"
    assert asm.disasm_use_inst(*asm.use_fmad(asm.USE_BANK_OUT, 0, asm.USE_BANK_SA, 3, asm.USE_BANK_PA, 3, asm.USE_BANK_TEMP, 0)) == "FMAD o0, sa3, pa3, r0"
    # TAG sampler state bit-exact against pd10-sgx-stage6.h
    assert asm.tag_state_words(1024, 600, fmt="BGRA8888", bilinear=False) == (0x001E0090, 0x6C3FF257)
    assert asm.tag_state_words(1024, 600, fmt="RGB565", bilinear=True) == (0x001E1490, 0x653FF257)

    # EOT 64x64 BGRA8888
    eot = asm.build_eot_program(31, 0x0003F03F, 0x00402000)
    assert len(eot) == 7
    assert eot[5] == (0x04210280, 0xFB200000)
    assert eot[6] == (0x01218380, 0xFB240040)
    assert asm.disasm_use_inst(*eot[5]) == "EMITPIX1"
    assert asm.disasm_use_inst(*eot[6]) == "EMITPIX2 BGRA8888 [end]"

    # EOT RGB565 experimental variant
    eot565 = asm.build_eot_program(31, 0x0003F03F, 0x00402000, rgb565=True)
    assert eot565[6] == (0x00218380 | (3 << 22), 0xFB240040)

    # EOT probe marker variant
    eot_probe = asm.build_eot_program(
        31, 0x0003F03F, 0x00402000, probe_marker_va=0x00203400
    )
    assert len(eot_probe) == 12
    assert asm.disasm_use_inst(*eot_probe[2]) == "ST [r1+0*4], r2"
    assert asm.disasm_use_inst(*eot_probe[3]) == "IDF drc0"
    assert asm.disasm_use_inst(*eot_probe[4]) == "WDF drc0"


def test_sgx_ta_vertex_shaders_bit_exact() -> None:
    ta_h = read_text("current/payload/gpu/sgx-ta.h")
    assert asm.flatten_use(asm.USE_VS_POS_ONLY) == parse_u32_array(ta_h, "vertex")
    assert asm.flatten_use(asm.USE_VS_FLUSH) == [0, 0xF8040140]
    assert asm.flatten_use(asm.USE_VS_END) == parse_u32_array(ta_h, "end")
    assert asm.flatten_use(asm.USE_VS_STATE) == parse_u32_array(ta_h, "state")

    # Verify repeat encoder reproduces vertex, end, state MOV instructions
    assert asm.use_mov_o0_pa0_repeat(4) == asm.USE_VS_POS_ONLY[0]
    assert asm.use_mov_o0_pa0_repeat(2) == asm.USE_VS_END[0]
    assert asm.use_mov_o0_pa0_repeat(11) == asm.USE_VS_STATE[0]

    # Disassembly sanity
    assert asm.disasm_use_inst(*asm.USE_VS_POS_ONLY[0]) == "MOV o0, pa0 (repeat=4)"
    assert asm.disasm_use_inst(*asm.USE_VS_POS_ONLY[1]) == "EMIT vertex"
    assert asm.disasm_use_inst(*asm.USE_VS_END[1]) == "EMIT end"
    assert asm.disasm_use_inst(*asm.USE_VS_STATE[1]) == "EMIT state"

    # TA DOUTU helper matches sgx-ta.h ta_doutu()
    for off in (0, 64, 128, 192):
        want = 10 | ((off << 4) & 0x7FF00) | ((off >> 11) & 0xF0)
        assert asm.ta_doutu_word(off) == want


def test_negative_inputs() -> None:
    cases = [
        lambda: asm.use_limm(128, 0),
        lambda: asm.use_limm(-1, 0),
        lambda: asm.use_limm(0, 0x1_0000_0000),
        lambda: asm.use_st(128, 0, 0),
        lambda: asm.use_st(0, 128, 0),
        lambda: asm.use_code_base(0),
        lambda: asm.use_code_base(0x00100080),
        lambda: asm.use_code_base(0x10000000),
        lambda: asm.pds_data_word(2, 0),
        lambda: asm.pds_doutu(64),
        lambda: asm.pds_bra(0x1000),
        lambda: asm.pds_and_ds1(0x82, 2, dst_word=0x31),
        lambda: asm.use_mov_o0_pa0_repeat(0),
        lambda: asm.use_mov_o0_pa0_repeat(17),
        lambda: asm.disasm_use([0x0]),
    ]
    for idx, fn in enumerate(cases):
        try:
            fn()
        except ValueError:
            continue
        raise AssertionError(f"negative case #{idx} did not raise ValueError")


def main() -> int:
    tests = (
        ("policy_header_constants", test_policy_header_constants),
        ("stage6_pds_bit_exact", test_stage6_pds_bit_exact),
        ("stage6_use_and_eot_bit_exact", test_stage6_use_and_eot_bit_exact),
        ("sgx_ta_vertex_shaders_bit_exact", test_sgx_ta_vertex_shaders_bit_exact),
        ("negative_inputs", test_negative_inputs),
    )
    for name, fn in tests:
        fn()
        print(f"PASS: {name}")
    print(f"ALL {len(tests)} SGX531 USSE/PDS tests passed (bit-exact vs C headers).")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
