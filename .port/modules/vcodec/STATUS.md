# Modul: vcodec
- Etap: wdrożono krok `M19b` — poprawiony 16-bitowy predykat selftestu `M19_MDP_XR24_RED` oraz poszerzony odstęp SYSRAM `RGB_ROT0` (`UV` na `0xc200c000`) pod pełnoekranowe blity `1024x600`.
- Slowa kluczowe logow: vcodec,VCODEC_DRV,VCODEC_MTX,VCODEC_JPG_MTX,VCODEC_MDP_MTX,VCODEC_VDEC_MTX,JPEG_HW,FHD_CHECK,MDP_TEST
- Ostatni dzialajacy punkt: `boot-0880d80a` (`b415-13919ee`): `M19_MDP_I420_2X OK=1 PIX_NZ=2048 P0=e861e861`, userspace `MDP_TEST rc=0 pix_nz=2048`, `M19_MDP_XR24_RED RC=0 CON=8000f080 P0=f800f800` (bit-exact czerwień RGB565), `JPEG_HW rc=0`, `V1_VDEC_MFV_ALIVE OK=1`, `M4U_FAULTS=0`.
- Ostatnia zmiana: poprawiono predykat `M19_MDP_XR24_RED` w `pd10-vcodec-drv.c` (zliczanie 256 pikseli `u16 == 0xf800U` zamiast 512 bajtów), przesunięto `ROT SYSRAM UV` na `0xc200c000U` i dodano regresyjną asercję w `test-vcodec-drv.py`.
- Oczekiwane na urzadzeniu: `M19_MDP_I420_2X OK=1`, `M19_MDP_XR24_RED OK=1 CON=8000f080 PIX_NZ=256 P0=f800f800`, `MDP_TEST rc=0`, poprawne blity `1024x600` dla `pd10_mdp_blit_phys()`, zero regresji JPEG/VDEC/audio/LCD.
- Nastepny krok: po zaliczeniu `M19b` + `KMS-7b` podpiąć `pd10-vcodec-mdp.h` do kamery HA i YouTube/FFmpeg NEON.
