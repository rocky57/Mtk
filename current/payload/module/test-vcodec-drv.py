#!/usr/bin/env python3
"""Host regression tests for MT6575 Vcodec + LARB0/2 M4U + HW-JPEG driver, policy, and CLI."""
import os
import re
import shlex
import subprocess
import tempfile
from pathlib import Path

P = Path(__file__).resolve().parent
PAYLOAD = P.parent


def test_driver_safety_invariants() -> None:
    """Verify active pd10-vcodec-drv.c locking, IRQ safety, and LARB3 isolation."""
    drv_src = (P / 'pd10-vcodec-drv.c').read_text(encoding='utf-8')
    code_only = re.sub(r'/\*.*?\*/|//[^\n]*', '', drv_src, flags=re.S)
    assert 'disable_irq_nosync(irq)' in code_only
    assert 'IRQF_NO_AUTOEN' in code_only
    assert 'PD10_M4U_INT_CLR_BIT' in code_only
    assert 'PD10_VDEC_INT_ACK' in code_only and 'PD10_VENC_INT_ACK_BIT' in code_only
    assert 'pd10_vcodec_release' in code_only
    assert 'mutex_lock_interruptible(' in code_only
    assert 'dma_mmap_coherent(' in code_only
    assert 'v->bufs[idx].busy' in code_only and 'v->bufs[sidx].busy' in code_only
    assert '((const u16 *)dst_cpu)[i] == 0xf800U' in code_only and 'pix_nz == 256U' in code_only
    assert '0xc200c000U' in code_only
    assert 'LARB3' not in code_only and '0xc20c1000' not in code_only.lower()
    print('PASS: active pd10-vcodec-drv.c safety, locking, mmap, and LARB3 isolation verified')


def test_m4u_and_jpeg_c_policy() -> None:
    cc = shlex.split(os.environ.get('CC', 'cc'))
    code = r'''
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pd10-vcodec-m4u.h"
#include "pd10-vcodec-uapi.h"
#include "../media/pd10-vcodec-mdp.h"

_Static_assert(sizeof(struct pd10_vcodec_info) == 32, "info ABI size");
_Static_assert(sizeof(struct pd10_vcodec_lock_req) == 8, "lock ABI size");
_Static_assert(sizeof(struct pd10_vcodec_wait_req) == 16, "wait ABI size");
_Static_assert(sizeof(struct pd10_vcodec_buf_req) == 16, "buf ABI size");
_Static_assert(sizeof(struct pd10_vcodec_reg_req) == 16, "reg ABI size");
_Static_assert(sizeof(struct pd10_vcodec_jpeg_req) == 32, "jpeg ABI size");
_Static_assert(sizeof(struct pd10_vcodec_sync_req) == 16, "sync ABI size");
_Static_assert(sizeof(struct pd10_vcodec_mdp_req) == 48, "mdp ABI size");
_Static_assert(sizeof(struct pd10_vcodec_mfv_dbk_req) == 40, "mfv dbk ABI size");

static size_t make_sof(u8 *out, u8 sof_marker, u16 w, u16 h, u8 comps,
                       const u8 *hv, const u8 *qid)
{
    size_t n = 0;
    out[n++] = 0xff; out[n++] = 0xd8; /* SOI */
    out[n++] = 0xff; out[n++] = 0xe0; out[n++] = 0x00; out[n++] = 0x06;
    out[n++] = 'J'; out[n++] = 'F'; out[n++] = 'I'; out[n++] = 'F';
    u16 seg_len = (u16)(8U + 3U * comps);
    out[n++] = 0xff; out[n++] = sof_marker;
    out[n++] = (u8)(seg_len >> 8); out[n++] = (u8)(seg_len & 0xff);
    out[n++] = 8;
    out[n++] = (u8)(h >> 8); out[n++] = (u8)(h & 0xff);
    out[n++] = (u8)(w >> 8); out[n++] = (u8)(w & 0xff);
    out[n++] = comps;
    for (u8 i = 0; i < comps; i++) {
        out[n++] = (u8)(i + 1U);
        out[n++] = hv[i];
        out[n++] = qid[i];
    }
    out[n++] = 0xff; out[n++] = 0xda; out[n++] = 0x00; out[n++] = 0x04;
    out[n++] = 0x00; out[n++] = 0x00;
    out[n++] = 0xff; out[n++] = 0xd9;
    return n;
}

int main(void)
{
    /* 1. Hardware map, stock VDEC/VENC IRQ offsets, and port bounds. */
    assert(PD10_SMI_LARB0_BASE == 0xc2081000U);
    assert(PD10_SMI_LARB2_BASE == 0xc2083000U);
    assert(PD10_VDEC_BASE == 0xc2084000U);
    assert(PD10_VENC_BASE == 0xc2085000U);
    assert(PD10_JPG_DMA_BASE == 0xc208e000U);
    assert(PD10_JPG_CODEC_BASE == 0xc209b000U);
    assert(PD10_VDEC_INT_ACK == 0x000cU && PD10_VDEC_INT_STA == 0x0010U);
    assert(PD10_VENC_INT_STA == 0x0078U && PD10_VENC_INT_ACK_BIT == 1U);
    assert(PD10_JPG_DEC_TBLS_ADDR == 0x0004U && PD10_JPG_DEC_TRIG == 0x0040U);
    assert(PD10_JPG_DEC_RST == 0x0044U && PD10_JPG_DEC_INT_STA == 0x0074U);
    assert(PD10_M4U_PT_BASE == 0x0800U);
    assert(PD10_M4U_INT_CLR == 0x0a20U && PD10_M4U_INT_CLR_BIT == 0x1000U);
    assert(pd10_m4u_larb_port_count(0) == 14U);
    assert(pd10_m4u_larb_port_count(1) == 13U);
    assert(pd10_m4u_larb_port_count(2) == 6U);
    assert(pd10_m4u_larb_port_count(3) == 3U);
    assert(pd10_m4u_larb_port_count(4) == 0U);
    assert(pd10_m4u_port_valid(2, 5) && !pd10_m4u_port_valid(2, 6));
    assert(pd10_m4u_port_valid(0, 13) && !pd10_m4u_port_valid(0, 14));

    /* 2. Alignment, descriptor, HW JPEG table/size, and bounded REG_RW guards. */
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

    assert(pd10_jpeg_hw_tbl_aligned(0x159b8000ULL));
    assert(!pd10_jpeg_hw_tbl_aligned(0ULL));
    assert(!pd10_jpeg_hw_tbl_aligned(0x159b8400ULL));
    assert(pd10_jpeg_hw_file_size_reg(152U) == 224U);
    assert(pd10_jpeg_hw_file_size_reg(0U) == 0U);
    assert(pd10_jpeg_hw_file_size_reg(0x80000000U) == 0U);

    assert(pd10_vcodec_reg_offset_ok(0U, 0x0010U));
    assert(pd10_vcodec_reg_offset_ok(1U, 0x0078U));
    assert(pd10_vcodec_reg_offset_ok(2U, 0x0074U));
    assert(!pd10_vcodec_reg_offset_ok(3U, 0x0000U));
    assert(!pd10_vcodec_reg_offset_ok(0U, 0x1000U));
    assert(!pd10_vcodec_reg_offset_ok(0U, 0x0002U));

    u32 samp = 0, ctrl = 0;
    assert(pd10_jpeg_hw_samp_ctrl(PD10_JPEG_FMT_YUV420, &samp, &ctrl) == 0 && samp == 0x0500U);
    assert(pd10_jpeg_hw_samp_ctrl(PD10_JPEG_FMT_GRAY, &samp, &ctrl) == 0 && samp == 0x00aaU && (ctrl & 0x80000000U));
    assert(pd10_jpeg_hw_samp_ctrl(PD10_JPEG_FMT_YUV444, &samp, &ctrl) == 0 && samp == 0x0000U);
    assert(pd10_jpeg_hw_samp_ctrl(PD10_JPEG_FMT_YUV422H, &samp, &ctrl) == 0 && samp == 0x0400U);
    assert(pd10_jpeg_hw_samp_ctrl(PD10_JPEG_FMT_YUV422V, &samp, &ctrl) == 0 && samp == 0x0100U);
    assert(pd10_jpeg_hw_samp_ctrl(PD10_JPEG_FMT_UNKNOWN, &samp, &ctrl) == -EINVAL);

    /* 3. Compact 64 MiB M4U page table map/unmap + overlap/bounds/rollback checks. */
    u32 *pt = calloc(PD10_M4U_DEFAULT_ENTRIES, sizeof(u32));
    assert(pt != NULL);
    assert(pd10_m4u_map_pages(pt, PD10_M4U_DEFAULT_APERTURE, 0x00001000ULL, 0x02000000ULL, 0x00010000ULL, 0x43eU) == 0);
    assert(pt[1] == (0x02000000U | 0x43eU));
    assert(pt[16] == (0x0200f000U | 0x43eU));
    assert(pd10_m4u_map_pages(pt, PD10_M4U_DEFAULT_APERTURE, 0x0000f000ULL, 0x03000000ULL, 0x00004000ULL, 0x43eU) == -EEXIST);
    assert(pt[17] == 0U);
    assert(pd10_m4u_map_pages(pt, PD10_M4U_DEFAULT_APERTURE, PD10_M4U_DEFAULT_APERTURE, 0x03000000ULL, 0x1000ULL, 0x43eU) == -EINVAL);
    assert(pd10_m4u_map_pages(pt, PD10_M4U_DEFAULT_APERTURE, 0x00020100ULL, 0x03000000ULL, 0x1000ULL, 0x43eU) == -EINVAL);
    assert(pd10_m4u_unmap_pages(pt, PD10_M4U_DEFAULT_APERTURE, 0x00001000ULL, 0x00011000ULL) == -ENOENT);
    assert(pt[1] == (0x02000000U | 0x43eU));
    assert(pd10_m4u_unmap_pages(pt, PD10_M4U_DEFAULT_APERTURE, 0x00001000ULL, 0x00010000ULL) == 0);
    assert(pt[1] == 0U && pt[16] == 0U);
    free(pt);

    /* 4. MT6575 HW JPEG baseline SOF0 header parser & geometry tests. */
    u8 jpg[128];
    struct pd10_jpeg_geom g;

    const u8 hv420[3] = { 0x22, 0x11, 0x11 }, q3[3] = { 0, 1, 1 };
    size_t n = make_sof(jpg, 0xc0, 1024, 600, 3, hv420, q3);
    assert(pd10_jpeg_header_parse(jpg, n, &g) == 0);
    assert(g.format == PD10_JPEG_FMT_YUV420);
    assert(g.mcu_per_row == 64U && g.mcu_rows == 38U && g.total_mcu == 2432U);
    assert(g.aligned_w == 1024U && g.aligned_h == 608U);
    assert(g.y_buf_bytes == 1024U * 608U && g.uv_buf_bytes == 512U * 304U);

    const u8 hv422[3] = { 0x21, 0x11, 0x11 };
    n = make_sof(jpg, 0xc0, 100, 75, 3, hv422, q3);
    assert(pd10_jpeg_header_parse(jpg, n, &g) == 0);
    assert(g.format == PD10_JPEG_FMT_YUV422H && g.aligned_w == 112U && g.aligned_h == 80U);

    const u8 hv1[1] = { 0x11 }, q1[1] = { 0 };
    n = make_sof(jpg, 0xc0, 640, 480, 1, hv1, q1);
    assert(pd10_jpeg_header_parse(jpg, n, &g) == 0);
    assert(g.format == PD10_JPEG_FMT_GRAY && g.uv_buf_bytes == 0U);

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

    /* 5. Full HD (1920x1080) H.264 Annex-B SPS parser & Level 4.1 DPB geometry checks. */
    static const u8 sps_1080p[] = {
        0x00, 0x00, 0x00, 0x01, 0x67, 0x64, 0x00, 0x28,
        0xac, 0xe5, 0x01, 0xe0, 0x08, 0x9f, 0x95,
    };
    struct pd10_h264_sps_info sps;
    struct pd10_vdec_geom vg;
    assert(pd10_h264_sps_parse(sps_1080p, sizeof(sps_1080p), &sps) == 0);
    assert(sps.profile_idc == 100U && sps.level_idc == 40U);
    assert(sps.width == 1920U && sps.height == 1080U && sps.max_num_ref_frames == 4U);
    assert(pd10_vdec_calc_geom(sps.width, sps.height, sps.max_num_ref_frames, &vg) == 0);
    assert(vg.aligned_w == 1920U && vg.aligned_h == 1088U && vg.mb_count == 8160U);
    assert(vg.y_bytes == 2088960U && vg.uv_bytes == 1044480U && vg.frame_bytes == 3133440U);
    assert(vg.dpb_frames == 6U && vg.total_dpb_bytes <= PD10_VDEC_MAX_POOL_BYTES);
    /* Reject 4K (> 1920x1088), zero dims, and corrupt SPS. */
    assert(pd10_vdec_calc_geom(3840U, 2160U, 4U, &vg) == -EOPNOTSUPP);
    assert(pd10_vdec_calc_geom(0U, 1080U, 4U, &vg) == -EOPNOTSUPP);
    assert(pd10_h264_sps_parse(sps_1080p, 4, &sps) == -EINVAL);
    /* 6. Verify MDP ratio formula matches stock libmhalmdp.so (1:1 and 16->32). */
    assert(pd10_mdp_calc_ratio(16U, 16U) == 0x00100000U);
    assert(pd10_mdp_calc_ratio(16U, 32U) == 0x0007bdefU);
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

        ctl_exe = t / 'pd10-vcodec-ctl'
        subprocess.run([*cc, '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', str(PAYLOAD / 'media/pd10-vcodec-ctl.c'), '-o', str(ctl_exe)], check=True)
        out = subprocess.check_output([str(ctl_exe), '--selftest'], text=True)
        assert 'SELFTEST_OK width=16 height=16 fmt=5 samp=0x0500' in out, out
        assert 'fhd=1920x1080 dpb=6/3133440 rgb565=0xffff' in out, out
    print('PASS: MT6575 LARB0/2 M4U policy, UAPI ABI sizes, HW-JPEG, Full HD 1080p SPS/DPB/YUV->RGB565, and pd10-vcodec-ctl verified')


def test_mfv_report() -> None:
    """Compile the sysfs formatter and check distinct DMA and ID results."""
    drv = (P / 'pd10-vcodec-drv.c').read_text(encoding='utf-8')
    fields = drv[drv.index('\tint mfv_fw_result,'):drv.index('\n};', drv.index('\tint mfv_fw_result,'))]
    formatter = drv[drv.index('static ssize_t mfv_report_show('):drv.index('static DEVICE_ATTR_RO(mfv_report)')]
    mock = """
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#define PD10_MFV_FW_DMA_DONE 2U
#define sysfs_emit(buf, ...) snprintf(buf, 1024, __VA_ARGS__)
#define dev_get_drvdata(dev) ((dev)->data)
typedef uint32_t u32;
struct device { void *data; };
struct device_attribute { int unused; };
static bool mfv_firmware_test;
struct pd10_vcodec_drv {
    bool clk_ok;
""" + fields + "};\n"
    check = """
int main(void)
{
    struct pd10_vcodec_drv v = {.clk_ok = true};
    struct device dev = {&v};
    char buf[1024];

    mfv_report_show(&dev, NULL, buf);
    assert(strstr(buf, "FW_RESULT=SKIP"));
    assert(strstr(buf, "DMA_DONE=0 DMA_STARTED=0"));

    mfv_firmware_test = true;
    v.mfv_fw_result = -ETIMEDOUT;
    mfv_report_show(&dev, NULL, buf);
    assert(strstr(buf, "FW_RESULT=FAIL"));
    assert(strstr(buf, "DMA_DONE=0 DMA_STARTED=0"));

    v.mfv_fw_dma_started = true;
    v.mfv_fw_quarantined = true;
    mfv_report_show(&dev, NULL, buf);
    assert(strstr(buf, "DMA_DONE=0 DMA_STARTED=1"));
    assert(strstr(buf, "DMA_QUARANTINED=1"));

    v.mfv_fw_reset_ok = true;
    v.mfv_fw_quarantined = false;
    v.mfv_fw_result = 0;
    v.mfv_fw_status = PD10_MFV_FW_DMA_DONE;
    v.mfv_fw_id_result = -ETIMEDOUT;
    mfv_report_show(&dev, NULL, buf);
    assert(strstr(buf, "FW_RESULT=UNVERIFIED RC=0 STA=00000002 ID=0"));
    assert(strstr(buf, "DMA_DONE=1 DMA_STARTED=1 RESET_OK=1 ID_CHECKED=1 ID_VERIFIED=0"));
    assert(strstr(buf, "DBK_SUBMITTED=0 DBK_CAPABLE=0"));

    v.mfv_fw_id = 5;
    v.mfv_fw_id_result = 0;
    mfv_report_show(&dev, NULL, buf);
    assert(strstr(buf, "FW_RESULT=PASS RC=0 STA=00000002 ID=5"));
    assert(strstr(buf, "ID_CHECKED=1 ID_VERIFIED=1"));
    return 0;
}
"""
    cc = shlex.split(os.environ.get('CC', 'cc'))
    with tempfile.TemporaryDirectory(prefix='pd10-mfv-report-') as td:
        src = Path(td) / 'test.c'
        exe = Path(td) / 'test'
        src.write_text(mock + formatter + check, encoding='utf-8')
        subprocess.run([*cc, '-std=c11', '-Wall', '-Wextra', '-Werror',
                        '-Wno-unused-parameter', str(src), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
    print('PASS: MFV report distinguishes skipped, timeout, DMA-only and verified ID results')


if __name__ == '__main__':
    test_driver_safety_invariants()
    test_mfv_report()
    test_m4u_and_jpeg_c_policy()
