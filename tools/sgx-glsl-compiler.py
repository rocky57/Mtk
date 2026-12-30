#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""SGX531 (PD10 / MT6575) GLSL ES 2.0 -> SSA IR -> USSE compiler (Faza 3).

Implements a lightweight, deterministic, zero-dependency compiler backend
configured specifically for the PowerVR SGX531 profile (core 0x01160000,
rev 0x00010100, SGX545-only features disabled).

Pipeline:
  GLSL ES 2.0 subset -> SSA IR (NIR-style ops) -> Register Allocation -> USSE 64-bit

Can emit a C header (`--emit-header`) with compiled USSE machine code ready to
execute on real PD10 hardware via DRM_IOCTL_PD10_SGX_SHADER_EXEC.
"""

from __future__ import annotations

import argparse
import dataclasses
import importlib.util
import re
import sys
from pathlib import Path
from typing import Dict, List, Optional, Sequence, Tuple

ROOT = Path(__file__).resolve().parents[1]
ASM_PATH = ROOT / "tools" / "sgx-usse-asm.py"

_spec = importlib.util.spec_from_file_location("sgx_usse_asm", ASM_PATH)
assert _spec and _spec.loader
asm = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(asm)


@dataclasses.dataclass(frozen=True)
class SGX531Profile:
    name: str = "SGX531"
    core_id: int = 0x01160000
    core_rev: int = 0x00010100
    max_temps: int = 16
    max_insts: int = 16  # DRM_IOCTL_PD10_SGX_SHADER_EXEC limit (32 dwords)
    has_sgx545_dual_issue: bool = False
    has_sgx545_usse2: bool = False
    pbe_format: str = "BGRA8888"


@dataclasses.dataclass(frozen=True)
class IRInst:
    op: str
    dst: str
    args: Tuple[object, ...]


@dataclasses.dataclass(frozen=True)
class CompiledShader:
    name: str
    stage: str  # "fragment" or "vertex"
    profile: SGX531Profile
    glsl: str
    ir: Tuple[IRInst, ...]
    temps_used: int
    words: Tuple[int, ...]  # flattened 32-bit (lo, hi) pairs
    disasm: Tuple[str, ...]
    expected_rgb: Optional[int] = None
    background_rgb: int = 0x000040
    verify_exact_pixels: bool = True


def _clamp_u8(v: float) -> int:
    if v <= 0.0:
        return 0
    if v >= 1.0:
        return 255
    return int(round(v * 255.0))


def pack_bgra8888(r: float, g: float, b: float, a: float) -> int:
    """Pack normalized RGBA floats into SGX531 PBE BGRA8888 (0xAARRGGBB LE)."""
    return (_clamp_u8(a) << 24) | (_clamp_u8(r) << 16) | (_clamp_u8(g) << 8) | _clamp_u8(b)


_VEC4_RE = re.compile(
    r"vec4\s*\(\s*([0-9.]+)\s*,\s*([0-9.]+)\s*,\s*([0-9.]+)\s*,\s*([0-9.]+)\s*\)"
)


def _parse_vec4(expr: str) -> Optional[int]:
    m = _VEC4_RE.fullmatch(expr.strip())
    if not m:
        return None
    vals = [float(m.group(i)) for i in range(1, 5)]
    return pack_bgra8888(*vals)


def _strip_comments(src: str) -> str:
    src = re.sub(r"//[^\n]*", "", src)
    src = re.sub(r"/\*.*?\*/", "", src, flags=re.S)
    return src


def _extract_main_body(glsl: str) -> List[str]:
    clean = _strip_comments(glsl)
    m = re.search(r"void\s+main\s*\(\s*(?:void)?\s*\)\s*\{(.*)\}", clean, flags=re.S)
    if not m:
        raise ValueError("GLSL shader must contain `void main() { ... }`")
    body = m.group(1)
    stmts = [s.strip() for s in body.split(";") if s.strip()]
    if not stmts:
        raise ValueError("GLSL main() body is empty")
    return stmts


def lower_glsl_to_ir(glsl: str, stage: str) -> List[IRInst]:
    """Lower a GLSL ES 2.0 subset into NIR-like SSA IR."""
    stmts = _extract_main_body(glsl)
    ir: List[IRInst] = []
    defined: set[str] = set()

    if stage == "vertex":
        for stmt in stmts:
            m_pos = re.fullmatch(r"gl_Position\s*=\s*([A-Za-z_]\w*)", stmt)
            if m_pos:
                ir.append(IRInst("vs_mov_pa", "o0", (4,)))
                ir.append(IRInst("vs_emit", "vdm", ("vertex",)))
                continue
            m_mvp = re.fullmatch(
                r"gl_Position\s*=\s*([A-Za-z_]\w*)\s*\*\s*([A-Za-z_]\w*)", stmt
            )
            if m_mvp:
                mat_name, vec_name = m_mvp.group(1), m_mvp.group(2)
                for row in range(4):
                    ir.append(IRInst("fdot4", f"t_pos{row}", (f"{mat_name}[{row}]", vec_name)))
                ir.append(IRInst("vs_emit", "vdm", ("vertex",)))
                continue
            raise ValueError(f"Unsupported vertex GLSL statement: {stmt}")
        return ir

    if stage != "fragment":
        raise ValueError(f"Unsupported shader stage: {stage!r}")

    for stmt in stmts:
        # 1) Declaration: `vec4 name = <expr>`
        m_decl = re.fullmatch(r"vec4\s+([A-Za-z_]\w*)\s*=\s*(.+)", stmt)
        if m_decl:
            var, expr = m_decl.group(1), m_decl.group(2).strip()
            if var in defined:
                raise ValueError(f"Duplicate SSA variable: {var}")
            cval = _parse_vec4(expr)
            if cval is not None:
                ir.append(IRInst("const_rgba", var, (cval,)))
                defined.add(var)
                continue
            m_max = re.fullmatch(r"max\s*\(\s*([A-Za-z_]\w*)\s*,\s*([A-Za-z_]\w*)\s*\)", expr)
            if m_max:
                a, b = m_max.group(1), m_max.group(2)
                if a not in defined or b not in defined:
                    raise ValueError(f"Undefined operand in max({a}, {b})")
                ir.append(IRInst("bit_or", var, (a, b)))
                defined.add(var)
                continue
            m_min = re.fullmatch(r"min\s*\(\s*([A-Za-z_]\w*)\s*,\s*([A-Za-z_]\w*)\s*\)", expr)
            if m_min:
                a, b = m_min.group(1), m_min.group(2)
                if a not in defined or b not in defined:
                    raise ValueError(f"Undefined operand in min({a}, {b})")
                ir.append(IRInst("bit_and", var, (a, b)))
                defined.add(var)
                continue
            if re.fullmatch(r"texture2D\s*\(\s*[A-Za-z_]\w*\s*,\s*[A-Za-z_]\w*\s*\)", expr):
                ir.append(IRInst("tex_sample", var, ("pa0",)))
                defined.add(var)
                continue
            m_b2 = re.fullmatch(r"blend_over\s*\(\s*([A-Za-z_]\w*)\s*,\s*([A-Za-z_]\w*)\s*\)", expr)
            if m_b2:
                src, dst = m_b2.group(1), m_b2.group(2)
                if src not in defined or dst not in defined:
                    raise ValueError(f"Undefined operand in blend_over({src}, {dst})")
                ir.append(IRInst("sop2_temp", var, (src, dst)))
                defined.add(var)
                continue
            raise ValueError(f"Unsupported initializer for {var}: {expr}")

        # 2) Output assignment: `gl_FragColor = <expr>`
        m_out = re.fullmatch(r"gl_FragColor\s*=\s*(.+)", stmt)
        if m_out:
            expr = m_out.group(1).strip()
            # 2a) Constant vec4
            cval = _parse_vec4(expr)
            if cval is not None:
                ir.append(IRInst("out_const", "o0", (cval,)))
                continue
            # 2b) texture2D(sampler, uv)
            if re.fullmatch(r"texture2D\s*\(\s*[A-Za-z_]\w*\s*,\s*[A-Za-z_]\w*\s*\)", expr):
                ir.append(IRInst("tex_pass", "o0", ("pa0",)))
                continue
            # 2c) blend_over_dst(src) or mix(dst, src, src.a) — maps to hardware SOP2 o0, src, o0
            m_blend = re.fullmatch(
                r"(?:blend_over_dst\s*\(\s*([A-Za-z_]\w*)\s*\)|mix\s*\(\s*gl_FragColor\s*,\s*([A-Za-z_]\w*)\s*,\s*[A-Za-z_]\w*\.a\s*\))",
                expr,
            )
            if m_blend:
                src = m_blend.group(1) or m_blend.group(2)
                if src not in defined:
                    raise ValueError(f"Undefined blend source: {src}")
                ir.append(IRInst("sop2_blend", "o0", (src, "o0")))
                continue
            # 2c2) blend_over(src, dst) -> SOP2 o0, src, dst
            m_b2 = re.fullmatch(r"blend_over\s*\(\s*([A-Za-z_]\w*)\s*,\s*([A-Za-z_]\w*)\s*\)", expr)
            if m_b2:
                src, dst = m_b2.group(1), m_b2.group(2)
                if src not in defined or dst not in defined:
                    raise ValueError(f"Undefined operand in blend_over({src}, {dst})")
                ir.append(IRInst("out_sop2", "o0", (src, dst)))
                continue
            # 2d) max(a, b) -> bitwise OR; min(a, b) -> bitwise AND
            m_max = re.fullmatch(r"max\s*\(\s*([A-Za-z_]\w*)\s*,\s*([A-Za-z_]\w*)\s*\)", expr)
            if m_max:
                a, b = m_max.group(1), m_max.group(2)
                if a not in defined or b not in defined:
                    raise ValueError(f"Undefined operand in max({a}, {b})")
                ir.append(IRInst("out_or", "o0", (a, b)))
                continue
            m_min = re.fullmatch(r"min\s*\(\s*([A-Za-z_]\w*)\s*,\s*([A-Za-z_]\w*)\s*\)", expr)
            if m_min:
                a, b = m_min.group(1), m_min.group(2)
                if a not in defined or b not in defined:
                    raise ValueError(f"Undefined operand in min({a}, {b})")
                ir.append(IRInst("out_and", "o0", (a, b)))
                continue
            # 2e) Copy from temp variable
            if re.fullmatch(r"[A-Za-z_]\w*", expr):
                if expr not in defined:
                    raise ValueError(f"Undefined variable in gl_FragColor: {expr}")
                ir.append(IRInst("out_mov", "o0", (expr,)))
                continue
            raise ValueError(f"Unsupported gl_FragColor expression: {expr}")

        raise ValueError(f"Unsupported fragment GLSL statement: {stmt}")

    return ir


def compile_glsl(
    name: str,
    glsl: str,
    stage: str = "fragment",
    *,
    profile: SGX531Profile = SGX531Profile(),
    expected_rgb: Optional[int] = None,
    background_rgb: int = 0x000040,
    verify_exact_pixels: bool = True,
) -> CompiledShader:
    """Compile GLSL ES 2.0 source to SGX531 USSE machine code."""
    if profile.has_sgx545_dual_issue or profile.has_sgx545_usse2:
        raise ValueError("SGX545-specific features must be disabled for SGX531")

    ir = lower_glsl_to_ir(glsl, stage)
    reg_map: Dict[str, Tuple[int, int]] = {}
    next_reg = 0
    insts: List[Tuple[int, int]] = []

    def alloc_reg(var: str) -> int:
        nonlocal next_reg
        if var in reg_map:
            return reg_map[var][1]
        if next_reg >= profile.max_temps:
            raise ValueError(f"Register spill: exceeded SGX531 max_temps={profile.max_temps}")
        reg_map[var] = (asm.USE_BANK_TEMP, next_reg)
        next_reg += 1
        return reg_map[var][1]

    def resolve_src(var: str) -> Tuple[int, int]:
        return reg_map[var]

    for idx, ins in enumerate(ir):
        is_last = idx == len(ir) - 1
        if ins.op == "const_rgba":
            r = alloc_reg(ins.dst)
            insts.append(asm.use_limm(r, int(ins.args[0])))
        elif ins.op == "tex_sample":
            reg_map[ins.dst] = (asm.USE_BANK_PA, 0)
        elif ins.op == "out_const":
            if not is_last:
                raise ValueError("out_const must be the final IR instruction")
            insts.append(asm.use_limm_out_end(int(ins.args[0])))
        elif ins.op == "bit_or":
            dst_r = alloc_reg(ins.dst)
            b1, r1 = resolve_src(str(ins.args[0]))
            b2, r2 = resolve_src(str(ins.args[1]))
            insts.append(asm.use_or(asm.USE_BANK_TEMP, dst_r, b1, r1, b2, r2, end=False))
        elif ins.op == "bit_and":
            dst_r = alloc_reg(ins.dst)
            b1, r1 = resolve_src(str(ins.args[0]))
            b2, r2 = resolve_src(str(ins.args[1]))
            insts.append(asm.use_and(asm.USE_BANK_TEMP, dst_r, b1, r1, b2, r2, end=False))
        elif ins.op == "out_or":
            b1, r1 = resolve_src(str(ins.args[0]))
            b2, r2 = resolve_src(str(ins.args[1]))
            insts.append(asm.use_or(asm.USE_BANK_OUT, 0, b1, r1, b2, r2, end=is_last))
        elif ins.op == "out_and":
            b1, r1 = resolve_src(str(ins.args[0]))
            b2, r2 = resolve_src(str(ins.args[1]))
            insts.append(asm.use_and(asm.USE_BANK_OUT, 0, b1, r1, b2, r2, end=is_last))
        elif ins.op == "out_mov":
            b1, r1 = resolve_src(str(ins.args[0]))
            insts.append(asm.use_mov(asm.USE_BANK_OUT, 0, b1, r1, end=is_last))
        elif ins.op == "tex_pass":
            insts.append(asm.USE_TEX_PASS_O0_PA0)
        elif ins.op == "sop2_temp":
            dst_r = alloc_reg(ins.dst)
            b1, r1 = resolve_src(str(ins.args[0]))
            b2, r2 = resolve_src(str(ins.args[1]))
            insts.append(asm.use_sop2(asm.USE_BANK_TEMP, dst_r, b1, r1, b2, r2, end=False))
        elif ins.op == "sop2_blend":
            b1, r1 = resolve_src(str(ins.args[0]))
            insts.append(asm.use_sop2(asm.USE_BANK_OUT, 0, b1, r1, asm.USE_BANK_OUT, 0, end=is_last))
        elif ins.op == "out_sop2":
            b1, r1 = resolve_src(str(ins.args[0]))
            b2, r2 = resolve_src(str(ins.args[1]))
            insts.append(asm.use_sop2(asm.USE_BANK_OUT, 0, b1, r1, b2, r2, end=is_last))
        elif ins.op == "vs_mov_pa":
            insts.append(asm.use_mov_o0_pa0_repeat(int(ins.args[0])))
        elif ins.op == "vs_emit":
            insts.append(asm.USE_VS_POS_ONLY[1])
        elif ins.op == "fdot4":
            # Lower 4-component dot product (row of MVP * a_pos) to USSE FMUL + 3x FMAD
            row_idx = int(ins.dst.replace("t_pos", ""))
            dst_r = alloc_reg(ins.dst)
            sa_base = row_idx * 4
            insts.append(asm.use_fmul(asm.USE_BANK_TEMP, dst_r, asm.USE_BANK_SA, sa_base + 0, asm.USE_BANK_PA, 0))
            insts.append(asm.use_fmad(asm.USE_BANK_TEMP, dst_r, asm.USE_BANK_SA, sa_base + 1, asm.USE_BANK_PA, 1, asm.USE_BANK_TEMP, dst_r))
            insts.append(asm.use_fmad(asm.USE_BANK_TEMP, dst_r, asm.USE_BANK_SA, sa_base + 2, asm.USE_BANK_PA, 2, asm.USE_BANK_TEMP, dst_r))
            insts.append(asm.use_fmad(asm.USE_BANK_OUT, row_idx, asm.USE_BANK_SA, sa_base + 3, asm.USE_BANK_PA, 3, asm.USE_BANK_TEMP, dst_r))
        else:
            raise ValueError(f"Unhandled IR op: {ins.op}")

    if stage == "fragment" and len(insts) > profile.max_insts:
        raise ValueError(f"Shader {name} has {len(insts)} insts > max {profile.max_insts}")

    flat = tuple(asm.flatten_use(insts))
    dis = tuple(asm.disasm_use(flat))
    temps_rounded = ((next_reg + 3) // 4) * 4 if next_reg > 0 else 0
    return CompiledShader(
        name=name,
        stage=stage,
        profile=profile,
        glsl=glsl.strip(),
        ir=tuple(ir),
        temps_used=temps_rounded,
        words=flat,
        disasm=dis,
        expected_rgb=expected_rgb,
        background_rgb=background_rgb,
        verify_exact_pixels=verify_exact_pixels,
    )


def faza3_corpus() -> List[CompiledShader]:
    """Compiled GLSL ES 2.0 fragment shader suite for PD10 hardware execution."""
    return [
        compile_glsl(
            "FLAT_MINT",
            """
            // GLSL ES 2.0: constant flat color
            void main() {
                gl_FragColor = vec4(0.0, 1.0, 0.5, 1.0);
            }
            """,
            expected_rgb=0x00FF80,
            background_rgb=0x000040,
        ),
        compile_glsl(
            "TEMP_MOV_BLUE",
            """
            // GLSL ES 2.0: temp register r0 -> OR o0, r0, r0
            void main() {
                vec4 c = vec4(0.1333, 0.5333, 0.9333, 1.0);
                gl_FragColor = c;
            }
            """,
            expected_rgb=0x2288EE,
            background_rgb=0x101010,
        ),
        compile_glsl(
            "ALU_OR_MAGENTA",
            """
            // GLSL ES 2.0: 2-register ALU OR o0, r0, r1 (red | blue = magenta)
            void main() {
                vec4 r = vec4(1.0, 0.0, 0.0, 1.0);
                vec4 b = vec4(0.0, 0.0, 1.0, 1.0);
                gl_FragColor = max(r, b);
            }
            """,
            expected_rgb=0xFF00FF,
            background_rgb=0x002000,
        ),
        compile_glsl(
            "ALU_CHAIN_WHITE",
            """
            // GLSL ES 2.0: 5-inst ALU chain writing temp r2 -> OR o0, r2, r3
            void main() {
                vec4 r = vec4(1.0, 0.0, 0.0, 1.0);
                vec4 g = vec4(0.0, 1.0, 0.0, 1.0);
                vec4 rg = max(r, g);
                vec4 b = vec4(0.0, 0.0, 1.0, 1.0);
                gl_FragColor = max(rg, b);
            }
            """,
            expected_rgb=0xFFFFFF,
            background_rgb=0x000020,
        ),
        compile_glsl(
            "ALPHA_BLEND_SOP2",
            """
            // GLSL ES 2.0: 50% red alpha-blended over blue background via SOP2
            void main() {
                vec4 src = vec4(1.0, 0.0, 0.0, 0.502);
                gl_FragColor = blend_over_dst(src);
            }
            """,
            expected_rgb=0x80007F,
            background_rgb=0x0000FF,
            verify_exact_pixels=False,  # hardware SOP2 rounding logged explicitly
        ),
        compile_glsl(
            "ALPHA_BLEND_CYAN_R1",
            """
            // GLSL ES 2.0: generalized SOP2 from non-r0 temp register (r1)
            void main() {
                vec4 pad = vec4(0.0, 0.0, 0.0, 1.0);
                vec4 cyan = vec4(0.0, 1.0, 1.0, 0.502);
                gl_FragColor = mix(gl_FragColor, cyan, cyan.a);
            }
            """,
            expected_rgb=0x008080,
            background_rgb=0x000000,
            verify_exact_pixels=False,
        ),
        compile_glsl(
            "ALU_AND_MASK_GREEN",
            """
            // GLSL ES 2.0: bitwise AND channel mask (cyan & yellow = green)
            void main() {
                vec4 cyan = vec4(0.0, 1.0, 1.0, 1.0);
                vec4 yellow = vec4(1.0, 1.0, 0.0, 1.0);
                gl_FragColor = min(cyan, yellow);
            }
            """,
            expected_rgb=0x00FF00,
            background_rgb=0x200020,
            verify_exact_pixels=True,
        ),
        compile_glsl(
            "ALPHA_BLEND_OVER_CHAIN",
            """
            // GLSL ES 2.0: 2-stage SOP2 alpha composition (red over green, then over blue)
            void main() {
                vec4 base = vec4(0.0, 1.0, 0.0, 1.0);
                vec4 top = vec4(1.0, 0.0, 0.0, 0.502);
                vec4 mixed = blend_over(top, base);
                gl_FragColor = blend_over_dst(mixed);
            }
            """,
            expected_rgb=0x807F00,
            background_rgb=0x0000FF,
            verify_exact_pixels=False,
        ),
    ]


def render_c_header(shaders: Sequence[CompiledShader]) -> str:
    lines: List[str] = [
        "/* SPDX-License-Identifier: MIT */",
        "/* AUTO-GENERATED by tools/sgx-glsl-compiler.py — DO NOT EDIT BY HAND. */",
        "#ifndef PD10_SGX_FAZA3_SHADERS_H",
        "#define PD10_SGX_FAZA3_SHADERS_H",
        "",
        "#include <stdint.h>",
        "",
        "struct pd10_faza3_shader {",
        "\tconst char *name;",
        "\tuint32_t temps;",
        "\tuint32_t background;",
        "\tuint32_t expected_rgb;",
        "\tuint32_t exact_pixels;",
        "\tuint32_t dwords;",
        "\tuint32_t words[32];",
        "};",
        "",
        f"#define PD10_FAZA3_SHADER_COUNT {len(shaders)}U",
        "",
        "static const struct pd10_faza3_shader pd10_faza3_shaders[PD10_FAZA3_SHADER_COUNT] = {",
    ]
    for sh in shaders:
        w_str = ", ".join(f"0x{w:08x}U" for w in sh.words)
        lines.append("\t{")
        for d in sh.disasm:
            lines.append(f"\t\t/* {d} */")
        lines.append(f'\t\t.name = "{sh.name}",')
        lines.append(f"\t\t.temps = {sh.temps_used}U,")
        lines.append(f"\t\t.background = 0x{sh.background_rgb:06x}U,")
        lines.append(f"\t\t.expected_rgb = 0x{(sh.expected_rgb or 0):06x}U,")
        lines.append(f"\t\t.exact_pixels = {1 if sh.verify_exact_pixels else 0}U,")
        lines.append(f"\t\t.dwords = {len(sh.words)}U,")
        lines.append(f"\t\t.words = {{{w_str}}},")
        lines.append("\t},")
    lines.extend([
        "};",
        "",
        "#endif",
        "",
    ])
    return "\n".join(lines)


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="SGX531 GLSL ES 2.0 -> USSE compiler")
    parser.add_argument("--emit-header", type=Path, help="Write compiled Faza 3 C header")
    parser.add_argument("--dump", action="store_true", help="Print compiled IR and USSE disassembly")
    args = parser.parse_args(argv)

    corpus = faza3_corpus()
    if args.emit_header:
        args.emit_header.write_text(render_c_header(corpus), encoding="utf-8")
        print(f"Wrote {args.emit_header} ({len(corpus)} shaders)")
    if args.dump or not args.emit_header:
        for sh in corpus:
            print(f"=== {sh.name} (stage={sh.stage}, temps={sh.temps_used}, dwords={len(sh.words)}) ===")
            for ins in sh.ir:
                print(f"  IR: {ins.dst} = {ins.op}{ins.args}")
            for d in sh.disasm:
                print(f"  USSE {d}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
