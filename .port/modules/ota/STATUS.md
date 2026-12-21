# Modul: ota
- Etap: Przyspieszenie zapisu eMMC OTA RECOVERY (z ~12 min do ~15–25 s) + realny postęp `fdatasync` + zapis nagłówka `ANDROID!` jako ostatni (przed testem CI + PD10)
- Slowa kluczowe logow: ota,emmc,mmcblk0,c1220000,mbr_lba,recovery,kexec,sha256,nanonet
- Ostatni dzialajacy punkt: `8a46255` (OTA RECOVERY pobrał i zapisał >90% obrazu w `boot-e7f3ebe6`, ale pojedyncze `CMD24` po ~70 ms przekroczyły `alarm(900)`).
- Ostatnia zmiana: dodano `pd10_poll_fast()` (busy-poll `udelay(5)` zamiast 10 ms snów jiffy przy `CONFIG_HZ=100`), wieloblokowy PIO `CMD25` (do 16 bloków) i zegar `h->io_limit` (8 MHz) wyłącznie przy `ota_recovery_unlocked` w `pd10-extra-mmc.c`/`pd10-emmc-state.h`, `fdatasync` co 256 KiB i zapis nagłówka `ANDROID!` na końcu w `ota-github.h` oraz `alarm(1800)` w `nano-net.c`.
- Oczekiwane na urzadzeniu: zapis + readback SHA-256 obrazu 5 MiB przez OTA RECOVERY kończy się w ~15–25 s z płynnym paskiem `WRITING: X/Y KiB` i `VERIFYING: X/Y KiB` oraz `OTA RECOVERY OK`.
- Nastepny krok: commit + push -> build CI -> wgranie nowego obrazu (zawierającego także Etap 4f GPU) i test bezprzewodowego OTA oraz logów Etapu 4f z SMB.
