# Plan kroku: mesa (SGX531, Linux 5.19)

- **Log sprzętowy**: `boot-7fbc3710` (`b351-c716b0a`, `RUNTIME_REVISION=v32.21`)
- **Stan**: `pd10-mesa-smoke` dalej **`MESA_SMOKE=PASS CLEAR_RGB=0000ff`**. Przeniesienie `mesa_gl_init` przed `sgx_open_pipe` nie zmieniło crasha — w `home.txt` jest ten sam **`mesa_sig=11 addr=0x4` w `libgallium-26.2.5.so + 0x2c3858`** (`0xb60a9858 - 0xb5de6000`).
- **Hipoteza**: Awaria nie wynika z podwójnego `open(/dev/dri/renderD128)`, flag `dlopen` ani kolejności `gbm_surface_create`. Jedyna pozostała różnica między `nano-home` a działającym `pd10-mesa-smoke` to środowisko uruchomienia / linkowanie (np. `libGL`/`drirc` nie pojawiają się w `home.txt`, `nano-home` mógł być wywołany z innym `stderr`/env/linkowaniem niż `pd10-mesa-smoke`).
- **Zakres**:
  - `current/payload/home/mesa-gl.h` (lub `current/payload/init` — sposób uruchamiania `nano-home` vs `pd10-mesa-smoke`)
- **Zmiana (1 mały krok)**:
  - Porównać w repo sposób kompilacji i uruchamiania `nano-home` względem `pd10-mesa-smoke` (flagi `cc`, `env`, `HOME`, `MESA_*`, `LD_LIBRARY_PATH`), i sprawdzić, dlaczego `home.txt` nie loguje `libGL: Can't open configuration file /etc/drirc`.
- **Weryfikacja**:
  - Po znalezieniu różnicy i wyrównaniu środowiska: brak `mesa_sig=11` w `home.txt`, pojawienie się `step=ctx_ok` i `RENDERER=MESA_GLES2` w `sgx-nano-home.txt`.
