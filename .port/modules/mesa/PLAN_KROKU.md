# PLAN KROKU: mesa (Stage 4B.3 — diagnoza ta_ret=-5 (-EIO) w pd10_sgx_ioctl_ta_submit)

## Obserwacja (`boot-43e7df00/mesa-probe.txt`, `b316-4199375`)
- `ta_scratch_va` rozwiązało `-EINVAL` (`-22`)!
- `pd10_sgx_ioctl_ta_submit()` przeszło walidację i uruchomiło `SGX531_TA_KICK`, po czym zwróciło `ta_ret=-5` (`-EIO`) dla `64x64`.
- Brak wpisu `mesa_gl_init` w `home.txt` (prawdopodobnie `sgx_compositor` nie został uruchomiony lub `nano-home` działało z obrazu przed OTA).

## Plan 1 małego kroku
1. Sprawdzić w `boot-43e7df00/kernel-boot.log` wokół linii 2220 (`TA_SUBMIT` / `BIF` / `event` / `idle`), dlaczego `ta_submit` zwrócił `-5` (`-EIO`).
