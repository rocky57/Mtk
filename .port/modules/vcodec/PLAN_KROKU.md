# Plan 1 kroku: vcodec (VCODEC_CTL w eMMC vs slim Recovery)
- Hipoteza: W `boot-4321e43c/vcodec-probe.txt` (`b252-6d43e99`) jądro jest w 100% zielone (`MTX=1/1/1/1/1/1`, `T4_JPEG_HW_DEC OK=1 INT=00000001 MCU=1`, `T6_FHD_1080P_BUF OK=1`, `VCODEC_DEV=PRESENT`). `VCODEC_CTL=ABSENT` wynika wyłącznie z celowego wyłączenia statycznej binarki `pd10-vcodec-ctl` w `slim_sgx_recovery` (limit 6 MiB Recovery).
- Zakres: `current/payload/prepare.py`, `current/payload/rebuild.sh` (bez zmian na slim Recovery; pełny build eMMC już buduje i pakuje `/bin/pd10-vcodec-ctl`).
- Zmiana: brak dodatkowego patcha w tym kroku — zweryfikować `pd10-vcodec-ctl info`/`jpeg-test`/`fhd-check` na pełnym obrazie eMMC po jego przywróceniu; na slim Recovery zostawić bez statycznej binarki.
- Weryfikacja (PD10 eMMC): `vcodec-probe.txt` -> brak `VCODEC_CTL=ABSENT`, `JPEG_TEST rc=0 int=0x00000001`, `FHD_CHECK rc=0`.
