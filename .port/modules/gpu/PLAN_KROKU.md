# Plan 1 kroku: gpu (Etap 6a+6b — rejestry TA/3D/PBE z powervr_sgx + boot-8e827cd2)
- Hipoteza: Na PD10 (`boot-8e827cd2/sgx-probe.txt`) ścieżka Stage-5b USSE działa czysto (`SUBMIT=PASS(128/128) BIF=00008000/00000000 IRQ=1`), a po sklonowaniu `The1TrueJoe/powervr_sgx` (`/tmp/powervr_sgx`) mamy zweryfikowane offsety 3D/TA dla SGX530/531 (`TA_KICK 0x0200`, `3D_KICK 0x0428`, `ISP_RENDER 0x0404`, `ISP_RGN_BASE 0x0408`, `ISP_BGOBJ 0x04C4`, `0x0A5C`/`0x0A64=0x4ffe`, `PDS_INV0/1 0x0AD0/0x0AD4`).
- Zakres: `current/payload/module/pd10-sgx-policy.h`, `current/payload/module/pd10-sgx-probe.c`, `current/payload/module/test-sgx-policy.py`.
- Zmiana: dodać stałe rejestrów `TA`/`3D`/`ISP`/`PBE` z `powervr_sgx` (`sgx530.md`/`sgx545.py`) i flagi `EVT_ENABLE` dla `TA_FINISHED` + `PIXELBE_END_RENDER` oraz dodać funkcję testową/ścieżkę 3D-PBE w `pd10-sgx-probe.c`.
- Weryfikacja: `python3 current/payload/module/test-sgx-policy.py` i `git diff --check`, a następnie test na PD10 w `sgx-probe.txt`.
