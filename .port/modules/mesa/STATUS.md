# Status modułu: mesa (SGX531, Linux 5.19)

- **Ostatni test sprzętowy (`boot-03f67099`, `b366-1c37843`)**:
  - `CPU_BUSY_PCT` w spoczynku spadło ze 100% na **`20.8%–25.0%`**, `GPU_US=8760` (`8.7 ms/klatkę`), `MINI_MESA=PASS frames=166 fps=16.56 px0=264e36` (11× szybciej!).
  - Pozostały lag i `CPU 98%` w pasku górnym: `bento_render_home()` przeliczało od zera cały ekran `1024x600` (tło + 6 kafelków + cienie + `scrim`) na każdej klatce animacji paska; w `hang-watch.txt` `pd10-sdio-poll` był w stanie `D` przez `usleep_range()`.
- **Zmieniono**:
  - `current/payload/home/bento-ui.h`: dodano cache `bento_home_cache[W*H]` dla bazowego pulpitu podczas rysowania/animacji paska górnego (`memcpy` zamiast pełnego re-renderu) oraz pominięto 8-warstwowy cień i pełnoekranowy `scrim` podczas ruchu paska (`shade_moving`).
  - `current/payload/module/pd10-extra-mmc.c`: zamieniono `usleep_range()` w `pd10_sdio_poll_fn` na `schedule_timeout_interruptible(1)` / `(2)` (stan `S`, zero `D_TASKS`).
- **Oczekiwane na urządzeniu**: płynne rozwijanie/zwijanie paska górnego bez przycięcia, `CPU %` na karcie w okolicach `20–30%` zamiast `98%`, `D_TASKS count=0` i `load < 0.5` w `hang-watch.txt`.
- **Następny krok**: commit + push → build CI → aktualizacja na PD10 (Delta-OTA dla UI albo `PEŁNY SYSTEM` dla kompletu z `pd10-extra-mmc.ko`) → weryfikacja płynności paska i `hang-watch.txt`.
