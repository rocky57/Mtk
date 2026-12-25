#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Host regression tests for Faza 4 EGL 1.4 + OpenGL ES 2.0 runtime.

Verifies:
  1. Unmodified current/payload/gpu/pd10-egl-smoke.c compiles & links cleanly
     against our Faza 4 headers (include/EGL/egl.h, include/GLES2/gl2.h) and
     pd10-sgx-gles2.c with -std=c99 -Wall -Wextra -Werror.
  2. Unit tests for NDC->screen conversion, winding normalization, GLSL shader
     attribute/uniform parsing, and VBO/shader/program state machine.
"""

from __future__ import annotations

import os
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
GPU_DIR = ROOT / "current" / "payload" / "gpu"

UNIT_HARNESS = r'''
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "pd10-sgx-gles2.c"

int main(void)
{
	/* Verify renderer identity */
	const char *r = (const char *)glGetString(GL_RENDERER);
	assert(r && strstr(r, "SGX531"));

	/* Verify NDC -> pixel mapping for 64x64 */
	assert(ndc_to_px(-1.0f, 64) == 0);
	assert(ndc_to_px(1.0f, 64) == 64);
	assert(ndc_to_px(0.0f, 64) == 32);
	assert(ndc_to_px(2.0f * 8.0f / 64.0f - 1.0f, 64) == 8);
	assert(ndc_to_px(2.0f * 48.0f / 64.0f - 1.0f, 64) == 48);

	/* Verify surface BO sizing matches pd10_layout() */
	assert(surface_bo_bytes(64, 64) == 64 * 64 * 4 + 4096);
	assert(surface_bo_bytes(1024, 600) == 1024 * 608 * 4 + 4096);

	/* Verify shader/program compile + link + location resolution */
	const char *vs_s = "attribute vec2 pos; void main(){ gl_Position=vec4(pos,0.0,1.0); }";
	const char *fs_s = "precision mediump float; uniform vec4 rgba; void main(){ gl_FragColor=rgba; }";
	GLuint vs = glCreateShader(GL_VERTEX_SHADER);
	GLuint fs = glCreateShader(GL_FRAGMENT_SHADER);
	GLint ok = 0;
	glShaderSource(vs, 1, &vs_s, NULL);
	glCompileShader(vs);
	glGetShaderiv(vs, GL_COMPILE_STATUS, &ok);
	assert(ok == GL_TRUE);
	glShaderSource(fs, 1, &fs_s, NULL);
	glCompileShader(fs);
	glGetShaderiv(fs, GL_COMPILE_STATUS, &ok);
	assert(ok == GL_TRUE);

	GLuint prog = glCreateProgram();
	glAttachShader(prog, vs);
	glAttachShader(prog, fs);
	glLinkProgram(prog);
	glGetProgramiv(prog, GL_LINK_STATUS, &ok);
	assert(ok == GL_TRUE);
	glUseProgram(prog);
	assert(glGetAttribLocation(prog, "pos") == 0);
	assert(glGetAttribLocation(prog, "nope") == -1);
	assert(glGetUniformLocation(prog, "rgba") == 0);
	assert(glGetUniformLocation(prog, "nope") == -1);
	glUniform4f(0, 1.0f, 0.5f, 0.0f, 1.0f);
	assert(pack_rgb24(g_programs[prog - 1].uniform_rgba) == 0xff8000U);

	/* Verify VBO + IBO lifecycle and primitive topology expansion (Faza 5) */
	GLuint vbo = 0, ibo = 0;
	const GLfloat tri[6] = {-0.5f, -0.5f, 0.5f, -0.5f, -0.5f, 0.5f};
	const GLushort idx_quad[6] = {0, 1, 2, 0, 2, 3};
	uint16_t raw_fan[6] = {0, 1, 2, 3, 4, 5};
	uint16_t out_idx[32];
	glGenBuffers(1, &vbo);
	glGenBuffers(1, &ibo);
	assert(vbo > 0 && ibo > 0 && vbo != ibo);
	glBindBuffer(GL_ARRAY_BUFFER, vbo);
	glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)sizeof tri, tri, GL_STATIC_DRAW);
	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
	glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)sizeof idx_quad, idx_quad, GL_STATIC_DRAW);
	assert(g_buffers[vbo - 1].size == sizeof tri);
	assert(g_buffers[ibo - 1].size == sizeof idx_quad);
	assert(g_bound_ibo == ibo);
	assert(gles2_expand_mode(GL_TRIANGLES, idx_quad, 6, out_idx, 32) == 6);
	assert(gles2_expand_mode(GL_TRIANGLE_STRIP, raw_fan, 4, out_idx, 32) == 6);
	assert(gles2_expand_mode(GL_TRIANGLE_FAN, raw_fan, 6, out_idx, 32) == 12);
	assert(out_idx[0] == 0 && out_idx[1] == 1 && out_idx[2] == 2);
	assert(out_idx[9] == 0 && out_idx[10] == 4 && out_idx[11] == 5);
	glDeleteBuffers(1, &ibo);
	glDeleteBuffers(1, &vbo);
	assert(g_bound_ibo == 0);
	assert(g_buffers[0].used == 0);

	/* Verify Z-buffer state, MVP transform & multi-batch 1024x600 scene (Faza 6) */
	const char *vs3_s = "attribute vec3 pos; uniform mat4 mvp; void main(){ gl_Position=mvp*vec4(pos,1.0); }";
	GLuint vs3 = glCreateShader(GL_VERTEX_SHADER);
	glShaderSource(vs3, 1, &vs3_s, NULL);
	glCompileShader(vs3);
	GLuint p3 = glCreateProgram();
	glAttachShader(p3, vs3);
	glAttachShader(p3, fs);
	glLinkProgram(p3);
	glUseProgram(p3);
	assert(glGetUniformLocation(p3, "mvp") == 1);
	static const GLfloat id4[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
	glUniformMatrix4fv(1, 1, GL_FALSE, id4);
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LESS);
	assert(gles2_current_ispa() == 0x00400000U);
	glDepthFunc(GL_LEQUAL);
	assert(gles2_current_ispa() == 0x00c00000U);
	glDisable(GL_DEPTH_TEST);
	assert(gles2_current_ispa() == 0x01d00000U);
	float v_in[3] = {0.0f, 0.0f, -0.5f}, v_out[3] = {0};
	gles2_transform_vertex(&g_programs[p3 - 1], (const uint8_t *)v_in, 3, 1024, 600, v_out);
	assert(v_out[0] > 511.5f && v_out[0] < 512.5f);
	assert(v_out[1] > 299.5f && v_out[1] < 300.5f);
	assert(v_out[2] > 0.24f && v_out[2] < 0.26f);
	glDeleteProgram(p3);
	glDeleteShader(vs3);

	/* Verify negative shader error handling */
	const char *bad_s = "void not_entry() {}";
	GLuint bad_sh = glCreateShader(GL_FRAGMENT_SHADER);
	glShaderSource(bad_sh, 1, &bad_s, NULL);
	glCompileShader(bad_sh);
	glGetShaderiv(bad_sh, GL_COMPILE_STATUS, &ok);
	assert(ok == GL_FALSE);

	glDeleteShader(bad_sh);
	glDeleteProgram(prog);
	glDeleteShader(vs);
	glDeleteShader(fs);
	assert(glGetError() == GL_NO_ERROR);

	puts("PASS: SGX531 Faza 4 EGL/GLES2 state machine & geometry unit tests");
	return 0;
}
'''


def main() -> int:
    cc = os.environ.get("CC", "cc")
    with tempfile.TemporaryDirectory(prefix="pd10-gles2-") as tmp:
        tmp_path = Path(tmp)

        # 1) Compile unmodified pd10-egl-smoke.c + pd10-sgx-gles2.c
        smoke_bin = tmp_path / "pd10-egl-smoke"
        subprocess.run(
            [
                cc, "-std=c99", "-Wall", "-Wextra", "-Werror",
                "-I", str(GPU_DIR / "include"),
                str(GPU_DIR / "pd10-egl-smoke.c"),
                str(GPU_DIR / "pd10-sgx-gles2.c"),
                "-o", str(smoke_bin),
            ],
            check=True,
        )
        print("PASS: unmodified pd10-egl-smoke.c compiles & links cleanly with Faza 4 EGL/GLES2")

        # 2) Compile & run unit test harness
        unit_c = tmp_path / "unit.c"
        unit_bin = tmp_path / "unit"
        unit_c.write_text(UNIT_HARNESS, encoding="utf-8")
        subprocess.run(
            [
                cc, "-std=c99", "-Wall", "-Wextra", "-Werror",
                "-I", str(GPU_DIR),
                str(unit_c), "-o", str(unit_bin),
            ],
            check=True,
        )
        subprocess.run([str(unit_bin)], check=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
