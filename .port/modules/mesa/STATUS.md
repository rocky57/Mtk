# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-980b6962`, `b341-dbf497e`)**: **`MESA_SMOKE=PASS` (`PowerVR SGX530`, EGL 1.4, OpenGL ES 2.0 Mesa 26.2.5)**! W klatce clear-only (`0 objects`) pusty VDM dał `ta_ret=-5` i pominął `render3d` (`CLEAR_RGB=000000`).
- **Zmieniono**:
  - `current/payload/mesa/sgx_pd10_backend.c`: w `pd10_kick()` dla pustego VDM (`vdm[0..3] == 0`) pomija `PD10_JOB_FLAG_TA` (`ta_handle = 0`) i uruchamia sam `PD10_JOB_FLAG_3D`.
- **Oczekiwane na urządzeniu**: brak `ta_ret=-5`, `r3d_ret=0` i `CLEAR_RGB != 000000` w `mesa-probe.txt` / `kernel-boot.log`.
- **Następny krok**: build CI/OTA i weryfikacja `mesa-probe.txt`, `kernel-boot.log` i `home.txt`.
