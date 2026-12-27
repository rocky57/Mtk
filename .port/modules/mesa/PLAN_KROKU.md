# Plan kroku diagnostyczno-naprawczego: mesa (`submit_job` `ta_ret=-5` / `BIF=0000c020`)

## Hipoteza
`TA_SUBMIT done: ret=-5 irq=0 BIF=0000c020/00000000 pds_pc=00000000` wynika z tego, że `pd10_kick()` kopiuje `ta_bo->cpu` od offsetu `0` zamiast od `c->vdm_start - c->vdm.bo.va` (w slocie 1 / `seq=2` początek ringu nie zawiera bieżącego strumienia VDM, więc `VDM_CTRL_STREAM_BASE` dostaje zera i generuje fault na VA `0x00000000`), a dodatkowo `SGX531_PDS_EXEC_BASE` maskuje dolne 20 bitów (`pds=00888000` -> `00800000`).

## Zakres zmian
1. `current/payload/mesa/sgx_pd10_backend.c` (`pd10_kick()`): kopiować strumień VDM od `vdm_off = c->vdm_start - c->vdm.bo.va` (z walidacją zakresu) zamiast od `0`; zalogować `vdm_off` i pierwsze 4 słowa VDM w `[sgx_pd10] kick`.
2. `current/payload/mesa/sgx_pd10_backend.c` (`pd10_kick()`): ustawiać `req.pds_va = c->pds_pix.bo.va & ~0xFFFFFU` (zgodnie z 1 MiB maską sprzętową `SGX531_PDS_EXEC_BASE`).
3. `current/payload/module/pd10-sgx-probe.c` (`pd10_sgx_ioctl_ta_submit()`): przy `ret == -EIO` zalogować pierwsze 4 słowa spod `bo_va + 0x10100U` (`vdm0..3`).

## Weryfikacja
- Host: `python3 current/payload/mesa/test-mesa-build-policy.py`.
- Sprzęt: w `kernel-boot.log` dla `ta=13` oczekiwane `vdm0..3 != 0`, `TA_SUBMIT done: ret=0 irq=1 BIF=00008000/00000000 pds_pc > 0`.
