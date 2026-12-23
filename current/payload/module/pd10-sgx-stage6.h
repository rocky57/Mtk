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

/*
 * PD10 Android libsrv_um.so 91ff200d, ARM 0x1d9f4..0x1db58
 * packs pitch and clip, 0x1c3f8..0x1c428 packs X:Y last tile.
 * Cross-checked against ec4f94e tools/tex/sgxtex.c sgxpbe_words and
 * drm/tests/powervr_sgx_blit.c host region streams. The 12-bit extent
 * and pitch/2-1 reproduce b159 R5=0x3f03f and R0=31 for 64x64.
 * The first four pages retain the original object and background.
 */
struct pd10_frame_layout {
	u32 cols, rows, streams, headers, bytes, last, pitch, extent, target_bytes;
};

static inline int pd10_layout(struct pd10_frame_layout *l, u32 w, u32 h)
{
	u32 count;

	if (w < 64 || w > 1024 || (w & 31) || h < 64 || h > 600)
		return 0;
	l->cols = w / 16;
	l->rows = (h + 15) / 16;
	count = l->cols * l->rows;
	l->streams = PD10_SGX_PB_BYTES;
	l->headers = l->streams + count * 64;
	l->bytes = (l->headers + count * 12 + 4095) & ~4095U;
	l->last = ((l->cols - 1) << 16) | (l->rows - 1);
	l->pitch = (w - 1) >> 1;
	l->extent = ((h - 1) << 12) | (w - 1);
	l->target_bytes = w * l->rows * 16 * 4 + 4096;
	return l->bytes <= PD10_SGX_BIF_TEST_VA - PD10_SGX_PB_VA;
}

/*
 * FRAME owns separate region streams above PD10_SGX_PB_BYTES. Reuse
 * the legacy scratch area below BG for 8 x 10 blocks of 128 bytes.
 * Each stream selects one object by the dword offset of its ISPA.
 * All three vertices have identical depth and attributes. Within a
 * 128x64 block the half planes x>=left, y>=top, x+y<=edge are unchanged
 * by raising left/top to the block origin and limiting the leg to 192.
 * The ISP still rasterizes directly into one full-sized output.
 */
static inline u32 pd10_frame_object(u32 *pb, const u32 *v, u32 x, u32 y)
{
	u32 bx = x & ~127U, by = y & ~63U;
	u32 left, top, edge, leg, off, j;

	if (v[0] != v[4] || v[3] != v[5] || v[2] <= v[0] ||
	    v[1] <= v[3] || v[2] - v[0] != v[1] - v[3])
		return 9; /* General triangle uses the original object. */

	edge = v[0] + v[1];
	if (x + 16 <= v[0] || y + 16 <= v[3] ||
	    (x > v[0] ? x : v[0]) + (y > v[3] ? y : v[3]) >= edge)
		return 0; /* Background only. */

	left = bx > v[0] ? bx : v[0];
	top = by > v[3] ? by : v[3];
	leg = edge - left - top;
	if (leg > 192)
		leg = 192;
	off = 32 * (1 + (by / 64) * 8 + bx / 128);
	for (j = 0; j < 20; j++)
		pb[off + j] = pb[j];
	pb[off + 14] = pd10_sgx_xy(left, top + leg);
	pb[off + 16] = pd10_sgx_xy(left + leg, top);
	pb[off + 18] = pd10_sgx_xy(left, top);
	return off + 9;
}

/* Small solid jobs fit the original Stage 6 parameter buffer. */
static inline void pd10_frame_compact(struct pd10_frame_layout *l)
{
	u32 count = l->cols * l->rows;

	if (count <= (PD10_SGX_PB_HEADERS - PD10_SGX_PB_STREAMS) / 64 &&
	    count <= (PD10_SGX_PB_BG - PD10_SGX_PB_HEADERS) / 12) {
		l->streams = PD10_SGX_PB_STREAMS;
		l->headers = PD10_SGX_PB_HEADERS;
		l->bytes = PD10_SGX_PB_BYTES;
	}
}

static inline void pd10_frame_state(u32 *pb, u32 *use,
				    const struct pd10_frame_layout *l,
				    const struct pd10_sgx_frame *frame)
{
	u32 *eot = use + PD10_SGX_USE_EOT / 4;
	u32 *bg = pb + PD10_SGX_PB_BG / 4;
	u32 i, n = l->cols * l->rows;

	bg[13] = pd10_sgx_xy(frame->width, 0);
	bg[15] = pd10_sgx_xy(0, frame->height);
	for (i = 0; i < n; i++) {
		u32 addr = l->streams + 64 * i;
		u32 *stream = pb + addr / 4;
		u32 *header = pb + l->headers / 4 + 3 * i;

		stream[1] = l->streams == PD10_SGX_PB_STREAMS ? 9 :
			pd10_frame_object(pb, frame->triangle.xy,
					      (i % l->cols) * 16, (i / l->cols) * 16);
		stream[0] = stream[1] ? 0x44a8ffffU : 0xc0000000U;
		stream[2] = 0xc0000000U;
		header[0] = (((i % l->cols) * 2) << 16) | ((i / l->cols) * 2);
		header[1] = addr;
		header[2] = 0;
		if (i == n - 1)
			header[0] |= 0x90000000U;
	}
	eot[0] = pd10_sgx_use_limm_lo(0, l->pitch);
	eot[1] = pd10_sgx_use_limm_hi(l->pitch) | 0x00800000U;
	eot[4] = pd10_sgx_use_limm_lo(5, l->extent);
	eot[5] = pd10_sgx_use_limm_hi(l->extent) | 0x00800000U;
	pd10_sgx_stage6_fragment(use + PD10_SGX_USE_BG / 4,
				 0xff000000U | frame->background);
}

/*
 * libsrv_um.so 91ff200d, offset 0x21dbc: SOP2 o0,pa0,o0.
 * Use r0 instead of pa0 (src1 bank 0); the source is a packed LIMM.
 * ec4f94e sgx_frame.c:sgxws_blend_words, DOUTU temps in groups of 4.
 */
static inline void pd10_material(u32 *pb, u32 *pds, u32 *use,
				const struct pd10_sgx_frame *f, u32 texture_va)
{
	u32 *obj = use + PD10_SGX_USE_OBJECT / 4;

	if (f->flags & PD10_FRAME_BLEND) {
		u32 rgba = (f->alpha << 24) | f->triangle.rgb;

		pds[PD10_SGX_PDS_OBJECT / 4] |= 1U << 24;
		obj[0] = pd10_sgx_use_limm_lo(0, rgba);
		obj[1] = pd10_sgx_use_limm_hi(rgba) | 0x00800000U;
		obj[2] = 0x10000000U;
		obj[3] = 0x80848addU;
	}
	if (f->flags & PD10_FRAME_TEXTURE) {
		u32 *p = pds + PD10_SGX_PDS_BG / 4;
		u32 *bg = pb + PD10_SGX_PB_BG / 4;
		u32 *shader = use + PD10_SGX_USE_BG / 4;

		/* Stock MTK transfer PDS at 0x22450, decoded per PDS.md MOVS.
		 * DOUTI DS0[2], DOUTT DS0[4:5], DS1[1]. Linear BGRA8,
		 * MTK 0x14564..0x145a4 sets iterator 0xf800, TEXDEP;
		 * 0x1df20..30 sets task word 2, 0x1d4ac..fc assigns slots.
		 * 0x1dc48..50 and 0x1dd4c..88 pack texture state. */
		p[0] |= 1U << 20;
		p[3] = texture_va;
		p[1] = 0;
		p[2] = 0x20U;
		p[4] = 0x0000f800U;
		p[8] = 0x001e0090U;
		p[9] = 0x6c000000U | ((f->width - 1) << 12) | (f->height - 1);
		p[16] = 0x07000305U;
		p[17] = 0x07040002U;
		p[18] = 0x07080384U;
		p[19] = 0xaf000000U;
		bg[13] = pd10_sgx_xy(0, f->width);
		bg[15] = pd10_sgx_xy(f->height, 0);
		shader[0] = 0xa0000000U;
		shader[1] = 0x50841009U; /* OR o0,pa0,pa0 */
	}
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

/* Each FRAME region has room for 7 object links and a terminator.
 * Each quad contributes two links. Keep object PDS, USSE and parameter
 * blocks within their existing pages. No userspace instructions or VAs. */
static inline int pd10_scene_valid(const struct pd10_scene *a)
{
 u32 i;
 if (a->version != PD10_SGX_ABI || !a->target || a->target==a->texture ||
     a->reserved || a->count>PD10_RECT_MAX || a->background>0xffffff ||
     (a->flags & ~(PD10_RGB565_OUT|PD10_RGB565_IN|PD10_LINEAR)) ||
     (!a->texture && (a->flags & (PD10_RGB565_IN|PD10_LINEAR)))) return 0;
 for(i=0;i<a->count;i++){
  const struct pd10_rect *r=&a->rects[i];
  if(!r->w || !r->h || r->x>=1024 || r->y>=600 ||
     r->w>1024-r->x || r->h>600-r->y) return 0;
 }
 return 1;
}

static inline int pd10_scene_build(u32 *pb,u32 *pds,u32 *use,const struct pd10_scene *a)
{
 u32 i;
 /* Experimental format fields from sgxtex.h and sgxtex_blit_source.
  * Require on-device readback before enabling scanout. */
 if(a->flags&PD10_RGB565_OUT)
  use[PD10_SGX_USE_EOT/4+12]=0x00218380U|(3U<<22);
 if(a->flags&PD10_RGB565_IN)
  pds[PD10_SGX_PDS_BG/4+9]=0x65000000U|(1023U<<12)|599U;
 if(a->flags&PD10_LINEAR) pds[PD10_SGX_PDS_BG/4+8]|=0x1400U;
 for(i=0;i<64*38;i++)
  pb[PD10_SGX_PB_BYTES/4+16*i]=0xc0000000U;
 for(i=0;i<a->count;i++){
  const struct pd10_rect *r=&a->rects[i];
  u32 po=0x300+96*i,uo=0x300+32*i,off=32+64*i;
  u32 *task=pds+po/4,*shader=use+uo/4;
  u32 x=r->x,y=r->y,endx=x+r->w,endy=y+r->h,tx,ty,j;
  memcpy(task,pds+PD10_SGX_PDS_OBJECT/4,18*sizeof(u32));
  task[0]=uo<<4;
  if((r->rgba>>24)==255)
   pd10_sgx_stage6_fragment(shader,r->rgba);
  else {
   task[0]|=1U<<24;
   shader[0]=pd10_sgx_use_limm_lo(0,r->rgba);
   shader[1]=pd10_sgx_use_limm_hi(r->rgba)|0x00800000U;
   shader[2]=0x10000000U;
   shader[3]=0x80848addU;
  }
  for(j=0;j<2;j++){
   u32 *o=pb+off+32*j;
   memcpy(o,pb,20*sizeof(u32));
   o[2]=(4U<<26)|(po>>4);
   o[14]=pd10_sgx_xy(j?endx:x,j?y:endy);
   o[16]=pd10_sgx_xy(j?x:endx,j?endy:y);
   o[18]=pd10_sgx_xy(j?endx:x,j?endy:y);
  }
  for(ty=y/16;ty<=(endy-1)/16;ty++)
   for(tx=x/16;tx<=(endx-1)/16;tx++){
    u32 *s=pb+PD10_SGX_PB_BYTES/4+16*(64*ty+tx);
    for(j=0;j<12 && s[j]!=0xc0000000U;j+=4) {}
    if(j==12) return 0;
    s[j]=s[j+2]=0x44a8ffffU;
    s[j+1]=off+9;
    s[j+3]=off+41;
    s[j+4]=0xc0000000U;
   }
 }
 return 1;
}
#endif
