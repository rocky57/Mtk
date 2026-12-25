# Plan 1 kroku: vcodec (Etap 3c-du — brakujące rejestry `DATA_UNIT`/`DU_ROW` + `SOI` + `RANGE_EN` test)
- Hipoteza: Stockowy `jpeg_drv.c:387-452` dowodzi, że (1) `TBLS_ADDR` jest buforem roboczym wypełnianym przez sam sprzęt, (2) `FILE_ADDR` musi wskazywać na `SOI` (`FF D8`) z rozmiarem `src_size + 16`, a (3) w naszym sterowniku brakowało rejestrów `DATA_UNIT(0..2)` (`+0x24/+0x28/+0x2c`) i `DU_ROW(0..2)` (`+0x18/+0x1c/+0x20`). Dodatkowo wariant `RANGE_EN=1` (`V2_SOI_RANGE`) odróżni brak `DATA_UNIT` od czekania na handshake `BRZ/MDP`.
- Zakres: `current/payload/module/pd10-vcodec-m4u.h`, `current/payload/module/pd10-vcodec-drv.c`, `.port/modules/vcodec/STATUS.md`.
- Zmiana: dodać `PD10_JPG_DEC_DU_ROW`/`DATA_UNIT`/`IDCT_*` i `pd10_jpg_dec_write_du_regs()`, przywrócić `SOI` + `src_size+16` w `pd10_vcodec_jpeg_run_hw()`, uruchomić 4 warianty `V1_SOI_DU`, `V2_SOI_RANGE`, `V3_SOI_DU_BRP`, `V4_OVF_IRQ`.
- Weryfikacja lokalna: `test-vcodec-policy.py`, `CC=cc` + `CC=clang test-vcodec-drv.py`, `check-driver-manifest.py`, `git diff --check`.
- Weryfikacja na PD10: `vcodec-probe.txt` z `V1_SOI_DU`/`V2_SOI_RANGE` `OK=1` i `MTX=1/1/1/1/1/1`.
