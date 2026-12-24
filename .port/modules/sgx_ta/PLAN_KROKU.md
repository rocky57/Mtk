# Plan 1 kroku: sgx_ta (skan masek zapisu 0x0204..0x0224 po odkryciu 0x0218=00400000)
- Hipoteza: W `boot-510e80bb` (`b190-3810672`) zapis `0x00410100` do `0x0218` został zamaskowany sprzętowo do `0x00400000` (tylko wyrównanie 1 MiB, nie adres strumienia VDM), a `BIF_FAULT` pozostał `0000c020/00000000`. Prawdziwy `VDM_CTRL_STREAM_BASE` to inny rejestr w bloku `0x0204..0x0224` (taki, który zachowa młodsze bity `0x00410100`, przynajmniej `[19:4]`).
- Zakres: `current/payload/module/pd10-sgx-probe.c` (`pd10_sgx_ioctl_ta_submit`).
- Zmiana:
  1. Przed `TA_KICK` wykonać bezpieczny skan zapis/odczyt/przywróć wartością `0x00410100U` dla `0x0204..0x0224` (krok 4, z pominięciem `0x0200` `TA_KICK` i `0x0218`) i wypisać `TA_SCAN2: off=readback`.
  2. Wyzerować wszystkie przeskanowane rejestry przed właściwym `TA_KICK` (nie zmieniać zachowania kicka poza `0x0218`).
- Weryfikacja: host `python3 current/payload/module/test-sgx-policy.py`; na PD10 w `sgx-stage6.txt` odczytać, który offset w `0x0204..0x0224` przyjmuje `0x00410100` (lub `0x00410000`), bez regresji Stage 6–9.
