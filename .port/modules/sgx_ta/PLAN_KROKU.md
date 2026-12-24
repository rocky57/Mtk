# Plan 1 kroku: sgx_ta (b202-97356ad: PSG[15]=02001002! Winding 012 nie zmienił POOL_NONZERO=0)
- Hipoteza: W `boot-56f205d4` (`b202-97356ad`) sprzętowy TA **zapisał `PSG[0]=0x02000000` i `PSG[15]=0x02001002`**, ale oba windingi (`{2,1,0}` i `{0,1,2}`) dały `POOL_NONZERO=0/786432`. Oznacza to, że to **nie winding CW/CCW** odrzuca trójkąt, tylko albo **`s[0]=0xd4c1`/`s[1]=0x01d00000`** w `TA_STATE_DATA` (np. MTE/ISP state lub `TA_STREAM` `s[2]=0x81c00003`), albo **`TA` faktycznie wyrenderował/zapisał w `TA_POOL` dopiero po wyłączeniu culling / zmianie `s[0]`**, albo **`PSG` kończy się dalej niż `0x1d03f`**.
- Zakres: `current/payload/gpu/pd10-sgx-test.c` (`prepare_ta`).
- Zmiana:
  1. Zalogować `PSG[16..23]` (`0x1d040..0x1d05f`) oraz `TA_OUT_SCAN` (pierwszy niezerowy adres w `0x1b000..0x320000` jeśli inny niż `0x1d000`/`0x1d03c`).
  2. W `TA_OUT2` zamiast odwróconego windingu sprawdzić `TA_STATE_DATA` **`s[0]=0x0000d0c1` (lub `s[0]=0x000090c1`, bez bitów cull/test)** i `s[7]=0x06001000` oraz sprawdzić, czy `POOL_NONZERO > 0` lub zmienia się `PSG[0]`/`PSG[15]`.
- Weryfikacja: host `python3 current/payload/module/test-sgx-policy.py`; na PD10 w `sgx-ta.txt` sprawdzić `TA_OUT_SCAN`, `PSG[16..23]` i `TA_OUT2` (Stage 6–9 nadal **PASS**).
