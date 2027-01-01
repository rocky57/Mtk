# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-1a624356`, `b457-289f9e2`)**:
  - Bit 31 (`0x80000000u`) w `sa_secondary()` zawiesił 3D (`rc=-11 irq=0`), potwierdzając że SGX531 wykonuje `sa_secondary()`.
- **Zmieniono**:
  - `current/payload/mesa/build-mesa.sh`: usunięto patch `old_sa` na `sa_secondary()` (przywrócono czyste upstreamowe `DOUTD`). Sonda `fuv` (`0 SA`) zostaje w `mesa-gl.h`.
- **Oczekiwane na urządzeniu**: brak `rc=-11` i odczyt `fuv=...` w `home.txt` (rozstrzyga `sgx_nir` vs `sa_secondary`).
- **Następny krok**: commit → build CI → OTA → odczyt `home.txt` na PD10.
