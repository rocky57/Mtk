# Plan kroku: mesa (SGX531, Linux 5.19)

- **Log sprzętowy**: `boot-980b6962` (`b341-dbf497e`, `RUNTIME_REVISION=v32.21`)
- **Kamień milowy**: `MESA_SMOKE=PASS PLATFORM=gbm EGL=1.4 VENDOR="Mesa" RENDERER="PowerVR SGX530 (ISP counters)" VERSION="OpenGL ES 2.0 Mesa 26.2.5" CLEAR_RGB=000000`.
- **Hipoteza**: W klatce clear-only (`0 objects`) Mesa wysyła pusty strumień VDM (`vdm=00000000/00000000/00000000/00000000`), przez co `TA_SUBMIT` zwraca `-5` (`BIF=0000c020/00000000`), a `pd10_sgx_ioctl_submit_job()` pomija `render3d` — stąd `CLEAR_RGB=000000`.
- **Zakres**:
  - `current/payload/mesa/sgx_pd10_backend.c` (`pd10_kick`)
- **Zmiana (1 mały krok)**:
  - W `pd10_kick()` przed wywołaniem `DRM_IOCTL_PD10_SGX_SUBMIT_JOB` sprawdzić, czy `vdm[0..3]` są zerowe (`0 objects`); jeśli tak, nie wysyłać pustego TA (`req.ta_handle = 0`), tylko sam `render3d` (jeśli backend/ioctl na to pozwala) albo zalogować przyczynę `0 objects` i zwrócić `r3d_ret`.
- **Weryfikacja**:
  - Na hoście: `python3 current/payload/mesa/test-mesa-build-policy.py`.
  - Na urządzeniu: w `mesa-probe.txt` i `kernel-boot.log` brak `ta_ret=-5`, pojawienie się `r3d_ret=0` oraz `CLEAR_RGB != 000000`.
