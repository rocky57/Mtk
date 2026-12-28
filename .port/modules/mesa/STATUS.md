# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-1820ac94`, `b354-1101ae0`)**: `mesa_gl_init rc=0 active=1`, `step=pipe_ok`, `step=ack_sent`. Ekran był statyczny, bo `nano-home.c` pomijał `memcpy` na `/dev/fb0` po `sgx_submit_view()`, a `mesa_gl_end_frame()` renderuje do offscreenowej powierzchni GBM (bez KMS scanoutu).
- **Zmieniono**:
  - `current/payload/home/nano-home.c`: dodano warunek `||(sgx_shared&&sgx_shared->mesa_active)` przy kopiowaniu klatki na `/dev/fb0` (pełnej i animacji buddy'ego).
  - `current/payload/home/mesa-gl.h`: cache tekstury GPU (`glTexSubImage2D` + FNV-1a).
  - `current/payload/home/sgx-present.h`: logi `parent=ack_recv`, `parent=submit_f1`, `frame1_enter`, `frame1_mesa_ok`.
- **Następny krok**: build CI/OTA i sprawdzenie żywego `nano-home` oraz `RENDERER=MESA_GLES2` na PD10.
