# Plan kroku: drm_kms (KMS-7d: weryfikacja 65b7a95 na eMMC + zbieranie logów KMS-7c/RGB565)

- Hipoteza (`boot-1cf53ae3`, 14:18–14:22): log z tabletu ma nadal `BUILD_TAG=b416-148fc79` (`SYSTEM=17017639 B`, `state=ram`, brak `blur=` i `KMS_XR24_PRIME_TEST`, obecny stary `mesa-mini.txt`), więc tablet nie uruchomił jeszcze builda `65b7a95` (zawierającego `KMS-7c` `AR24`/`XR24`, natywny SGX531 `RGB565` PBE `0x30008000u` oraz `pd10-video`). Ponieważ `state=ram`, szybka Delta-OTA nie przetrwa restartu — wymagana jest Pełna aktualizacja eMMC (`BOOT+SYSTEM`).
- Zakres: bez zmian kodu kernela `drm_kms` przed pierwszym realnym bootem na `65b7a95`; po wgraniu `65b7a95` ocenić nowe pola diagnostyczne.
- Krok weryfikacyjny na PD10:
  1. Wgrać `65b7a95` przez **Pełna aktualizacja (eMMC)** (lub flash `boot.img` + `system.squashfs` z `pd10-ota-latest`), zrestartować tablet i wysłać logi SMB.
  2. Sprawdzić w nowym `boot-*`: `BUILD_TAG=b425-65b7a95`, `KMS_XR24_PRIME_TEST=PASS` (w `sgx-probe.txt`), `[mesa-gl] step=scanout_rgb565_ok` lub `[mesa-gl] export ...` (w `home.txt`), oraz `DIRECT_KMS=1 PRESENT=SGX_DRM_KMS_DIRECT` (w `sgx-stage9.txt`).
  3. Jeśli `scanout_rgb565_ok` lub `XR24` nadal odpadnie, użyć dokładnych wartości `fd/errno/fmt/stride` z `[mesa-gl] export fail` jako wejścia do `KMS-7e`.
- Kryterium sukcesu: `BUILD_TAG` >= `65b7a95`, `KMS_XR24_PRIME_TEST=PASS`, `scanout565=1`, `CPU_UI=0 GPU_UI=1 DIRECT_KMS=1 PRESENT=SGX_DRM_KMS_DIRECT`.
