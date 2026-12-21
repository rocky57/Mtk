# Plan 1 kroku: gpu (naprawa błędu kompilacji ARM `pt_cpu[1]` -> `pt_tbl[...]` w `pd10-sgx-probe.c:928`)
- Hipoteza: W [pd10-sgx-probe.c](current/payload/module/pd10-sgx-probe.c#L928) użyto `pt_cpu[1] = 0U;` na wskaźniku typu `void *pt_cpu` zamiast będącego już w zasięgu `u32 *pt_tbl` z linii 764, przez co ARM GCC zgłosił `invalid use of void expression`.
- Zakres: `current/payload/module/pd10-sgx-probe.c` (linia 928).
- Zmiana: zamienić `pt_cpu[1] = 0U;` na `pt_tbl[pd10_sgx_bif_pt_index(PD10_SGX_USE_TEST_VA)] = 0U;`.
- Weryfikacja lokalna: `test-sgx-policy.py` (`cc` + `clang`), `git diff --check`.
- Weryfikacja CI: kompilacja ARM `pd10-sgx-probe.o` w `build-recovery.yml` przechodzi bez błędów.
