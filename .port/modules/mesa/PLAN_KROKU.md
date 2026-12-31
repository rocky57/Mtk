# Plan kroku: mesa (fix Power Menu animacji + wyrównanie paska/siatki YouTube i HA + test RGB565)

- Hipoteza (`boot-1cf53ae3` + audyt `65b7a95`):
  1. Objawy „okienko Cast zamiast odtwarzacza YT” i „brak `RGB565`/`blur`” wynikają z tego, że tablet nadal bootował stary obraz `b416-148fc79` (`state=ram`); w `65b7a95` `ODTWÓRZ` wywołuje już `media_player_open_now("yt","video",...)` i `sgx_dri.so` ma natywny `RGB565`.
  2. Prześwitywanie animacji w Power Menu to realny bug w `nano-home.c:822`: `bento_home_anim` nie sprawdza `!hw_menu`, więc animacja kostki/EQ rysuje się nadal pod/nad otwartym oknem Power Menu.
  3. Krzywe wyrównanie YT i HA to realne rozjazdy współrzędnych w `yt-ui.h:659-695` (górny pasek `16..1008` zamiast siatki Hero `18..1006`, niespójne `y=16/19/20/28`) i `ha-ui.h:284-317` (pusta dziura `504..722`, ikona `y=12` poza środkiem `29`, licznik bez wyrównania do prawej `1006`).
- Zakres: `current/payload/home/nano-home.c`, `current/payload/home/hardware-keys.h`, `current/payload/home/yt-ui.h`, `current/payload/home/ha-ui.h`.
- Zmiana (1 krok):
  1. `nano-home.c`: dodać `!hw_menu` do `bento_home_anim` (zatrzymać animację kostki/EQ i `bento_anim_redraw` gdy otwarte Power Menu); w `hardware-keys.h` podnieść krycie tła modalnego ze `168U` na `210U` i tła panelu blur na `235U`.
  2. `yt-ui.h`: wyrównać górny pasek do dokładnie `x=18..1006` (zgodnej z Hero i kartami), wyśrodkować pionowo logo, tekst, lupę i pigułki (`y=10, h=38`, środek `29`) oraz zaktualizować identyczne `hit()` w `yt_ui_touch`.
  3. `ha-ui.h`: wyrównać górny pasek i pasek filtrów do `x=18..1006`, wyśrodkować logo `ha_draw_home_logo` na `y=15`, rozszerzyć/wyrównać pigułkę hosta i prawą pigułkę podsumowania `KAM/WŁ/CZUJ` do `x=1006` oraz zsynchronizować `hit()`.
- Weryfikacja: host `test-gpu-dl.py`, `test-vcodec-media.py`, `test-yt-client.py`, `test-ha-client.py`; na PD10 po Pełnej aktualizacji eMMC: brak prześwitywania w Power Menu, równe paski YT/HA, lokalny player VCodec po kliknięciu `ODTWÓRZ` oraz `scanout565=1 DIRECT_KMS=1`.
