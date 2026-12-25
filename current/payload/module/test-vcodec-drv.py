#!/usr/bin/env python3
"""Host regression tests for dormant MT6575 Vcodec + LARB2 M4U + HW-JPEG driver & policy."""
import os
import re
import shlex
import subprocess
import tempfile
from pathlib import Path

P = Path(__file__).resolve().parent
PAYLOAD = P.parent


def test_dormant_isolation() -> None:
    """Ensure pd10-vcodec-drv.c is NOT wired into active boot/build yet."""
    for rel in ('module/Makefile', 'prepare.py', 'init', 'unified.dts'):
        text = (PAYLOAD / rel).read_text(encoding='utf-8')
        assert 'pd10-vcodec-drv' not in text, f'Dormant driver leaked into {rel}'

    drv_src = (P / 'pd10-vcodec-drv.c').read_text(encoding='utf-8')
    code_only = re.sub(r'/\*.*?\*/|//[^\n]*', '', drv_src, flags=re.S)
    assert 'disable_irq_nosync(irq)' in code_only
    assert 'IRQF_NO_AUTOEN' in code_only
    assert 'PD10_M4U_INT_CLR_BIT' in code_only
    assert 'pd10_vcodec_release' in code_only
    assert 'mutex_lock_interruptible(' in code_only
    assert 'LARB3' not in code_only and '0xc20c1000' not in code_only.lower()
    print('PASS: dormant pd10-vcodec-drv.c isolation and safety invariants verified')


def test_m4u_and_jpeg_c_policy() -> None:
    cc = shlex.split(os.environ.get('CC', 'cc'))
    code = r'''
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pd10-vcodec-m4u.h"
#include "pd10-vcodec-uapi.h"

_Static_assert(sizeof(struct pd10_vcodec_info) == 32, "info ABI size");
_Static_assert(sizeof(struct pd10_vcodec_lock_req) == 8, "lock ABI size");
_Static_assert(sizeof(struct pd10_vcodec_wait_req) == 16, "wait ABI size");
_Static_assert(sizeof(struct pd10_vcodec_buf_req) == 16, "buf ABI size");

static size_t make_sof(u8 *out, u8 sof_marker, u16 w, u16 h, u8 comps,
                       const u8 *hv, const u8 *qid)
{
    size_t n = 0;
    out[n++] = 0xff; out[n++] = 0xd8; /* SOI */
    /* APP0 dummy segment */
    out[n++] = 0xff; out[n++] = 0xe0; out[n++] = 0x00; out[n++] = 0x06;
    out[n++] = 'J'; out[n++] = 'F'; out[n++] = 'I'; out[n++] = 'F';
    /* SOF segment */
    u16 seg_len = (u16)(8U + 3U * comps);
    out[n++] = 0xff; out[n++] = sof_marker;
    out[n++] = (u8)(seg_len >> 8); out[n++] = (u8)(seg_len & 0xff);
    out[n++] = 8; /* precision */
    out[n++] = (u8)(h >> 8); out[n++] = (u8)(h & 0xff);
    out[n++] = (u8)(w >> 8); out[n++] = (u8)(w & 0xff);
    out[n++] = comps;
    for (u8 i = 0; i < comps; i++) {
        out[n++] = (u8)(i + 1U);
        out[n++] = hv[i];
        out[n++] = qid[i];
    }
    /* SOS + EOI */
    out[n++] = 0xff; out[n++] = 0xda; out[n++] = 0x00; out[n++] = 0x04;
    out[n++] = 0x00; out[n++] = 0x00;
    out[n++] = 0xff; out[n++] = 0xd9;
    return n;
}

int main(void)
{
    /* 1. Hardware map and port bounds (stock mt6575_m4u.ko). */
    assert(PD10_SMI_LARB0_BASE == 0xc2081000U);
    assert(PD10_SMI_LARB2_BASE == 0xc2083000U);
    assert(PD10_VDEC_BASE == 0xc2084000U);
    assert(PD10_VENC_BASE == 0xc2085000U);
    assert(PD10_JPG_DMA_BASE == 0xc208e000U);
    assert(PD10_JPG_CODEC_BASE == 0xc209b000U);
    assert(PD10_M4U_PT_BASE == 0x0800U);
    assert(PD10_M4U_INT_CLR == 0x0a20U && PD10_M4U_INT_CLR_BIT == 0x1000U);
    assert(pd10_m4u_larb_port_count(0) == 14U);
    assert(pd10_m4u_larb_port_count(1) == 13U);
    assert(pd10_m4u_larb_port_count(2) == 6U);
    assert(pd10_m4u_larb_port_count(3) == 3U);
    assert(pd10_m4u_larb_port_count(4) == 0U);
    assert(pd10_m4u_port_valid(2, 5) && !pd10_m4u_port_valid(2, 6));
    assert(pd10_m4u_port_valid(0, 13) && !pd10_m4u_port_valid(0, 14));

    /* 2. Alignment & descriptor guards. */
    assert(pd10_m4u_pt_aligned(0x03b80000ULL));
    assert(!pd10_m4u_pt_aligned(0ULL));
    assert(!pd10_m4u_pt_aligned(0x03b80010ULL));
    assert(!pd10_m4u_pt_aligned(0x100000000ULL));
    assert(pd10_m4u_protect_pa_aligned(0x03b80010ULL));
    assert(!pd10_m4u_protect_pa_aligned(0x03b80004ULL));
    assert(pd10_m4u_pte_flags_ok(0x002U));
    assert(pd10_m4u_pte_flags_ok(0x43eU));
    assert(!pd10_m4u_pte_flags_ok(0x001U));
    assert(!pd10_m4u_pte_flags_ok(0x1002U));

    /* 3. Compact 64 MiB M4U page table map/unmap + overlap/bounds/rollback checks. */
    u32 *pt = calloc(PD10_M4U_DEFAULT_ENTRIES, sizeof(u32));
    assert(pt != NULL);
    assert(pd10_m4u_map_pages(pt, PD10_M4U_DEFAULT_APERTURE, 0x00001000ULL, 0x02000000ULL, 0x00010000ULL, 0x43eU) == 0);
    assert(pt[1] == (0x02000000U | 0x43eU));
    assert(pt[16] == (0x0200f000U | 0x43eU));
    /* Overlap rejected without mutating existing entries. */
    assert(pd10_m4u_map_pages(pt, PD10_M4U_DEFAULT_APERTURE, 0x0000f000ULL, 0x03000000ULL, 0x00004000ULL, 0x43eU) == -EEXIST);
    assert(pt[17] == 0U);
    /* Out-of-aperture and unaligned rejected. */
    assert(pd10_m4u_map_pages(pt, PD10_M4U_DEFAULT_APERTURE, PD10_M4U_DEFAULT_APERTURE, 0x03000000ULL, 0x1000ULL, 0x43eU) == -EINVAL);
    assert(pd10_m4u_map_pages(pt, PD10_M4U_DEFAULT_APERTURE, 0x00020100ULL, 0x03000000ULL, 0x1000ULL, 0x43eU) == -EINVAL);
    /* Unmap partial-absent rejected; exact unmap clears cleanly. */
    assert(pd10_m4u_unmap_pages(pt, PD10_M4U_DEFAULT_APERTURE, 0x00001000ULL, 0x00011000ULL) == -ENOENT);
    assert(pt[1] == (0x02000000U | 0x43eU));
    assert(pd10_m4u_unmap_pages(pt, PD10_M4U_DEFAULT_APERTURE, 0x00001000ULL, 0x00010000ULL) == 0);
    assert(pt[1] == 0U && pt[16] == 0U);
    free(pt);

    /* 4. MT6575 HW JPEG baseline SOF0 header parser & geometry tests. */
    u8 jpg[128];
    struct pd10_jpeg_geom g;

    /* 1024x600 YUV420 (2x2, 1x1, 1x1) -> 64x38 MCUs = 1024x608 aligned. */
    const u8 hv420[3] = { 0x22, 0x11, 0x11 }, q3[3] = { 0, 1, 1 };
    size_t n = make_sof(jpg, 0xc0, 1024, 600, 3, hv420, q3);
    assert(pd10_jpeg_header_parse(jpg, n, &g) == 0);
    assert(g.format == PD10_JPEG_FMT_YUV420);
    assert(g.mcu_per_row == 64U && g.mcu_rows == 38U && g.total_mcu == 2432U);
    assert(g.aligned_w == 1024U && g.aligned_h == 608U);
    assert(g.y_buf_bytes == 1024U * 608U && g.uv_buf_bytes == 512U * 304U);

    /* 100x75 YUV422H (2x1) -> aligned 112x80. */
    const u8 hv422[3] = { 0x21, 0x11, 0x11 };
    n = make_sof(jpg, 0xc0, 100, 75, 3, hv422, q3);
    assert(pd10_jpeg_header_parse(jpg, n, &g) == 0);
    assert(g.format == PD10_JPEG_FMT_YUV422H && g.aligned_w == 112U && g.aligned_h == 80U);

    /* 640x480 grayscale (1x1). */
    const u8 hv1[1] = { 0x11 }, q1[1] = { 0 };
    n = make_sof(jpg, 0xc0, 640, 480, 1, hv1, q1);
    assert(pd10_jpeg_header_parse(jpg, n, &g) == 0);
    assert(g.format == PD10_JPEG_FMT_GRAY && g.uv_buf_bytes == 0U);

    /* Reject progressive SOF2 (0xC2), oversize (>4096), 4-comp CMYK, bad sampling (4x4), truncated. */
    n = make_sof(jpg, 0xc2, 1024, 600, 3, hv420, q3);
    assert(pd10_jpeg_header_parse(jpg, n, &g) == -EOPNOTSUPP);
    n = make_sof(jpg, 0xc0, 5000, 600, 3, hv420, q3);
    assert(pd10_jpeg_header_parse(jpg, n, &g) == -EOPNOTSUPP);
    const u8 hv4[4] = { 0x11, 0x11, 0x11, 0x11 }, q4[4] = { 0, 1, 1, 1 };
    n = make_sof(jpg, 0xc0, 640, 480, 4, hv4, q4);
    assert(pd10_jpeg_header_parse(jpg, n, &g) == -EOPNOTSUPP);
    const u8 hvbad[3] = { 0x44, 0x11, 0x11 };
    n = make_sof(jpg, 0xc0, 640, 480, 3, hvbad, q3);
    assert(pd10_jpeg_header_parse(jpg, n, &g) == -EOPNOTSUPP);
    assert(pd10_jpeg_header_parse(jpg, 8, &g) == -EINVAL);
    return 0;
}
'''
    with tempfile.TemporaryDirectory(prefix='pd10-vcodec-drv-') as td:
        t = Path(td)
        src = t / 'test.c'
        exe = t / 'test'
        src.write_text(code, encoding='utf-8')
        subprocess.run([*cc, '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-I', str(P), str(src), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
    print('PASS: MT6575 LARB2/M4U page-table policy, UAPI ABI sizes, and HW-JPEG SOF0 parser verified')


if __name__ == '__main__':
    test_dormant_isolation()
    test_m4u_and_jpeg_c_policy()
