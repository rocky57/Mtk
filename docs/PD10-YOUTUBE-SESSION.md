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
