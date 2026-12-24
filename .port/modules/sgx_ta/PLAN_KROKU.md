# Plan 1 kroku: sgx_ta (b201-37dcb81: TA zapisał PSG[0]=0x02000000, ale POOL_NONZERO=0 — test cull/winding!)
- Hipoteza: W `boot-22f625d0` (`b201-37dcb81`) sprzętowy **TA faktycznie zapisał do pamięci `PSG[0] = 0x02000000`** pod `0x0041d000` (pusty nagłówek regionu), bez błędu BIF (`00008000/00000000`) i z `TA_IRQ=1`. Potok VDM → PDS → MTE → TE działa już w pełni, a jedyny trójkąt `(2,1,0)` został najpewniej **wycięty (backface cull lub clipping)** przed alokacją strony w `TA_POOL` (`POOL_NONZERO=0`).
- Zakres: `current/payload/gpu/pd10-sgx-test.c` (`prepare_ta`).
- Zmiana:
  1. W przebiegu 1 (oryginał) zalogować też `PSG[8..15]` (`0x1d020..0x1d03f`), żeby zobaczyć wszystkie 16 kafelków `4x4`.
  2. Bez ruszania `sgx-ta.h` przygotować drugi szybki przebieg (`TA_OUT2`) w tym samym teście: odwrócić kolejność indeksów na `{0,1,2}` (`idx[0]=0x00010000U`, `idx[1]=2U`), nadpisać tylko 8B w `TA_INDICES` i wyzerować `PSG[0..15]`, puścić drugi `TA_SUBMIT` i zalogować `TA_OUT2 POOL_NONZERO`, `PSG[0..7]` i `TPC[0..3]`.
- Weryfikacja: host `python3 current/payload/module/test-sgx-policy.py`; na PD10 w `sgx-ta.txt` sprawdzić, czy `TA_OUT2` daje `POOL_NONZERO > 0` (Stage 6–9 nadal **PASS**).
