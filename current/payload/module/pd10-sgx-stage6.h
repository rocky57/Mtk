/* SPDX-License-Identifier: MIT */
#ifndef PD10_SGX_STAGE6_H
#define PD10_SGX_STAGE6_H

/*
 * Host-binned ISP jobs based on the SGX530 experiments in powervr_sgx
 * (docs/log/entries/2026-11-29-2345-sgx530-host-triangle-every-tile.md).
 * PDS and emit encodings adapted from tools/tex/sgxtex.c (MIT,
 * Copyright (c) 2026 Joseph Telaak). These are bring-up values for SGX531.
 */
#define PD10_SGX_PB_VA		0x00200000U
#define PD10_SGX_PB_BYTES	0x4000U
#define PD10_SGX_PB_STREAMS	0x1000U
#define PD10_SGX_PB_HEADERS	0x2640U
#define PD10_SGX_PB_BG		0x3000U
#define PD10_SGX_PB_EOT_MARKER	0x3400U
#define PD10_SGX_EOT_MARKER	0x53475845U /* "SGXE" */
#define PD10_SGX_PDS_EVENT	0x000U
#define PD10_SGX_PDS_SECONDARY	0x100U
#define PD10_SGX_PDS_BG		0x140U
#define PD10_SGX_PDS_OBJECT	0x1c0U
#define PD10_SGX_USE_EOT		0x080U
#define PD10_SGX_USE_PTOFF	0x100U
#define PD10_SGX_USE_BG		0x180U
#define PD10_SGX_USE_OBJECT	0x200U
#define PD10_SGX_USE_SECONDARY	0x280U
#define PD10_SGX_USE_ROUTE	0x300U
#define PD10_SGX_USE_ROUTE_STRIDE 0x40U
#define PD10_SGX_PB_ROUTE_MARKERS 0x3410U
#define PD10_SGX_ROUTE_COUNT	3U

static inline const char *pd10_sgx_page_area(u32 va, u32 target)
{
	if (va == PD10_SGX_SUBMIT_PDS_VA)
		return "PDS";
	if (va == PD10_SGX_SUBMIT_USE_VA)
		return "USSE";
	if (va - PD10_SGX_PB_VA < PD10_SGX_PB_BYTES)
		return "PB";
	if (va - target < PD10_SGX_RENDER3D_BYTES)
		return "GEM_TARGET";
	return "OUTSIDE_JOB";
}

static inline u32 pd10_sgx_xy(u32 x, u32 y)
{
	return (0x4000U + 16U * x) | ((0x4000U + 16U * y) << 16);
}

static inline void pd10_sgx_stage6_pb(u32 *pb, u32 colour)
{
	u32 *bg = pb + PD10_SGX_PB_BG / 4;
	u32 tile;

	/* Two background TSP words per vertex (u, v). Depth is 1.0. */
	bg[0] = (3U << 26) | (PD10_SGX_PDS_SECONDARY >> 4);
	bg[1] = 0x10030001U;
	bg[2] = (4U << 26) | (PD10_SGX_PDS_BG >> 4);
	bg[5] = bg[8] = 0x3f800000U;
	bg[9] = 2;
	bg[11] = pd10_sgx_xy(0, 0);
	bg[13] = pd10_sgx_xy(64, 0);
	bg[15] = pd10_sgx_xy(0, 64);
	bg[12] = bg[14] = bg[16] = 0x3f800000U;

	pb[0] = bg[0];
	pb[1] = bg[1];
	pb[2] = (4U << 26) | (PD10_SGX_PDS_OBJECT >> 4);
	pb[3] = pb[5] = pb[7] = 0x3f800000U;
	pb[4] = pb[6] = pb[8] = colour;
	pb[9] = 0x01d00200U; /* ISPA: always pass, no depth write, ISPB follows */
	pb[10] = 0x000000f0U;
	pb[11] = 0x46124612U;
	pb[12] = 0x42U; /* two TSP words per vertex */
	pb[13] = 0x40000000U;
	pb[14] = pd10_sgx_xy(8, 56);
	pb[16] = pd10_sgx_xy(56, 8);
	pb[18] = pd10_sgx_xy(8, 8);
	pb[15] = pb[17] = pb[19] = 0x3f000000U;

	for (tile = 0; tile < 16; tile++) {
		u32 *stream = pb + (PD10_SGX_PB_STREAMS + 0x40U * tile) / 4;
		u32 *region = pb + PD10_SGX_PB_HEADERS / 4 + 3 * tile;

		stream[0] = 0x44a8ffffU;
		stream[1] = 9; /* dword offset of ISPA */
		stream[2] = 0xc0000000U;
		region[0] = ((tile % 4) * 2U << 16) | ((tile / 4) * 2U);
		region[1] = PD10_SGX_PB_STREAMS + 0x40U * tile;
	}
	pb[PD10_SGX_PB_HEADERS / 4 + 3 * 15] |= 0x90000000U;
}

/* PD10 Stage 6 hypothesis from b153: pairs alternate DS0, DS1.
 * Only data words are interleaved. Instructions use linear offsets. */
static inline u32 pd10_sgx_pds_word(u32 bank, u32 reg)
{
	return (reg / 2U) * 4U + bank * 2U + reg % 2U;
}

static inline void pd10_sgx_stage6_pds(u32 *pds)
{
	/*
	 * Logical bank data before packing. in1 selects ptoff or end-of-tile.
	 * End-of-tile DOUTU gets the tile XY from in0 and the last-tile
	 * bit from in1, plus b28 to enable the PBE write.
	 */
	static const u32 ds0[8] = {
		0x01000000U | (PD10_SGX_USE_PTOFF << 4), 0x00800000U,
		0x01000000U | (PD10_SGX_USE_PTOFF << 4), 0x00c00000U,
		0x07f7f800U, 0x08000000U, 0U, 0U,
	};
	static const u32 ds1[8] = {
		0x02000000U | (PD10_SGX_USE_EOT << 4), 0U, 8U, 2U,
		0U, 0U, 0x10000000U, 0U,
	};
	static const u32 instructions[] = {
		0xcf820870U, 0x8700c100U, 0x90000005U, 0x07000305U,
		0xaf000000U, 0xcf820c70U, 0x8700c100U, 0x90000016U,
		0xcf821470U, 0x8700c100U, 0x9000000dU, 0x07040305U,
		0xaf000000U, 0x07840606U, 0xf7800b70U, 0xcf08c030U,
		0xc7601830U, 0xf7811970U, 0xcf0ac070U, 0xc760c030U,
		0x07601605U, 0xaf000000U, 0xcf821070U, 0x8700c100U,
		0x9000001bU, 0x07040305U, 0xaf000000U, 0xaf000000U,
	};
	u32 *secondary = pds + PD10_SGX_PDS_SECONDARY / 4;
	u32 *bg = pds + PD10_SGX_PDS_BG / 4;
	u32 *object = pds + PD10_SGX_PDS_OBJECT / 4;
	u32 *event = pds + PD10_SGX_PDS_EVENT / 4;
	u32 i;

	for (i = 0; i < 8; i++) {
		event[pd10_sgx_pds_word(0, i)] = ds0[i];
		event[pd10_sgx_pds_word(1, i)] = ds1[i];
	}
	memcpy(event + 16, instructions, sizeof(instructions));
	/* Other tasks use only DS0[0:1] and a zero DS1[0]. */
	secondary[0] = PD10_SGX_USE_SECONDARY << 4;
	bg[0] = PD10_SGX_USE_BG << 4;
	object[0] = PD10_SGX_USE_OBJECT << 4;
	secondary[1] = bg[1] = object[1] = 4;
	secondary[12] = bg[16] = object[16] = 0x07000305U; /* DOUTU */
	secondary[13] = bg[17] = object[17] = 0xaf000000U; /* HALT */
}

static inline void pd10_sgx_stage6_fragment(u32 *use, u32 colour)
{
	use[0] = pd10_sgx_use_limm_lo(0, colour);
	/* LIMM o0, colour [skipinv end]. */
	use[1] = pd10_sgx_use_limm_hi(colour) | 0x00840001U;
}

/*
 * The diagnostic EOT task stores one word into the driver-owned PB, then runs
 * the ordinary emits. r1/r2 are free in the existing EOT program.
 */
static inline void pd10_sgx_stage6_eot_probe(u32 *use)
{
	u32 *eot = use + PD10_SGX_USE_EOT / 4;
	const u32 marker_va = PD10_SGX_PB_VA + PD10_SGX_PB_EOT_MARKER;

	memmove(eot + 10, eot, 14 * sizeof(*eot));
	eot[0] = pd10_sgx_use_limm_lo(1, marker_va);
	eot[1] = pd10_sgx_use_limm_hi(marker_va) | 0x00800000U;
	eot[2] = pd10_sgx_use_limm_lo(2, PD10_SGX_EOT_MARKER);
	eot[3] = pd10_sgx_use_limm_hi(PD10_SGX_EOT_MARKER) | 0x00800000U;
	eot[4] = pd10_sgx_use_st_lo(1, 0, 2);
	eot[5] = PD10_SGX_USE_ST_HI;
	eot[6] = PD10_SGX_USE_IDF_LO;
	eot[7] = PD10_SGX_USE_IDF_HI;
	eot[8] = PD10_SGX_USE_WDF_LO;
	eot[9] = PD10_SGX_USE_WDF_HI;
}

/*
 * Keep the same four PDS data rows and entry address. Any invocation of
 * the pixel-event program now launches the task without decoding in1.
 */
static inline void pd10_sgx_stage6_event_dispatch(u32 *pds)
{
	u32 *event = pds + PD10_SGX_PDS_EVENT / 4;

	memset(event, 0, 16 * sizeof(*event));
	event[pd10_sgx_pds_word(0, 0)] = 0x02000000U | (PD10_SGX_USE_EOT << 4);
	event[16] = PD10_SGX_PDS_INST_DOUTU;
	event[17] = PD10_SGX_PDS_INST_HALT;
}

static inline void pd10_sgx_stage6_event_probe(u32 *pds, u32 *use)
{
	u32 *eot = use + PD10_SGX_USE_EOT / 4;

	pd10_sgx_stage6_event_dispatch(pds);
	pd10_sgx_stage6_eot_probe(use);
	eot[10] = PD10_SGX_USE_NOP_END_LO;
	eot[11] = PD10_SGX_USE_NOP_END_HI;
}

/*
 * Keep the SGX530 dispatch priority (ptoff, EOT, default). All three paths
 * launch the known marker program using the same DOUTU operand layout.
 */
static inline void pd10_sgx_stage6_route_probe(u32 *pds, u32 *use)
{
	static const u32 code[] = {
		0xcf820870U, 0x8700c100U, 0x90000005U, /* if !(in1 & 8), test EOT */
		0x07000305U, 0xaf000000U,              /* DS0[0:1], DS1[0] */
		0xcf820c70U, 0x8700c100U, 0x9000000aU, /* if !(in1 & 2), default */
		0x07040305U, 0xaf000000U,              /* DS0[2:3], DS1[0] */
		0x07080305U, 0xaf000000U,              /* DS0[4:5], DS1[0] */
	};
	u32 *event = pds + PD10_SGX_PDS_EVENT / 4;
	u32 i;

	pd10_sgx_stage6_event_probe(pds, use);
	event[pd10_sgx_pds_word(1, 2)] = 8; /* DS1[2] */
	event[pd10_sgx_pds_word(1, 3)] = 2; /* DS1[3] */
	memcpy(event + 16, code, sizeof(code));
	for (i = 0; i < PD10_SGX_ROUTE_COUNT; i++) {
		u32 offset = PD10_SGX_USE_ROUTE + i * PD10_SGX_USE_ROUTE_STRIDE;
		u32 va = PD10_SGX_PB_VA + PD10_SGX_PB_ROUTE_MARKERS + 4 * i;
		u32 *shader = use + offset / 4;

		event[pd10_sgx_pds_word(0, 2 * i)] = 0x02000000U | (offset << 4);
		memcpy(shader, use + PD10_SGX_USE_EOT / 4, 12 * sizeof(*shader));
		shader[0] = pd10_sgx_use_limm_lo(1, va);
		shader[1] = pd10_sgx_use_limm_hi(va) | 0x00800000U;
	}
}

/* Select only the predicate. Keep DOUTU arguments and USSE unchanged. */
static inline void pd10_sgx_stage6_bit_probe(u32 *pds, u32 *use,
					    u32 mask, bool want_set)
{
	u32 *event = pds + PD10_SGX_PDS_EVENT / 4;

	pd10_sgx_stage6_event_probe(pds, use);
	event[pd10_sgx_pds_word(1, 2)] = mask;       /* DS1[2] */
	event[16] = 0xcf820870U; /* AND in1, DS1[2], DS1[0x30] */
	event[17] = 0x8700c100U; /* TSTZ DS1[0x30], p0 */
	event[18] = 0x90000004U; /* BRA p0 to instruction 4 */
	event[19] = want_set ? PD10_SGX_PDS_INST_DOUTU : PD10_SGX_PDS_INST_HALT;
	event[20] = want_set ? PD10_SGX_PDS_INST_HALT : PD10_SGX_PDS_INST_DOUTU;
	event[21] = PD10_SGX_PDS_INST_HALT;
}

/*
 * Two-bit selector. SGX530 encodings from The1TrueJoe/powervr_sgx
 * tools/tex/sgxtex.c (MIT): S1_IN(n)=2*(0x40+n), S2_DS1(w)=2*w.
 * DS0[0] bit 25 is set in the task word. Use it as a known calibration
 * source before interpreting IN0/IN1. All destinations are private PB slots.
 */
static inline void pd10_sgx_stage6_pair(u32 *pds, u32 *use, u32 scene, u32 pair)
{
	u32 *e = pds + PD10_SGX_PDS_EVENT / 4;
	u32 *c = e + 16;
	u32 i, src = scene == PD10_SGX_RENDER3D_IN0 ? 0x80U : 0x82U;

	pd10_sgx_stage6_event_probe(pds, use);
	for (i = 0; i < 4; i++) {
		u32 off = PD10_SGX_USE_ROUTE + i * PD10_SGX_USE_ROUTE_STRIDE;
		u32 *task = use + off / 4;
		u32 va = PD10_SGX_PB_VA + PD10_SGX_PB_ROUTE_MARKERS + 4 * i;

		e[pd10_sgx_pds_word(0, 2 * i)] = 0x02000000U | (off << 4);
		memcpy(task, use + PD10_SGX_USE_EOT / 4, 12 * sizeof(*task));
		task[0] = pd10_sgx_use_limm_lo(1, va);
		task[1] = pd10_sgx_use_limm_hi(va) | 0x00800000U;
	}
	if (scene == PD10_SGX_RENDER3D_CAL) {
		src = 0;
		e[pd10_sgx_pds_word(1, 2)] = (pair & 1U) ? 0x02000000U : 0;
		e[pd10_sgx_pds_word(1, 3)] = (pair & 2U) ? 0x02000000U : 0;
	} else if (scene == PD10_SGX_RENDER3D_FLAGS) {
		e[pd10_sgx_pds_word(1, 2)] = 4;
		e[pd10_sgx_pds_word(1, 3)] = 256;
	} else {
		e[pd10_sgx_pds_word(1, 2)] = 1U << (2 * pair);
		e[pd10_sgx_pds_word(1, 3)] = 2U << (2 * pair);
	}
	/* Branch on high bit first, then low bit. Absolute instruction indices. */
	c[0] = 0xcf000c70U | (src << 16);
	c[1] = 0x8700c100U;
	c[2] = 0x9000000aU;
	for (i = 0; i < 2; i++) {
		u32 *b = c + 3 + 7 * i;

		b[0] = 0xcf000870U | (src << 16);
		b[1] = 0x8700c100U;
		b[2] = 0x90000000U | (8 + 7 * i);
		b[3] = 0x07000305U | ((3 - 2 * i) << 18);
		b[4] = PD10_SGX_PDS_INST_HALT;
		b[5] = 0x07000305U | ((2 - 2 * i) << 18);
		b[6] = PD10_SGX_PDS_INST_HALT;
	}
}

static inline void pd10_sgx_stage6_use(u32 *use, u32 target_va, u32 colour)
{
	u32 *eot = use + PD10_SGX_USE_EOT / 4;
	const u32 values[] = {31U, 0U, 0x0003f03fU, 0x8000U, target_va};
	const u32 regs[] = {0U, 4U, 5U, 6U, 7U};
	u32 i;

	for (i = 0; i < 5; i++) {
		eot[2 * i] = pd10_sgx_use_limm_lo(regs[i], values[i]);
		eot[2 * i + 1] = pd10_sgx_use_limm_hi(values[i]) | 0x00800000U;
	}
	/* emitpix1, then emitpix2 [end] with BGRA8888 sideband 0x204. */
	eot[10] = 0x04210280U;
	eot[11] = 0xfb200000U;
	eot[12] = 0x01218380U;
	eot[13] = 0xfb240040U;
	use[PD10_SGX_USE_PTOFF / 4 + 1] = 0xf8348000U; /* ptoff [end] */
	use[PD10_SGX_USE_SECONDARY / 4 + 1] = PD10_SGX_USE_NOP_END_HI;
	pd10_sgx_stage6_fragment(use + PD10_SGX_USE_BG / 4, PD10_SGX_PBE_TILE_COLOUR);
	pd10_sgx_stage6_fragment(use + PD10_SGX_USE_OBJECT / 4, colour);
}

/* Tile (0,0), preserving the full render BO row pitch. */
static inline void pd10_sgx_stage6_pbe_tile(u32 *pds, u32 *use, u32 scene)
{
	u32 *event = pds + PD10_SGX_PDS_EVENT / 4;
	u32 *eot = use + PD10_SGX_USE_EOT / 4;
	const u32 last = PD10_SGX_PBE_TILE_SIDE - 1;
	const u32 clip = (last << 12) | last;

	if (scene != PD10_SGX_RENDER3D_ROUTE_TILE)
		pd10_sgx_stage6_event_dispatch(pds);
	/*
	 * Fixed tile (0,0): reuse the SGX530 tile word with write enable
	 * (bit 28) and last tile (bit 27) in DOUTU's third operand.
	 */
	if (scene != PD10_SGX_RENDER3D_ROUTE_TILE)
		event[pd10_sgx_pds_word(1, 0)] = 0x18000000U; /* DS1[0] */
	eot[4] = pd10_sgx_use_limm_lo(5, clip);
	eot[5] = pd10_sgx_use_limm_hi(clip) | 0x00800000U;
	if (scene != PD10_SGX_RENDER3D_NO_MARKER)
		pd10_sgx_stage6_eot_probe(use);
}

#endif
