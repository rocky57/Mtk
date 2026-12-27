# PLAN KROKU: mesa (Stage 4B.3 — rozdzielenie ta_ret i r3d_ret w pd10_sgx_ioctl_submit_job)

## Obserwacja (`boot-b1fcacb6/mesa-probe.txt`, `b311-208c8ef`)
- `[sgx_pd10] kick seq=2 ta=13 rt=17 64x64 req=0x400000 pds=0x12cc000 u0=0xf00000 u10=0xf00000 rc=-22 fence=0`.
- Wszystkie adresy (`req`, `pds`, `u0`, `u10`) są poprawnie wyrównane, a `ta=13` ma rozmiar `0x320000U`.

## Plan 1 małego kroku
1. W `current/payload/module/pd10-sgx-probe.c` w `pd10_sgx_ioctl_submit_job()` zalogować przez `dev_info(drm->dev, ...)` osobno wynik `ta_submit` i `render3d` (`pd10_draw`), żeby w jednym boocie ustalić, która z tych dwóch funkcji zwraca `-22`.
