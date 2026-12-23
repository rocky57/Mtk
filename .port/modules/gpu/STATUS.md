# Modul: gpu
- Etap: wdrożono patch Stage 8 (`FRAME` ISP stream + osie XY w `pd10_sgx_xy` + `EURASIA_REGIONHEADER0_EMPTY` w `pd10_scene_build` + naprawa OOB/hard-IRQ w `pd10_sgx_ta_pte_val`), gotowy do buildu ARM i weryfikacji na PD10.
- Slowa kluczowe logow: mali,gpu,drm,fbdev,egl,mesa,sgx,mmsys2,c2060000,larb3,gdc,bif,irq
- Ostatni dzialajacy punkt: na PD10 (`boot-eafd1501`, `b187-80c21e1`) Stage 1–6 **PASS** i Stage 7 `DYNAMIC_TRIANGLES=PASS` (37/37).
- Ostatnia zmiana: poprawiono `pd10_sgx_xy(x,y)` na `((0x4000+16*x)<<16)|(0x4000+16*y)` z zachowaniem `+area` windingu (`pb[14]<->pb[16]`), usunięto odwrócone `bg[13]`/`bg[15]` w `pd10_material()`, przywrócono strumień `{0x44a8ffffU, 9, 0xc0000000U}` w `pd10_frame_state()`, dodano bit `0x40000000U` (`EMPTY`) na pustych kaflach w `pd10_scene_build()` oraz naprawiono OOB i logowanie w hard-IRQ w `pd10_sgx_ta_pte_val()`.
- Oczekiwane na urzadzeniu: `STAGE6=PASS`, `STAGE8=PASS` (`GPU_FULLSCREEN=PASS`, wszystkie 8 klatek `64x64..1024x600` w tym `X0=72` i `X0=432` z `BAD_PIXELS=0`), odblokowane `GPU_BLEND=PASS` i `GPU_TEXTURE=PASS` (`STAGE7=PASS`) oraz aktywne tło GPU Aurora w `sgx-stage9.txt`.
- Nastepny krok: zbudować obraz ARM, uruchomić na PD10 i zweryfikować `sgx-stage7.txt`, `sgx-stage8.txt`, `sgx-stage9.txt` oraz `sgx-summary.txt`.
