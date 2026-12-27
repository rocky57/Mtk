# PLAN KROKU: mesa (Stage 4B.3 — diagnoza ta_ret=-22 w pd10_sgx_ioctl_ta_submit)

## Obserwacja (`boot-af397fa6/kernel-boot.log`)
- `pd10-sgx-probe c2060000.gpu: submit_job: ta_ret=-22 ta=13 64x64`
- `-22` (`-EINVAL`) pochodzi bezpośrednio z `pd10_sgx_ioctl_ta_submit()`.

## Plan 1 małego kroku
1. W `current/payload/module/pd10-sgx-probe.c` w `pd10_sgx_ioctl_ta_submit()` zalogować przez `dev_info` miejsce, w którym zwracane jest `-EINVAL` dla `ta=13`.
