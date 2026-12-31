# Plan kroku: vcodec (M19b ZWERYFIKOWANY PASS — gotowy do integracji userspace)

- Status sprzętowy (`boot-57048465`, `b416-148fc79`): 100% PASS na fizycznym PD10 — `M19_MDP_I420_2X OK=1 PIX_NZ=2048 P0=e861e861 LARB1=00000000`, `M19_MDP_XR24_RED OK=1 RC=0 CON=8000f080 PIX_NZ=256 P0=f800f800`, userspace `MDP_TEST rc=0 pix_nz=2048`, `JPEG_HW rc=0`, `FHD_CHECK rc=0`, `T1..T6 OK=1`, `V1_VDEC_MFV_ALIVE OK=1`, `M4U_FAULTS=0`.
- Zakres zmian kernela: **BRAK** — sterownik `pd10-vcodec-drv.c` i `pd10-vcodec-mdp.h` są domknięte i nie wymagają kolejnego patcha.
- Audyt długu technicznego (Reguła 3): brak otwartych protez w `pd10-vcodec-drv.c` (`ROT_DONE` polling, zmapowane tylko aktywne bloki, SYSRAM UV na `0xc200c000` pod `1024x600`).
- Następny krok (userspace): po potwierdzeniu `DIRECT_KMS=1` w `drm_kms` wdrożyć `pd10-video` (FFmpeg ARMv7 NEON + `PD10_VCODEC_IOCTL_MDP_BLIT` `I420 -> RGB565` + DRM KMS + ALSA) pod YouTube i kamerę HA.
