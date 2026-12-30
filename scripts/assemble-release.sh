#!/usr/bin/env bash
# Run in a directory containing the downloaded matrix artifacts (no build needed).
set -euo pipefail
shopt -s nullglob
checks=( *.sha256 )
manifests=( *.txt )
sources=( *-source.tar.gz )
archives=( *.tar.gz )
[[ ${#checks[@]} == 7 && ${#manifests[@]} == 6 && ${#sources[@]} == 1 && ${#archives[@]} == 7 ]] ||
    { echo "Incomplete release matrix" >&2; exit 1; }
sha256sum --check "${checks[@]}"
sha256sum "${archives[@]}" > SHA256SUMS
{
    printf 'Prebuilt Linux x86_64 packages. Extract the matching archive and run `bash install.sh --system`.\n'
    printf 'For other ABI targets, build the accompanying source archive locally.\n\n'
    printf '| Distribution | Qmmp | Qt | Build |\n|---|---|---|---|\n'
    for m in "${manifests[@]}"; do
        value() { awk -F= -v key="$1" '$1==key {print $2; exit}' "$m"; }
        printf '| %s %s | %s | %s | %s |\n' "$(value os)" "$(value os_version)" "$(value qmmp_version)" "$(value qt_version)" "$(value build_mode)"
    done
} > RELEASE-NOTES.md
