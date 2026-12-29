# Plan kroku: mesa (usunięcie 100% CPU w sgx_compositor + DEMO MESA GLES2 + mesa-mini.txt)

- **Log sprzętowy (`boot-361c54dc`, `b363-c344225`)**:
  - `MESA_SMOKE=PASS CLEAR_RGB=00ff40` i 45 klatek `1024x600` `ht_kick rc=0 irq=1` przeszły sprzętowo bez błędów, ALE `power-samples.txt` pokazuje **`CPU_BUSY_PCT=100.0` non-stop (`load=3.61` na 1 rdzeniu CPU)**.
- **Root cause lagowania UI (`sgx-present.h:296-304` + `nano-home.c:765-766`)**:
  - Na każdej klatce animacji buddy'ego (co 75 ms) i paska górnego (co 20 ms) `sgx_compositor` robi **podwójny render 1024x600**: najpierw `sgx_scene_run()` (upload 1.2 MB + GPU + DPI flip), a potem **drugi raz** `mesa_gl_draw_rgb565(0, 0, 1024, 600)` (CPU hash + konwersja 614 400 pikseli RGB565→RGBA8888 + `glTexSubImage2D` 2.45 MB + CPU host-tiling 2432 kafelków), podczas gdy rodzic i tak kopiuje `pixels[]` na `/dev/fb0`. To saturuje 1-rdzeniowy MT6575 w 100%.
- **Zakres**:
  - `current/payload/home/sgx-present.h` (`sgx_compositor:296-306`) + `current/payload/home/nano-home.c` (linie 765–766)
  - `current/payload/nanonet/smb-upload.h` (dodanie `"mesa-mini.txt"`)
  - `current/payload/home/sgx-ui.h` (przycisk `DEMO MESA GLES2 (10s)` odpalający `pd10-mesa-mini` na czystym `/dev/fb0`)
  - `current/payload/mesa/sgx_pd10_backend.c` (wyciszenie spamu `wait_seq` co klatkę)
- **Zmiana (1 krok)**:
  1. W `sgx-present.h`: przy `g_mesa_gl.ready` **nie** uruchamiać jednocześnie `sgx_scene_run()` ani 2.45 MB `mesa_gl_draw_rgb565()` na każdej klatce — w `sgx_compositor` renderować w Mesie lekką scenę wektorową (`sgx_shared->accents`, zero 2.45 MB uploadu tekstur CPU!), a w `nano-home.c` nie wysyłać `sgx_submit_view()` przy każdym 20 ms / 75 ms tiku paska górnego i małego kafelka buddy'ego.
  2. Dodać `"mesa-mini.txt"` do `smb-upload.h` oraz przycisk `DEMO MESA GLES2` w `sgx-ui.h` (wyłączne `/dev/fb0` na 10 s dla `pd10-mesa-mini`).
  3. Wyciszyć `wait_seq` w `sgx_pd10_backend.c` i stare debug printy w `sgx-present.h`.
- **Weryfikacja**: Host (`test-sgx-ui.py`, `test-mesa-build-policy.py`, `git diff --check`); PD10: spadek `CPU_BUSY_PCT` ze 100% do <20%, płynny pasek górny i `mesa-mini.txt` z `MINI_MESA=PASS` na SMB.
