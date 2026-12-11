TabletOS Nano v29.1 - zintegrowany builder MT6575
================================================
Uruchom jako zwykly uzytkownik Manjaro:
  bash Build-PD10-v29.1-Manjaro.sh
Opcjonalnie JOBS=2. --self-test testuje pakowanie i regresje, --extract-only rozpakowuje.
Samodzielny skrypt: nie wymaga plikow v27/v28/v29 ani recznego nakladania zmian.
Tak jak v27: rootless Podman (Debian bookworm), przypiety commit 5.19-rc4,
ARM gcc, dziewiec modulow ladowanych etapowo, ramdisk, dwa DTB, MTK Recovery.
W out/: recovery-pd10-nano-v29.1-display-EXPERIMENTAL.img
oraz recovery-pd10-nano-v29.1-safe-EXPERIMENTAL.img, build-report.txt i SHA256SUMS.
Brak automatycznego flashowania. W razie bledu wyslij build.log.
Pierwszy test: DISPLAY, tylko RECOVERY / Download Only z poprzednim scatter.
Nie zaznaczaj BOOTIMG, PRELOADER, FORMAT ani Firmware Upgrade.
SAFE: ten sam kernel, bez ladowania eksperymentalnych modulow i bez wezlow USB/touch/display.
Testowa FAT32 SD: PD10-LOG.OK w katalogu glownym. Zachowane logi SD/UART/LCD/USB.
Jezeli pojawi sie /dev/ttyACM0, bash PD10-USB-capture.sh /dev/ttyACM0.

Co sie zmienilo: nowe MUSB v29 (gadget PIO), korzysta z PHY, clock i IRQ z v27.
Do tego pelna kompilacja osmiu dodatkowych obiektow v28/v29. Zachowany LCD, SD,
PMIC, GT827, EINT i PHY v27. Alternatywne EINT/PHY, power, M4U, ALSA i SGX
sa w kernelu, ale nie zostaly aktywowane: istnieja konflikty zakresow MMIO
z v27 i brakuje potwierdzonych zaleznosci. Nie jest to pelny IOMMU, audio
analogowe, GPU 3D, host/OTG lub bezpieczny dynamiczny power-off.
Szczegoly: AUDIT.md, ports/v28, ports/v29, new-driver-objects.txt.
Packer nadal sprawdza poprawne naglowki i limit 6 MiB.
Brak lokalnej kompilacji ARM i testow sprzetowych; build na Manjaro jest bramka.

Hotfix v29.1: nazwa zmiennej w IRQ MUSB zgodna z makrem musb_ep_select
z kernela 5.19; kompilacja obiektu ARM MUSB przed pelnym buildem. Bez zmian
w DT, LCD, MSDC, PMIC, EINT, konfiguracji USB, innych sterownikach i pakowaniu.
