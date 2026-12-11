# Initial import status

Source snapshots are recovered from actual available scripts and ZIPs. See
inventory.tsv and snapshots.json for the exact list. Some earlier artifacts
(v22/v24-v27 full builders, v30.20-v30.22 standalone scripts, v30.24 and v31.0
standalone scripts) could not be copied from older project attachments. Their
available changes are carried in later snapshots; exact missing originals are
not reconstructed or mislabeled. The full stock Android source tree and raw
ROM backup were not available. This is a source/diagnostic export, not a fully
built flash image or a device data backup.

## Aktualizacja v32.6 — 2026-12-11

Zachowano osobno oryginalne snapshoty v32.4.3 i v32.5 oraz utworzono bieżący
kandydat v32.6. Inwentarz zawiera 49 historycznych snapshotów i jeden aktualny;
liczby opisują katalogi źródeł, nie liczbę niezależnych uruchomień sprzętu.
Prywatny backup zachowuje wszystkie materiały poprzedniej paczki i nowe wyniki
testów hosta. Bieżący audyt obejmuje pięć sesji CDC, sześć logów builda,
zrzuty stock i dostępne zdjęcia błędu startu. Powtórzone fragmenty CDC
potraktowano jako ten sam dowód, nie jako dodatkowe testy.

Usunięte z current/ stare bootfix/embedfix są zachowane w history/v32.4.3.
Nowy import usuwa wyłącznie znane, niezmodyfikowane stare pliki tej poprawki;
nie czyści dowolnych plików użytkownika. Aktualny builder nie używa starego
BOOT-only rescue, bo wymaga poprawionego kernela i API geometrii EXT_CSD.
