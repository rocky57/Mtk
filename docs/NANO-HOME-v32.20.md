# Nano Home v32.20 — ustawienia budzika z tabletu

## Zmiana

Ekran natywnego Nano Home ma teraz przycisk **BUDZIK** na ekranie głównym
(również w trybie nocnym) oraz pozycję w ustawieniach zdjęć. Na tablecie można
ustawić włączenie, godzinę i minutę, dni tygodnia, źródło alarmu oraz głośność.
Dotknięcie **ZAPISZ USTAWIENIA** wysyła ograniczone żądanie przez prywatny plik
w `/run/pd10`; `nano-net` waliduje zakresy i zapisuje pełną konfigurację przez
dotychczasowy atomowy mechanizm, więc panel web i tablet używają tego samego
stanu. Zapis trwały wykonuje proces potomny, nie pętla harmonogramu alarmu.
Żądanie ze starszą generacją konfiguracji jest odrzucane zamiast nadpisywać
nowszą zmianę; użytkownik dostaje jawny status.

## Granice i walidacja funkcji

Zmiana dotyczy ustawień, nie potwierdzenia dźwięku. Harmonogram nadal wymaga
wiarygodnego czasu systemowego; sprawność lokalnego PCM, głośnika PD10 i alarmu
po restarcie nie została potwierdzona sprzętowo. Błąd lub niepewność zapisu
jest widoczna na ekranie; Recovery nadal przechowuje konfigurację tylko w RAM,
a trwałość w normalnym obrazie zależy od istniejącego zapisywalnego overlay.

Ustawienia dotykowe weszły w runtime `v32.20`. Obsługa poziomu głośności
lokalnego alarmu i responsywność klawiszy zostały poprawione w `v32.21`;
szczegóły i zakres dowodów opisuje
[raport audio v32.21](UPDATE-AUDIO-v32.21.md). Nazwy wrappera i obrazu są
odrębnymi metadanymi: `current/snapshot.json` zachowuje skrypt bazowy v32.6,
a workflow może tworzyć tylko obraz po buildzie.
