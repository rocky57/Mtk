# Modul: ota
- Etap: Opcja A wdrożona (przed testem CI + PD10) — bezpieczne OTA pełnej partycji `RECOVERY` (6 MiB) z GitHub Releases (`pd10-ota-latest/recovery.img`) z podwójnym zamkiem eMMC i readbackiem SHA-256.
- Slowa kluczowe logow: ota,emmc,mmcblk0,c1220000,mbr_lba,recovery,kexec,sha256,nanonet
- Ostatni dzialajacy punkt: `4e22827` (`tag: pd10-ota-latest`) — Opcja B zbudowana i opublikowana w CI; live PD10 `emmc_layout`: `valid=1 raw_sectors=7634944 mbr_lba=7936`.
- Ostatnia zmiana: dodano izolowaną bramkę `pd10_emmc_recovery_write_ok_at()` + sysfs `ota_recovery_unlock` (domyślnie `0`) w `pd10-emmc-state.h`/`pd10-extra-mmc.c`, publikację `IMAGE recovery.img` w `ci-recovery.sh`/`build-recovery.yml`, 5-etapowy `ota_flash_recovery()` z walidacją nagłówków `ANDROID!+KERNEL+RECOVERY` na dysku i readbackiem `SHA-256` w `ota-github.h`, oraz przycisk w Web UI i `ota-ui.h`.
- Oczekiwane na urzadzeniu: po 1 wgraniu tego obrazu po USB -> kliknięcie `ZAINSTALUJ PEŁNY RECOVERY (eMMC)` z Web/UI pobiera nowy `recovery.img` z GitHuba, potwierdza `OTA RECOVERY OK: ... readback SHA256 verified`, po restarcie startuje nowy build bez kabla USB.
- Nastepny krok: commit + push -> build CI -> ostatni flash po USB -> test OTA RECOVERY na tablecie i dalsze etapy GPU (`4f+`) już bez kabla USB.
