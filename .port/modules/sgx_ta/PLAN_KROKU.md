# Plan kroku — sgx_ta (po boot-c8e568a1 / b205-355ba33)
- Hipoteza: `TA_OUT NZ=` ujawnił **7 słów** przy `TE_PSGREGION_BASE` (`0x01d000..0x01d168`, krok `0x3c=60B`: `02000000`, `02001002`, `02002004`, `02003006`, `02027006`, `0204b006`, `0206f006`), podczas gdy deskryptor DPM (`TA_OUT DESC`) jest całkowicie nietknięty (`0x300` stron wolnych, `POOL_NONZERO=0`). To znaczy, że `TE_PSG` kończy się przy `TERMINATE`, ale nie przydzielił żadnej strony z puli — brakuje informacji, czy **jakikolwiek prymityw w ogóle dotarł z MTE do TE**.
- Zakres/plik/funkcja: `current/payload/module/pd10-sgx-probe.c` (log `TA_REGS post` po `TA_SUBMIT`).
- Zmiana: dopisać do `TA_REGS post` odczyt trzech rejestrów sprzętowych z `sgx531defs.h`: `EUR_CR_TE_RGNBBOX_X` (`0x0228`), `EUR_CR_TE_RGNBBOX_Y` (`0x022C`) oraz `EUR_CR_TE_STATE` (`0x0274`) (`bbox=%08x/%08x te_st=%08x`).
- Interpretacja:
  - jeśli `bbox` zostanie `000001ff/000001ff` → żaden trójkąt nie dotarł do TE (błąd jest w `TA_STATE_PDS` / `INDEX_LIST` / `TA_VERTEX_PDS` / `vertex` w `sgx-ta.h`),
  - jeśli `bbox` zmieni się na obszar trójkąta (`0..3`) → trójkąt dotarł do TE, ale TE/DPM nie zapisał go do puli (błąd w `DPM` / `TE_PSG`).
- Weryfikacja (host): `python3 current/payload/module/test-sgx-policy.py` i `git diff --check`.
- Weryfikacja (PD10): sprawdzić `bbox=... te_st=...` w linii `TA_REGS post:` w `kernel-boot.log`.
