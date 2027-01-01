# Nano Home i sesja YouTube

Baza testów to `50ba1d2`. W zgłoszeniu klient TV otrzymał `UNPLAYABLE`
z uciętym powodem `The page nee`, a klienci anonimowi otrzymali
`LOGIN_REQUIRED`. Taki wynik pochodzi z pobierania danych filmu przed
uruchomieniem dekodera. Sam log nie potwierdza wygaśnięcia tokenu.

Proces sieciowy wybiera najpierw sesję TV. Przy komunikacie o przeładowaniu
może raz odczytać publiczną wersję klienta z `www.youtube.com/tv` bez
nagłówka autoryzacji. Akceptuje jedynie liczbową wersję klienta TV.
Przy odrzuceniu sesji wykonuje najwyżej jedno odświeżenie. Dla własnego
klienta Google korzysta z `oauth2.googleapis.com/token`. Brak zgody
wymaga ponownego logowania. Odmowa odtwarzania na koncie kończy próbę.
Nie każda odpowiedź YouTube zawiera bezpośrednio odtwarzalny adres.

Testy hosta obejmują parser adresów w `nanonet/test-yt-client.py` oraz
symulowane odpowiedzi HTTPS i interfejs w `nanonet/test-yt-session.py`.
Oba pliki znajdują się w `current/payload`. Symulacja obejmuje odmowę
przy HTTP 200, HTTP 401, cofnięcie zgody, zmianę konta, ponowienie
z nową wersją TV i otwarcie odtwarzacza tylko po przyjęciu żądania.

Po instalacji kompilacji zawierającej jednocześnie nano-net i nano-home
należy wybrać film w YouTube i dotknąć ODTWÓRZ. Przy prośbie o zalogowanie
należy użyć przycisku ZALOGUJ lub KONTO, zatwierdzić kod na telefonie
i ponownie dotknąć ODTWÓRZ. Weryfikacja sprzętowa wymaga obrazu i dźwięku
na tablecie. Przekazanie adresu do odtwarzacza potwierdza tylko zapis
zlecenia. W razie problemu w `yt-status.txt` z SMB należy sprawdzić
`TV`, `REFRESH` i `VER`. Wartość `RAM` oznacza sesję do restartu,
`REVOKED` wymaga ponownej autoryzacji. Nie udostępniać plików OAuth,
kodu logowania ani adresów strumieni.

## Naprawa logowania i odtwarzania na bazie adf927f

Po wyświetleniu QR błąd mógł pochodzić z pierwszego odpytywania
serwera. Obsługa HTTP odczytywała błąd przed złożeniem fragmentów
odpowiedzi i sprawdzała go tylko na podstawie tekstowej diagnostyki.
Obecna obsługa interpretuje wynik po złożeniu odpowiedzi, także przy
HTTP 200 i 403. Oczekiwanie, ograniczenia częstotliwości i przejściowe
problemy mają oddzielne stany. Proces logowania respektuje czas
ważności kodu podany przez serwer w zakresie do 3600 sekund. Zamknięcie
aktywnego okna QR anuluje oczekiwanie.

Wersja odtwarzacza otrzymuje w jednym prywatnym poleceniu adres filmu,
adres powiązanego audio i identyfikację HTTP klienta, który uzyskał
strumień. Wybór preferuje bezpośrednio dostępne MP4 z H.264 w ustawionej
rozdzielczości oraz zachowuje obsługę HLS. Dekoder oddziela oczekiwanie
na pierwszą klatkę od odtwarzania i zachowuje przyczynę błędu także po
zakończeniu procesu. Przy logowaniu yt-status.txt zawiera pola
LOGIN_STAGE, RESULT i HTTP z ograniczonym zestawem identyfikatorów.

Wcześniejsze elementy zachowane w tym wydaniu:

| Zmiana | Co nadal obowiązuje |
| --- | --- |
| dacbc6c | Puste linie IPC i osobna kopia pola wyszukiwania. |
| 0a31d85, a01d7c9, df39cb4 | Logowanie urządzeniowe, kod tekstowy i pełny QR wersji 3. |
| d0dc99c, 78d4a53 | Dobór H.264 i porcjowanie odczytu googlevideo. |
| ef37a94, ba2e3c8 | Ustawienie jakości, osobna ścieżka audio i User-Agent strumienia. |
| 1a881a6 | Próba odnowienia sesji TV, odświeżenie wersji klienta i otwieranie UI po przekazaniu żądania. |

Testy lokalne wykorzystują symulowane odpowiedzi OAuth, w tym odpowiedź
dzielącą identyfikator błędu między fragmenty HTTP. Odtwarzanie na
koncie wymaga potwierdzenia na urządzeniu. Pliki yt-status.txt,
media-state.txt i media-video.log służą do rozróżnienia błędu sesji,
wyboru strumienia i rozruchu dekodera.

## Powtórne RELOAD po odnowieniu tokenu

W zgłoszonym logu widoczny jest wynik
`TV=RELOAD REFRESH=OK VER=7.20250312.16.00`. Serwer OAuth przyjął
odnowienie sesji, a klient TV powtórzył żądanie przeładowania przed
przekazaniem adresu filmu do odtwarzacza. Bazą poprawki jest `103d824`.

Profil TV używa wersji `7.20260707.07.00` i odpowiadającego jej
User-Agent Cobalt z publicznej konfiguracji
[yt-dlp 526601c4](https://github.com/yt-dlp/yt-dlp/blob/526601c4a3910b18638c9def33cb677dfa901317/yt_dlp/extractor/youtube/_base.py#L361).
Starsze wersje według daty z lokalnego cache i bootstrapu są pomijane.
Po powtórnym RELOAD klient sprawdza istniejące profile IOS, AND i VR
anonimowo, w obrębie tego samego hosta YouTube. Odmowa autoryzacji,
cofnięcie zgody i inne przyczyny odmowy odtwarzania na koncie kończą
próbę. Tryb anonimowy sprawdza dane dostępne publicznie i używa
User-Agent profilu, który otrzymał adres filmu.

`BOOT` podaje wynik pobrania wersji, `GUEST` liczbę prób anonimowych,
a `SRC` profil, który uzyskał adres bezpośrednio od YouTube.
`TV=RELOAD REFRESH=OK SRC=NONE` oznacza, że adres filmu dalej nie
jest dostępny. Gdy pojawi się `SRC=TV` lub nazwa klienta mobilnego,
o starcie obrazu i dźwięku rozstrzygają odtwarzanie na tablecie,
`media-state.txt` i `media-video.log`.

## Lokalny odtwarzacz i spójność klatki

W kolejnym zgłoszeniu zapisano komunikat „Uruchamianie filmu (vcodec)…”.
Taki wpis powstaje przy zleceniu wyszukania strumienia. Na innym filmie
klatka pojawiła się na ekranie z poszatkowanymi pasami. Są to osobne
etapy, a samo zdjęcie nie określa, gdzie powstały artefakty.

Odtwarzacz lokalny używa standardowego wejścia FFmpeg, które obsługuje
zakresy HTTP na adresie przekazanym przez usługę. Wybiera dekodowalną
ścieżkę dopasowaną do jakości użytkownika, w tym w playlistach HLS,
i pomija klatki zgłoszone jako uszkodzone przez dekoder. W trybie
YouTube używa konwersji RGB565 w CPU. Konwersja korzysta ze stride
każdej płaszczyzny AVFrame i mapuje piksele bez dzielenia w pętli
wewnętrznej. Nano Home publikuje dopiero zweryfikowaną kopię klatki.
Jeśli zapis nakłada się na odczyt, na ekranie pozostaje poprzednia
pełna klatka.

Worker zapisuje STAGE=RESOLVE po przyjęciu zlecenia. Profile iOS
i Android są sparowane z User-Agent z tego samego publicznego źródła
co profil TV. Pola IOS, AND i VR w yt-status.txt pokazują wynik prób
anonimowych. Odtwarzanie wymaga adresu rzeczywiście zwróconego przez
usługę. Po uzyskaniu adresu media-state.txt i media-video.log pokazują
start strumienia, kodek i backend konwersji.
