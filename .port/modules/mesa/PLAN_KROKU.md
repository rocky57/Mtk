# PLAN KROKU: mesa (Stage 4B.3 — osobne BO dla pds_va/use0_va/use10_va w pd10_sgx_ioctl_ta_submit)

## Zmiana
- W `current/payload/module/pd10-sgx-probe.c` (`pd10_sgx_ioctl_ta_submit`) zdjęto wymóg, aby `pds_va`, `use0_va` i `use10_va` mieściły się w tym samym `ta_bo` (`bo_va..bo_end`); wymagane jest tylko poprawne `request_base` oraz niezerowe adresy `< 0x0f000000U`.
