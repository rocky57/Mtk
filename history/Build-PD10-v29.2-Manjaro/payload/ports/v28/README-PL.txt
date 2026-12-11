PD10 / MT6575 - v28 PORT SOURCE OVERLAY (experimental, NOT recovery.img)

Cel: rzeczywisty port kodu z kernel 3.0.13 do API nowego Linuksa.
Oryginalny rozpakowany kernel: SHA256
57772d685f7e03e9a628ae7ad3c470f8500963ff1e8d99b46270e6c74abdaeb2
36 345 symboli. evidence/ zawiera symbole i wybrane deasemblacje.

Nowy kod:
- EINT: 32 linie, mask/unmask, ACK, dispatch, polaryzacja i typ IRQ.
  Brak debounce, wakeup i both-edge. Wymaga nadrzednego GIC.
- USB2 PHY: power-on, recover, savecurrent, kalibracja slew rate,
  timeout. Nie jest to jeszcze kontroler MUSB ani gadget/host.
- MM1/MM2: sekwencje power-on, timeout, obsluga polaryzacji E1.
  Domena always-on: brak power-off i zapisu/odtwarzania LARB.
  Nie zastepuje wszystkich zegarow i domen SoC. Sekwencja E1 nie
  modyfikuje maski IRQ; wymaga poprawnego irqchip GIC/polaryzacji.
- Audio: helper AFE DL1 (base, end, current, limit 12 KiB, alignment,
  clock guard) oraz material do portu IRQ; bez ALSA i kodeka.
- GT827: dane z v27; nie dodajemy konkurencyjnego sterownika.
- M4U: oryginal zawiera stub, nie odzyskano pelnego IOMMU.
- GPU: brak pelnego portu SGX i odpowiedniego userspace.

Uzycie:
  bash apply-to-kernel.sh --check /sciezka/do/linux-5.19
  bash apply-to-kernel.sh --apply /sciezka/do/linux-5.19
Skrypt dodaje nowe pliki i wpisy Kbuild/Kconfig. Nie nadpisuje innych
sterownikow, nie zmienia DT/config i nie flashuje tabletu. Uzywaj na
kopii zrodel v27 po przygotowaniu drzewa przez jego builder.

Integracja wymaga recznego przegladu DT v27 (pd10-v28.dtsi.example),
jednego wlasciciela zakresow MMIO, faktycznych clock/regulator, ECO,
IRQ i MUSB glue. Wezly przykladowe maja status disabled. Nie wlaczaj
ich w ciemno. Po integracji mozna wlaczyc odpowiednie CONFIG_PD10_V28_*
przez scripts/config i wykonac normalny build ARM v27. Nie ma nowego
obrazu recovery. Nie udalo sie uzyskac bajtow zrodel v27 w tym srodowisku.

Testy wykonane: kompilacja czterech jednostek C z lokalnymi naglowkami
Linux 6.12.107 x86-64 (host, nie ARM 5.19; OF zalezy od konfiguracji
hosta), bash -n, kontrola zastosowania overlay dwukrotnie na drzewie
testowym. Brak testu linkowania calego kernela i sprzetu. Log w tests/.
