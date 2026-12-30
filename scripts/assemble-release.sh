#!/usr/bin/env bash
# Run in a directory containing the downloaded matrix artifacts (no build needed).
set -euo pipefail
shopt -s nullglob
checks=( *.sha256 )
manifests=( *.txt )
sources=( *-source.tar.gz )
archives=( *.tar.gz )
windows=( *.zip )
[[ ${#checks[@]} == 7 && ${#manifests[@]} == 6 && ${#sources[@]} == 1 && ${#archives[@]} == 6 && ${#windows[@]} == 1 ]] ||
    { echo "Incomplete release matrix" >&2; exit 1; }
sha256sum --check "${checks[@]}"
sha256sum "${archives[@]}" "${windows[@]}" > SHA256SUMS
{
    printf 'Linux x86_64: install Python 3 with venv support, extract the matching .tar.gz archive and run `bash install.sh --system` (or use `--without-msb` to skip MSB).\n'
    printf 'Windows x86_64: extract the .zip archive and merge its bin and lib directories into the matching Qmmp installation while Qmmp is closed. For MSB, install Python 3.12 x64 and run `setup-msb.ps1`.\n'
    printf 'For other ABI targets, build the accompanying source archive locally.\n\n'
    printf '| Distribution | Qmmp | Qt |\n|---|---|---|\n'
    for m in "${manifests[@]}"; do
        value() { awk -F= -v key="$1" '$1==key {print $2; exit}' "$m"; }
        printf '| %s %s | %s | %s |\n' "$(value os)" "$(value os_version)" "$(value qmmp_version)" "$(value qt_version)"
    done
} > RELEASE-NOTES.md
