#!/usr/bin/env python3
"""Compile the production table and check its hardware ownership contract.

This checks source data, not audible output. The native-driver host harness
separately exercises execution, readback failures, rollback and exclusion.
"""

import json
import os
from pathlib import Path
import shlex
import subprocess
import tempfile
import unittest


MODULE = Path(__file__).resolve().parents[1] / "module"
STOCK = Path(__file__).resolve().parent / "fixtures" / "pd10-stock-pcm-20261218.json"


class SourceProfile(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        code = r'''
#include <stdint.h>
#include <stdio.h>
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
#include "pd10-audio-source-profile.h"
static void dump(const char *name, const struct pd10_audio_step *p, size_t n)
{
    size_t i;
    for (i = 0; i < n; ++i)
        printf("%s %u %u %u %u %u\n", name, p[i].offset, p[i].bank,
               p[i].mask, p[i].value, p[i].delay_us);
}
#define DUMP(name) dump(#name, name, sizeof(name) / sizeof(name[0]))
int main(void)
{
    printf("profile %u %u %u\n", PD10_AUDIO_SOURCE_PROFILE_VERSION,
           PD10_AUDIO_SOURCE_PROFILE_RATE, PD10_AUDIO_SOURCE_PCM_READY);
    DUMP(pd10_source_analog);
    DUMP(pd10_source_pcm);
    DUMP(pd10_source_pcm_src2);
    DUMP(pd10_source_tone);
    DUMP(pd10_source_poweroff);
    return 0;
}
'''
        with tempfile.TemporaryDirectory(prefix="pd10-audio-source-") as temp:
            path = Path(temp)
            source, binary = path / "check.c", path / "check"
            source.write_text(code, encoding="utf-8")
            compiler = (os.environ.get("HOSTCC") or os.environ.get("HOST_CC")
                        or os.environ.get("CC") or "cc")
            command = shlex.split(compiler)
            command += ["-std=c11", "-Wall", "-Wextra", "-Werror",
                        "-I", str(MODULE), str(source), "-o", str(binary)]
            subprocess.run(command, check=True, capture_output=True, text=True)
            lines = subprocess.check_output([str(binary)], text=True).splitlines()
        cls.tables = {}
        for line in lines:
            name, *values = line.split()
            cls.tables.setdefault(name, []).append(tuple(map(int, values)))
        cls.stock = json.loads(STOCK.read_text(encoding="utf-8"))["captures"]

    def table(self, name):
        return self.tables["pd10_source_" + name]

    def test_source_implements_only_the_documented_48k_pcm_candidate(self):
        # READY means the source route exists, not that sound was measured.
        # This is the table schema accepted by resolve-audio.py, not a
        # runtime release number; v32.19 preserves that schema.
        self.assertEqual(self.tables["profile"], [(1, 48000, 1)])

    def test_no_dma_irq_or_engine_enable_in_tables(self):
        # DMA base/current/end, AFE_DAC_CON0 and IRQ remain driver-owned.
        allowed = {0x108, 0x10c, 0x110, 0x118, 0x168, 0x200}
        for name in ("analog", "pcm", "pcm_src2", "tone", "poweroff"):
            for offset, bank, mask, value, delay in self.table(name):
                if bank == 0:
                    self.assertIn(offset, allowed | ({0x14, 0x24, 0x28, 0x30}
                                                    if name == "pcm" else set()))
                    if offset == 0x200:
                        self.assertEqual((mask, value), (1 << 30, 0))

    def test_pcm_route_and_distinct_rate_encodings(self):
        digital = {offset: (mask, value) for offset, bank, mask, value, delay
                   in self.table("pcm") + self.table("pcm_src2") if bank == 0}
        # Independent binary evidence: normal MODE_DAC and Set_Stereo.
        self.assertEqual(digital[0x24], (1 << 27, 1 << 27))
        self.assertEqual(digital[0x28], (1 << 17, 1 << 17))
        self.assertEqual(digital[0x30], (1 << 31, 1 << 31))
        dac_mask, dac = digital[0x14]
        self.assertEqual(dac_mask, 0x0018000f)
        self.assertEqual(dac & 0xf, 10)  # 48 kHz DL1 encoding
        self.assertEqual(dac & (1 << 19), 1 << 19)  # memory master
        self.assertEqual(dac & (1 << 20), 0)  # stereo
        src_mask, src = digital[0x108]
        # AudDrv_probe clears the full register before playback; the PCM
        # candidate now carries that initialization into its owned path.
        self.assertEqual(src_mask, 0xffffffff)
        self.assertEqual(src >> 28, 8)  # 48 kHz SRC encoding
        self.assertEqual(src & 0x0300063b, 0x03000603)
        self.assertNotIn(0x100, digital)
        self.assertEqual(digital[0x110], (0xffffffff, 0x08800000))
        self.assertEqual(digital[0x168], (0xffffffff, 0x10))

    def test_stock_defaults_replace_dirty_bootloader_state(self):
        # Execute the compiled production tables against observed dirty Linux
        # defaults and unrelated sentinel bits. This is a table contract test;
        # test-audio-driver.py executes real prepare/rollback/readback logic.
        initial = {
            (0, 0x108): 0x0f000000,
            (0, 0x10c): 0,
            (0, 0x168): 0x00007f00,
            (0, 0x30): 0x00123456,
            (0, 0x24): 0x100,
            (0, 0x28): 0x80,
            (0, 0x14): 0x40000000,
            (0, 0x10): 0x3000,  # engine and DMA still belong to ALSA
            (0, 0x40): 0xc2038000,
            (0, 0x44): 0xc2038100,
            (0, 0x48): 0xc203afff,
            (0, 0x3a0): 0x90,
            (0, 0x118): 0x12345678,  # tone source is unrelated to PCM
            (1, 0x100): 0xdead0000,
        }
        registers = dict(initial)
        changed = set()
        for offset, bank, mask, value, delay in self.table("pcm") + self.table("pcm_src2"):
            key = bank, offset
            old = registers.get(key, 0)
            registers[key] = (old & ~mask) | value
            changed.add(key)
        self.assertEqual(registers[0, 0x108], 0x83000603)
        self.assertEqual(registers[0, 0x10c], 0xf000ffff)
        self.assertEqual(registers[0, 0x168], 0x10)
        self.assertEqual(registers[0, 0x30], 0x80123456)
        self.assertEqual(registers[0, 0x24], 0x08000100)
        self.assertEqual(registers[0, 0x28], 0x00020080)
        self.assertEqual(registers[0, 0x14], 0x4008000a)
        self.assertEqual(registers[1, 0x100], 0xdead8020)
        for key in ((0, 0x10), (0, 0x40), (0, 0x44), (0, 0x48),
                    (0, 0x3a0), (0, 0x118)):
            self.assertNotIn(key, changed)
            self.assertEqual(registers[key], initial[key])

    def test_active_stock_capture_matches_defaults_but_not_48k_rate(self):
        digital = {offset: value for offset, bank, mask, value, delay
                   in self.table("pcm") + self.table("pcm_src2") if bank == 0}
        for phase in ("mp3-low", "mp3-high"):
            stock = {key: int(value, 16) for key, value
                     in self.stock[phase]["registers"].items()}
            # The captured Android stream is 44.1 kHz. Only rate-independent
            # fields transfer directly to the existing 48 kHz PCM contract.
            self.assertEqual(stock["AFE_DAC_CON1"] & 0xf, 9)
            self.assertEqual(stock["AFE_DL_SRC2_1"] >> 28, 7)
            self.assertEqual(digital[0x14] & 0xf, 10)
            self.assertEqual(digital[0x108] >> 28, 8)
            self.assertEqual(digital[0x108] & 0x0fffffff,
                             stock["AFE_DL_SRC2_1"] & 0x0fffffff)
            self.assertEqual(digital[0x10c] & 0xffff,
                             stock["AFE_DL_SRC2_2"] & 0xffff)
            self.assertEqual(digital[0x30], stock["AFE_CONN4"])
            self.assertEqual(digital[0x110], stock["AFE_DL_SDM_CON0"])
            self.assertEqual(digital[0x168] & ~0x3f,
                             stock["AFE_SDM_GAIN_STAGE"] & ~0x3f)
            # Conservative gain is an explicit choice, not a byte-for-byte
            # claim that the source profile is the captured Android profile.
            self.assertEqual(digital[0x168] & 0x3f, 0x10)
            self.assertEqual(stock["AFE_SDM_GAIN_STAGE"] & 0x3f, 0x1e)
            self.assertEqual(digital[0x10c] >> 16, 0xf000)
            self.assertEqual(stock["AFE_DL_SRC2_2"] >> 16, 0xffff)

    def test_pcm_and_tone_own_only_their_distinct_source_fields(self):
        pcm = {offset for offset, bank, *_ in self.table("pcm") + self.table("pcm_src2") if bank == 0}
        tone = {offset for offset, bank, *_ in self.table("tone") if bank == 0}
        self.assertNotIn(0x118, pcm)  # no internal tone source programmed
        self.assertNotIn(0x100, tone)  # reserved on MT6575
        self.assertNotIn(0x100, pcm)
        shutdown = {offset: value for offset, bank, mask, value, delay
                    in self.table("poweroff") if bank == 0}
        self.assertNotIn(0x100, shutdown)
        self.assertEqual({off for off, bank, *_ in self.table("pcm_src2") if bank == 0}, {0x108, 0x10c})
        self.assertEqual(shutdown[0x108], 0)
        self.assertEqual(shutdown[0x118], 0)

    def test_only_documented_abb_playback_registers(self):
        allowed = {0x100, *range(0x300, 0x32c, 4), 0x338, 0x344,
                   0x400, 0x404, 0x440, 0x444, 0x448, 0x480, 0x484, 0x4c4}
        for name in ("analog", "pcm", "pcm_src2", "tone", "poweroff"):
            for offset, bank, mask, value, delay in self.table(name):
                if bank == 1:
                    self.assertIn(offset, allowed)
                    self.assertEqual(mask & 0xffff0000, 0)
                    if offset == 0x100:
                        self.assertEqual((mask, value), (0x8020, 0x8020))

    def test_ordered_decoder_and_power_start_are_retained(self):
        analog = self.table("analog")
        decoder = [(mask, value) for offset, bank, mask, value, delay in analog
                   if offset == 0x324]
        self.assertEqual(decoder, [(0xffff, 0x52), (0xffff, 0x57)])
        power = [offset for offset, bank, mask, value, delay in analog
                 if offset >= 0x400]
        self.assertEqual(power, [0x400, 0x404, 0x440, 0x444, 0x448,
                                 0x480, 0x484, 0x4c4])
        self.assertEqual(analog[0], (0x30c, 1, 2, 0, 0))

    def test_poweroff_disables_analog_path_before_rails(self):
        analog = [step for step in self.table("poweroff") if step[1] == 1]
        self.assertEqual([step[0] for step in analog],
                         [0x30c, 0x324, 0x338, 0x404, 0x448, 0x4c4])
        # Do not silently add AUDIO_GLB0 shutdown: the GPL source explicitly
        # leaves global bias enabled because this register is shared.
        self.assertFalse(any(step[0] == 0x480 for step in analog))
        final = {offset: (mask, value) for offset, bank, mask, value, delay
                 in analog}
        self.assertEqual(final[0x30c], (0xffff, 2))
        self.assertEqual(final[0x404], (0x800, 0x800))
        self.assertEqual(final[0x448], (0xffff, 0))

    def test_steps_are_aligned_bounded_and_do_not_escape_masks(self):
        for name in ("analog", "pcm", "pcm_src2", "tone", "poweroff"):
            for offset, bank, mask, value, delay in self.table(name):
                self.assertEqual(offset % 4, 0)
                self.assertIn(bank, (0, 1))
                self.assertNotEqual(mask, 0)
                self.assertEqual(value & ~mask, 0)
                self.assertLessEqual(delay, 150)


if __name__ == "__main__":
    unittest.main()
