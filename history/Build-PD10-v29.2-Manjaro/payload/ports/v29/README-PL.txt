PD10 / MT6575 v29 -- eksperymentalna nakladka kodu na Linux 5.19
NIE jest to recovery.img ani pelny port wszystkich urzadzen.

Co faktycznie zawiera:
1. Power MM1/MM2: sekwencje on/off z binarnego kernela, oczekiwanie
   na status, rollback i polaryzacja E1 (syscon c0009000, offset 0x58,
   SPI75/77/79). Domyslnie always-on; dynamiczne wylaczanie wymaga
   jawnej deklaracji DT i zakonczonego save/restore WSZYSTKICH klientow
   LARB oraz DMA. Nie zaimplementowano jeszcze ich pelnego kontekstu.
2. M4U: cztery tablice po 1 MiB, 1 GiB IOVA kazda, 4 KiB PTE, map/unmap,
   walidacja zakresu, wykrywanie kolizji, MMUEN, PT_BASE, invalidate,
   odczyt tagow TLB i raport fault IRQ. Prywatne API dla kodu kernela.
   To NIE jest pelny IOMMU framework ani potwierdzony DMA mapping.
   Brak pewnych flag PTE i pelnego protokolu synchronizacji; porty
   pozostaja wylaczone, jeden port eksperymentalnie i tylko przy
   zatrzymanych silnikach DMA. Brak podlaczenia LCD/ALSA do tego API.
3. MUSB: glue do glownego stosu 5.19, tryb device/peripheral PIO,
   W1C, L1 IRQ, EP0 reset, FIFO ep1..8 (single buffering), gen PHY v28.
   Nie implementuje host/OTG/DMA. Nie skompilowano obiektu MUSB tutaj.
4. ALSA: rzeczywisty snd_card/PCM playback, DMA buffer DL1 do 12 KiB,
   prepare/start/stop/pointer/period IRQ, S16_LE stereo 48 kHz.
   Wymaga potwierdzonego profilu AFE, routingu, zegarow i kodeka.
   Nie ma jeszcze pelnej inicjalizacji analogowego glosnika/PMIC,
   miksowania ani capture. Nie potwierdzono poprawnej transmisji DMA.
5. SGX: identyfikacja GPU po wlaczeniu pieciu zegarow; bez DRM/render.
   Dostepne zrodla referencyjne wskazuja SGX531 rev110, DDK 1.8@905891.
   prepare-sgx-source.sh pobiera przypiety kod referencyjny z GitHub,
   sprawdza commit i trzy bloby; nie buduje go ani nie uruchamia.
   Zrodla referencyjne nie sa pelnym portem na 5.19. Akceleracja wymaga
   portu GPU MMU/firmware, render/submit, synchronizacji oraz userspace.

Kod napisano na podstawie stock PD10 3.0.13 i map rejestrow publicznych
referencji MT6575 (patrz SOURCES.txt). Nie kopiowano vendor driverow.

Uzycie: bash apply-to-kernel.sh --check TREE
        bash apply-to-kernel.sh --apply TREE
        CROSS_COMPILE=arm-linux-gnueabihf- PD10_CONFIG=/path/to/config \
          bash apply-to-kernel.sh --build-check TREE
Na KOPII przygotowanych zrodel 5.19 v27 + v28. Weryfikuj, ze PHY v28 jest
obecny. W trybie --build-check skrypt tworzy osobny katalog Kbuild i
kompiluje piec nowych obiektow ARM; wymaga dzialajacego cross-toolchaina.
Skrypt nie tworzy DT automatycznie, nie nadpisuje v27/v28, nie flashuje.
Wszystkie przykladowe wezly DT sa wylaczone: nie ma pelnych plikow v27
w aktualnym srodowisku. Nie wlaczaj jednoczesnie dwoch sterownikow
zarzadzajacych tym samym MMIO ani nie wlaczaj dynamicznego power-off,
zanim nie ma pelnego context save/restore. Brak testow na fizycznym PD10.

Testy wykonane: kompilacja czterech jednostek C na naglowkach hosta
Linux 6.12.107 x86-64 W=1, test tabeli M4U w C, test instalatora na
syntetycznym drzewie 5.19. NIE wykonano pelnej kompilacji ARM 5.19,
linkowania kernela, testu sprzetowego ani pobrania DDK skryptem.
