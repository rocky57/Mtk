# Modul: vcodec
- Etap: wdrożono krok `M19` — produkcyjny `PD10_VCODEC_IOCTL_MDP_BLIT` (`CAP_MDP_BLIT`), eksport `pd10_mdp_blit_phys()` dla DRM KMS (`XR24 -> RGB565`), usunięty dług techniczny (`udelay(500)` → polling `ROT_DONE`, 7 zbędnych `ioremap`, dead-code `M4..M16`) oraz `--mdp-test` w `pd10-vcodec-ctl`.
- Slowa kluczowe logow: vcodec,VCODEC_DRV,VCODEC_MTX,VCODEC_JPG_MTX,VCODEC_MDP_MTX,VCODEC_VDEC_MTX,JPEG_HW,FHD_CHECK,MDP_TEST
- Ostatni dzialajacy punkt: `boot-48272246` (`b411-0583700`): 5/5 `M18_*` PASS (bit-exact `RGB565`, `2x` scaling `2048 B`, `I420` biały `ef5d` i czerwony `e861`, `PRZ0=0 ROT=00330001/00000000 REQ=0/0 LARB1=0`), `V1_VDEC_MFV_ALIVE` i `T4_JPEG_HW_DEC` PASS.
- Ostatnia zmiana: wydzielono `pd10_mdp_run_blit()`, wyeksportowano `pd10_mdp_blit_phys()`, dodano `IOCTL_MDP_BLIT`, zredukowano selftest do `M19_MDP_I420_2X` + `M19_MDP_XR24_RED` (z autokalibracją R/B `0x8000f080`/`0x8000f280`), dodano `mdp-test` w `pd10-vcodec-ctl` i `init`.
- Oczekiwane na urzadzeniu: `M19_MDP_I420_2X OK=1 PIX_NZ=2048 P0=e861e861`, `M19_MDP_XR24_RED OK=1 P0=f800f800`, `MDP_TEST rc=0 pix_nz=2048`, zero regresji `JPEG_HW`, `V1_VDEC_MFV_ALIVE`, audio i LCD.
- Nastepny krok: po zaliczeniu `M19` + `KMS-7` podpiąć `pd10-vcodec-mdp.h` do strumienia kamery HA i YouTube/FFmpeg NEON.
