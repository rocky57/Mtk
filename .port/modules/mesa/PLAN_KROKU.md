# Plan kroku: mesa (boot-1a624356)

- **Hipoteza**: W `boot-1a624356` (`b457-289f9e2`) dodanie `0x80000000u` (bit 31) do `DOUTD` w `sa_secondary()` zawiesiło 3D (`rc=-11 irq=0`), co **dowodzi**, że `sa_secondary()` jest faktycznie wykonywane przez SGX531, ale bit 31 psuje `DOUTD` dla SA (a przez timeout nie zobaczyliśmy jeszcze wyniku sondy `fuv`).
- **Zakres**: `current/payload/mesa/build-mesa.sh` (`sgx_frame530.c`).
- **Zmiana**:
  1. W `build-mesa.sh` usunąć nasz patch `old_sa` na `sa_secondary()` (przywrócić czyste upstreamowe `(MIN2(n - 16 * d, 16) - 1) | (base + 16 * d) << 8`, które nie wiesza 3D).
  2. Zostawić sondę `fuv` (`vec4(vUv.x, vUv.y, 0.0, 1.0)`, 0 SA) w `mesa-gl.h`, żeby po odblokowaniu 3D od razu zobaczyć w `home.txt`, czy `sgx_nir` bez SA daje `~808000`.
- **Weryfikacja**: `bash -n current/payload/mesa/build-mesa.sh`; na PD10 brak `rc=-11` i odczyt `fuv=... fsc=... fsu=...` w `home.txt`.
