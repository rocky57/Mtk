# Plan kroku: mesa (boot-fa10a088)

- **Hipoteza**: W `boot-fa10a088` `clr=0a1122(1)` i `rop=e82020(1)` (`ef2021` w RGB565) działają co do piksela (fixed `iter_shader` bez SA/USSE), natomiast `rbl=21175b(0)`, `grad=0a1122(0)` i `tex=000000(0)` zawodzą — czyli psuje się jedna z 3 rzeczy: (A) teksturowanie `DOUTT`, (B) skompilowane instrukcje USSE / `doutu()`, albo (C) ładowanie uniformów `sa_secondary()` (`DOUTD`).
- **Zakres**: `current/payload/home/mesa-gl.h` (`mesa_gl_verify_rendering`), `current/payload/module/pd10-sgx-probe.c` (`pd10_sgx_bo_mmap` dług techniczny: `pgprot_writecombine`).
- **Macierz diagnostyczna (1 boot, 3 nowe izolujące pola na czystym tle `0a1122`, `GL_BLEND` OFF)**:
  1. `tex_raw` — shader `gl_FragColor = texture2D(uTex, vUv);` (bez `* uTint`, bez `sa_secondary` — czysty test `DOUTT`).
  2. `fs_const` — skompilowany FS z wbudowaną stałą (`gl_FragColor = vec4(0.1, 0.9, 0.2, 1.0) + vec4(0.0, vUv.x*0.01, 0.0, 0.0);` — wymusza kompilator NIR→USSE, ale ZERO uniformów `sa_secondary`).
  3. `fs_uni` — skompilowany FS z 1 uniformem `sa` (`gl_FragColor = uColor + vec4(0.0, vUv.x*0.01, 0.0, 0.0);` — testuje samo `sa_secondary` `DOUTD` bez `GL_BLEND`).
  + w `pd10_sgx_bo_mmap()` dodać `pgprot_writecombine(vma->vm_page_prot)` dla `bo->pages`.
- **Weryfikacja**: `python3 current/payload/home/test-gpu-dl.py`; na PD10 wynik `tex_raw`/`fs_const`/`fs_uni` w `home.txt` wskaże dokładnie czy winny jest `DOUTT`, kompilator USSE, czy `sa_secondary` (`DOUTD`).
