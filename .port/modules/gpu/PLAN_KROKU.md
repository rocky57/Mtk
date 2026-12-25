# Plan kroku — gpu (usunięcie bitu EMPTY 0x02000000U w pd10_scene_build)
- Hipoteza: W `boot-18b9b94d` (`b228-8314aee`) fix PBE `RGB565` (`r6 = 0x30008000U`) zadziałał w 100% — pierwsze 64 piksele `X=0..63, Y=0` oraz akcent `(8,8)` są idealne (`P0=0000,0049,0092,00db A0=f800`). Błąd wystąpił dokładnie na granicy `X=64, Y=0` (`GOT=0000 EXPECT=1240`), bo `test->accents[0] = {8,8,56,48}` kończy się na `X=63` (`tx=0..3`), a kafel `tx=4, ty=0` (`X=64..79`) ma w `pd10_scene_build()` ustawiony bit `0x02000000U` (`EURASIA_REGIONHEADER0_EMPTY`), przez co ISP pomija cały kafel razem z teksturą tła.
- Zakres:
  1. `current/payload/module/pd10-sgx-stage6.h:495,526`: usunąć `headers[3*i] |= 0x02000000U;` i `headers[3*(64*ty+tx)] &= ~0x02000000U;` (każdy kafel zostaje z pustym strumieniem obiektów `0xc0000000U`, tak jak działające `pd10_frame_state()` w `GPU_TEXTURE=PASS`/`GPU_FULLSCREEN=PASS`).
  2. `current/payload/module/test-sgx-policy.py:99-100`: zaktualizować asercję na brak bitu `0x02000000U` w pustym i niepustym kaflu.
- Weryfikacja (host): `python3 current/payload/module/test-sgx-policy.py`, `python3 current/payload/gpu/test-renderer.py`, `git diff --check`.
- Weryfikacja (PD10): `sgx-shaders.txt` -> `RGB565=PASS BATCH_QUADS=3 BAD_PIXELS=0 GUARD_CHANGED=0`, `sgx-nano-home.txt` -> `RENDERER=GPU_RASTER` lub `GPU_HYBRID` (`FRAMES>=1`).
