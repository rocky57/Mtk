#!/usr/bin/env bash
set -euo pipefail

DEST_DIR="${1:-/Volumes/Dane/PD10}"
BASE_URL="${PD10_OTA_URL:-https://github.com/rocky57/Mtk/releases/download/pd10-ota-latest}"
WITH_RECOVERY="${PD10_WITH_RECOVERY:-0}"

if [[ ! -d "$DEST_DIR" ]]; then
  echo "Brak katalogu docelowego: $DEST_DIR" >&2
  exit 1
fi

CURL_ARGS=(-fsSL --retry 5 --retry-all-errors --retry-delay 2)
if [[ -n "${GITHUB_TOKEN:-}" ]]; then
  CURL_ARGS+=(-H "Authorization: Bearer ${GITHUB_TOKEN}")
fi

TMP_DIR="$(mktemp -d)"
trap 'rm -rf "$TMP_DIR"' EXIT

echo "Pobieranie pd10-ota-manifest.txt z $BASE_URL..."
curl "${CURL_ARGS[@]}" "${BASE_URL}/pd10-ota-manifest.txt" -o "${TMP_DIR}/pd10-ota-manifest.txt"

sha256_file() {
  if command -v sha256sum >/dev/null 2>&1; then
    sha256sum "$1" | awk '{print $1}'
  else
    shasum -a 256 "$1" | awk '{print $1}'
  fi
}

while read -r kind name size sha; do
  if [[ "$kind" == "FILE" ]] || [[ "$kind" == "IMAGE" && "$WITH_RECOVERY" == "1" ]]; then
    echo "Pobieranie $name ($size B)..."
    curl "${CURL_ARGS[@]}" "${BASE_URL}/${name}" -o "${TMP_DIR}/${name}"
    got_sha="$(sha256_file "${TMP_DIR}/${name}")"
    if [[ "$got_sha" != "$sha" ]]; then
      echo "BŁĄD SHA256 dla $name: oczekiwano $sha, jest $got_sha" >&2
      exit 1
    fi
    cp -f "${TMP_DIR}/${name}" "${DEST_DIR}/${name}"
  fi
done < <(tr -d '\r' < "${TMP_DIR}/pd10-ota-manifest.txt")

cp -f "${TMP_DIR}/pd10-ota-manifest.txt" "${DEST_DIR}/pd10-ota-manifest.txt"
echo "Gotowe: zsynchronizowano OTA do $DEST_DIR"
