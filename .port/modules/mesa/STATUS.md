# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-2b90ec28`, `b456-59c9742`)**:
  - `fsc=ff00ff`, `fsu=00ff00`, `grad=081021(0)` — identyczne jak `b453` (same nasycone `00`/`ff`, brak wartości pośrednich).
- **Zmieniono**:
  - `current/payload/mesa/build-mesa.sh`: w `sa_secondary()` dodano `0x80000000u` (bit 31 `LAST`) na ostatnim `DOUTD`.
  - `current/payload/home/mesa-gl.h`: dodano sondę `fuv` (`vec4(vUv.x, vUv.y, 0.0, 1.0)`, 0 SA) w `mesa_gl_verify`, aby rozdzielić `sgx_nir` od `sa_secondary` DMA.
- **Oczekiwane na urządzeniu**: `fuv=~808000`, `fsc=~19e533`, `fsu=~1966e5` i `ok=1` (`GPU_UI=1 DIRECT_KMS=1`).
- **Następny krok**: commit → build CI → OTA → odczyt `home.txt` na PD10.
