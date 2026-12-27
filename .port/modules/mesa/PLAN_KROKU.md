# Plan kroku diagnostyczno-naprawczego: mesa (`TA_SUBMIT ret=-110`, `BIF=00008000` czysty!)

## Hipoteza
W `boot-6e66cdd4` `pds_pool`/`usse_pool` wyeliminowały BIF fault (`BIF=00008000/00000000`) i `Assertion 'v <= max'`, ale `TA_SUBMIT` kończy się `-110` (`event2=0x10`, `pds_pc=0012c05c`), ponieważ `build-mesa.sh` mapuje `0x01160000` na `&sgx_cores[0]` (**SGX545**), przez co Mesa generuje słowa VDM/PDS dla SGX545 (np. `vdm[0]=0x4004b014` → SGX531 czyta `0x4b014<<2=0x12c050` w pustym obszarze zamiast właściwego offsetu PDS).

## Zakres zmian
1. `current/payload/mesa/build-mesa.sh` (patch `sgx_core.c`): zamiast na sztywno `&sgx_cores[0]` (SGX545), wyszukać w `sgx_cores[]` wpis odpowiadający **SGX531** lub **SGX530** (a jeśli brak, zalogować dostępne wpisy w trakcie buildu i użyć najbliższego `SGX53x`).
2. `current/payload/home/mesa-gl.h`: dodać `fflush(stderr)` i krótki trace etapów `mesa_gl_init()` (`gbm`, `eglInit`, `cfg`, `surf`, `ctx`, `shaders`), żeby zobaczyć dokładnie na czym zatrzymuje się `nano-home` po `open fd=6`.

## Weryfikacja
- Host: `bash -n current/payload/mesa/build-mesa.sh && python3 current/payload/mesa/test-mesa-build-policy.py && python3 current/payload/home/test-sgx-ui.py`.
- Sprzęt: w `mesa-probe.txt` `RENDERER` ma wskazywać `SGX530`/`SGX531`, a w `kernel-boot.log` `TA_SUBMIT done: ret=0 irq=1`.
