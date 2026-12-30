#!/usr/bin/env bash
# Build and package one Linux/amd64 target from a clean Git checkout.
set -euo pipefail
cd "$(dirname "$(realpath "$0")")/.."
target="${1:-ubuntu26.10-qmmp2.3.3}"
case "$target" in
    debian13) image=debian:13; os=debian; os_version=13; mode=native ;;
    ubuntu26.04) image=ubuntu:26.04; os=ubuntu; os_version=26.04; mode=native ;;
    ubuntu26.10) image=ubuntu:26.10; os=ubuntu; os_version=26.10; mode=native ;;
    ubuntu26.10-qmmp2.3.3) image=ubuntu:26.10; os=ubuntu; os_version=26.10; mode=upstream ;;
    fedora45) image=fedora:45; os=fedora; os_version=45; mode=native ;;
    arch) image=archlinux:base; os=arch; os_version=rolling; mode=native ;;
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
out="$PWD/dist/release/$target"
mkdir -p "$out"
stage="$(mktemp -d)"
trap 'rm -rf -- "$stage"' EXIT

docker buildx build --pull --platform linux/amd64 --target artifacts \
    --build-arg "BASE_IMAGE=$image" --build-arg "QMMP_MODE=$mode" \
    --build-arg "BUILD_JOBS=${BUILD_JOBS:-2}" --output "type=local,dest=$stage/bin" .
info="$stage/bin/BUILD-INFO.txt"
for line in "plugin_version=$version" "os=$os" "os_version=$os_version" "architecture=x86_64" "build_mode=$mode"; do
    grep -Fxq "$line" "$info" || { echo "Unexpected build target: $line" >&2; exit 1; }
done
qmmp="$(sed -n 's/^qmmp_version=//p' "$info")"
qt="$(sed -n 's/^qt_version=//p' "$info")"
[[ "$qmmp" =~ ^2\.[234]\.[0-9]+$ && "$qt" =~ ^6\.[0-9]+\.[0-9]+$ ]]
[[ "$mode" != upstream || "$qmmp" == 2.3.3 ]]
for file in libpmd.so libfmp.so libvgmopna.so qmmp-pmd-helper qmmp-fmp-helper qmmp-vgm-helper install.sh COPYING licenses/pmdmini-LICENSE.md licenses/ymfm-LICENSE licenses/98fmplayer-LICENSE; do
    [[ -s "$stage/bin/$file" ]] || { echo "Missing artifact: $file" >&2; exit 1; }
done
name="qmmp-pc88-pc98-$version-linux-x86_64-$os$os_version-qmmp$qmmp"
if [[ "$os" == arch ]]; then name="qmmp-pc88-pc98-$version-linux-x86_64-arch-qmmp$qmmp"; fi
# Include the build mode in the custom upstream archive's name to prevent collisions.
if [[ "$mode" == upstream ]]; then name="$name-upstream"; fi
mv "$stage/bin" "$stage/$name"
tar -C "$stage" -czf "$out/$name.tar.gz" "$name"
cp "$stage/$name/BUILD-INFO.txt" "$out/$name.txt"
(cd "$out" && sha256sum "$name.tar.gz" "$name.txt" > "$name.sha256")

# Include the corresponding source exactly once in the matrix.
if [[ "$target" == ubuntu26.10-qmmp2.3.3 ]]; then
    source_name="qmmp-pc88-pc98-$version-source"
    git archive --format=tar.gz --prefix="qmmp-pc88-pc98-$version/" \
        --output="$out/$source_name.tar.gz" HEAD
    (cd "$out" && sha256sum "$source_name.tar.gz" > "$source_name.sha256")
fi
printf 'Packaged %s in %s\n' "$name" "$out"
