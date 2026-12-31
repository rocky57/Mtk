# MT6575 VDEC / MFV / MDP — Mapa rejestrów i architektury (RE z dumpa PD10)

Źródło: oryginalne binarki stock Androida PD10 (`drivers/system_lib/libh264dec_ca9_lib.so`, `libvcodecdrv.so`, `libvcodec_oal.so`, `libmhalmdp.so`, `modules/mt6575_vcodec_kernel_driver.ko`).
Pełne, lokalne disassemblacje leżą w `.port/modules/vcodec/disasm/` (zignorowane w `.gitignore`, gotowe do natychmiastowego `grep`).

---

## 1. Architektura sprzętowa MT6575 (kluczowe ustalenie)

MT6575 **nie ma pełnego sprzętowego dekodera strumienia H.264 (VLD/CABAC/MC)** — cały pipeline stock Androida działa jako 4-etapowa hybryda:

| Etap | Blok | Gdzie działa w stocku | Stan na PD10 (Linux 5.19) |
|------|------|-----------------------|---------------------------|
| **H.264 Parser + CAVLC/CABAC + Intra/Inter MC + IDCT** | ARM Cortex-A9 + NEON | `libh264dec_ca9_lib.so` (otwarty `h264bsd` + ARM OpenMAX DL NEON `omxVCM4P10_*`) | Gotowe do podpięcia (FFmpeg ARMv7 NEON lub lekki dekoder) |
| **H.264 In-Loop Deblocking Filter (opcjonalna akceleracja HW)** | **MFV RISC (`0xc2084000`)** | `h264bsdFilterPicture` (`0x1c688`) + mikrokod `h264_dec_hp_inst_pac` (`0x1ad0` B w `.rodata` `0x371c8`) | Zegary, LARB2, M4U, IRQ 113/114, reset (`V1_VDEC_MFV_ALIVE`) działają; mapa 21 rejestrów poniżej |
| **Sprzętowy JPEG** | **JPG_CODEC (`0xc209b000`) + JPG_DMA (`0xc208e000`)** | `libjpeg.so` / `libmhaldrv.so` | **DZIAŁA** (`JPEG_HW`, `PD10_VCODEC_IOCTL_JPEG_DEC`) |
| **Skaler + konwersja `I420 → RGB565`** | **MDP (`RDMA0 → PRZ0 → RGB_ROT0`)** | `libmhalmdp.so` (`RDMA_I`, `RESZ_I`, `ROTDMA_I`) | Pipeline działa, poprawka kolorów/skalowania w `M18_*` (czeka na boot) |

Inne kodeki w dumpie: `libmp4dec_ca9_lib.so` nie dotyka VDEC; `libvp8dec_ca9_lib.so` używa tego samego mechanizmu `VP8LockHW`/`VP8WaitISR`; `libh264enc_ca9_lib.so` / `libmpeg4enc_ca9.so` korzystają z `VENC` (`0xc2085000`).

---

## 2. Mapa rejestrów MFV / VDEC (`0xc2084000`, rozmiar `0x1000`)

Zweryfikowane z `H264SwDecInit` (`0x36d50`, Thumb), `h264bsdFilterPicture` (`0x1c688`, ARM) oraz `mt6575_vcodec_kernel_driver.ko` (`MT6575_Video_ISR`, `mflexvideo_driver_init`):

* **GIC IRQ:** `113` (`SPI 81`, VDEC) i `114` (`SPI 82`, VENC), `polarity=0, sens=1` (active-low level).
* **ISR ACK (kernel):**
  1. `sta = readl(0xc2084010)` (`PD10_VDEC_INT_STA`)
  2. `writel(sta, 0xc208400c)` (`PD10_VDEC_INT_ACK`)
  3. `writel(1, 0xc2085078)` (`PD10_VENC_INT_STA` / wspólny clear)

### Sekwencja `h264bsdFilterPicture` (wszystkie 21 rejestrów `r4 = 0xc2084000`)

| Offset | R/W | Wartość / znaczenie |
|--------|-----|---------------------|
| `+0x000` | R/W | Soft reset: zapisz `1`, czekaj aż samo wyzeruje się (`!= 1`) |
| `+0x004` | W | Trigger / GO: zapisz `1` (po `VCodecInvalidateCachedBufferAll`) — start asynchronicznego deblockingu + IRQ |
| `+0x008` | W | IRQ enable: `2` |
| `+0x00c` | W | IRQ ack: `2` (po załadowaniu mikrokodu) |
| `+0x010` | R | IRQ status: bit 1 (`0x2`) = DMA ładowania mikrokodu zakończone |
| `+0x014` | W | Liczba wierszy do przefiltrowania: `((mb_h / 2) * 16 + 16)` (faza 0, mid-frame) lub `mb_h * 16` (pełna klatka / małe ramki `< 5` MB) |
| `+0x018` | W | Wymiary obrazu w pikselach: `((mb_h * 16) << 16) | (mb_w * 16)` |
| `+0x01c` | W | Stała konfiguracyjna: `0x00800110` (literal pool `0x1cb0c`) |
| `+0x020` | W | Stała konfiguracyjna: `0x00001050` (literal pool `0x1cb08`) |
| `+0x024` | W | `0` |
| `+0x030` | W | `src_y_pa` (bufor Y wejściowy) |
| `+0x034` | W | `src_u_pa = src_y_pa + mb_w * mb_h * 256` |
| `+0x038` | W | `src_v_pa = src_y_pa + mb_w * mb_h * 320` (`mb_w*mb_h*5*64`) |
| `+0x03c` | W | `dst_y_pa` (`== src_y_pa`, in-place) |
| `+0x040` | W | `dst_u_pa` (`== src_u_pa`, in-place) |
| `+0x044` | W | `dst_v_pa` (`== src_v_pa`, in-place) |
| `+0x048` | W | `mb_info_pa` (tablica parametrów makrobloków: bS / QP) |
| `+0x080` | W | DMA start ładowania mikrokodu: `1` |
| `+0x084` | W | Adres fizyczny mikrokodu: `fw_pa + 16` (pomija 16-bajtowy nagłówek `h264_dec_hp_inst_pac`) |
| `+0x43c` | R | ID załadowanego mikrokodu (`== 5` oznacza że `h264_dec_hp_inst_pac` już siedzi w SRAM i nie trzeba go ładować ponownie) |
| `+0xfe8` | W | Tryb profilu: `0` dla Baseline (`profile_idc <= 66`), `1` dla Main/High (`profile_idc > 66`) |
| `+0xff0` | W | `work_pa` (bufor roboczy wiersza DBK) |
| `+0xff4` | W | `work_pa + mb_w * 128` |
| `+0xff8` | W | `mb_info_pa + 128` |
| `+0xffc` | W | `0x110` (`272`) |

### Mikrokod MFV (`h264_dec_hp_inst_pac`)
* Lokalizacja w stocku: `libh264dec_ca9_lib.so` `.rodata` offset `0x371c8`, rozmiar `0x1ad0` (`6864` B).
* Nagłówek (`+0x00..+0x0f`): `11082322 00000000 0000afbf 00000000` (data `2011-08-23`).
* Payload DMA (`+0x10..`): `00001a80 00001950 04780400 0503c000 ...` (ID `5` -> po załadowaniu `readl(0xc208443c) == 5`).

---

## 3. Mapa rejestrów MDP (`RDMA0 → PRZ0 → RGB_ROT0`)

Zweryfikowane z `libmhalmdp.so` (`RDMA_I::_Config`, `RESZ_I::_Config`, `ROTDMA_I::_Config`):

* **MMSYS1 MOUT (`0xc2080000`):**
  * `RDMA0_MOUT_SEL` (`+0x138`) = `0x04`, `RDMA0_MOUT_EN` (`+0x130`) = `1`
  * `MOUT_ISEL` (`+0x10c`) = `0`, `MOUT_SEL` (`+0x158`) = `0x02`, `MOUT_EN` (`+0x150`) = `1`
  * `PRZ0_ISEL` (`+0x114`) = `0`, `PRZ0_MOUT_SEL` (`+0x168`) = `0x02`, `PRZ0_MOUT_EN` (`+0x160`) = `1`
  * `RGBROT0_ISEL` (`+0x128`) = `0`
* **RDMA0 (`0xc208a000`):**
  * `CON` (`+0x360`): `RGB565 = 0x8000f082`, `I420 (YUV420P) = 0x8a69f085` (V-sub=2, H-sub=2)
  * `SRC_Y/U/V_PA`: `+0x340`, `+0x344`, `+0x348`
  * `SRC_W_H` (`+0x34c`), `SRC_STRIDE` (`+0x354`), `CLIP_W_H` (`+0x358`), `CLIP_STRIDE` (`+0x35c`), `EN` (`+0x30`)
* **PRZ0 (`0xc2085000` / `PD10_PRZ0_BASE`):**
  * `CFG` (`+0x00`): aktywny `0x01e00e40` (`LBMAX=0x1e0<<16 | 0x0e40`), bypass `0x00008000`
  * `IN_SIZE` (`+0x10`) = `(src_h << 16) | src_w`, `OUT_SIZE` (`+0x14`) = `(dst_h << 16) | dst_w`
  * `H_RATIO` (`+0x18`) = `(((src_w - 1) << 20) + (dst_w - 1) / 2) / (dst_w - 1)` (1:1 = `0x00100000`, 16→32 = `0x0007bdef`), analogicznie `V_RATIO` (`+0x1c`)
  * `EN` (`+0x04`) = `1`
* **RGB_ROT0 (`0xc208c000`):**
  * `HW_TRIG` (`+0x200`) = `0` (zawsze `0` dla mem2mem!)
  * `DST_PA` (`+0x318`), `SRC_W_H` (`+0x330`), `CLIP_W_H` (`+0x338`), `DST_STRIDE` (`+0x348`), `CON` (`+0x368`) = `0x80000032` (`RGB565`), `EN` (`+0x30`) = `1`
  * Zakończenie: `IRQ_STA` (`+0x00`) bit 0 (`ROT_DONE`), `EN` (`+0x30`) == `0`.

---

## 4. Plan kolejnych krótkich iteracji (minimum bootów)

1. **Boot 1 (obecny `M18_*`):** potwierdzić na PD10 bit-exact `RGB565`, skalowanie `2x` i `I420 → RGB565` (biały + czerwony).
2. **Iteracja 2 (MDP ioctl + userspace):** zaimplementować `PD10_VCODEC_IOCTL_MDP_BLIT` w `pd10-vcodec-drv.c` (z pollingiem `ROT_DONE` zamiast `udelay(500)` i sprzątaniem starych `ioremap`), podpiąć gotowy szkielet `current/payload/media/pd10-vcodec-mdp.h` pod kamerę HA i YouTube/FFmpeg NEON → tekstura SGX531.
3. **Iteracja 3 (opcjonalnie MFV DBK):** jeśli przy H.264 720p będzie potrzebne odciążenie CPU, włączyć `PD10_VCODEC_IOCTL_MFV_DBK` (21 rejestrów z §2 + ładowanie mikrokodu do `0xc2084084`).
