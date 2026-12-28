# Plan kroku: mesa (SGX531, Linux 5.19)

- **Log sprzętowy**: `boot-2b684605` (`b356-b0b981e`): `hang-watch.txt` pokazuje `NANO_HOME pid=452 state=R wchan=0 ctxt=133/18937` (100% CPU w userspace, 0 dobrowolnych przełączeń przez 150 s, zero wzrostu stosu).
- **Root cause (100% potwierdzone w kodzie)**: Wzajemna rekurencja ogonowa (`-Os` → nieskończona pętla 100% CPU bez stack overflow) między `rect()` a `sgx_accent()`:
  - `nano-home.c:130`: `rect()` przy `sgx_mesa_on()` (`sgx_shared->mesa_active == 1`) wywołuje `sgx_accent()` i robi `return`.
  - `sgx-present.h:53`: `sgx_accent()` przy `!sgx_active || sgx_count >= PD10_RECT_MAX || hw_menu || hw_alarm()` wywołuje z powrotem `rect()`.
  - Gdy tylko dziecko ustawi `sgx_shared->mesa_active = 1` (jeszcze przed `ack` -> `sgx_active == 0`, a także po 32. prostokącie), rodzic wpada w `rect() -> sgx_accent() -> rect()` na zawsze.
- **Zakres**:
  - `current/payload/home/nano-home.c` (linia 130: `rect()`)
  - `current/payload/home/sgx-present.h` (opcjonalnie: usunąć zbędny heartbeat/tymczasowe logi)
- **Zmiana (1 mały krok)**:
  - Usunąć `if(sgx_mesa_on()){sgx_accent(x,y,w,h,c);return;}` z `rect()` w `nano-home.c:130` — `rect()` zawsze rysuje do bufora `pixels` (który idzie jako tekstura RGB565 do Mesy i jako fallback na `fb0`), a `sgx_accent()` bezpiecznie deleguje fallback do `rect()`.
- **Weryfikacja**:
  - Na hoście: `python3 current/payload/home/test-sgx-ui.py` + `python3 current/payload/home/test-alarm-ui.py`.
  - Na urządzeniu: brak 100% CPU w `hang-watch.txt`, żywy ekran `nano-home`, `parent=ack_recv` → `step=frame1_enter` → `step=frame1_mesa_ok` oraz `RENDERER=MESA_GLES2` w `sgx-nano-home.txt`.
