#!/bin/sh
set -eu

if [ "$#" -lt 1 ]; then
  echo "Uzycie: $0 <nazwa_modulu> [slowa_kluczowe_oddzielone_przecinkami]"
  echo "Przyklad: $0 gpu \"mali,gpu,drm,fbdev,egl,mesa\""
  exit 1
fi

MOD_NAME="$1"
KEYWORDS="${2:-$MOD_NAME}"
MOD_DIR=".port/modules/${MOD_NAME}"

mkdir -p "$MOD_DIR"

if [ ! -f "${MOD_DIR}/STATUS.md" ]; then
  cat <<INNER_EOF > "${MOD_DIR}/STATUS.md"
# Modul: ${MOD_NAME}
- Etap: start / analiza zaleznosci
- Slowa kluczowe logow: ${KEYWORDS}
- Ostatni dzialajacy punkt: brak
- Aktualny cel: przygotowanie pierwszego malego kroku
INNER_EOF
fi

if [ ! -f "${MOD_DIR}/PLAN_KROKU.md" ]; then
  cat <<INNER_EOF > "${MOD_DIR}/PLAN_KROKU.md"
# Plan 1 kroku (${MOD_NAME})
- Hipoteza: [do uzupelnienia przez diagnostyke]
- Zakres: [konkretny plik/funkcja]
- Zmiana: [1 maly krok]
INNER_EOF
fi

if [ ! -f "${MOD_DIR}/keywords.txt" ]; then
  printf "%s\n" "$KEYWORDS" > "${MOD_DIR}/keywords.txt"
fi

if [ ! -f "${MOD_DIR}/boot.log" ]; then
  : > "${MOD_DIR}/boot.log"
fi

echo "Gotowe: zainicjowano modul '${MOD_NAME}' w ${MOD_DIR}"
