#!/usr/bin/env bash
# Build and package one Linux/amd64 target from a clean Git checkout.
set -euo pipefail
cd "$(dirname "$(realpath "$0")")/.."
target="${1:-ubuntu26.10}"
case "$target" in
    debian13) image=debian:13; os=debian; os_version=13 ;;
    ubuntu26.04) image=ubuntu:26.04; os=ubuntu; os_version=26.04 ;;
    ubuntu26.10) image=ubuntu:26.10; os=ubuntu; os_version=26.10 ;;
    fedora45) image=fedora:45; os=fedora; os_version=45 ;;
    arch) image=archlinux:base; os=arch; os_version=rolling ;;
    *) echo "Unknown target: $target" >&2; exit 2 ;;
esac
version="$(sed -nE 's/^project\(qmmp_pc88_pc98 VERSION ([0-9]+\.[0-9]+\.[0-9]+) .*/\1/p' CMakeLists.txt)"
[[ "$version" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]]
if [[ "${GITHUB_REF_TYPE:-}" == tag && "${GITHUB_REF_NAME:-}" != "v$version" ]]; then
    echo "Tag must match the CMake project version: v$version" >&2
    exit 1
fi
if [[ -n "$(git status --porcelain --untracked-files=normal)" ]]; then
    echo "Commit or stash local changes before packaging a release." >&2
    exit 1
fi
mbmus_revision="$(git rev-parse HEAD:vendor/libmbmus)"
[[ -f vendor/libmbmus/CMakeLists.txt && "$(git -C vendor/libmbmus rev-parse HEAD)" == "$mbmus_revision" ]] ||
    { echo "Initialize the pinned libmbmus submodule before packaging." >&2; exit 1; }
out="$PWD/dist/release/$target"
mkdir -p "$out"
stage="$(mktemp -d)"
trap 'rm -rf -- "$stage"' EXIT

docker buildx build --pull --platform linux/amd64 --target artifacts \
    --build-arg "BASE_IMAGE=$image" --build-arg "LIBMBMUS_REVISION=$mbmus_revision" \
    --build-arg "BUILD_JOBS=${BUILD_JOBS:-2}" --output "type=local,dest=$stage/bin" .
info="$stage/bin/BUILD-INFO.txt"
for line in "plugin_version=$version" "os=$os" "os_version=$os_version" "architecture=x86_64" "libmbmus_revision=$mbmus_revision"; do
    grep -Fxq "$line" "$info" || { echo "Unexpected build target: $line" >&2; exit 1; }
done
qmmp="$(sed -n 's/^qmmp_version=//p' "$info")"
qt="$(sed -n 's/^qt_version=//p' "$info")"
[[ "$qmmp" =~ ^2\.[234]\.[0-9]+$ && "$qt" =~ ^6\.[0-9]+\.[0-9]+$ ]]
for file in libpmd.so libfmp.so libvgmopna.so libmsb.so qmmp-pmd-helper qmmp-fmp-helper qmmp-vgm-helper install.sh COPYING licenses/pmdmini-LICENSE.md licenses/ymfm-LICENSE licenses/98fmplayer-LICENSE licenses/libmbmus-LICENSE; do
    [[ -s "$stage/bin/$file" ]] || { echo "Missing artifact: $file" >&2; exit 1; }
done
name="qmmp-pc88-pc98-$version-linux-x86_64-$os$os_version-qmmp$qmmp"
if [[ "$os" == arch ]]; then name="qmmp-pc88-pc98-$version-linux-x86_64-arch-qmmp$qmmp"; fi
mv "$stage/bin" "$stage/$name"
tar -C "$stage" -czf "$out/$name.tar.gz" "$name"
cp "$stage/$name/BUILD-INFO.txt" "$out/$name.txt"
(cd "$out" && sha256sum "$name.tar.gz" "$name.txt" > "$name.sha256")

# Include the corresponding source exactly once in the matrix.
if [[ "$target" == ubuntu26.10 ]]; then
    source_name="qmmp-pc88-pc98-$version-source"
    source_root="qmmp-pc88-pc98-$version"
    mkdir -p "$stage/source/$source_root/vendor/libmbmus"
    git archive HEAD | tar -xf - -C "$stage/source/$source_root"
    git -C vendor/libmbmus archive "$mbmus_revision" | tar -xf - -C "$stage/source/$source_root/vendor/libmbmus"
    tar -C "$stage/source" -czf "$out/$source_name.tar.gz" "$source_root"
    (cd "$out" && sha256sum "$source_name.tar.gz" > "$source_name.sha256")
fi
printf 'Packaged %s in %s\n' "$name" "$out"
