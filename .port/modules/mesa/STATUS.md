# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-2b684605`, `b356-b0b981e`)**: `hang-watch.txt` pokazał `NANO_HOME pid=452 state=R wchan=0 ctxt=133/18937` (100% CPU w userspace) przez wzajemną rekurencję ogonową `rect() -> sgx_accent() -> rect()` po ustawieniu `sgx_shared->mesa_active = 1`.
- **Zmieniono**:
  - `current/payload/home/nano-home.c`: usunięto `if(sgx_mesa_on()){sgx_accent(...);return;}` z `rect()` oraz tymczasowy 5-sekundowy heartbeat `hb_next`.
  - `current/payload/home/sgx-present.h`: usunięto nieużywane `sgx_mesa_on()`.
- **Oczekiwane na urządzeniu**: koniec 100% CPU w `hang-watch.txt`, żywy ekran `nano-home`, `parent=ack_recv` → `step=frame1_mesa_ok`, `RENDERER=MESA_GLES2` w `sgx-nano-home.txt` oraz 10 s demo `pd10-mesa-mini` w `mesa-mini.txt`.
- **Następny krok**: build CI/OTA i weryfikacja na PD10.
