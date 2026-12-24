# Plan kroku — sgx_ta (weryfikacja piksel-po-pikselu BAD_PIXELS=0 dla TA_3D_64x64)
- Hipoteza (SUKCES): W `boot-b29ea609` (`b225-ce996a8`) pełny sprzętowy potok `TA -> 3D (ISP/TSP -> PBE)` na `64×64` ZADZIAŁAŁ: `TA_3D_64x64 ERR=0 IRQ=1 EVT=80040000 BIF=00008000/00000000 NZ=4096/4096 PX0=ff00ff00`.
- Zakres: `current/payload/gpu/pd10-sgx-test.c` (`prepare_ta`): rozszerzyć raport `TA_3D_64x64` o policzenie pikseli wewnątrz i na zewnątrz trójkąta `(8,8)-(56,8)-(8,56)` (`TRI_MATCH`, `BG_MATCH`, `BAD_PIXELS`), żeby potwierdzić kształt trójkąta piksel po pikselu.
- Weryfikacja (host): `cc -Wall -Wextra -Werror -fsyntax-only`, `test-sgx-policy.py`, `test-renderer.py`, `git diff --check`.
- Weryfikacja (PD10): `TA_3D_64x64 ERR=0 ... BAD_PIXELS=0` w `sgx-ta.txt` / `sgx-stage6.txt`.
