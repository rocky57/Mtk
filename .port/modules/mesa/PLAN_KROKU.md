# Plan kroku: mesa (cache pulpitu dla paska górnego + eliminacja D-state w pd10-sdio-poll)

- **Log sprzętowy (`boot-03f67099`, `b366-1c37843`)**:
  - **Fix `pd10-extra-mmc.c` i `pd10-mesa-mini` zadziałał**: w spoczynku `CPU_BUSY_PCT` spadło ze 100% na **`20.8%–25.0%`**, `MINI_MESA=PASS frames=166 fps=16.56 px0=264e36` (11× szybciej!), `GPU_US=8760` (8.7 ms/klatkę).
  - **Dlaczego przy rozwijaniu paska nadal jest lag i `CPU 98%`?** Podczas animacji paska (`bento_ui_tick` co 20 ms) `bento_home_render()` przelicza od zera na CPU cały ekran `1024x600` (`bento_background`, 6× `bento_glass_elevated` z 8-warstwowymi cieniami, `bento_photo_fallback`, dok) i pełnoekranowy `scrim` + 8-warstwowy cień paska (~250 ms/klatkę), co dobija CPU do 98% dokładnie w chwili otwarcia paska.
  - **Dodatkowy ślad w `hang-watch.txt`**: `D_TASKS count=1 streak=10 91:pd10-sdio-poll@pd10_sdio_poll_fn` (`load=1.75`) — `usleep_range()` śpi w stanie `D` (`TASK_UNINTERRUPTIBLE`) i wyzwala zrzuty `hang-trace`.
- **Zakres**:
  - `current/payload/home/bento-ui.h` (`bento_home_render`, cache tła pulpitu dla animacji paska górnego)
  - `current/payload/module/pd10-extra-mmc.c` (`pd10_sdio_poll_fn:744-748`)
- **Zmiana (1 krok)**:
  1. W `bento-ui.h`: dodać cache `bento_home_cache[W*H]` dla bazowego pulpitu (bez paska). Gdy `sh > 0` (rozwijanie/zwijanie/przeciąganie lub otwarty pasek) i stan pulpitu pod spodem nie zmienił się, kopiować bazę przez `memcpy` (~2 ms zamiast ~250 ms) i rysować **tylko** pasek górny (bez 8-warstwowego `bento_shadow_rr` i pełnoekranowego `scrim` w trakcie animacji).
  2. W `pd10-extra-mmc.c:745-747`: zamienić `usleep_range(...)` na `schedule_timeout_interruptible(1)` / `schedule_timeout_interruptible(2)`, aby `pd10-sdio-poll` spał w stanie `S` (`D_TASKS=0`, `load < 0.5`).
- **Weryfikacja**:
  - Host: `test-bento-reorg.py`, `test-bento-clock.py`, `test-storage.py`, `git diff --check`.
  - PD10: płynne otwieranie paska górnego, spadek `CPU %` na pasku z `98%` do `~20-30%`, `D_TASKS count=0` w `hang-watch.txt`.
