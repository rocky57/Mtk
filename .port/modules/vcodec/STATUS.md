# Modul: vcodec
- Etap: wdrożono krok `M18_*` — naprawa `PRZ0` CFG (`0x01e00e40`), zamiana `+0x10` (IN) / `+0x14` (OUT) i `ratio=0x0007bdf8`, poprawa `RDMA0 CON=0x8a69f085` dla `I420`, stałe `rot+0x200=0` (mem2mem) oraz odczyt `R340`.
- Slowa kluczowe logow: vcodec,VCODEC_DRV,VCODEC_MTX,VCODEC_JPG_MTX,VCODEC_MDP_MTX,VCODEC_VDEC_MTX,JPEG_HW,FHD_CHECK
- Ostatni dzialajacy punkt: `boot-74f5f501` (`b409-99fd232`): pełny pipeline `RDMA0->PRZ0->RGB_ROT0->DRAM` kończył się bez stallu (`OK=1`, `ROT=00330001/00000000`, `REQ=0/0`, `LARB1=0`), ale zwracał `P0=04400440` przez błędną konfigurację `PRZ0` i `I420 CON`.
- Ostatnia zmiana: zastąpiono `M17_*` 5-testową niezależną macierzą `M18_{RGB565_PRZBYP,RGB565_PRZ_CFG,RGB565_SCALE2X,I420_WHITE,I420_RED}` w `pd10-vcodec-drv.c`.
- Oczekiwane na urzadzeniu: `M18_RGB565_PRZ_CFG` `OK=1 PIX_NZ=512 P0~f81ff81f`, `M18_RGB565_SCALE2X` `OK=1 PIX_NZ=2048 PRZ0=00000000`, `M18_I420_WHITE` biały (`~ffffffff`) i `M18_I420_RED` czerwony (`~f800f800`), bez regresji `V1_VDEC_MFV_ALIVE`, `JPEG_HW`, audio i LCD.
- Nastepny krok: po zaliczeniu `M18_*` zastąpić `udelay(500)` pollingiem `ROT_DONE`, usunąć nieużywane `ioremap` i wystawić ioctl `MDP` + kolejkowanie `VDEC`.
