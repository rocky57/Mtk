#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Host regression tests for SGX531 Faza 2 (ctx/fence/recovery/shader uAPI)."""

from __future__ import annotations

import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
MOD_DIR = ROOT / "current" / "payload" / "module"
GPU_DIR = ROOT / "current" / "payload" / "gpu"

HARNESS = r'''
#include <assert.h>
#include <stdio.h>
#include "pd10-sgx-faza2.h"
#include "pd10-sgx-uapi.h"

int main(void)
{
	/* Valid 1-inst solid LIMM o0, 0xff00ffff [skipinv end] */
	const uint32_t solid_ok[2] = {0x0000ffffU, 0xfca7f071U};
	/* Valid 2-inst blend (LIMM r0 + SOP2 [end]) */
	const uint32_t blend_ok[4] = {0x0000ff00U, 0xfca20000U, 0x10000000U, 0x80848addU};
	/* Valid 1-inst texture passthrough OR o0, pa0, pa0 [end] */
	const uint32_t tex_ok[2] = {0xa0000000U, 0x50841009U};
	/* Invalid: missing END bit on last inst */
	const uint32_t no_end[2] = {0x0000ff00U, 0xfca20000U};
	/* Invalid: forbidden ST opcode (0xf02a0000) even with END bit */
	const uint32_t bad_st[2] = {0x80004002U, 0xf02e0000U};
	/* Invalid: forbidden STR opcode (0xfe290000) even with END bit */
	const uint32_t bad_str[2] = {0x2000004bU, 0xfe2d0000U};
	/* Valid max-length (32 dwords = 16 instructions) */
	uint32_t max_ok[PD10_SGX_SHADER_MAX_WORDS];
	unsigned i;

	for (i = 0; i < PD10_SGX_SHADER_MAX_WORDS; i += 2) {
		max_ok[i] = 0x00000000U;
		max_ok[i + 1] = (i + 2 == PD10_SGX_SHADER_MAX_WORDS) ? 0xf8040140U : 0xf8000140U;
	}

	assert(pd10_sgx_shader_valid(solid_ok, 2) == 1);
	assert(pd10_sgx_shader_valid(blend_ok, 4) == 1);
	assert(pd10_sgx_shader_valid(tex_ok, 2) == 1);
	assert(pd10_sgx_shader_valid(max_ok, PD10_SGX_SHADER_MAX_WORDS) == 1);

	assert(pd10_sgx_shader_valid(NULL, 2) == 0);
	assert(pd10_sgx_shader_valid(solid_ok, 0) == 0);
	assert(pd10_sgx_shader_valid(solid_ok, 1) == 0);
	assert(pd10_sgx_shader_valid(solid_ok, 3) == 0);
	assert(pd10_sgx_shader_valid(max_ok, PD10_SGX_SHADER_MAX_WORDS + 2) == 0);
	assert(pd10_sgx_shader_valid(no_end, 2) == 0);
	assert(pd10_sgx_shader_valid(bad_st, 2) == 0);
	assert(pd10_sgx_shader_valid(bad_str, 2) == 0);

	/* Fence comparisons including wrap-around */
	assert(pd10_sgx_fence_reached(0, 0) == 1);
	assert(pd10_sgx_fence_reached(5, 0) == 1);
	assert(pd10_sgx_fence_reached(1, 1) == 1);
	assert(pd10_sgx_fence_reached(2, 1) == 1);
	assert(pd10_sgx_fence_reached(1, 2) == 0);
	assert(pd10_sgx_fence_reached(0x00000001U, 0xffffffffU) == 1);
	assert(pd10_sgx_fence_reached(0xffffffffU, 0x00000001U) == 0);

	/* Context slot bounds */
	assert(pd10_sgx_ctx_slot(0) == -1);
	assert(pd10_sgx_ctx_slot(1) == 0);
	assert(pd10_sgx_ctx_slot(PD10_SGX_CTX_MAX) == (int)(PD10_SGX_CTX_MAX - 1));
	assert(pd10_sgx_ctx_slot(PD10_SGX_CTX_MAX + 1) == -1);
	assert(pd10_sgx_ctx_slot(0xffffffffU) == -1);

	/* UAPI ioctl macros compile cleanly */
	assert(DRM_IOCTL_PD10_SGX_CTX_CREATE != DRM_IOCTL_PD10_SGX_CTX_DESTROY);
	assert(DRM_IOCTL_PD10_SGX_WAIT_FENCE != DRM_IOCTL_PD10_SGX_RECOVER);
	assert(DRM_IOCTL_PD10_SGX_SHADER_EXEC != DRM_IOCTL_PD10_SGX_TA_SUBMIT);
	assert(PD10_SGX_SHADER_MAX_DWORDS == PD10_SGX_SHADER_MAX_WORDS);

	puts("PASS: SGX531 Faza 2 policy, fence, context and uAPI checks");
	return 0;
}
'''


def main() -> int:
    cc = os.environ.get("CC", "cc")
    with tempfile.TemporaryDirectory(prefix="pd10-sgx-faza2-") as tmp:
        tmp_path = Path(tmp)
        c_file = tmp_path / "harness.c"
        bin_file = tmp_path / "harness"
        test_bin = tmp_path / "pd10-sgx-test"
        c_file.write_text(HARNESS, encoding="utf-8")

        subprocess.run(
            [cc, "-std=c99", "-Wall", "-Wextra", "-Werror", "-I", str(MOD_DIR), str(c_file), "-o", str(bin_file)],
            check=True,
        )
        subprocess.run([str(bin_file)], check=True)

        # Verify pd10-sgx-test.c compiles cleanly with strict flags on host
        subprocess.run(
            [
                cc, "-std=c99", "-Wall", "-Wextra", "-Werror",
                str(GPU_DIR / "pd10-sgx-test.c"), "-o", str(test_bin),
            ],
            check=True,
        )
        # Run host-only --reference to confirm clean execution without DRM fd
        out = subprocess.run([str(test_bin), "--reference"], check=True, capture_output=True, text=True)
        assert out.stdout.strip(), "empty --reference output"
        print("PASS: pd10-sgx-test.c builds cleanly and --reference passes")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
