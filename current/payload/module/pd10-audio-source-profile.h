/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef PD10_AUDIO_SOURCE_PROFILE_H
#define PD10_AUDIO_SOURCE_PROFILE_H

/*
 * MT6575 analog playback and internal-tone sequence, transcribed from the
 * GPL kernel driver by MediaTek (Chipeng, Stan Huang and Charlie Lu):
 * 4Fwolf/gs202-kernel-3.0.13
 * commit 29337a97a71535fac5e0d31b5c862e2e76a7bc5b
 * mediatek/platform/mt6575/kernel/drivers/sound/auddrv_kernel_driver.c
 * LouderSPKSound(), AudDrv_Clk_On(), AudDrv_probe().
 *
 * PCM register facts were independently checked in the public MT6575
 * LG vee5ss binary HAL, SHA256:
 * 31207bfdbe1516b2db4fc504b81f5840b31af4385de50613aa1c193d36bb750a.
 * No binary, disassembly or proprietary source code is included here.
 *
 * v32.19 also restores PCM initialization defaults from AudDrv_probe(),
 * cross-checked against active PD10 Android register captures. The internal
 * tone and analog power sequence are intentionally retained. This remains
 * SOURCE_DERIVED_UNVERIFIED, not a validated captured PD10 PCM profile.
 * PCM_READY identifies an implemented route, not verified audible output.
 * See ../native/AUDIO-SOURCE-PROFILE.md for source hashes and limitations.
 */
#define PD10_AUDIO_SOURCE_PROFILE_VERSION 1
#define PD10_AUDIO_SOURCE_PROFILE_RATE 48000
#define PD10_AUDIO_SOURCE_PCM_READY 1

enum pd10_audio_bank {
	PD10_AUDIO_BANK_AFE,
	PD10_AUDIO_BANK_ABB,
};

struct pd10_audio_step {
	u16 offset;
	u8 bank;
	u32 mask;
	u32 value;
	u32 delay_us;
};

/*
 * All analog values occupy the low 16 bits. AudDrv_probe() uses 0xffff
 * masks for the same AUDIO_CON registers. Preserve the upper halfword.
 * Repeated AUDIO_CON9 writes are intentional and must not be coalesced.
 * The amplifier must remain muted while this sequence is applied.
 */
static const struct pd10_audio_step pd10_source_analog[] = {
	{ 0x30c, PD10_AUDIO_BANK_ABB, 0x0002, 0x0000, 0 }, /* bias on */
	{ 0x300, PD10_AUDIO_BANK_ABB, 0xffff, 0x0000, 0 }, /* AUDIO_CON0 */
	{ 0x304, PD10_AUDIO_BANK_ABB, 0xffff, 0x0c0c, 0 }, /* AUDIO_CON1 */
	{ 0x308, PD10_AUDIO_BANK_ABB, 0xffff, 0x000c, 0 }, /* AUDIO_CON2 */
	{ 0x30c, PD10_AUDIO_BANK_ABB, 0xffff, 0x01b0, 0 }, /* AUDIO_CON3 */
	{ 0x310, PD10_AUDIO_BANK_ABB, 0xffff, 0x1818, 0 }, /* AUDIO_CON4 */
	{ 0x314, PD10_AUDIO_BANK_ABB, 0xffff, 0x0440, 0 }, /* AUDIO_CON5 */
	{ 0x318, PD10_AUDIO_BANK_ABB, 0xffff, 0x0533, 0 }, /* AUDIO_CON6 */
	{ 0x31c, PD10_AUDIO_BANK_ABB, 0xffff, 0x003f, 0 }, /* AUDIO_CON7 */
	{ 0x320, PD10_AUDIO_BANK_ABB, 0xffff, 0x0000, 0 }, /* AUDIO_CON8 */
	{ 0x324, PD10_AUDIO_BANK_ABB, 0xffff, 0x0052, 0 }, /* decoder stage 1 */
	{ 0x338, PD10_AUDIO_BANK_ABB, 0xffff, 0x0040, 0 }, /* AUDIO_CON14 */
	{ 0x344, PD10_AUDIO_BANK_ABB, 0xffff, 0x0000, 0 }, /* AUDIO_CON17 */
	{ 0x324, PD10_AUDIO_BANK_ABB, 0xffff, 0x0057, 0 }, /* decoder stage 2 */
	{ 0x328, PD10_AUDIO_BANK_ABB, 0xffff, 0x01a1, 0 }, /* AUDIO_CON10 */
	{ 0x400, PD10_AUDIO_BANK_ABB, 0xffff, 0x102b, 0 }, /* AUDIO_NCP0 */
	{ 0x404, PD10_AUDIO_BANK_ABB, 0xffff, 0x0600, 0 }, /* AUDIO_NCP1 */
	{ 0x440, PD10_AUDIO_BANK_ABB, 0xffff, 0x1030, 0 }, /* AUDIO_LDO0 */
	{ 0x444, PD10_AUDIO_BANK_ABB, 0xffff, 0x3010, 0 }, /* AUDIO_LDO1 */
	{ 0x448, PD10_AUDIO_BANK_ABB, 0xffff, 0x0013, 0 }, /* AUDIO_LDO2 */
	{ 0x480, PD10_AUDIO_BANK_ABB, 0xffff, 0x2920, 0 }, /* AUDIO_GLB0 */
	{ 0x484, PD10_AUDIO_BANK_ABB, 0xffff, 0x0000, 0 }, /* AUDIO_GLB1 */
	{ 0x4c4, PD10_AUDIO_BANK_ABB, 0xffff, 0x0001, 0 }, /* AUDIO_REG1 */
};

/*
 * Fixed 48 kHz, stereo, 16-bit DL1 memory playback to the analog DAC.
 * Numeric routing fields and DAC/SRC rate encodings are hardware facts
 * from Afe_DL_Start(0) and Afe_Set_Stereo in the binary identified above.
 * Analog wiring is supplied by the GPL sequence above, also checked
 * against the original PD10 kernel binary. DMA and AFE/DL1 enable remain
 * the ALSA driver's responsibility; this table never starts the engine.
 *
 * DAC_CON1 rate is 0xa; SRC2 rate is 8. They are different encodings.
 * SDM gain 0x10 is the GPL register header's documented -6 dB default.
 * SRC2 mute speed bits 10:9 come from GPL AudDrv_probe().
 * AudDrv_probe() also initializes CONN4[31] and clears the complete SDM
 * register. Copying only LouderSPKSound()'s later masked writes left stale
 * SDM bits 15:8 behind (0x00007f10 in the PD10 Linux capture). The live
 * Android capture has SDM=0x1e; retain our quieter gain=0x10 but initialize
 * the whole register, with the old value saved in the driver's undo journal.
 */
static const struct pd10_audio_step pd10_source_pcm[] = {
	{ 0x200, PD10_AUDIO_BANK_AFE, 0x40000000, 0x00000000, 0 },
	{ 0x024, PD10_AUDIO_BANK_AFE, 0x08000000, 0x08000000, 0 },
	{ 0x028, PD10_AUDIO_BANK_AFE, 0x00020000, 0x00020000, 0 },
	{ 0x030, PD10_AUDIO_BANK_AFE, 0x80000000, 0x80000000, 0 },
	{ 0x014, PD10_AUDIO_BANK_AFE, 0x0018000f, 0x0008000a, 0 },
	/* AFE+0x100 is reserved in the MT6575 GPL map. PD10 readback stays zero. */
	{ 0x110, PD10_AUDIO_BANK_AFE, 0xffffffff, 0x08800000, 0 },
	{ 0x168, PD10_AUDIO_BANK_AFE, 0xffffffff, 0x0000001e, 0 },
	{ 0x100, PD10_AUDIO_BANK_ABB, 0x00008020, 0x00008020, 0 },
};
/* Separate SRC2 from the route so bounded test devices can move its
 * programming after AFE enable, without touching DMA or analog rails.
 * AudDrv_probe() clears SRC2_1 and initializes SRC2_2's low half to 0xffff
 * before later playback writes. Reproduce those defaults in this owned PCM
 * path so incoming bootloader bits cannot leak through the old masks.
 * Android captured SRC2_1=0x73000603 at 44.1 kHz; 48 kHz requires 0x83...
 * Android captured SRC2_2=0xffffffff. Keep the existing, lower upper-half
 * gain 0xf000 and initialize the low half; its channel meaning is not assumed.
 */
static const struct pd10_audio_step pd10_source_pcm_src2[] = {
	{ 0x10c, PD10_AUDIO_BANK_AFE, 0xffffffff, 0xffffffff, 0 },
	{ 0x108, PD10_AUDIO_BANK_AFE, 0xffffffff, 0x83000603, 0 },
};

/*
 * Digital preparation for the documented internal tone. The caller must:
 *   1. keep DL1 and the external amplifier off;
 *   2. apply analog and digital preparation;
 *   3. limit SRC/SDM gain before enabling the signal;
 *   4. set AFE_DAC_CON0 bit0, wait >=150 us, then set TOP_CONTROL_0 bit30;
 *   5. enable the amplifier for a bounded interval and shut it down first.
 * The 0xf000 SRC gain is the source's reference value, NOT a safe default
 * for a test. Explicit documented alternatives: 0x0040 = -66 dBv, 0 = mute.
 */
static const struct pd10_audio_step pd10_source_tone[] = {
	{ 0x200, PD10_AUDIO_BANK_AFE, 0x40000000, 0x00000000, 0 },
	{ 0x108, PD10_AUDIO_BANK_AFE, 0xf3000003, 0x83000003, 0 },
	{ 0x10c, PD10_AUDIO_BANK_AFE, 0xffff0000, 0xf0000000, 0 },
	{ 0x118, PD10_AUDIO_BANK_AFE, 0xffffffff, 0x08828828, 0 },
	{ 0x168, PD10_AUDIO_BANK_AFE, 0xffff00ff, 0x0000001e, 0 },
	{ 0x110, PD10_AUDIO_BANK_AFE, 0xffffffff, 0x08800000, 0 },
	{ 0x100, PD10_AUDIO_BANK_ABB, 0x00008020, 0x00008020, 0 },
};

/*
 * Quiesce before restoring the saved state. Analog order comes from
 * AudDrv_probe(). The source explicitly leaves AUDIO_GLB0 enabled.
 * Caller has already disabled the amplifier and stopped AFE/DL1.
 * Intersect every mask with the actual undo journal: PCM does not own
 * AFE+0x118. Neither path owns reserved AFE+0x100.
 */
static const struct pd10_audio_step pd10_source_poweroff[] = {
	{ 0x10c, PD10_AUDIO_BANK_AFE, 0xffff0000, 0x00000000, 0 },
	{ 0x200, PD10_AUDIO_BANK_AFE, 0x40000000, 0x00000000, 0 },
	{ 0x118, PD10_AUDIO_BANK_AFE, 0xffffffff, 0x00000000, 0 },
	{ 0x108, PD10_AUDIO_BANK_AFE, 0x00000001, 0x00000000, 0 },
	{ 0x30c, PD10_AUDIO_BANK_ABB, 0x0000ffff, 0x00000002, 0 },
	{ 0x324, PD10_AUDIO_BANK_ABB, 0x00000002, 0x00000000, 0 },
	{ 0x338, PD10_AUDIO_BANK_ABB, 0x000000f0, 0x00000000, 0 },
	{ 0x404, PD10_AUDIO_BANK_ABB, 0x00000800, 0x00000800, 0 },
	{ 0x448, PD10_AUDIO_BANK_ABB, 0x0000ffff, 0x00000000, 0 },
	{ 0x4c4, PD10_AUDIO_BANK_ABB, 0x00000001, 0x00000000, 0 },
};

/*
 * MT6575 Voice Uplink (VUL) 16 kHz capture path from ABB ADC/MICBIAS.
 * Analog bias and PGA/ADC power-up (AUDIO_CON20..32) + AFE UL_SRC_0 (0x114).
 */
static const struct pd10_audio_step pd10_source_capture_analog[] = {
	{ 0x100, PD10_AUDIO_BANK_ABB, 0x8020, 0x8020, 0 }, /* ABB audio clock */
	{ 0x400, PD10_AUDIO_BANK_ABB, 0xffff, 0x102b, 0 }, /* AUDIO_NCP0 */
	{ 0x404, PD10_AUDIO_BANK_ABB, 0x0e00, 0x0600, 0 }, /* AUDIO_NCP1 */
	{ 0x440, PD10_AUDIO_BANK_ABB, 0x1fff, 0x1030, 0 }, /* AUDIO_LDO0 */
	{ 0x444, PD10_AUDIO_BANK_ABB, 0xffff, 0x3010, 0 }, /* AUDIO_LDO1 */
	{ 0x448, PD10_AUDIO_BANK_ABB, 0x0013, 0x0013, 0 }, /* AUDIO_LDO2 */
	{ 0x480, PD10_AUDIO_BANK_ABB, 0xffff, 0x2920, 0 }, /* AUDIO_GLB0 */
	{ 0x484, PD10_AUDIO_BANK_ABB, 0xffff, 0x0000, 0 }, /* AUDIO_GLB1 */
	{ 0x4c4, PD10_AUDIO_BANK_ABB, 0x0001, 0x0001, 0 }, /* AUDIO_REG1 */
	{ 0x30c, PD10_AUDIO_BANK_ABB, 0x0002, 0x0000, 0 }, /* AUDIO_CON3: bias on */
	{ 0x3ac, PD10_AUDIO_BANK_ABB, 0xffff, 0x8000, 200 }, /* AUDIO_CON31 */
	{ 0x380, PD10_AUDIO_BANK_ABB, 0xffff, 0x3f3f, 0 }, /* AUDIO_CON20: uplink preamp gain */
	{ 0x3b8, PD10_AUDIO_BANK_ABB, 0xffff, 0x8000, 0 }, /* AUDIO_CON34: VMIC power */
	{ 0x338, PD10_AUDIO_BANK_ABB, 0xc0c0, 0x00c0, 200 }, /* AUDIO_CON14: uplink preamp */
	{ 0x390, PD10_AUDIO_BANK_ABB, 0xffff, 0x0000, 0 }, /* AUDIO_CON24: analog mic */
	{ 0x38c, PD10_AUDIO_BANK_ABB, 0xffff, 0xcc00, 200 }, /* AUDIO_CON23: L/R ADC + preamp on */
	{ 0x384, PD10_AUDIO_BANK_ABB, 0xffff, 0x1100, 0 }, /* AUDIO_CON21: L preamp input mic1 */
	{ 0x388, PD10_AUDIO_BANK_ABB, 0xffff, 0x1100, 0 }, /* AUDIO_CON22: R preamp input mic1 */
};

static const struct pd10_audio_step pd10_source_capture_ul[] = {
	{ 0x014, PD10_AUDIO_BANK_AFE, 0x0080f000, 0x00004000, 0 }, /* DAC_CON1: AWB 16 kHz stereo */
	{ 0x028, PD10_AUDIO_BANK_AFE, 0x84000000, 0x84000000, 0 }, /* AFE_CONN2: UL_SRC -> AWB */
	{ 0x114, PD10_AUDIO_BANK_AFE, 0x001e0783, 0x000a0001, 0 }, /* AFE_UL_SRC_0: 16 kHz (SR<<17|SR<<19), UL_SRC_ON */
};

static const struct pd10_audio_step pd10_source_capture_poweroff[] = {
	{ 0x114, PD10_AUDIO_BANK_AFE, 0x00000003, 0x00000000, 0 }, /* AFE_UL_SRC_0 off */
	{ 0x028, PD10_AUDIO_BANK_AFE, 0x84000000, 0x00000000, 0 }, /* AFE_CONN2: disconnect UL_SRC -> AWB */
	{ 0x38c, PD10_AUDIO_BANK_ABB, 0xffff, 0x4400, 0 }, /* AUDIO_CON23: close MIC power */
	{ 0x3b8, PD10_AUDIO_BANK_ABB, 0xffff, 0x0000, 0 }, /* AUDIO_CON34: VMIC off */
	{ 0x3ac, PD10_AUDIO_BANK_ABB, 0xffff, 0x0000, 0 }, /* AUDIO_CON31 off */
	{ 0x380, PD10_AUDIO_BANK_ABB, 0xffff, 0x0000, 0 }, /* AUDIO_CON20: gain 0 */
};

#endif
