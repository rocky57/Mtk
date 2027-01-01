# Plan kroku: audio (boot-2b90ec28)

- **Hipoteza**: W `boot-2b90ec28` `top=80000008` i `ul_src0=000a0001` zapisały się poprawnie, ale `vul_cur=00000180` nadal stoi. Wg MT6575 `AudioYusuApStreamIn.cpp` + `AudioAfe.cpp` + `auddrv_kernel_driver.c`: `VUL` to wyłącznie uplink modemu, a **nagrywanie mikrofonu na AP używa `AWB` (DRAM DMA: `AFE_AWB_BASE=0x070`, `AFE_AWB_CUR=0x074`, `AFE_AWB_END=0x078`, `AFE_CONN2=0x84000000`, `AFE_DAC_CON1` `4<<12` + `0<<23`, `AFE_DAC_CON0` `BIT(6)`)**.
- **Zakres**: `current/payload/module/pd10-audio-source-profile.h` (`pd10_source_capture_ul`, `pd10_source_capture_poweroff`), `current/payload/module/pd10-audio-native.c` (`cap_prepare`, `cap_trigger`, `poll_cap`).
- **Zmiana**:
  1. W `pd10_source_capture_ul`: dodać `AFE_CONN2` (`0x028`, maska `0x84000000`, wartość `0x84000000`) i `AFE_DAC_CON1` (`0x014`, maska `0x0080f000`, wartość `0x00004000`: AWB 16 kHz stereo); w `pd10_source_capture_poweroff` wyzerować `AFE_CONN2` (`0x84000000`).
  2. W `pd10-audio-native.c`: przełączyć capture z `VUL_CUR` (`0x084`) / `BIT(3)` na `AWB_BASE`/`AWB_CUR`/`AWB_END` (`0x070`/`0x074`/`0x078`) i `AWB_ENABLE` (`BIT(6)`) + wyczyścić `BIT(3)` w `AUDIO_TOP_CON0` (`0x0001007c`).
- **Weryfikacja**: `python3 current/payload/native/test-audio-driver.py` (CI Linux); na PD10 `awb_cur` przesuwa się w `[cap_dma, cap_dma+cap_bytes)` i `audio-test-mic.txt` kończy się sukcesem.
