#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Host regression tests for tools/sgx-glsl-compiler.py (Faza 3)."""

from __future__ import annotations

import importlib.util
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
COMP_PATH = ROOT / "tools" / "sgx-glsl-compiler.py"
HEADER_PATH = ROOT / "current" / "payload" / "gpu" / "sgx-faza3-shaders.h"

spec = importlib.util.spec_from_file_location("sgx_glsl_compiler", COMP_PATH)
assert spec and spec.loader
comp = importlib.util.module_from_spec(spec)
sys.modules[spec.name] = comp
spec.loader.exec_module(comp)


def test_sgx531_profile_rejects_sgx545() -> None:
    bad_p = comp.SGX531Profile(has_sgx545_dual_issue=True)
    try:
        comp.compile_glsl("BAD", "void main() { gl_FragColor = vec4(1.0, 0.0, 0.0, 1.0); }", profile=bad_p)
    except ValueError:
        return
    raise AssertionError("SGX545 profile should be rejected")


def test_fragment_corpus_and_header_sync() -> None:
    corpus = comp.faza3_corpus()
    assert len(corpus) == 8
    by_name = {s.name: s for s in corpus}

    # Verify flat color compiles to 1-inst LIMM [skipinv end]
    assert len(by_name["FLAT_MINT"].words) == 2
    assert by_name["FLAT_MINT"].temps_used == 0

    # Verify multi-register ALU chain compiles to 5 USSE insts using r0..r3
    chain = by_name["ALU_CHAIN_WHITE"]
    assert len(chain.words) == 10
    assert chain.temps_used == 4
    assert "OR r2, r0, r1" in chain.disasm[2]
    assert "OR o0, r2, r3 [end]" in chain.disasm[4]

    # Verify generalized non-r0 SOP2, bitwise AND mask, and 2-stage SOP2 blend chain
    assert "SOP2 o0, r1, o0 [end]" in by_name["ALPHA_BLEND_CYAN_R1"].disasm[-1]
    assert "AND o0, r0, r1 [end]" in by_name["ALU_AND_MASK_GREEN"].disasm[-1]
    assert "SOP2 r2, r1, r0" in by_name["ALPHA_BLEND_OVER_CHAIN"].disasm[2]
    assert "SOP2 o0, r2, o0 [end]" in by_name["ALPHA_BLEND_OVER_CHAIN"].disasm[3]

    # Verify every compiled fragment shader obeys Faza 2 kernel safety rules:
    # even dwords, <= 32, no ST/STR, final inst has END bit (0x00040000)
    for sh in corpus:
        assert 2 <= len(sh.words) <= 32 and len(sh.words) % 2 == 0
        for i in range(0, len(sh.words), 2):
            op7 = sh.words[i + 1] >> 25
            assert op7 not in (0x78, 0x7F), f"forbidden store opcode in {sh.name}"
        assert (sh.words[-1] & 0x00040000) != 0, f"missing END bit in {sh.name}"

    # Verify generated C header is in sync with compiler output
    expected_header = comp.render_c_header(corpus)
    actual_header = HEADER_PATH.read_text(encoding="utf-8")
    assert actual_header == expected_header, "sgx-faza3-shaders.h is out of sync with compiler"


def test_texture_and_vertex_shaders() -> None:
    tex = comp.compile_glsl(
        "TEX_PASS",
        "void main() { gl_FragColor = texture2D(u_tex, v_uv); }",
        stage="fragment",
    )
    assert tex.words == (0xA0000000, 0x50841009)

    tex_blend = comp.compile_glsl(
        "TEX_BLEND",
        """
        void main() {
            vec4 t = texture2D(u_tex, v_uv);
            gl_FragColor = blend_over_dst(t);
        }
        """,
        stage="fragment",
    )
    assert tex_blend.words == (0x90000000, 0x80848ADD)
    assert "SOP2 o0, pa0, o0 [end]" in tex_blend.disasm[0]

    vs = comp.compile_glsl(
        "VS_POS",
        "void main() { gl_Position = a_pos; }",
        stage="vertex",
    )
    assert vs.words == (0xA0000000, 0x28A13001, 0xA0200000, 0xFB275000)

    vs_mvp = comp.compile_glsl(
        "VS_MVP_IR",
        "void main() { gl_Position = u_mvp * a_pos; }",
        stage="vertex",
    )
    assert [ins.op for ins in vs_mvp.ir] == ["fdot4", "fdot4", "fdot4", "fdot4", "vs_emit"]
    assert vs_mvp.temps_used == 4
    assert len(vs_mvp.words) == 34  # 4 * (FMUL + 3x FMAD) + EMIT vertex
    assert "FMUL r0, sa0, pa0" in vs_mvp.disasm[0]
    assert "FMAD o3, sa15, pa3, r3" in vs_mvp.disasm[15]
    assert "EMIT vertex" in vs_mvp.disasm[16]


def test_negative_glsl_cases() -> None:
    bad_cases = [
        ("fragment", "void foo() {}"),
        ("fragment", "void main() {}"),
        ("fragment", "void main() { gl_FragColor = unknown_var; }"),
        ("fragment", "void main() { vec4 a = vec4(1.0,0.0,0.0,1.0); vec4 a = vec4(0.0,1.0,0.0,1.0); gl_FragColor = a; }"),
        ("geometry", "void main() { gl_FragColor = vec4(1.0,0.0,0.0,1.0); }"),
    ]
    for stage, src in bad_cases:
        try:
            comp.compile_glsl("NEG", src, stage=stage)
        except ValueError:
            continue
        raise AssertionError(f"negative case did not fail: stage={stage} src={src!r}")


def main() -> int:
    tests = (
        ("sgx531_profile_rejects_sgx545", test_sgx531_profile_rejects_sgx545),
        ("fragment_corpus_and_header_sync", test_fragment_corpus_and_header_sync),
        ("texture_and_vertex_shaders", test_texture_and_vertex_shaders),
        ("negative_glsl_cases", test_negative_glsl_cases),
    )
    for name, fn in tests:
        fn()
        print(f"PASS: {name}")
    print(f"ALL {len(tests)} SGX531 Faza 3 GLSL compiler tests passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
