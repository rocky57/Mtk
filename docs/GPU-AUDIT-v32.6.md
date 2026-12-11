# PD10: akceleracja 2D i 3D — audyt v32.6

## Wynik

**G2D wykonuje sprzętowe kopiowanie i mieszanie obrazu. PowerVR SGX 3D nie ma działającego portu w aktualnym obrazie Linux 5.19.** To dwa oddzielne bloki. Włączenie zegara, obecność `/dev/fb0`, modułu M4U albo komunikatu `G2D ... PASS` nie oznacza obsługi OpenGL ES.

Ten dokument opisuje źródła i dostarczone pomiary, a nie deklarowaną zgodność przyszłego obrazu. Nowa implementacja w tej zmianie to pasywny raport dostępności i rejestr sterowników; nie jest to sterownik renderujący SGX.

## Dowody z tabletu

| Źródło | Dowód | Co rzeczywiście potwierdza |
|---|---|---|
| `PD10-USB-20261210-095712.log`, wiersze 81–82, 470 | Rejestracja G2D, później sprawdzenie COPY/BLEND i odczyt możliwości przez HOME | Działające operacje 2D z kontrolą wyniku w pamięci |
| `PD10-USB-20261210-100641.log`, 49–50, 58 | Kolejny udany test G2D | Brak regresji tych operacji w v30.15 |
| `PD10-USB-20261210-104215.log`, 82–83, 495 oraz `...104341.log`, 71–72, 496 | G2D działa również w v30.16 | Potwierdzenie tego samego, wcześniejszego uruchomienia; nie dwa niezależne testy sprzętu |
| `PD10-USB-20261210-231853.log`, 281 | HOME widzi COPY/BLEND PASS w v31.2 | Dowód 2D także przy równoczesnych problemach eMMC i WMT |
| `PD10-stock-fullport-HKFCCbXo.txt`, 111–118 | Stock Android ładuje `pvrsrvkm`, `mtklfb` i `mt6575_m4u` | Fabryczny stos ma komponenty SGX/display/memory; same moduły nie są benchmarkiem renderingu |
| Ten sam plik, 48, 185–200 | IRQ 120 obsługuje SGX; spis zawiera biblioteki EGL/GLES MTK | Istnieją tropy ABI oryginalnego stosu. Zapisano nazwy plików, nie ich zawartość |
| `stock/radio-on.txt`, 270, 316; `stock/radio-off.txt`, 262, 308 | Ten sam stos SGX pozostaje załadowany niezależnie od Wi‑Fi | To nie jest sterownik zastępowany przez MT6620 |

W dostarczonych danych nie ma testu utworzenia kontekstu EGL, narysowania trójkąta i odczytu pikseli przez nowy kernel. Nie ma również binariów oryginalnego `pvrsrvkm.ko`, `libEGL_mtk.so`, `libGLESv2_mtk.so` ani pełnego kompletu Services userspace. Prywatny katalog `stock/modules` zawiera moduły radiowe. Nie należy przedstawiać nazw bibliotek z listingu jako odzyskanych bibliotek.

## Co już jest w źródłach

`history/Patch-PD10-v30.11-Manjaro/payload/g2d/pd10-g2d-v30.c` implementuje rzeczywiste 2D: dwie własne, spójne pamięci DMA, operacje RGB565 COPY i BLEND oraz odczyt i sprawdzenie pikseli. `current/payload/home/nano-home.c` odpyta ten interfejs i używa go przy mieszaniu paneli. Jeśli sprzęt nie przejdzie testu, renderer pozostaje przy CPU. Nie ma tu shaderów, kontekstu GLES, kolejki renderowania SGX ani API DRM render node.

Archiwalny `ports-archive/PD10-v29-port/PD10-v29-port/drivers/pd10-sgx-v29.c` jest próbą odczytania ID/revision po włączeniu zegarów. Kończy probe wartością `-ENODEV`, również po odczycie prawidłowego ID. Nie rejestruje sterownika 3D. Bieżący builder odrzuca jego `compatible` w gotowym Device Tree. Zachowano tę blokadę.

Archiwalny `pd10-m4u-v29.c` ma prywatne eksperymentalne mapowanie tabel i portów. Nie implementuje standardowego `iommu_ops`, przyłączenia urządzeń do domen ani pełnej integracji z Linux DMA API. SGX ma dodatkowo własne zarządzanie MMU/buforami w Services. W badanych plikach `sysconfig.c`/`sysutils_linux.c` sterownika SGX nie ma wywołań `m4u_*`; obecność obu modułów w stocku nie dowodzi bezpośredniej zależności SGX od zarchiwizowanego sterownika M4U.

## Porównanie z właściwym BSP

Sprawdzono źródło GPL ze stałej rewizji [`Demeterp/w732_kernel_src@7fc283d1e0b00d51748c824ed7f311609211d8fe`](https://github.com/Demeterp/w732_kernel_src/tree/7fc283d1e0b00d51748c824ed7f311609211d8fe/mediatek/platform/mt6575/kernel/drivers/gpu/pvr). Jest to źródło referencyjne MT6575, nie dowód identyczności wszystkich ustawień płyty Philips z PD10.

| Obszar | Konkret ze źródła | Konsekwencja dla portu |
|---|---|---|
| Rodzina GPU | `include4/config_kernel.h`: SGX531, rewizja rdzenia 110, `ANDROID`, kontroler wyświetlania `mtklfb` | Nie podmieniać sterownikiem Mali ani nowym PVR Rogue |
| DDK | `include4/pvrversion.h`: Services/DDK 1.8, branch 18, build 905891 | Biblioteki, bridge ioctl, rozmiary struktur i kod inicjalizacji muszą być zgodne z tym interfejsem albo zostać razem przeportowane |
| Weryfikacja ABI | `services4/srvkm/devices/sgx/sgxinit.c`, 2021–2070 | Sterownik odrzuca niezgodne opcje client/KM i numer wersji/build DDK. Wyłączenie kontroli nie naprawia ABI |
| Warstwa systemowa | `services4/system/mt6575/sysutils_linux.c`, 73–129, 251–310 | Oprócz zegarów używa MTK SYSRAM/GDC, konfiguracji SMI oraz zmian stanu zasilania; starej sekwencji nie można zastąpić samym `clk_prepare_enable()` |
| Oczekiwanie sprzętowe | `SysDeInitGDC()` w tym samym pliku ma nieograniczoną pętlę oczekującą na idle | Przy porcie potrzebne są ograniczenia czasu i prawidłowe wycofanie inicjalizacji, bez zwolnienia pamięci używanej nadal przez DMA |
| Stare API kernela | `services4/srvkm/env/linux/osfunc.c`: `init_timer`, trzyargumentowe `access_ok`, `mmap_sem`, stara sygnatura `get_user_pages`; `mmap.c`: `VM_RESERVED` | To nie kompiluje się jako gotowy moduł dla 5.19; mechaniczna podmiana nazw nie sprawdza poprawności pinowania/cache/mmap |
| Wyświetlanie | `services4/3rdparty/mtklfb/mtklfb_linux.c` i `config_kernel.h` | Fabryczny komponent framebuffer/display jest częścią kontraktu. Aktualny natywny framebuffer RGB565 nie jest automatycznie zgodnym backendem dla tego stosu |
| Rejestry i IRQ | `sysconfig.h`: SGX MMIO `0xc2060000`, IRQ 120 w numeracji vendor | Przeniesienie do GIC/DT wymaga poprawnego tłumaczenia numeracji i polaryzacji; nie wpisujemy 120 jako numeru SPI na próbę |

[Dokumentacja Mesa PowerVR](https://docs.mesa3d.org/drivers/powervr.html) opisuje sterownik Vulkan dla architektury Rogue i nowszych układów. Wprost wyklucza GPU sprzed Series6 z tej ścieżki Vulkan. Nie jest to gotowy otwarty sterownik dla SGX531. Aktualizacja Mesa albo kernela sama w sobie nie zamknie tego braku.

## Co dostarcza v32.6

`current/payload/gpu/pd10-driver-status.sh` zapisuje rozdzielne wyniki:

- `G2D_2D`: brak urządzenia, urządzenie nieprzetestowane albo potwierdzony COPY/BLEND. Potwierdzenie pochodzi wyłącznie z bieżącego logu HOME po sprawdzeniu przez sterownik.
- `SGX_KERNEL_MODULE_PRESENT` i `SGX_DEVICE_PRESENT`: obecność interfejsu kernela; nie wynik renderingu.
- `EGL_LIBRARY_FILES_PRESENT` / `GLES_LIBRARY_FILES_PRESENT`: jedynie obecność niepustych plików, bez deklarowania poprawnego ELF lub ABI.
- `GPU_3D`: `UNAVAILABLE_MISSING_SGX_KERNEL_INTERFACE`, `UNAVAILABLE_MISSING_EGL_GLES` albo `UNVERIFIED_KERNEL_USERSPACE_ABI_AND_RENDERING`. Skrypt nigdy nie wyprowadza PASS z samej obecności plików.
- Liczby urządzeń RTC, IIO, ALSA playback i HCI oraz rzeczywiste dowiązania sterowników do urządzeń.

Skrypt tylko czyta stan. Nie uruchamia starego identify-v29, nie mapuje `/dev/mem`, nie przestawia M4U/GDC ani zegarów, nie ładuje modułów i nie wywołuje bibliotek EGL. Nie zawiera danych sieci, haseł ani numerów seryjnych.

`gpu/drivers.json` opisuje moduły wraz z ograniczeniami i warunkami funkcjonalnego sprawdzenia. `gpu/check-driver-manifest.py` porównuje rejestr z bieżącym Kbuild i listami modułów pakowanymi przez builder. Nowy nieopisany moduł powoduje błąd weryfikacji.

## Sprawdzenie

Lokalnie zaliczono `gpu/check-driver-manifest.py` i `gpu/test-driver-status.py`. Drugi test obejmuje brak GPU, obecne G2D z wynikiem PASS, sam węzeł DRM, sam interfejs SGX, atrapy bibliotek i nieaktualny/niepasujący wpis logu. Żaden przypadek nie zostaje błędnie uznany za potwierdzone 3D. To sprawdzenie logiki raportowania, nie test SGX na tablecie.

Za zakończony port 3D można uznać dopiero spójny zestaw kernel Services/SoC glue + pasujący userspace, prawidłową inicjalizację MMU/pamięci oraz renderowanie z kontrolą pikseli i wyjściem z błędu. W tej zmianie taki zestaw nie powstał i nie jest deklarowany.

## Identyfikatory porównanych plików referencyjnych

| Plik względem katalogu `gpu/pvr` | Git blob SHA-1 |
|---|---|
| `include4/config_kernel.h` | `e4f3b223a10f81e022a626f0cee403ebfd8acb67` |
| `include4/pvrversion.h` | `ecca7622cf2e2f63f4e616747cc6e398b6569f9c` |
| `services4/system/mt6575/sysconfig.h` | `7943900fcf3e1be3cccec45593838f035d4112af` |
| `services4/system/mt6575/sysconfig.c` | `49e4d2f65a864462e0674802c246458e44750b81` |
| `services4/system/mt6575/sysutils_linux.c` | `db78ecccc310f48dd04a9e1263bf6bded30d5bf0` |
| `services4/srvkm/devices/sgx/sgxinit.c` | `846035a45243caac6d02ee5027e4d45d2d4b3015` |
| `services4/srvkm/env/linux/osfunc.c` | `63a75f596f823585b486b4bc3eab14f7b41748df` |
| `services4/srvkm/env/linux/mmap.c` | `a63223cb7d05c2baeb72ff571d005fca29868593` |
| `services4/3rdparty/mtklfb/mtklfb_linux.c` | `4eda5a29d860ac1d5dcf5ffcbc01c4b88f702098` |
