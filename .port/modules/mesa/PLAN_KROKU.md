# Plan kroku: mesa (boot-dfc449fa)

- **Hipoteza**: W `boot-dfc449fa` `clr=0a1122(1)`, `rop=e82020(1)` (`ef2021` RGB565) oraz **`traw=00ff00` (tekstura `DOUTT` bez `sa_secondary`) przeszły 100% co do piksela**, natomiast wszystkie 5 testów z `tri->prog >= 0` + `sa_secondary()` (`DOUTD` → `sa`: `rbl`, `grad`, `tex`, `fsc`, `fsu`) zawiodły. W `pd10_sgx_run_hw()` (`pd10-sgx-probe.c:944-951`) przed `ht_kick` nadpisujemy rejestry `0x0A78`/`0x0A7C`/`0x0A80`/`0x0A00`/`0x0ABC` wartościami z SGX545/`libsrv_init` (zerując `DMS_G2/G3/G4` i nadpisując `USE_G0`), których upstreamowy `sgx530_init_regs` w ogóle nie dotyka po resecie.
- **Zakres**: `current/payload/module/pd10-sgx-probe.c` (`pd10_sgx_run_hw` w gałęzi `s->ht_cur.active`).
- **Zmiana**:
  1. W `pd10_sgx_run_hw()` przy `s->ht_cur.active` pominąć zerowanie `SGX531_DMS_G2/G3/G4` (`0x0A7C/0x0A80/0x0A78`) oraz nadpisywanie `SGX531_USE_G0` (`0x0A00`) i `SGX531_PDS_KICK_SZ` (`0x0ABC`), zachowując sprzętowe wartości z resetu SGX531 (analogicznie do `sgx530_init_regs` w `pvrsgx_core.c`) + jednorazowo zalogować ich wartości po resecie (`HT_RESET_REGS`).
- **Weryfikacja**: `python3 current/payload/module/test-sgx-policy.py`; na PD10 w `home.txt` sprawdzić `[mesa-gl] verify ... rbl=... grad=... tex=... fsc=... fsu=... ok=1` oraz `HT_RESET_REGS` w `kernel-boot.log`.
