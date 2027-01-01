#!/usr/bin/env python3
import os, subprocess, sys, tempfile
from pathlib import Path

P = Path(__file__).resolve().parent
PAYLOAD = P.parent

with tempfile.TemporaryDirectory() as d:
    tmp = Path(d)
    src = tmp / 'sgx_policy_test.c'
    exe = tmp / 'sgx_policy_test'
    src.write_text(r"""
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "pd10-sgx-policy.h"
#include "pd10-sgx-uapi.h"
typedef uint32_t u32;
#include "pd10-sgx-stage6.h"

static void test_stage6_bif(void)
{
    assert(pd10_sgx_edm_events(0) == 0x2204f00fU);
    assert(pd10_sgx_edm_events(1) == 0);
    assert(PD10_SGX_EVT_PBE_END == 0x40000U);
    assert(pd10_sgx_3d_result(1, 0x8000, 0) == 0);
    assert(pd10_sgx_3d_result(0, 0x8000, 0) == -ETIMEDOUT);
    assert(pd10_sgx_3d_result(1, 0x8000, 0x1000) == -EIO);
    assert(pd10_sgx_3d_result(1, 0xc002, 0) == -EIO);
    const u32 status[] = {0xc002, 0xc080}, faults[] = {0x1f000, 0x13f5000};
    for (unsigned i = 0; i < 2; i++) {
        u32 va = faults[i] & PD10_SGX_BIF_VA_MASK;
        assert(pd10_sgx_3d_result(1, status[i], faults[i]) == -EIO);
        assert(pd10_sgx_3d_result(0, status[i], faults[i]) == -EIO);
        assert((status[i] & PD10_SGX_BIF_FAULT_MASK) == (i ? 128U : 2U));
        assert(status[i] & PD10_SGX_BIF_PF_N_RW);
        assert(!(faults[i] & PD10_SGX_BIF_SB_MASK));
        assert(pd10_sgx_bif_pd_index(va) == (i ? 4U : 0U));
        assert(pd10_sgx_bif_pt_index(va) == (i ? 1013U : 31U));
        assert(!strcmp(pd10_sgx_page_area(va, 0x400000), "OUTSIDE_JOB"));
    }
    assert(!strcmp(pd10_sgx_page_area(0x100000, 0x400000), "PDS"));
    assert(!strcmp(pd10_sgx_page_area(0x101000, 0x400000), "USSE"));
    assert(!strcmp(pd10_sgx_page_area(0x203000, 0x400000), "PB"));
    assert(!strcmp(pd10_sgx_page_area(0x403000, 0x400000), "GEM_TARGET"));
    assert(!strcmp(pd10_sgx_page_area(0x404000, 0x400000), "OUTSIDE_JOB"));
    assert(!strcmp(pd10_sgx_mapping_state(0, 1, 1, 1), "WRONG_DIR"));
    assert(!strcmp(pd10_sgx_mapping_state(1, 0, 0, 0), "NO_PDE"));
    assert(!strcmp(pd10_sgx_mapping_state(1, 4097, 8193, 0), "WRONG_PT"));
    assert(!strcmp(pd10_sgx_mapping_state(1, 4097, 4097, 0), "NO_PTE"));
    assert(!strcmp(pd10_sgx_mapping_state(1, 4097, 4097, 8193), "MAPPED"));
}

static void test_full_frame(void)
{
    static u32 pb[65536], use[1024], pds[1024];
    struct pd10_frame_layout l;
    struct pd10_sgx_frame f={.width=1024, .height=600, .background=0x123456};
    assert(sizeof(f)==80 && !pd10_layout(&l,0,600) && !pd10_layout(&l,1023,600));
    assert(!pd10_layout(&l,1024,601) && !pd10_layout(&l,0xffffffff,0xffffffff));
    assert(pd10_layout(&l,64,64) && l.extent==0x3f03f && l.pitch==31 && l.last==0x30003);
    assert(pd10_layout(&l,1024,600) && l.last==0x3f0025 && l.extent==0x2573ff);
    assert(l.pitch==511 && l.rows*l.cols==2432 && l.bytes<=sizeof pb);
    assert(l.target_bytes==1024*608*4+4096 && l.headers+2432*12<=l.bytes);
    pd10_sgx_stage6_pb(pb,0xff000000);
    pd10_sgx_stage6_pds(pds);
    pd10_sgx_stage6_use(use,0x400000,0xff000000);
    pb[l.bytes/4]=0xcafef00d;
    pd10_frame_state(pb,use,&l,&f);
    assert(pb[l.bytes/4]==0xcafef00d);
    for(u32 i=0;i<2432;i++){
        u32 *r=pb+l.headers/4+i*3;
        u32 *s=pb+r[1]/4;
        assert(r[0]==((i==2431?0x90000000U:0U)|((i%64)<<17)|((i/64)*2)));
        assert(r[1]==0x4000+i*64 && r[1]+64<=l.headers);
        assert(s[0]==0x44a8ffffU && s[1]==9U && s[2]==0xc0000000U);
    }
    /* Verify SGX531 X-high/Y-low vertex XY packing (rejects old swapped XY). */
    assert(pd10_sgx_xy(72, 8) == 0x44804080U && pd10_sgx_xy(120, 8) == 0x47804080U);
    assert(pd10_sgx_xy(432, 592) == 0x5b006500U && pd10_sgx_xy(1016, 8) == 0x7f804080U);
    assert(pb[PD10_SGX_PB_BG/4+13] == 0x80004000U && pb[PD10_SGX_PB_BG/4+15] == 0x40006580U);
    assert(use[PD10_SGX_USE_EOT/4]==511);
    assert(use[PD10_SGX_USE_EOT/4+4]==pd10_sgx_use_limm_lo(5,0x2573ff));
    assert(use[PD10_SGX_USE_EOT/4+5]==(pd10_sgx_use_limm_hi(0x2573ff)|0x00800000U));
    f.flags=PD10_FRAME_BLEND|PD10_FRAME_TEXTURE;
    f.alpha=128;
    pd10_material(pb,pds,use,&f,0x800000);
    assert(pb[PD10_SGX_PB_BG/4+13] == 0x80004000U && pb[PD10_SGX_PB_BG/4+15] == 0x40006580U);
    assert(use[PD10_SGX_USE_OBJECT/4+3]==0x80848addU);
    assert(pds[PD10_SGX_PDS_BG/4+2]==0x20 && pds[PD10_SGX_PDS_BG/4+4]==0xf800);
    assert(pds[PD10_SGX_PDS_BG/4+3]==0x800000);
    assert(pds[PD10_SGX_PDS_BG/4+9]==0x6c3ff257);
    struct pd10_scene a={.version=1,.target=1,.texture=2,.flags=PD10_RGB565_OUT|PD10_RGB565_IN,.count=2,
                         .rects={{432,8,56,48,0xff119944},{992,576,32,24,0x80001122}}};
    assert(pd10_scene_valid(&a));
    assert(pd10_scene_build(pb,pds,use,&a));
    assert(pb[0x4000/4]==0x44a8ffffU && pb[0x4000/4+1]==(0x2e00U/4+9) && pb[0x4000/4+2]==0xc0000000U);
    assert((pb[l.headers/4] & 0x02000000U) == 0U);
    assert((pb[l.headers/4+3*27] & 0x02000000U) == 0U);
    assert((pb[l.headers/4+3*2431] & 0xd0000000U) == 0x90000000U);
    assert(pb[0x4000/4+16*27+1]==41 && pb[0x4000/4+16*27+3]==73);
    assert(pb[0x4000/4+16*2431+1]==105);
    assert(pb[0x4000/4+16*2431+4]==0xc0000000U);
    assert(pb[32+14]==pd10_sgx_xy(488,8) && pb[32+16]==pd10_sgx_xy(432,56) && pb[64+18]==pd10_sgx_xy(488,56));
    assert(pds[PD10_SGX_PDS_BG/4+9]==0x653ff257U);
    assert(use[PD10_SGX_USE_EOT/4+6]==pd10_sgx_use_limm_lo(6,0x30008000U));
    assert(use[PD10_SGX_USE_EOT/4+7]==(pd10_sgx_use_limm_hi(0x30008000U)|0x00800000U));
    assert(use[PD10_SGX_USE_EOT/4+12]==0x01218380U);
    a.count=4;
    a.rects[1]=a.rects[2]=a.rects[3]=a.rects[0];
    assert(!pd10_scene_build(pb,pds,use,&a));
    a.rects[0].w=0xffffffff;
    assert(!pd10_scene_valid(&a));
    a.count=PD10_RECT_MAX+1;
    assert(!pd10_scene_valid(&a));
    a.count=0;
    a.target=a.texture;
    assert(!pd10_scene_valid(&a));
    assert(pb[l.bytes/4]==0xcafef00d);

}

static void test_stage6_layout(void)
{
    u32 pb[PD10_SGX_PB_BYTES / 4] = {0};
    u32 pds[4096 / 4] = {0};
    u32 use[4096 / 4] = {0};
    u32 *last = pb + PD10_SGX_PB_HEADERS / 4 + 3 * 15;
    u32 *eot = use + PD10_SGX_USE_EOT / 4;
    u32 original_eot[14];
    u32 marker_va = PD10_SGX_PB_VA + PD10_SGX_PB_EOT_MARKER;

    assert(sizeof(struct drm_pd10_sgx_render3d) == 32);
    assert(PD10_SGX_PB_VA + PD10_SGX_PB_BYTES <= PD10_SGX_BIF_TEST_VA);
    assert(pd10_sgx_bif_pd_index(PD10_SGX_PB_VA) ==
           pd10_sgx_bif_pd_index(PD10_SGX_SUBMIT_PDS_VA));
    assert(PD10_SGX_PB_VA >= PD10_SGX_SUBMIT_USE_VA + 4096);
    pd10_sgx_stage6_pb(pb, 0xffff0000U);
    assert(pb[14] == 0x43804080 && pb[16] == 0x40804380 && pb[18] == 0x40804080);
    assert(pb[PD10_SGX_PB_STREAMS / 4 + 1] == 9);
    assert(last[0] == 0x90060006 && last[1] == 0x13c0 && last[2] == 0);
    pd10_sgx_stage6_pds(pds);
    const u32 packed[16] = {
        0x01001000, 0x00800000, 0x02000800, 0,
        0x01001000, 0x00c00000, 8, 2,
        0x07f7f800, 0x08000000, 0, 0,
        0, 0, 0x10000000, 0
    };
    assert(!memcmp(pds, packed, sizeof(packed)));
    assert(pds[16] == 0xcf820870 && pds[36] == 0x07601605);
    const u32 tasks[] = {PD10_SGX_PDS_SECONDARY, PD10_SGX_PDS_BG, PD10_SGX_PDS_OBJECT};
    const u32 shaders[] = {PD10_SGX_USE_SECONDARY, PD10_SGX_USE_BG, PD10_SGX_USE_OBJECT};
    for (unsigned j = 0; j < 3; j++) {
        const u32 *t = pds + tasks[j] / 4;
        assert(t[0] == shaders[j] << 4 && t[1] == 4 && t[2] == 0);
    }
    assert(pds[PD10_SGX_PDS_SECONDARY / 4 + 12] == 0x07000305);
    assert(pds[PD10_SGX_PDS_OBJECT / 4 + 16] == 0x07000305);
    pd10_sgx_stage6_use(use, 0x00400000U, 0xffff0000U);
    assert(use[PD10_SGX_USE_EOT / 4 + 10] == 0x04210280);
    assert(use[PD10_SGX_USE_EOT / 4 + 13] == 0xfb240040);
    assert(use[PD10_SGX_USE_BG / 4 + 1] == 0xfca7f181);
    assert(PD10_SGX_PB_EOT_MARKER >= PD10_SGX_PB_BG + 17 * sizeof(u32));
    assert(PD10_SGX_PB_EOT_MARKER + sizeof(u32) <= PD10_SGX_PB_BYTES);
    assert(PD10_SGX_USE_EOT + 24 * sizeof(u32) <= PD10_SGX_USE_PTOFF);
    memcpy(original_eot, eot, sizeof(original_eot));
    pd10_sgx_stage6_eot_probe(use);
    assert(eot[0] == pd10_sgx_use_limm_lo(1, marker_va));
    assert(eot[2] == pd10_sgx_use_limm_lo(2, PD10_SGX_EOT_MARKER));
    assert(eot[4] == pd10_sgx_use_st_lo(1, 0, 2));
    assert(eot[5] == PD10_SGX_USE_ST_HI);
    assert(eot[7] == PD10_SGX_USE_IDF_HI && eot[9] == PD10_SGX_USE_WDF_HI);
    assert(!memcmp(eot + 10, original_eot, sizeof(original_eot)));
    assert(use[PD10_SGX_USE_PTOFF / 4 + 1] == 0xf8348000U);

    pd10_sgx_stage6_use(use, 0x00400000U, 0xffff0000U);
    pd10_sgx_stage6_event_probe(pds, use);
    assert(pds[0] == 0x02000800 && pds[1] == 0 && pds[2] == 0);
    assert(pds[16] == PD10_SGX_PDS_INST_DOUTU);
    assert(pds[17] == PD10_SGX_PDS_INST_HALT);
    assert(pds[PD10_SGX_PDS_BG / 4 + 16] == PD10_SGX_PDS_INST_DOUTU);
    assert(eot[0] == pd10_sgx_use_limm_lo(1, marker_va));
    assert(eot[10] == PD10_SGX_USE_NOP_END_LO && eot[11] == PD10_SGX_USE_NOP_END_HI);

    pd10_sgx_stage6_route_probe(pds, use);
    assert(pds[6] == 8 && pds[7] == 2);
    assert(pds[18] == 0x90000005 && pds[23] == 0x9000000a);
    assert(pds[19] == 0x07000305 && pds[24] == 0x07040305 && pds[26] == 0x07080305);
    assert(PD10_SGX_PB_ROUTE_MARKERS + 4 * PD10_SGX_ROUTE_COUNT <= PD10_SGX_PB_BYTES);
    for (u32 route = 0; route < PD10_SGX_ROUTE_COUNT; route++) {
        u32 offset = PD10_SGX_USE_ROUTE + route * PD10_SGX_USE_ROUTE_STRIDE;
        u32 addr = PD10_SGX_PB_VA + PD10_SGX_PB_ROUTE_MARKERS + 4 * route;
        assert(pds[4 * route] == (0x02000000U | (offset << 4)));
        assert(pds[4 * route + 1] == 0);
        assert(use[offset / 4] == pd10_sgx_use_limm_lo(1, addr));
        assert(use[offset / 4 + 10] == PD10_SGX_USE_NOP_END_LO);
        assert(use[offset / 4 + 11] == PD10_SGX_USE_NOP_END_HI);
    }
}

static void test_stage6_pbe_tile(void)
{
    u32 pds[4096 / 4] = {0};
    u32 use[4096 / 4] = {0};
    u32 *eot = use + PD10_SGX_USE_EOT / 4;
    u32 emit[4];

    pd10_sgx_stage6_pds(pds);
    pd10_sgx_stage6_use(use, 0x00400000U, 0xffff0000U);
    memcpy(emit, eot + 10, sizeof(emit));
    pd10_sgx_stage6_pbe_tile(pds, use, PD10_SGX_RENDER3D_PBE_TILE);
    assert(pds[0] == 0x02000800 && pds[2] == 0x18000000);
    assert(pds[16] == PD10_SGX_PDS_INST_DOUTU);
    assert(pds[17] == PD10_SGX_PDS_INST_HALT);
    assert(eot[0] == pd10_sgx_use_limm_lo(1, PD10_SGX_PB_VA + PD10_SGX_PB_EOT_MARKER));
    assert(eot[10] == pd10_sgx_use_limm_lo(0, 31));
    assert(eot[14] == pd10_sgx_use_limm_lo(5, 0x0000f00f));
    assert(eot[18] == pd10_sgx_use_limm_lo(7, 0x00400000U));
    assert(!memcmp(eot + 20, emit, sizeof(emit)));
    u32 baseline[24], route[32];
    memcpy(baseline, eot, sizeof(baseline));
    for (u32 scene = 11; scene <= 15; ++scene) {
        memset(pds, 0, sizeof(pds));
        memset(use, 0, sizeof(use));
        pd10_sgx_stage6_pds(pds);
        memcpy(route, pds, sizeof(route));
        pd10_sgx_stage6_use(use, 0x00400000U, 0xffff0000U);
        pd10_sgx_stage6_pbe_tile(pds, use, scene);
        if (scene == 13) assert(!memcmp(route, pds, sizeof(route)));
        else assert(pds[2] == 0x18000000 && pds[16] == PD10_SGX_PDS_INST_DOUTU);
        if (scene == 14) assert(!memcmp(eot, baseline + 10, 14 * sizeof(u32)));
        else assert(!memcmp(eot, baseline, sizeof(baseline)));
    }
}

/* Independent physical-word model. Decode the selected DOUTU before
 * resolving the task to its PB slot. Do not use the packing helper. */
static u32 cal_hit(const u32 *data, const u32 *code)
{
    u32 pc = (data[0] & data[7]) ? 3 : (code[2] & 0xff);
    pc = (data[0] & data[6]) ? pc + 3 : (code[pc + 2] & 0xff);
    u32 src = (code[pc] >> 18) & 0x1f;
    assert(src < 4 && code[pc + 1] == PD10_SGX_PDS_INST_HALT);
    u32 task = data[4 * src];
    for (u32 slot = 0; slot < 4; slot++)
        if (task == 0x02003000U + 0x400U * slot)
            return 1U << slot;
    return 0;
}

static void test_stage6_pair(void)
{
    u32 pds[1024] = {0}, use[1024] = {0};
    for (u32 scene = 16; scene <= 19; scene++) {
        unsigned count = scene == 19 ? 4 : scene == 18 ? 1 : 16;
        for (u32 pair = 0; pair < count; pair++) {
            pd10_sgx_stage6_pds(pds);
            pd10_sgx_stage6_use(use, 0x00400000U, 0xffff0000U);
            pd10_sgx_stage6_pair(pds, use, scene, pair);
            assert(pds[PD10_SGX_PDS_SECONDARY / 4] == PD10_SGX_USE_SECONDARY << 4);
            u32 *c = pds + 16;
            u32 source = scene == 19 ? 0 : scene == 16 ? 0x80 : 0x82;
            assert(c[0] == (0xcf000c70U | source << 16));
            assert(c[3] == (0xcf000870U | source << 16) && c[10] == c[3]);
            assert(c[1] == 0x8700c100U && c[4] == c[1] && c[11] == c[1]);
            assert(c[2] == 0x9000000a && c[5] == 0x90000008 && c[12] == 0x9000000f);
            if (scene == 19) {
                u32 old[16] = {0x02003000, 0, 0x02003400, 0,
                               0x02003800, 0, 0x02003c00, 0};
                old[10] = (pair & 1) ? 0x02000000 : 0;
                old[11] = (pair & 2) ? 0x02000000 : 0;
                assert(cal_hit(old, c) == 4);
                assert(cal_hit(pds, c) == (1U << pair));
            }
            for (u32 n = 0; n < 4; n++) {
                u32 in = scene == 19 ? pds[0] : scene == 18 ?
                    ((n & 1) * 4 + (n >> 1) * 256) : n << (2 * pair);
                u32 pc = (in & pds[7]) ? 3 : (c[2] & 0xff);
                pc = (in & pds[6]) ? pc + 3 : (c[pc+2] & 0xff);
                u32 sel = scene == 19 ? pair : n;
                assert(c[pc] == (0x07000305U | sel << 18));
                assert(c[pc+1] == PD10_SGX_PDS_INST_HALT);
                u32 off = PD10_SGX_USE_ROUTE + sel * PD10_SGX_USE_ROUTE_STRIDE;
                assert(pds[4*sel] == (0x02000000U | off << 4));
                assert(use[off/4] == pd10_sgx_use_limm_lo(1, PD10_SGX_PB_VA + PD10_SGX_PB_ROUTE_MARKERS + 4*sel));
                assert(use[off/4+11] == PD10_SGX_USE_NOP_END_HI);
            }
        }
    }
}

static void test_stage6_bit_probe(void)
{
    u32 pds[4096 / 4] = {0};
    u32 use[4096 / 4] = {0};
    u32 control[12];
    u32 *shader = use + PD10_SGX_USE_EOT / 4;

    pd10_sgx_stage6_event_probe(pds, use);
    memcpy(control, shader, sizeof(control));
    for (unsigned mask = 2; mask <= 8; mask *= 4) {
        for (unsigned want_set = 0; want_set <= 1; want_set++) {
            pd10_sgx_stage6_bit_probe(pds, use, mask, want_set);
            assert(pds[0] == 0x02000800 && pds[1] == 0 && pds[2] == 0);
            assert(pds[6] == mask && pds[18] == 0x90000004);
            assert(pds[19 + (want_set ? 0 : 1)] == PD10_SGX_PDS_INST_DOUTU);
            assert(pds[19 + (want_set ? 1 : 0)] == PD10_SGX_PDS_INST_HALT);
            assert(pds[21] == PD10_SGX_PDS_INST_HALT);
            assert(!memcmp(shader, control, sizeof(control)));
        }
    }
}

static void test_compact_frame(void)
{
    u32 pb[PD10_SGX_PB_BYTES / 4], use[1024] = {0};
    struct pd10_frame_layout l;
    assert(pd10_layout(&l, 128, 64));
    pd10_frame_compact(&l);
    assert(l.streams == PD10_SGX_PB_STREAMS && l.headers == PD10_SGX_PB_HEADERS);
    for (u32 x = 8; x <= 72; x += 64) {
        struct pd10_sgx_frame f = {
            .width = 128, .height = 64,
            .triangle.xy = {x, 56, x + 48, 8, x, 8}
        };
        memset(pb, 0, sizeof pb);
        pd10_sgx_stage6_pb(pb, 0x714098);
        pb[14] = pd10_sgx_xy(f.triangle.xy[2], f.triangle.xy[3]);
        pb[16] = pd10_sgx_xy(f.triangle.xy[0], f.triangle.xy[1]);
        pb[18] = pd10_sgx_xy(f.triangle.xy[4], f.triangle.xy[5]);
        pd10_frame_state(pb, use, &l, &f);
        for (u32 i = 0; i < 32; ++i) {
            u32 *r = pb + l.headers / 4 + 3 * i;
            u32 *s = pb + (l.streams + 64 * i) / 4;
            assert((r[0] & 0x40000000U) == 0U);
            assert(s[0] == 0x44a8ffffU && s[1] == 9U && s[2] == 0xc0000000U);
        }
        int x0 = (int)(pb[14] >> 16), y0 = (int)(pb[14] & 0xffffU);
        int x1 = (int)(pb[16] >> 16), y1 = (int)(pb[16] & 0xffffU);
        int x2 = (int)(pb[18] >> 16), y2 = (int)(pb[18] & 0xffffU);
        assert((x1 - x0) * (y2 - y0) - (y1 - y0) * (x2 - x0) > 0);
        assert(pb[18] == pd10_sgx_xy(x, 8) && (pb[18] >> 16) == 0x4000U + 16U * x);
    }
}

int main(void) {
    assert(!pd10_sgx_reset_drained(0, 0));
    assert(!pd10_sgx_reset_drained(1, 1));
    assert(pd10_sgx_reset_drained(1, 0));
    assert(pd10_sgx_reset_drained(1, 0x100));
    test_compact_frame();
    test_stage6_bif();
    test_full_frame();
    test_stage6_layout();
    test_stage6_pair();
    test_stage6_bit_probe();
    test_stage6_pbe_tile();
    /* Missing MMSYS2 mapping must skip MMIO. */
    assert(pd10_sgx_mmio_gate(0, 0x4, 0x6) == PD10_SGX_SKIP_NO_MMSYS2);
    /* Missing MMSYS2+0x400 bit 2 must skip MMIO. */
    assert(pd10_sgx_mmio_gate(1, 0x0, 0x6) == PD10_SGX_SKIP_MFG_CTL_OFF);
    assert(pd10_sgx_mmio_gate(1, 0xfffffffbU, 0x4) == PD10_SGX_SKIP_MFG_CTL_OFF);
    /* Zero MFG_CORE_CK_SEL (bits [2:0] in +0x504) must skip MMIO to avoid AXI hang. */
    assert(pd10_sgx_mmio_gate(1, 0x4, 0x0) == PD10_SGX_SKIP_CORE_CLK_OFF);
    assert(pd10_sgx_mmio_gate(1, 0x4, 0xfffffff8U) == PD10_SGX_SKIP_CORE_CLK_OFF);
    /* Active bit 2 and nonzero core clock selector (BSP 0x4 or 0x6) allow safe read. */
    assert(pd10_sgx_mmio_gate(1, 0x4, 0x4) == PD10_SGX_MMIO_OK);
    assert(pd10_sgx_mmio_gate(1, 0x4, 0x6) == PD10_SGX_MMIO_OK);
    assert(pd10_sgx_mmio_gate(1, 0x00000007U, 0x1) == PD10_SGX_MMIO_OK);

    /* Core ID/revision validity checks. */
    assert(!pd10_sgx_id_valid(0x0, 0x00010100U));
    assert(!pd10_sgx_id_valid(0xffffffffU, 0x00010100U));
    assert(!pd10_sgx_id_valid(0x01150000U, 0xffffffffU));
    assert(pd10_sgx_id_valid(0x01120000U, 0x00010100U));

    /* Verified BSP/stock PD10 MFG_CORE_CK_SEL selectors only (0x4 or 0x6). */
    assert(pd10_sgx_clk_sel_valid(0x4U));
    assert(pd10_sgx_clk_sel_valid(0x6U));
    assert(!pd10_sgx_clk_sel_valid(0x0U));
    assert(!pd10_sgx_clk_sel_valid(0x1U));
    assert(!pd10_sgx_clk_sel_valid(0x5U));
    assert(!pd10_sgx_clk_sel_valid(0x7U));
    assert(!pd10_sgx_clk_sel_valid(0x10U));
    assert(!pd10_sgx_clk_sel_valid(0xffffffffU));

    /* SMI_LARB3+0x200 bit 0 indicates M4U translation for G3D port 0. */
    assert(pd10_sgx_larb3_m4u_bypass(0x0U));
    assert(pd10_sgx_larb3_m4u_bypass(0x4U));
    assert(!pd10_sgx_larb3_m4u_bypass(0x1U));
    assert(!pd10_sgx_larb3_m4u_bypass(0xffffffffU));

    /* Stage-2b guard: all hardware prerequisites must hold before bus/reset writes. */
    assert(pd10_sgx_stage2b_ready(PD10_SGX_MMIO_OK, 1, 1, 1, 0x0U, 0x1U));
    assert(!pd10_sgx_stage2b_ready(PD10_SGX_SKIP_CORE_CLK_OFF, 1, 1, 1, 0x0U, 0x1U));
    assert(!pd10_sgx_stage2b_ready(PD10_SGX_MMIO_OK, 0, 1, 1, 0x0U, 0x1U));
    assert(!pd10_sgx_stage2b_ready(PD10_SGX_MMIO_OK, 1, 0, 1, 0x0U, 0x1U));
    assert(!pd10_sgx_stage2b_ready(PD10_SGX_MMIO_OK, 1, 1, 0, 0x0U, 0x1U));
    assert(!pd10_sgx_stage2b_ready(PD10_SGX_MMIO_OK, 1, 1, 1, 0x1U, 0x1U));
    assert(!pd10_sgx_stage2b_ready(PD10_SGX_MMIO_OK, 1, 1, 1, 0x0U, 0x0U));

    /* Stage-3a guards: 4 KiB 32-bit BIF page-directory alignment and fault mask. */
    assert(!pd10_sgx_bif_dir_aligned(0ULL));
    assert(!pd10_sgx_bif_dir_aligned(0x1001ULL));
    assert(!pd10_sgx_bif_dir_aligned(0x100000000ULL));
    assert(pd10_sgx_bif_dir_aligned(0x12345000ULL));
    assert(pd10_sgx_bif_dir_aligned(0xfffff000ULL));
    assert(pd10_sgx_bif_fault_clean(0x0U));
    assert(pd10_sgx_bif_fault_clean(0x00008000U));
    assert(!pd10_sgx_bif_fault_clean(0x00000001U));
    assert(!pd10_sgx_bif_fault_clean(0x00003fffU));

    /* Stage-3b guards: 28-bit BIF 2-level PD/PT indexing and valid entry encoding. */
    assert(pd10_sgx_bif_pd_index(0x00000000U) == 0U);
    assert(pd10_sgx_bif_pd_index(PD10_SGX_BIF_TEST_VA) == 1U);
    assert(pd10_sgx_bif_pd_index(0x0ffff000U) == 63U);
    assert(pd10_sgx_bif_pt_index(PD10_SGX_BIF_TEST_VA) == 0U);
    assert(pd10_sgx_bif_pt_index(0x00401000U) == 1U);
    assert(pd10_sgx_bif_pt_index(0x007ff000U) == 1023U);
    assert(pd10_sgx_bif_entry(0ULL) == 0U);
    assert(pd10_sgx_bif_entry(0x1001ULL) == 0U);
    assert(pd10_sgx_bif_entry(0x025b6000ULL) == 0x025b6001U);
    assert(PD10_SGX_SOFT_RESET_ALL == 0x0003ffffU);
    assert(PD10_SGX_SOFT_RESET_BIF_UP == 0x0003fffeU);
    assert(PD10_SGX_MNE_SYSCACHE_BYP == 0x00008180U);
    assert(PD10_SGX_CLKGATECTL_RUN == 0x00055555U);
    assert(PD10_SGX_CLKGATECTL2_RUN == 0x00001555U);
    assert(PD10_SGX_CLKGATECTL_AUTO == 0x000aaa6aU);
    assert(PD10_SGX_CLKGATECTL2_AUTO == 0x00002aaaU);
    assert(PD10_SGX_PDS_UNMAPPED_VA == 0x00800000U);
    assert(PD10_SGX_EDM_UNMAPPED_OFF == 0x00400000U);
    assert(pd10_sgx_bif_pd_index(PD10_SGX_PDS_UNMAPPED_VA) == 2U);
    assert(PD10_SGX_EVENT_KICKER_VA == 0x00400f00U);
    assert(pd10_sgx_bif_pt_index(PD10_SGX_USE_TEST_VA) == 1U);
    assert(PD10_SGX_PDS_DOUTU0_EVT == 0x0020000fU);
    assert(PD10_SGX_PDS_DOUTU1_EVT == 0x04000000U);
    assert(PD10_SGX_PDS_DOUTU2_EVT == 0x00000001U);
    assert(PD10_SGX_PDS_INST_DOUTU == 0x07000305U);
    assert(PD10_SGX_PDS_INST_HALT == 0xaf000000U);
    assert(PD10_SGX_USE_LIMM_SW_LO == 0x00004000U);
    assert(PD10_SGX_USE_LIMM_SW_HI == 0xfc200000U);
    assert(PD10_SGX_USE_STR_EVT_LO == 0x2000004bU);
    assert(PD10_SGX_USE_STR_EVT_HI == 0xfe290000U);
    assert(PD10_SGX_EVT_CLEAR_SW == 0x80004000U);
    assert(PD10_SGX_USE_NOP_END_LO == 0x00000000U);
    assert(PD10_SGX_USE_NOP_END_HI == 0xf8040140U);
    assert(PD10_SGX_OUT_TEST_VA == 0x00402000U);
    assert(pd10_sgx_bif_pt_index(PD10_SGX_OUT_TEST_VA) == 2U);
    assert(PD10_SGX_USE_ST_HI == 0xf02a0000U);
    assert(PD10_SGX_USE_IDF_HI == 0xf8200000U && PD10_SGX_USE_WDF_HI == 0xf9200000U);
    /* Verify USSE LIMM and ST encoders 1:1 against stock libsrv_init.so words. */
    assert(pd10_sgx_use_limm_lo(0U, 0x00004000U) == PD10_SGX_USE_LIMM_SW_LO);
    assert(pd10_sgx_use_limm_hi(0x00004000U) == PD10_SGX_USE_LIMM_SW_HI);
    assert(pd10_sgx_use_limm_lo(0U, 0xdeadbeefU) == 0x000dbeefU);
    assert(pd10_sgx_use_limm_hi(0xdeadbeefU) == 0xfc237150U);
    assert(pd10_sgx_use_limm_lo(2U, 0xdeadbeefU) == 0x004dbeefU);
    assert(pd10_sgx_use_limm_lo(1U, 0x0036a018U) == 0x0036a018U);
    assert(pd10_sgx_use_limm_hi(0x0036a018U) == 0xfc200010U);
    assert(pd10_sgx_use_limm_lo(1U, PD10_SGX_OUT_TEST_VA) == 0x00202000U);
    assert(pd10_sgx_use_limm_hi(PD10_SGX_OUT_TEST_VA) == 0xfc200020U);
    assert(pd10_sgx_use_st_lo(1U, 0U, 2U) == 0x80004002U);
    assert(pd10_sgx_use_st_lo(2U, 4U, 1U) == 0x80008201U);
    assert(pd10_sgx_use_st_lo(1U, 1U, 2U) == 0x80004082U);
    assert(PD10_SGX_SUBMIT_PDS_VA == 0x00100000U);
    assert(PD10_SGX_SUBMIT_USE_VA == 0x00101000U);
    assert(pd10_sgx_bif_pd_index(PD10_SGX_SUBMIT_PDS_VA) == 0U);
    assert(pd10_sgx_use_code_base(PD10_SGX_SUBMIT_USE_VA, PD10_SGX_USE_DM_EVENT) == 0x03001010U);
    assert(sizeof(struct drm_pd10_sgx_submit) == 40U);
    assert(sizeof(struct drm_pd10_sgx_bo_read) == 24U);
    assert(PD10_SGX_SUBMIT_MAX_DWORDS == 128U);
    assert(PD10_SGX_PDS_INV_CSC == 0x00000100U);
    assert(PD10_SGX_DMS_G1 == 0x00208200U);
    assert(PD10_SGX_MNE_CTRL == 0x00000100U);
    assert(PD10_SGX_EDM_CTRL == 0x00013c01U);
    assert(PD10_SGX_DMS_CTRL == 0x2204f00fU);
    assert(PD10_SGX_EVT_TA_TERMINATE == 0x00001000U);
    assert(PD10_SGX_EVT_TA_FINISHED == 0x00002000U);
    assert(PD10_SGX_EVT_PBE_END == 0x00040000U);
    assert(PD10_SGX_EVT_ISP_TILE == 0x00800000U);
    assert(PD10_SGX_EVT2_TRIG_3D == 0x00000008U);
    assert(PD10_SGX_EVT2_TRIG_TA == 0x00000010U);
    assert(PD10_SGX_BIF_TA_REQ_BASE == 0x0c90U);
    assert(PD10_SGX_BIF_3D_REQ_BASE == 0x0cacU);
    assert(PD10_SGX_BIF_ZLS_REQ_BASE == 0x0cb0U);
    assert(PD10_SGX_EVT_3D_MASK == 0x00046000U);
    assert(PD10_SGX_TA_KICK == 0x0200U);
    assert(PD10_SGX_ISP_BGOBJ == 0x04bcU);
    assert(PD10_SGX_ISP_CTL == 0x0400U);
    assert(PD10_SGX_ISP_RENDER == 0x0404U);
    assert(PD10_SGX_ISP_RGN_BASE == 0x0408U);
    assert(PD10_SGX_3D_KICK == 0x0428U);
    assert(PD10_SGX_ISP_BGOBJ_ADDR == 0x04c4U);
    assert(PD10_SGX_USE_INVAL == 0x0a08U);
    assert(PD10_SGX_PIX_EVT_ADDR == 0x0a5cU);
    assert(PD10_SGX_PIX_EVT_CFG == 0x0a64U);
    assert(PD10_SGX_PIX_EVT_CFG_531 == 0x00004ffeU);
    assert(PD10_SGX_PDS_INV0 == 0x0ad0U);
    assert(PD10_SGX_PDS_INV1 == 0x0ad4U);
    assert(pd10_sgx_use_code_base(PD10_SGX_USE_TEST_VA, PD10_SGX_USE_DM_EVENT) == 0x03004010U);
    assert(pd10_sgx_use_code_base(0U, PD10_SGX_USE_DM_EVENT) == 0U);
    assert(pd10_sgx_use_code_base(0x00401004U, PD10_SGX_USE_DM_EVENT) == 0U);
    assert(pd10_sgx_use_code_base(0x10000000U, PD10_SGX_USE_DM_EVENT) == 0U);
    return 0;
}
""")
    cc = os.environ.get('CC', 'cc')
    subprocess.run([cc, '-std=c99', '-Wall', '-Wextra', '-Werror', '-I', str(P), str(src), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)

    # Verify actual #ifdef PD10_SGX_PROBE preprocessing in unified.dts.
    (tmp / 'pd10-home.dts').write_text('/* stub for isolated unified.dts cpp check */\n')
    dts = PAYLOAD / 'unified.dts'
    off = subprocess.check_output(
        [cc, '-E', '-P', '-nostdinc', '-I', str(tmp), '-undef', '-D__DTS__', '-x', 'assembler-with-cpp', str(dts)],
        text=True,
    )
    assert 'yecon,pd10-sgx-probe' not in off, 'SGX probe node leaked into default DT'
    on = subprocess.check_output(
        [cc, '-E', '-P', '-DPD10_SGX_PROBE=1', '-nostdinc', '-I', str(tmp), '-undef', '-D__DTS__', '-x', 'assembler-with-cpp', str(dts)],
        text=True,
    )
    assert on.count('yecon,pd10-sgx-probe') == 1, 'SGX probe node missing when PD10_SGX_PROBE=1'
    assert 'interrupts = <0 88 8>;' in on, 'Expected LEVEL_LOW (8) IRQ polarity for SGX531 SPI 88'
    assert 'reg = <0xc2060000 0x10000>, <0xc20c0400 0x120>, <0xc000706c 0x2>, <0xc20c1000 0x210>, <0xc20c4000 0x100>;' in on
    assert 'clocks = <&pd10_clk 160>, <&pd10_clk 177>, <&pd10_clk 174>, <&pd10_clk 164>, <&pd10_clk 179>, <&pd10_clk 162>, <&pd10_clk 176>;' in on
    assert 'smi-larb3' not in off and 'mfg-gdc' not in off, 'SGX Stage-2 resources leaked into default DT'
    assert 'yecon,sgx-core-clk-sel = <0x6>;' in on
    assert 'yecon,sgx-core-clk-sel' not in off, 'SGX clock selector leaked into default DT'

    probe_src = (P / 'pd10-sgx-probe.c').read_text(encoding='utf-8')
    assert 'devm_platform_ioremap_resource_byname(pdev, "sgx")' in probe_src
    assert 'devm_platform_ioremap_resource_byname(pdev, "mmsys2")' not in probe_src, \
        'Exclusive mmsys2 resource claim conflicts with pd10_clk <0xc20c0300 0x104> (-EBUSY)'
    assert 'devm_platform_ioremap_resource_byname(pdev, "smi-larb3")' not in probe_src, \
        'Exclusive smi-larb3 claim would conflict with shared audio M4U check at 0xc20c1200'
    assert 'devm_ioremap(dev, mm2_res->start, resource_size(mm2_res))' in probe_src
    assert 'devm_ioremap(dev, larb3_res->start, resource_size(larb3_res))' in probe_src
    assert 'pd10_sgx_stage2b_ready(' in probe_src
    assert 'larb3 + LARB3_MMU_EN)' in probe_src and 'writel(' in probe_src
    assert 'writel(0' not in probe_src.split('LARB3_MMU_EN')[0].splitlines()[-1]
    assert 'LARB3_MMU_EN' not in '\n'.join(l for l in probe_src.splitlines() if 'writel(' in l), \
        'Stage-2b must never modify shared SMI_LARB3+0x200 (M4U)'
    assert 'pd10_sgx_bif_dir_aligned(' in probe_src
    assert 'pd10_sgx_bif_fault_clean(' in probe_src
    assert 'disable_irq_nosync(irq)' in probe_src
    assert 'free_irq(s->irq, s)' in probe_src
    assert 'dma_free_coherent(dev, 4096, pd_cpu, pd_dma)' in probe_src
    assert 'pd10_sgx_bif_pd_index(' in probe_src
    assert 'pd10_sgx_bif_pt_index(' in probe_src
    assert 'pd10_sgx_bif_entry(' in probe_src
    assert 'SGX531_PDS_PC_BASE' in probe_src
    assert 'dma_free_coherent(dev, 4096, pt_cpu, pt_dma)' in probe_src
    assert 'dma_free_coherent(dev, 4096, pg_cpu, pg_dma)' in probe_src

    rebuild_src = (PAYLOAD / 'rebuild.sh').read_text(encoding='utf-8')
    assert '--module DRM --disable DRM_FBDEV_EMULATION' in rebuild_src
    assert "grep -qx 'CONFIG_DRM=m' linux/.config" in rebuild_src
    assert 'arm-linux-gnueabihf-strip --strip-unneeded' in rebuild_src
    assert 'PD10_SGX_RECOVERY_SLIM=1' in rebuild_src
    init_src = (PAYLOAD / 'init').read_text(encoding='utf-8')
    assert 'lab_load drm' in init_src and 'DRM_MODULE=LOADED' in init_src
    assert '/bin/pd10-sgx-test' in init_src
    prep_src = (PAYLOAD / 'prepare.py').read_text(encoding='utf-8')
    assert 'sgx_drm=False' in prep_src and 'drivers/gpu/drm/drm.ko' in prep_src
    assert 'slim_sgx_recovery=False' in prep_src
    assert 'DRM_IOCTL_DEF_DRV(PD10_SGX_GET_PARAM' in probe_src
    assert 'DRM_IOCTL_DEF_DRV(PD10_SGX_BO_CREATE' in probe_src
    assert 'DRM_RENDER_ALLOW' in probe_src
    assert 'drm_mm_init(&s->mm' in probe_src
    gem_ops = probe_src.split('pd10_sgx_gem_funcs = {', 1)[1].split('};', 1)[0]
    vm_ops = probe_src.split('pd10_sgx_gem_vm_ops = {', 1)[1].split('};', 1)[0]
    assert '.mmap = pd10_sgx_bo_mmap,' in gem_ops
    assert '.vm_ops = &pd10_sgx_gem_vm_ops,' in gem_ops
    assert '.open = drm_gem_vm_open,' in vm_ops and '.close = drm_gem_vm_close,' in vm_ops
    assert 'PD10_SGX_CLKGATECTL_RUN' in probe_src
    assert 'SGX531_USE_CODE_BASE15' in probe_src and 'SGX531_PDS_EXEC_BASE' in probe_src and 'SGX531_EVENT_KICKER' in probe_src
    assert 'SGX531_EVENT_KICK' in probe_src and 'PD10_SGX_PDS_INST_HALT' in probe_src and 'SGX531_PDS_INV' in probe_src
    assert 'PD10_SGX_CLKGATECTL_AUTO' in probe_src and 'PD10_SGX_PDS_UNMAPPED_VA' in probe_src and 'SGX531_EDM_ADDR' in probe_src
    assert 'PD10_SGX_PDS_INST_DOUTU' in probe_src and 'PD10_SGX_USE_NOP_END_HI' in probe_src and 'PD10_SGX_EDM_UNMAPPED_OFF' in probe_src
    assert 'SGX531_DMS_CTRL' in probe_src and 'PD10_SGX_DMS_CTRL' in probe_src and 'SGX531_EDM_CTRL' in probe_src
    assert 'PD10_SGX_USE_LIMM_SW_LO' in probe_src and 'PD10_SGX_USE_STR_EVT_LO' in probe_src and 'STAGE4F_USSE=' in probe_src and 'USE_FAULT=' in probe_src and 'PD10_SGX_EVT_CLEAR_SW' in probe_src and 'PD10_SGX_EVENT_KICKER_VA' in probe_src and 'PDS_W0=' in probe_src and 'PD10_SGX_MNE_SYSCACHE_BYP' in probe_src and 'PD10_SGX_SOFT_RESET_BIF_UP' in probe_src and 'D00=' in probe_src and 'CLK_4D=' in probe_src
    assert 'pds_code[3] = 0U;' in probe_src and 'pds_code[4] = PD10_SGX_PDS_INST_DOUTU;' in probe_src and 'pds_code[5] = PD10_SGX_PDS_INST_HALT;' in probe_src
    # Regression guard (b415-13919ee): CLKGATECTL_AUTO (0x000aaa6a) sets FORCE_ON on bit 3
    # (CLKGATESTATUS=0x8), pinning MMSYS2_MFG_IDLE=0 and causing -EAGAIN on every subsequent submit.
    # All post-SOFT_RESET idle paths must zero CLKGATECTL/CLKGATECTL2 instead.
    for anchor in ('static u32 pd10_sgx_wait_mfg_idle(', 'reset_gpu:', 'static int pd10_sgx_recover_locked('):
        pos = probe_src.index(anchor)
        end = probe_src.index('\n}\n', pos)
        window = probe_src[pos:end]
        assert 'PD10_SGX_CLKGATECTL_AUTO' not in window, f'{anchor} must not write CLKGATECTL_AUTO after SOFT_RESET'
        assert 'writel(0U, sgx + SGX531_CLKGATECTL);' in window, f'{anchor} must zero CLKGATECTL after SOFT_RESET'
    assert 'XR24_BUF=%u' in probe_src

    # Verify userspace DRM self-test compiles cleanly under strict C99.
    sgx_test_bin = tmp / 'pd10-sgx-test'
    subprocess.run(
        [cc, '-std=c99', '-Os', '-Wall', '-Wextra', '-Werror', str(PAYLOAD / 'gpu/pd10-sgx-test.c'), '-o', str(sgx_test_bin)],
        check=True,
    )

    # Verify cache/preflight.py --archive accepts slim SGX Recovery CPIO (without
    # bin/pd10-media, with bin/pd10-sgx-test + lib/pd10/drm.ko) ONLY when
    # PD10_SGX_RECOVERY_SLIM=1, while default eMMC still strictly requires bin/pd10-media.
    def _newc(entries):
        out = bytearray()
        for idx, (name, body) in enumerate(entries, start=1):
            nb = name.encode('ascii') + b'\0'
            hdr = (
                f'070701{idx:08x}{0o100755:08x}{0:08x}{0:08x}{1:08x}{0:08x}'
                f'{len(body):08x}{0:08x}{0:08x}{0:08x}{0:08x}{len(nb):08x}{0:08x}'
            ).encode('ascii')
            out.extend(hdr + nb)
            out.extend(b'\0' * ((-len(out)) & 3))
            out.extend(body)
            out.extend(b'\0' * ((-len(out)) & 3))
        trailer = b'TRAILER!!!\0'
        thdr = (
            f'070701{0:08x}{0:08x}{0:08x}{0:08x}{1:08x}{0:08x}'
            f'{0:08x}{0:08x}{0:08x}{0:08x}{0:08x}{len(trailer):08x}{0:08x}'
        ).encode('ascii')
        out.extend(thdr + trailer)
        out.extend(b'\0' * ((-len(out)) & 3))
        return bytes(out)

    slim_cpio = tmp / 'slim-sgx.cpio'
    slim_cpio.write_bytes(_newc([
        ('init', b'#!/bin/sh\n'),
        ('bin/busybox', b'bb'),
        ('bin/nano-home', b'nh'),
        ('bin/wpa_supplicant', b'wpa'),
        ('lib/pd10/wlan_mt6620.ko', b'wlan'),
        ('bin/pd10-sgx-test', b'sgxtest'),
        ('lib/pd10/drm.ko', b'drmko'),
    ]))
    preflight = PAYLOAD / 'cache/preflight.py'
    env_default = {k: v for k, v in os.environ.items() if k != 'PD10_SGX_RECOVERY_SLIM'}
    env_slim = dict(env_default, PD10_SGX_RECOVERY_SLIM='1')
    assert subprocess.run(
        [sys.executable, str(preflight), '--archive', str(slim_cpio)],
        env=env_default,
        capture_output=True,
    ).returncode != 0, 'Default preflight unexpectedly accepted CPIO without bin/pd10-media'
    subprocess.run(
        [sys.executable, str(preflight), '--archive', str(slim_cpio)],
        env=env_slim,
        check=True,
    )

print('PASS: SGX531 MMIO clock/bridge gate policy and unified.dts opt-in preprocessing')
