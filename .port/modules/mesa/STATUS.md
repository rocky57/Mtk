# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-c7c1e328`, `b321-37963d4`)**: `MESA_SMOKE=PASS` (`OpenGL ES 3.0 Mesa 26.2.5`), `seq=1` (`32x32`) odrzucone (`-EINVAL`), `seq=2` (`64x64`) `TA_SUBMIT done: ret=-5 irq=0 BIF=0000c020/00000000 pds_pc=00000000`, `pds=00888000` obcięte przez `PDS_EXEC_BASE` do `00800000`.
- **Zmieniono**:
  - `current/payload/mesa/sgx_pd10_backend.c` (`pd10_kick()`): kopiowanie VDM od `vdm_off = c->vdm_start - c->vdm.bo.va` zamiast od `0`, `req.pds_va = c->pds_pix.bo.va & ~0xFFFFFU`, log `vdm_off` i `vdm[0..3]`.
  - `current/payload/module/pd10-sgx-probe.c` (`pd10_sgx_ioctl_ta_submit()`): przy `ret == -EIO` log `TA_VDM -EIO: vdm=...` spod `bo_va + 0x10100U`.
- **Oczekiwane na urządzeniu**: `vdm != 0`, `TA_SUBMIT done: ret=0 irq=1 BIF=00008000/00000000 pds_pc > 0`.
- **Następny krok**: weryfikacja `kernel-boot.log` i `mesa-probe.txt` po kolejnym boocie (oraz sprawdzenie `r3d_ret` / `CLEAR_RGB`).
