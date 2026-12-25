# Plan 1 kroku: vcodec (pakowanie pd10-vcodec-ctl do obrazu recovery)
- Hipoteza: W `boot-428c2533/vcodec-probe.txt` (`b249-5e756eb`) cały sterownik `pd10-vcodec-drv` przechodzi w 100%: `VCODEC_DRV=5`, `CLK_OK=1 NCLKS=12`, `MTX=1/1/1/1/1/1`, `T4_JPEG_HW_DEC OK=1 INT=00000001`, `T6_FHD_1080P_BUF OK=1`, `VCODEC_DEV=PRESENT`. Jedyna brakująca rzecz to `VCODEC_CTL=ABSENT` — binarka `pd10-vcodec-ctl` (`current/payload/media/pd10-vcodec-ctl.c`) jest kompilowana tylko w teście hostowym (`test-vcodec-drv.py:210`) i nie jest pakowana do `/bin/pd10-vcodec-ctl` w obrazie recovery.
- Zakres: skrypt budujący recovery (`rebuild.sh` / `prepare.py` — miejsce pakowania binarek ARM userspace z `current/payload/media/`).
- Zmiana:
  1. Skompilować `current/payload/media/pd10-vcodec-ctl.c` jako statyczną/standardową binarkę ARMv7 i spakować jako `/bin/pd10-vcodec-ctl` w ramdisku recovery (zmieścić w limicie 6 MiB).
  2. Istniejący blok w `current/payload/init:945-949` automatycznie uruchomi `info`, `jpeg-test` i `fhd-check`.
- Weryfikacja (host): `test-vcodec-drv.py`, `test-vcodec-policy.py`, kontrola rozmiaru `RECOVERY <= 6291456 B`.
- Weryfikacja (PD10): `vcodec-probe.txt` -> brak `VCODEC_CTL=ABSENT`, `JPEG_TEST rc=0 int=0x00000001`, `FHD_CHECK rc=0`.
