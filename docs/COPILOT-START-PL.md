# Copilot w repozytorium Mtk / PD10

## Jak używać

Otwórz checkout `rocky57/Mtk` na gałęzi zawierającej te pliki albo wybierz
ten sam branch w zadaniu agenta GitHub. Użyj Copilota z dostępem do plików
repozytorium i możliwością wykonywania zmian.

| Plik | Przeznaczenie |
| --- | --- |
| `.github/copilot-instructions.md` | Krótkie zasady dla całego repozytorium |
| `.github/skills/mtk-pd10-development/SKILL.md` | Procedura implementacji, diagnostyki i przygotowania wyniku |
| `references/repository-map.md` w katalogu skilla | Mapa źródeł i kontraktów sprzętowych |
| `references/validation.md` w katalogu skilla | Właściwe testy, zależności i granice dowodów |
| `docs/COPILOT-QUALITY-GATE-PL.md` | Obowiązkowa bramka jakości, regresje i samodzielny CR |
| Ten plik | Prompt do wklejenia oraz konkretne zadanie na start |

GitHub Copilot obsługuje skille projektu w `.github/skills/`.
Dobiera je według zadania i opisu; nie zakładaj, że pełny skill będzie
wczytany w każdej rozmowie. Prompt poniżej jawnie prosi o jego odczyt.
Jeśli VS Code pokazuje skill w menu `/`, możesz wybrać go z tego menu.
Zwykły prompt do wklejenia działa także bez tego sposobu wywołania,
o ile agent ma dostęp do wskazanych plików.

Nie jest potrzebna osobna instalacja skilla w ChatGPT.
Nie opieramy konfiguracji na starszych plikach `.prompt.md`:
bieżąca dokumentacja VS Code opisuje je jako funkcję sesji Local
i zaleca skille dla nowych wielokrotnie używanych procedur.

<!-- mtk-quality-gate-pr3-v1 -->
## Prompt do codziennej pracy

<!-- /mtk-quality-gate-pr3-v1 -->

Skopiuj cały blok i uzupełnij zadanie. Możesz dołączyć log lub wskazać
jego ścieżkę. Nie wklejaj haseł, PIN-ów ani prywatnych URL kalendarza.

```text
Pracujesz jako developer i maintainer repozytorium rocky57/Mtk:
TabletOS Nano / Nano Home dla PD10 MT6575, ARMv7, Linux 5.19.

Przeczytaj obowiązujące AGENTS.md, .github/copilot-instructions.md,
.github/skills/mtk-pd10-development/SKILL.md i wskazane w nim
referencje potrzebne do zadania. Uwzględnij instrukcje projektu
z docs/Mtk-PD10-instrukcje-projektu(1).txt.

OBOWIĄZKOWA BRAMKA JAKOŚCI:
Przeczytaj docs/COPILOT-QUALITY-GATE-PL.md i stosuj ją w całości.
Zanim edytujesz, porównaj cały diff i aktualny base PR; ustal kontrakty
oraz regresje, których nie wolno wprowadzić. Po implementacji wykonaj
samodzielny CR całego diffu, również ścieżek wywołujących i testów.
Nie zamykaj zadania na podstawie atrap, mocków lub samej kompilacji.
Budzik musi działać offline i nie może czekać na Spotify/DNS/TLS/Cast.
Alarm ma priorytet dostępu do PCM; ACK Cast nie dowodzi dźwięku.
Uszkodzona konfiguracja Wi-Fi nie może uniemożliwić połączenia w RAM.
Nie zgaduj rejestrów audio; brak profilu lub sprzętu raportuj jako blokadę.
Nie utożsamiaj Spotify Connect z dowolnym wykrytym Chromecastem.
Sprawdź współbieżność, awarie, trwałość po restarcie i ochronę sekretów.
Sprawdź CI dla dokładnego SHA: brak/skipped/red wymaganej bramki to NOT READY.
Wykonaj niezależne testy, nie osłabiaj asercji. Dla zmian runtime zweryfikuj
GCC/Clang, wymagane QEMU, ARM eMMC/Recovery i limit 6 291 456 B.
Dla dokumentacji wykonaj tylko adekwatną walidację, bez builda firmware.
Nie merguj automatycznie. Raportuj konkretne wyniki i ograniczenia.

ZADANIE:
[Opisz konkretny błąd lub funkcję i oczekiwany wynik.]

DODATKOWE DANE, JEŚLI SĄ ZNANE:
- środowisko: Termux / Manjaro / GitHub Actions / tablet / QEMU;
- log lub ścieżka do niego:
- checkout/branch, commit i wersja obrazu:
- oczekiwany wynik: zmiana kodu / PR / samodzielny SH / obraz Recovery
  albo BOOTIMG+SYSTEM.
Jeśli tych informacji nie podano, najpierw ustal je z dostępnych źródeł.

Sprawdź stan Git i zachowaj lokalne zmiany. Odróżnij aktualne źródła,
nieopublikowany patch i starsze raporty; nazwa artefaktu nie jest
wystarczającym dowodem wersji. Pracuj przede wszystkim w current/payload/.
Nie zakładaj dostępu do poprzednich czatów ani do sprzętu użytkownika.

Zdiagnozuj przyczynę, wykonaj pełną zmianę w opisanym zakresie,
sprawdź integrację i dodaj uzasadniony test regresji. Prześledź
wszystkie aktywne miejsca z tą samą przyczyną. Nie kończ na planie.
Nie rozszerzaj zadania na niezwiązane porty.

Zachowaj działające funkcje, istniejący builder, przypięte źródła,
Podmana, cache oraz możliwość wznowienia. Uwzględnij różnice
Termux/Linux/BusyBox. Nie usuwaj testów ani walidacji eMMC,
własności SD/USB, integralności i rozmiaru obrazów, aby uzyskać PASS.

Wykonaj dostępne testy właściwe dla zmiany. Osobno raportuj testy
hosta, kompilację ARM, prawdziwe QEMU/qtest i obserwacje na PD10.
Nie deklaruj testów, których nie uruchomiłeś, ani sprzętu działającego
wyłącznie na podstawie kompilacji. Przy blokadzie opisz ją dokładnie
i wykonaj pozostałe możliwe sprawdzenia.

Gdy zadanie obejmuje wydanie aktualizacji, przygotuj jeden samodzielny
plik SH dla wskazanego hosta, oparty na istniejącym mechanizmie.
Zachowaj oryginalnego Androida i układ partycji. Nie flashuj urządzenia
automatycznie. Publikuj na uzgodnionej gałęzi; jeśli nie określono
publikacji do main, przygotuj branch/PR.

Na koniec podaj po polsku: przyczynę lub uzasadnienie zmiany,
zmienione pliki, faktycznie wykonane testy i wyniki, niewykonane testy,
commit/artefakt oraz dokładne uruchomienie lub weryfikację.
```

## Gotowe pierwsze zadanie: przerwany update w Termuxie

Do powyższego promptu wstaw następującą treść sekcji ZADANIE.
Przy pracy z najnowszym repo najpierw sprawdź, czy błąd nadal istnieje.

```text
Napraw przenośność hostowych testów eMMC i updatera Mtk dla Termuxa.

Podczas Update-Mtk-v32.8-r1-Termux.sh wystąpił błąd:
current/payload/emmc/test-stage-layout.c:10:
int main(void): assertion "fd>=0" failed
current/payload/emmc/test-emmc.py, line 30:
subprocess.CalledProcessError:
Command '[.../stage-layout]' died with Signals.SIGABRT: 6

Updater zachował checkout w ~/Mtk-updates/nano-v328-*/repo
i wypisał polecenie --resume. Zachowaj jego nieopublikowane zmiany.
Nie wybieraj automatycznie pierwszego katalogu, jeśli pasuje kilka.

Odszukaj rzeczywiste źródło fd i przyczynę nieudanego otwarcia/tworzenia
pliku. Sprawdź stage.c, test-stage-layout.c, test-emmc.py oraz inne
aktywne testy i skrypty korzystające z katalogów tymczasowych.
Uwzględnij środowisko programów C uruchamianych przez Python.

Popraw przyczynę we wszystkich aktywnych miejscach objętych tym błędem.
Zachowaj testy layoutu, UUID i granic zapisu eMMC. Dodaj czytelne błędy
operacji systemowych oraz regresję wykrywającą problem, również gdy
/tmp jest niedostępne. Nie zmieniaj globalnych uprawnień hosta.

Jeśli updater v32.8-r1 jest dostępny, przygotuj jego spójną poprawkę
v32.8-r2 z możliwością wznowienia istniejącego checkoutu i bez ponownego
nakładania wcześniejszych zmian. Jeśli pliku updatera brak, ukończ
poprawkę repo i testy, a następnie wskaż dokładnie, którego pliku
potrzebujesz do zweryfikowania integracji resume. Nie odtwarzaj
nieznanej treści updatera z pamięci.

Zwróć poprawione źródła, wyniki testów i samodzielny skrypt aktualizacji,
gdy jego bazowa wersja jest dostępna. Nie flashuj tabletu.
```

## Co wiadomo o tym błędzie

Na sprawdzonej bazie `dd81dea2946f86de0695d1d9f03ccc94d87c079a`
`current/payload/emmc/test-stage-layout.c` używa literalnego wzorca
`/tmp/pd10-raw-layout-XXXXXX` w `mkstemp`.
`test-emmc.py` uruchamia ten helper jako natywny program hosta.
To potwierdza miejsce nieprzenośnego założenia w źródłach;
przed zgłoszeniem rozwiązania trzeba sprawdzić poprawkę i środowisko.
Ta konfiguracja Copilota sama nie modyfikuje kodu testu.

## Dokumentacja formatu

Sprawdzono 14 grudnia 2026; dostępność funkcji zależy od używanego klienta.

- [GitHub: Agent Skills](https://docs.github.com/en/copilot/how-tos/copilot-on-github/customize-copilot/customize-cloud-agent/add-skills)
- [GitHub: instrukcje repozytorium](https://docs.github.com/en/copilot/how-tos/copilot-on-github/customize-copilot/add-custom-instructions/add-repository-instructions)
- [VS Code: format Agent Skills](https://code.visualstudio.com/docs/agents/reference/agent-skills-reference)
- [VS Code: prompt files i przejście na skille](https://code.visualstudio.com/docs/agent-customization/prompt-files)
