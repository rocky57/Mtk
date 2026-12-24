# Modul: sgx_ta
- Etap: naprawiono wszystkie 4 błędy spięcia `TA -> 3D (ISP/TSP -> PBE)` na `64×64` w `pd10-sgx-probe.c` (`ERR=22` w `pd10_draw`, usunięcie błędnego nadpisywania `submit_pt_cpu`, bit `LAST_RGN` `0x80000000` w `0x1d0b4`, wspólny `PDS_EXEC_BASE`/`USE_CODE_BASE0` + `BG` na `0x1c000` i `PIX_EVT_ADDR` na `0x1b000`).
- Slowa kluczowe logow: sgx,ta,vdm,dpm,pds,bif,mte,usse,c2060000
- Ostatni dzialajacy punkt: `boot-72a3b8c0` (`b224-d07dbef`): `TA_SUBMIT=PASS`, `POOL_NONZERO=54/786432`, 16 wskaźników `00021000..000211c0`.
- Ostatnia zmiana: `current/payload/module/pd10-sgx-probe.c` (`pd10_draw` + `pd10_sgx_run_hw`).
- Oczekiwane na urzadzeniu: `TA_3D_64x64 ERR=0 IRQ=1 BIF=00008000/00000000 NZ>0` z pikselami trójkąta wyrenderowanego sprzętowo przez `TA -> ISP/TSP -> PBE`.
- Nastepny krok: opcjonalnie `/port-patch gpu` (naprawa `nano-home` `CPU_SAFE`), potem build ARM i boot na PD10.
