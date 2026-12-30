# Plan kroku: vcodec (M12 — diagnostyka LARB1/RDMA0 SYSRAM + FIFO/CFG/DESC)
Hipoteza: w `boot-5222b694` wszystkie 6 testów `M11_*` dały `RD_W=deadbeef/deadbeef` mimo `RPOS=00040000` i `Q=1/1` — `RDMA0` nie zapisał ani bajtu pod `sysram+0x1000`, bo albo (a) `LARB1` ma aktywny/błędny M4U lub blokadę portu, (b) `rdma0+0x384` oczekuje offsetu względnego zamiast `0xc2001000`, albo (c) brakuje `CFG=0x8000` / geometrii FIFO (`+0x36c/+0x370`) / trybu deskryptorowego.
Audyt długu technicznego (Rule 3):
- Brak protez w ścieżce `JPEG_HW`/`VDEC` (oba `OK=1`); macierz `M12_*` zastępuje `M11_*` w tym samym bloku z pełnym save/restore `MMSYS1`.
Zmiany w `current/payload/module/pd10-vcodec-drv.c` (1 boot, niezależna macierz `M12_*`):
1. `M12_LARB1_DUMP`: jednorazowy zrzut `LARB1` (`+0x200/+0x204/+0x380/+0xa00/+0xa04`) i readback `RDMA0` (`+0x18/+0x340/+0x360/+0x384/+0x388/+0x3c0/+0x3c4/+0x3c8`).
2. `M12_RDMA_SYSRAM_REL`: `rdma0+0x384=0x00001000` (offset względny) + skan całych 32 KiB `sysram` (`SYS_WR` = liczba słów != `0xdeadbeef`).
3. `M12_RDMA_CFG8000`: `rdma0+0x18=0x00008000` (bit init jak w `ROTDMA`) + `PRZ0` 1:1 -> `RGBROT0`.
4. `M12_RDMA_FIFO_CFG`: `rdma0+0x36c=0x0110200f`, `+0x370=0x00020011`, `+0x384=0xc2001000` + `PRZ0` 1:1 -> `RGBROT0`.
5. `M12_RDMA_DESC1`: `RDMA0` w trybie deskryptorowym (`CFG=0x00028080`, `nwords=1`, `src_dma` do `+0x70`) + `PRZ0` 1:1 -> `RGBROT0`.
Bezpieczeństwo: wyłącznie dolne 32 KiB MDP SYSRAM (`0xc2000000..0xc2007fff`), 0 zapisów do `LARB3`/`AUDIO_SRAM`.
Weryfikacja: `test-vcodec-drv.py`, `test-vcodec-policy.py`; na PD10: `SYS_WR>0` lub `RD_W=f81ff81f` / `IPOS>0` / `PIX_NZ>0` przy zachowaniu `JPEG_HW rc=0`, `V1_VDEC_MFV_ALIVE OK=1`, `FHD_CHECK rc=0`.
