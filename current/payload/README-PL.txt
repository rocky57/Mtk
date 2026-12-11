TabletOS Nano / PD10 MT6575 — v32.6

Bieżące zmiany: CHANGES-v32.6.txt. Zakres sterowników: PD10-PORT-STATUS.txt.
To kandydat źródłowy z testami hosta, bez potwierdzenia na PD10.

Manjaro, wykorzystanie istniejącej ukończonej bazy v30.11 i Podmana:
  bash Patch-PD10-v32.6-unified-Manjaro.sh --self-test
  bash Patch-PD10-v32.6-unified-Manjaro.sh
Opcjonalnie podaj katalog bazy jako jedyny argument.

Domyślnie powstają BOOTIMG i SYSTEM v32.6. Wariant jednoplikowy:
  PD10_IMAGE_MODE=recovery bash Patch-PD10-v32.6-unified-Manjaro.sh
Aktualny kernel, runtime i HOME mieszczą się w jednym pliku tylko wtedy,
gdy rzeczywisty packer potwierdzi limit 6 291 456 B; przekroczenie = błąd.
Recovery działa z RAM, bez SYSTEM i bez nadawania prawa zapisu eMMC.

PD10_BT_ENABLE=1 włącza eksperymentalny ciągły most STP/HCI do hci_vhci.
Domyślnie 0. Nie zawiera BlueZ ani gotowego parowania/audio. Nie łączyć
z historycznym PD10_WMT_BT_TEST=1. Wi-Fi ma ciągły serwis WMT także bez BT.
PD10_AUDIO_NATIVE=auto wykorzystuje tylko zweryfikowany aktywny profil;
dostępne capture nie mają aktywnego DL1, więc build domyślnie używa diagnostyki.

--recover kończy pakowanie istniejącego kandydata v32.6 bez rekompilacji.
--repair-boot nie jest obsługiwany w aktualnym obrazie: stary BOOT-only patch
nie naprawia hosta MMC. Dokładne oryginały pozostają w archiwum historii.

Po buildzie kieruj się jego INSTALL-PL.txt i SHA256SUMS. Nie zamieniaj
adresów liniowych stock scatter na sektory Android mmcblk0 ani RAW USER.
Nowy stage0 wyznacza mapowanie z EXT_CSD i sprawdza oczekiwany MBR/EBR/SYSTEM.
Skrypt niczego nie flashuje automatycznie.

Pełny opis w README repozytorium i docs/ audytu v32.6. Oryginały logów,
archiwa oraz dane stock pozostają w prywatnej części paczki; skrypt Termux
wypycha tylko źródła repo/ do publicznego rocky57/Mtk.
