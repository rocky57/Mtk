# Plan kroku: audio (boot-2b3d7a12)

- **Hipoteza**: W `boot-2b3d7a12` `CAP_CUR_DIAG` potwierdziło `vul_cur=00000180` (stoi) przy `ul_src0=00020403` i `AFE_TOP=80000078`. Wg MT6575 `AudioAfe.cpp` (`Afe_UL_Start`) i `auddrv_register.h`: (1) `AFE_UL_SRC_0` wymaga obu pól `SR<<17 | SR<<19` (`0x000a0001`, bez bitu 1 i `0x0400`), (2) `AUDIO_TOP_CON0` ma nadal zgaszone bity PDN `0x70` (`BIT(4)|BIT(5)|BIT(6)`), (3) `VUL_BASE`/`VUL_END` (`0x080`/`0x088`) nie istnieją na MT6575 (VUL używa na stałe SYSRAM `0x2700..0x2880`).
- **Zakres**: `current/payload/module/pd10-audio-source-profile.h` (`pd10_source_capture_ul`), `current/payload/module/pd10-audio-native.c` (`cap_prepare`, `cap_poll_fn`).
- **Zmiana**:
  1. W `pd10_source_capture_ul`: zmienić `AFE_UL_SRC_0` (`0x114`) na maskę `0x001e0783`, wartość `0x000a0001` (16 kHz, `UL_SRC_ON=1`, IIR/DC-removal=0, bit 1=0).
  2. W `cap_prepare()`: wyczyścić `0x00010074` w `AUDIO_TOP_CON0` (zamiast tylko `BIT(2)|BIT(16)`), usunąć zapisy do nieistniejących `VUL_BASE`/`VUL_END` (`0x080`/`0x088`) i dodać `top=` do `CAP_CUR_DIAG`.
- **Weryfikacja**: `python3 current/payload/native/test-audio-driver.py`; na PD10 `vul_cur` rusza z `0x180` i `audio-test-mic.txt` kończy się sukcesem.
