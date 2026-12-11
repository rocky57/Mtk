# Sourced by rebuild.sh inside the existing ARM container.
pd10_copy_changed() {
 local src=$1 dest=$2 tmp
 if cmp -s -- "$src" "$dest"; then return 0; fi
 tmp=$(mktemp "${dest}.XXXXXXXX")
 if ! cp --preserve=mode -- "$src" "$tmp" || ! mv -f -- "$tmp" "$dest"; then rm -f -- "$tmp"; return 1; fi
}
pd10_cached_binary() {
 local output=$1 identity=$2 stamp key recorded old_hash f arg hash
 local -a inputs=() args=()
 shift 2
 while [[ $# -gt 0 && $1 != -- ]]; do inputs+=("$1"); shift; done
 [[ $# -gt 1 && $1 == -- ]] || return 2
 shift; args=("$@")
 stamp="${output}.pd10-cache"
 key=$({ printf '%s\0' "$identity"; for f in "${inputs[@]}"; do sha256sum -- "$f" || exit; done; for arg in "${args[@]}"; do case "$arg" in -DNANO_BUILD_EPOCH=*) printf '%s\0' '-DNANO_BUILD_EPOCH=generated-on-cache-miss';; *) printf '%s\0' "$arg";; esac; done; } | sha256sum)
 key=${key%% *}
 if [[ -s "$output" && -s "$stamp" ]]; then
  read -r recorded old_hash < "$stamp" || :
  hash=$(sha256sum -- "$output"); hash=${hash%% *}
  if [[ ${recorded:-} == "$key" && ${old_hash:-} == "$hash" ]]; then echo "CACHE HIT: $output"; return 0; fi
 fi
 rm -f -- "$stamp"
 echo "CACHE MISS: $output"
 "${args[@]}"
 test -s "$output"
 hash=$(sha256sum -- "$output"); hash=${hash%% *}
 printf '%s %s\n' "$key" "$hash" > "$stamp.tmp"
 mv -f -- "$stamp.tmp" "$stamp"
}
