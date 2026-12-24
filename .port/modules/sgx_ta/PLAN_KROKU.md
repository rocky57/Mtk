# Plan kroku — sgx_ta (po boot-a62f0a1d / b211-76a5464)
- Hipoteza: `mte_sig=01816213/00000000 te_sig=94458f17/00000000 clip=00000000` są **identyczne co do bitu** dla wszystkich 3 testów (`screen`, `NDC`, `NDC_012 + s[0]=0x90c1`), przy `mte_sig[1]=0` (zero zapisów MTE->MEM) i `clip=0`. To dowodzi, że zmiana wierzchołków, indeksów i `s[0]` w ogóle nie dociera do MTE/TE — problem siedzi w `INDEX_LIST` (`s[2..7]`), `TA_VERTEX_PDS` (`vp[]`) lub `USE vertex[]`, a `mte_sig[0]`/`te_sig[0]` pochodzą prawdopodobnie wyłącznie z `TA_STATE_PDS` i `TA_END_PDS`.
- Zakres/plik/funkcja: `current/payload/gpu/pd10-sgx-test.c` (`prepare_ta`, sekcja `TA_PROBE`, linie ~817–848).
- Zmiana:
  1. Dodać 2 szybkie testy `TA_PROBE` (userspace, bez zmian w module kernela — `TA_REGS post:` loguje się automatycznie):
     - `TEST=NO_DRAW`: ustawić `s[2]=0xc0000000U` (bez `INDEX_LIST`) — sprawdzi, czy `mte_sig`/`te_sig` są identyczne jak z `INDEX_LIST`.
     - `TEST=S4_BIT24`: przywrócić `s[2]` i ustawić `s[4] |= 0x01000000U` (bit z `libGLESv2_mtk.so:331b0`).
- Weryfikacja (host): kompilacja `pd10-sgx-test.c` / test hostowy + `git diff --check`.
- Weryfikacja (PD10): porównać `mte_sig`/`te_sig`/`bbox`/`POOL_NONZERO` w `kernel-boot.log` dla `NO_DRAW` i `S4_BIT24` względem pełnego draw (`01816213`/`94458f17`).
