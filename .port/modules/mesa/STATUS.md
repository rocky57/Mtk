# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-8d1168f6`, `b435-c2ab4a5`)**:
  - `mesa-probe.txt`: `[sgx_pd10] ht_kick seq=1 64x64 rc=0 irq=1 bif=00008000/00000000` → `wait_seq seq=1` → **`Segmentation fault` (`MESA_SMOKE_EXIT=139`)**.
  - `home.txt` / `sgx-nano-home.txt`: `scanout_rgb565_ok 1024x600`, `GPU_UI=1 DIRECT_KMS=1 FRAMES=210 FLIPS=270`, `NANO_HOME state=S` (nie wisi), ale ekran był **zielony z pionowymi niebiesko-czarnymi pasami** (zdjęcie `IMG20261231183056.jpg`).
  - **Root cause #1 (SIGSEGV w `pd10-mesa-smoke` i korupcja `kb->size`):** `struct pd10_kif_bo` w `sgx_pd10_backend.c` nie osadzało `struct sgxws_bo_impl base;` jako pierwszego pola (`sgx_frame.h:105`), przez co `sgxws_bo_wait()` (`bo->impl->kif->bo_wait`) skakało w śmieci przy `glReadPixels()`, a `sgxws_bo_cpu_written()` nadpisywało `kb->size`.
  - **Root cause #2 (brak bramy readback przed przejęciem scanoutu w `nano-home`):** `mesa_gl_init()` uruchamiało `GPU_UI=1` na `RGB565` bez testu pikseli; jeśli `RGB565` PBE lub kompilowane shadery dadzą zły kolor, tablet zostaje z nieczytelnym ekranem.
- **Zmieniono**:
  - `current/payload/mesa/sgx_pd10_backend.c`: osadzono `struct sgxws_bo_impl base;` jako pierwsze pole `struct pd10_kif_bo`, inicjalizacja `kb->base.kif = &pd10_kif`, `bo->impl = &kb->base`.
  - `current/payload/mesa/pd10-mesa-smoke.c`: osobny `win_attr_565` dla testu `RGB565`, `fflush(stdout)`.
  - `current/payload/home/mesa-gl.h` + `sgx-present.h`: dodano `mesa_gl_verify_rendering()` (readback `clr`/`rect`/`grad`/`bg`) z automatycznym fallbackiem `RGB565 -> XR24 (MDP HW) -> CPU_UI`, oraz poprawiono dopasowanie `EGL_NATIVE_VISUAL_ID=XRGB8888`.
  - `current/payload/module/clk-mt6575-pd10.c` + `pd10-rgu-restart.h` + `pd10-keypad.c` + `pd10-keypad-policy.h` + `hardware-key-policy.h` + `hardware-keys.h`: dodano sprzętowy `pm_power_off` (MT6575 `RTC_BBPU`) i wyłączanie tabletu po 5 s przytrzymania POWER (kernel `orderly_poweroff(true)` + 8 s `kernel_power_off()` fallback + userspace `HW_POWEROFF`).
  - `current/payload/Dockerfile.mesa` + `current/wrapper.sh.in`: podbito `org.tabletos.pd10.mesa-revision` z `10` na `11`.
- **Oczekiwane na urządzeniu**: `MESA_SMOKE=PASS ... CLEAR_RGB=00ff40 RGB565_OK=1 CLEAR_RGB565=00ff40`, w `home.txt` obecne `[mesa-gl] verify ... ok=1` (na `RGB565` lub po auto-fallbacku `XR24`), czytelny ekran UI oraz wyłączanie tabletu po 5 s przytrzymania POWER.
- **Następny krok**: commit → build CI → Full eMMC OTA (zmienione moduły kernela + `sgx_dri.so` + `pd10-mesa-smoke` + `nano-home`) → weryfikacja na PD10.
