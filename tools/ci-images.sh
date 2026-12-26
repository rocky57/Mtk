#!/usr/bin/env bash
# Restore exact saved OCI/docker image archives or build the same Bookworm toolchain.
set -Eeuo pipefail
repo=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd -P)
root=${MTK_CI_ROOT:-$HOME/.cache/mtk-pd10-ci}
images="$root/images"; mkdir -p "$images"
old=localhost/tabletos-pd10-toolchain:bookworm-armhf-v1
media=localhost/tabletos-pd10-toolchain:bookworm-armhf-media-v3
wlan=localhost/tabletos-pd10-toolchain:bookworm-armhf-media-v3-wlan-v3
mesa=localhost/tabletos-pd10-toolchain:bookworm-armhf-media-v3-mesa-v1
p="$repo/current/payload"; b="$repo/history/Patch-PD10-v29.3-Manjaro/payload"
prepare() {
 local name=$1 tag=$2 dockerfile=$3 context=$4; shift 4
 local archive="$images/$name.tar" id="$images/$name.id" digest="$images/$name.sha256"
 if [[ -s "$archive" && -s "$id" && -s "$digest" ]]; then
  (cd "$images"; sha256sum -c "$name.sha256")
  podman load -i "$archive"
  [[ $(podman image inspect --format '{{.Id}}' "$tag") == "$(cat "$id")" ]] || { echo "Restored image ID differs: $tag" >&2; return 1; }
  echo "CACHE HIT: $tag"
 else
  echo "CACHE MISS: $tag"
  podman build "$@" -t "$tag" -f "$dockerfile" "$context"
  podman image inspect --format '{{.Id}}' "$tag" > "$id.tmp"
  podman save --format docker-archive -o "$archive.tmp" "$tag"
  mv "$archive.tmp" "$archive"; mv "$id.tmp" "$id"
  (cd "$images"; sha256sum "$name.tar" > "$name.sha256")
 fi
}
case ${1:-all} in
 old) prepare old "$old" "$b/Dockerfile" "$b" ;;
 current) prepare media "$media" "$p/Dockerfile" "$p"; prepare wlan "$wlan" "$p/Dockerfile.wlan" "$p" --pull=never ;;
 mesa) prepare media "$media" "$p/Dockerfile" "$p"; prepare wlan "$wlan" "$p/Dockerfile.wlan" "$p" --pull=never; prepare mesa "$mesa" "$p/Dockerfile.mesa" "$p" --pull=never ;;
 all) prepare old "$old" "$b/Dockerfile" "$b"; prepare media "$media" "$p/Dockerfile" "$p"; prepare wlan "$wlan" "$p/Dockerfile.wlan" "$p" --pull=never ;;
 *) echo 'Usage: ci-images.sh [old|current|mesa|all]' >&2; exit 2;;
esac
