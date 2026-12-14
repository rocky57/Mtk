TabletOS Nano / PD10 MT6575 — v32.6-r3

Nano Home runtime reports v32.9 from the single source `runtime-version`;
the build report, home screen, network panel and boot diagnostics use it.
Image filenames retain the v32.6 base naming.

Zmiany runtime r3: zgodna konfiguracja WPA, poprawione operacje kluczy MT6620,
powrót mediów po wysunięciu karty na PC, JPG z orientacją EXIF, PNG,
wybór AUTO / DAY / NIGHT i dokładny stan zdjęć oraz odtwarzacza MP3.
Pełny raport: docs/RUNTIME-REVIEW-v32.6-r3.md w repozytorium Mtk.

Ustawienia ramki zdjęć są dostępne z przycisku PHOTO SETTINGS; w trybie
pełnoekranowym otwiera je dotknięcie zdjęcia. Ekran zachowuje NEXT PHOTO,
AUTO / DAY / NIGHT, pełny ekran, ręczne wybudzenie trybu dziennego na 5 minut
i diagnostykę dostępności zdjęć. W Wi-Fi adres panelu i PIN są widoczne pod
paginacją. Przy normalnym starcie z potwierdzonym trwałym overlay eMMC
połączenie zapisuje profil w `/etc/pd10-wpa.conf` z prawami root-only 0600;
plik nie jest szyfrowany. Usługa używa go przy następnym starcie. W Recovery
i przy stanie RAM profil pozostaje tymczasowy i ekran to sygnalizuje.

Panel sieciowy przyjmuje prywatny adres Google Calendar tylko przez HTTPS.
Ukrywa go na stronie statusu, zachowuje przy pustym polu i usuwa razem z cache
przyciskiem „Usuń adres ICS”. Pogoda wymaga współrzędnych dziesiętnych;
wyświetla temperaturę w °C, opisy i lekkie ikony, a brak lokalizacji, brak
połączenia oraz nieaktualne dane pokazuje jawnie.

Zdjęcia JPG/JPEG/PNG: folder TabletOS-photos w głównym katalogu karty FAT.
Muzyka MP3: folder TabletOS-music; pozostają też Music i TabletOS-audio.
Pliki umieść bezpośrednio w tych folderach. Nie trzeba konwertować JPG do PPM.
Po kopiowaniu przez USB wysuń dysk na PC, aby tablet wznowił lokalny odczyt.
Marker PD10-LOG.OK ze znaną treścią PD10-LOG-CARD zezwala na eksport RW;
sam lokalny odczyt zdjęć nie wymaga markera. Nie montuj karty RW równolegle.
Obraz Recovery ma ustawienia w RAM, więc wybór trybu nie jest trwały po restarcie.

MP3: wykrycie i dekodowanie pliku nie oznacza jeszcze dźwięku z głośnika.
Bez zweryfikowanego aktywnego profilu audio build używa diagnostycznego DMA,
nie udostępniając urządzenia ALSA. UI i raport pokazują ten brak jawnie.

Spotify Connect jest dostępne w panelu ustawień sieciowych jako sterowanie
istniejącą sesją: OAuth PKCE, wybór urządzenia, playlisty, zapisane utwory,
wyszukiwanie i podstawowe sterowanie. Nie jest to odbiornik Spotify na PD10
ani Google Cast. Sterowanie wymaga Spotify Premium. Token jest przechowywany
niezaszyfrowany, w pliku root-only 0600; trwałość wymaga zapisywalnego overlay
eMMC, a Recovery przechowuje token tylko tymczasowo. Logowanie odbywa się w
zewnętrznej przeglądarce przez ręczne wklejenie adresu callback.

Budzik ma alarm wizualny i po niepowodzeniu Google Cast próbuje uruchomić
wbudowany ton PCM. Przycisk TEST SOUND w ustawieniach korzysta z tej samej
ścieżki. Aktywny profil audio pozostaje jednak wyłączony, bo dostępne capture
nie potwierdzają routingu DL1 ani dźwięku z głośnika. Dlatego nie ma gwarancji
alarmu offline ani słyszalnego dźwięku; testy hosta sprawdzają fallback i
diagnostykę, nie fizyczną słyszalność. Spotify Connect nie jest jeszcze
źródłem alarmu ani zakładką wspólnego odtwarzacza.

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
