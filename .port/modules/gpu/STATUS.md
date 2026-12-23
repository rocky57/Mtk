# Modul: gpu
- Etap: Stage 6 **PASS**, Stage 7 **PARTIAL** (`DYNAMIC_TRIANGLES=PASS`, 37/37 zadań, `BAD_PIXELS=0`), Stage 8 **FAIL** (`ERRNO=110` timeout na 2. klatce `64x64`), Stage 9 **CPU** (`boot-eafd1501`, `b187-80c21e1`)
- Slowa kluczowe logow: mali,gpu,drm,fbdev,egl,mesa,sgx,mmsys2,c2060000,larb3,gdc,bif,irq
- Ostatni dzialajacy punkt: PD10 (`boot-eafd1501`): Stage 6 (`clear` + `triangle` + `PBE_TILE_MARKER` `IRQ=1`, `BAD_PIXELS=0`) i Stage 7 (`JOBS=37 FAILURES=0 LAST_IRQ=1`, `DYNAMIC_TRIANGLES=PASS`) przeszły czysto na sprzęcie!
- Ostatnia zmiana: `80c21e1` (logowanie stanu BIF PTE w ścieżce TA/submit); Stage 8 (`pd10-sgx-test --stage8`) zawiesza 2. klatkę `64x64` (`RET=-110`, `IRQ_SEEN=0`, `PDS_PC=00000000`, `BIF=00008000/00000000`).
- Oczekiwane na urzadzeniu: Stage 8 `FRAME=0` przechodzi bez timeoutu (`RET=0`, `IRQ=1`) i odblokowuje `GPU_FULLSCREEN=PASS` oraz `STAGE9=GPU`.
- Nastepny krok: zdiagnozować i naprawić timeout `-110` na 2. klatce w `pd10-sgx-test --stage8` (prawdopodobnie brak resetu/czyszczenia stanu między kolejnymi wywołaniami `RENDER3D` z `FLAGS=0` lub `STREAM=1000`).
