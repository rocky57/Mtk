# Plan kroku: mesa (SGX531, Linux 5.19)

- **Log sprzętowy**: `boot-1820ac94` (`b354-1101ae0`, `RUNTIME_REVISION=v32.21`)
- **Odkrycie**: Proces potomny `sgx_compositor()` jest **w 100% zdrowy**:
  `mesa_gl_init rc=0 active=1` → `step=pipe_ok` → `step=ack_sent`.
  Brak `step=frame1_enter` oznacza, że **proces nadrzędny `nano-home`** nigdy nie wysłał pierwszej ramki po `ack_sent` (utknął po swojej stronie albo ma wyścig/timeout podczas startu Mesy).
- **Zakres**:
  - `current/payload/home/sgx-present.h` (`sgx_tick_pipe` / `sgx_submit_pipe` — po stronie rodzica)
- **Zmiana (1 mały krok)**:
  - Sprawdzić w `sgx-present.h`, kiedy rodzic wysyła `send(sgx_link, &ack, 1, ...)` i dlaczego po otrzymaniu `ack_sent` nie wyzwala pierwszej klatki (`step=frame1_enter`).
- **Weryfikacja**:
  - Na hoście: `python3 current/payload/home/test-sgx-ui.py`.
  - Na urządzeniu: pojawienie się `step=frame1_enter`, `step=frame1_mesa_ok` w `home.txt` oraz `RENDERER=MESA_GLES2` w `sgx-nano-home.txt`.
