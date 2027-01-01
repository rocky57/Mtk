# Status modułu: audio (MT6575 AFE + ABB, Linux 5.19)

- **Ostatni test sprzętowy (`boot-2b90ec28`, `b456-59c9742`)**:
  - `top=80000008`, `ul_src0=000a0001`, `vul_cur=00000180` (stoi — na MT6575 `VUL` jest tylko dla modemu).
- **Zmieniono**:
  - `current/payload/module/pd10-audio-source-profile.h`: przełączono capture na `AWB` (`AFE_DAC_CON1` `0x00004000`, `AFE_CONN2` `0x84000000`) i dodano rozłączanie `AFE_CONN2` w `poweroff`.
  - `current/payload/module/pd10-audio-native.c`: przełączono capture z `VUL` (`0x084`, `BIT(3)`) na `AWB_BASE`/`AWB_CUR`/`AWB_END` (`0x070`/`0x074`/`0x078`) i `AWB_ENABLE` (`BIT(6)`), czyszczenie `0x0001007c` w `AUDIO_TOP_CON0`.
- **Oczekiwane na urządzeniu**: `awb_cur` przesuwa się w `[cap_dma, cap_dma+cap_bytes)` i test mikrofonu (`audio-test-mic.txt`) przechodzi bez `errno=5`.
- **Następny krok**: commit → build CI → Full eMMC OTA → test mikrofonu na PD10.
