#!/usr/bin/env bash
# Install the Qmmp PC-88/PC-98 plugins from a source or binary package.
set -euo pipefail

die() { echo "$*" >&2; exit 1; }

system_install=false
enable_msb=ON
while [[ $# -gt 0 ]]; do
    case "$1" in
        --system) system_install=true ;;
        --with-msb) enable_msb=ON ;;
        --without-msb) enable_msb=OFF ;;
        --help|-h) echo "Usage: bash install.sh [--system] [--without-msb]"; exit 0 ;;
        *) die "Usage: bash install.sh [--system] [--without-msb]" ;;
    esac
    shift
done
cd "$(dirname "$(realpath "$0")")"

for tool in ldd awk install; do
    command -v "$tool" >/dev/null || die "Missing tool: $tool"
done

qmmp_bin="${QMMP_BIN:-$(command -v qmmp || true)}"
[[ -n "$qmmp_bin" && -x "$qmmp_bin" ]] || die "Qmmp not found; set QMMP_BIN"
versions="$(LC_ALL=C "$qmmp_bin" --version 2>&1)"
printf '%s\n' "$versions"
qmmp_version="$(awk '/^QMMP version:/ {print $3; exit}' <<<"$versions")"
qt_runtime="$(awk '/^Using Qt version:/ {print $NF; exit}' <<<"$versions")"
[[ "$qmmp_version" =~ ^2\.[234]\.[0-9]+$ && "$qt_runtime" =~ ^6\.[0-9]+\.[0-9]+$ ]] ||
    die "Qmmp 2.2–2.4 with Qt 6 is required."

deps="$(ldd "$(realpath "$qmmp_bin")")"
qmmp_library="${QMMP_LIBRARY:-$(awk '$1 ~ /^libqmmp\.so/ && $2 == "=>" && !found {print $3; found=1}' <<<"$deps")}"
[[ -n "$qmmp_library" && -f "$qmmp_library" ]] ||
    die "Unable to locate libqmmp; set QMMP_LIBRARY"

plugins="${QMMP_ORIGINAL_PLUGINS:-}"
if [[ -z "$plugins" ]]; then
    first_plugin=""
    if command -v dpkg >/dev/null; then
        first_plugin="$(dpkg -L qmmp 2>/dev/null | awk '/\/Input\/[^/]+\.so$/ && !found {print; found=1}' || true)"
    elif command -v rpm >/dev/null; then
        first_plugin="$(rpm -ql qmmp 2>/dev/null | awk '/\/Input\/[^/]+\.so$/ && !found {print; found=1}' || true)"
    elif command -v pacman >/dev/null; then
        first_plugin="$(pacman -Qlq qmmp 2>/dev/null | awk '/\/Input\/[^/]+\.so$/ && !found {print; found=1}' || true)"
    fi
    if [[ -n "$first_plugin" && -f "$first_plugin" ]]; then
        plugins="$(dirname "$(dirname "$first_plugin")")"
    fi
fi
[[ -d "$plugins/Input" ]] ||
    die "Set QMMP_ORIGINAL_PLUGINS to the directory containing Input and Output"

echo "Qmmp library: $qmmp_library"
echo "Qmmp plugins: $plugins"

prepare_msb_runtime() {
    command -v python3 >/dev/null || die "Install Python 3 and python3-venv."
    msb_data="${XDG_DATA_HOME:-$HOME/.local/share}/qmmp-pc88-pc98/msb"
    mkdir -p "$msb_data"
    if [[ -f BUILD-INFO.txt ]]; then
        msb_script="$PWD/msb-capture.py"
        msb_requirements="$PWD/msb-requirements.txt"
    else
        msb_script="$PWD/plugins/msb/scripts/msb-capture.py"
        msb_requirements="$PWD/plugins/msb/requirements.txt"
    fi
    [[ -s "$msb_script" && -s "$msb_requirements" ]] || die "Incomplete MSB runtime files"
    if [[ ! -x "$msb_data/venv/bin/python" ]]; then
        python3 -m venv "$msb_data/venv"
    fi
    if ! "$msb_data/venv/bin/python" -c 'import unicorn; assert unicorn.__version__ == "2.1.4"' >/dev/null 2>&1; then
        "$msb_data/venv/bin/python" -m pip install --disable-pip-version-check -r "$msb_requirements"
    fi
}

if [[ -f BUILD-INFO.txt ]]; then
    # Read the manifest as data; do not execute it.
    manifest() { awk -F= -v key="$1" '$1 == key {print substr($0,length(key)+2); exit}' BUILD-INFO.txt; }
    cat BUILD-INFO.txt
    binary_modules=(libpmd.so libfmp.so libvgmopna.so)
    if [[ "$enable_msb" == ON ]]; then binary_modules+=(libmsb.so); fi
    for module in "${binary_modules[@]}"; do
        [[ -s "$module" ]] || die "Incomplete binary package: $module"
    done
    for format in pmd fmp vgm; do
        [[ -x "qmmp-$format-helper" ]] || die "Incomplete binary package: qmmp-$format-helper"
    done
    [[ "$(manifest qmmp_version)" == "$qmmp_version" ]] ||
        die "Qmmp version mismatch ($(manifest qmmp_version) vs $qmmp_version). Build from source instead."
    [[ "$(manifest architecture)" == "$(uname -m)" ]] ||
        die "Wrong CPU architecture. Build from source instead."
    [[ -r /etc/os-release ]] || die "Unable to identify the operating system"
    # This file is supplied by the operating system, not the release archive.
    . /etc/os-release
    if [[ "${ID:-}" == arch ]]; then VERSION_ID=rolling; fi
    [[ "$(manifest os)" == "${ID:-}" && "$(manifest os_version)" == "${VERSION_ID:-rolling}" ]] ||
        die "This binary targets a different Linux distribution/version. Build from source instead."
    qt_build="$(manifest qt_version)"
    [[ "$qt_build" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ && "$qt_runtime" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ &&
        "${qt_build%.*}" == "${qt_runtime%.*}" ]] ||
        die "Qt version mismatch ($qt_build vs $qt_runtime). Build from source instead."

    bin_dir="$PWD"
    qt_core="$(awk '$1 ~ /^libQt6Core\.so/ && $2 == "=>" && !found {print $3; found=1}' <<<"$deps")"
    libpaths="$(dirname "$qmmp_library")"
    [[ -z "$qt_core" ]] || libpaths="$libpaths:$(dirname "$qt_core")"
    for binary in "${binary_modules[@]}" qmmp-pmd-helper qmmp-fmp-helper qmmp-vgm-helper; do
        binary="$bin_dir/$binary"
        if ! report="$(LD_LIBRARY_PATH="$libpaths${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" ldd -r "$binary" 2>&1)" ||
            grep -Eq 'not found|undefined symbol' <<<"$report"; then
            printf '%s\n' "$report" >&2
            die "Binary dependencies are incompatible. Build from source instead."
        fi
    done
else
    [[ -f CMakeLists.txt ]] || die "No source files or complete binary package found"
    for tool in cmake cc c++; do
        command -v "$tool" >/dev/null || die "Missing tool: $tool"
    done
    header_version() {
        local file="$1/qmmp/qmmp.h"
        [[ -f "$file" ]] || return 1
        local part
        local values=()
        for part in MAJOR MINOR PATCH; do
            values+=("$(awk -v key="QMMP_VERSION_$part" '$1=="#define" && $2==key {print $3; exit}' "$file")")
        done
        printf '%s.%s.%s' "${values[@]}"
    }
    headers="${QMMP_INCLUDE_DIR:-}"
    if [[ -z "$headers" ]]; then
        for candidate in /usr/include /usr/local/include "$PWD/vendor/qmmp-2.3.3/include"; do
            if [[ "$(header_version "$candidate" || true)" == "$qmmp_version" ]]; then
                headers="$candidate"
                break
            fi
        done
    fi
    [[ -n "$headers" && "$(header_version "$headers" || true)" == "$qmmp_version" ]] ||
        die "Matching Qmmp $qmmp_version headers not found. Set QMMP_INCLUDE_DIR (the parent of qmmp/)."
    msb_cmake_args=()
    if [[ "$enable_msb" == ON ]]; then
        prepare_msb_runtime
        msb_cmake_args+=("-DPython3_EXECUTABLE=$msb_data/venv/bin/python")
    fi
    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_QMMP_PLUGINS=ON -DENABLE_PMD=ON -DENABLE_FMP=ON -DENABLE_VGM=ON -DENABLE_MSB="$enable_msb" \
        -DQMMP_LIBRARY="$qmmp_library" -DQMMP_INCLUDE_DIR="$headers" "${msb_cmake_args[@]}"
    cmake --build build --parallel "${JOBS:-2}"
    bin_dir="$PWD/build"
fi

# Validate the complete suite before installing anything.
modules=(libpmd.so libfmp.so libvgmopna.so)
if [[ "$enable_msb" == ON ]]; then
    modules+=(libmsb.so)
fi
for module in "${modules[@]}"; do
    [[ -s "$bin_dir/$module" ]] || die "Missing built module: $module"
done
for format in pmd fmp vgm; do
    [[ -x "$bin_dir/qmmp-$format-helper" ]] || die "Missing built helper: $format"
done
data="$HOME/.local/share/qmmp-pc88-pc98"
helper_dir="$HOME/.local/libexec"
if [[ "$enable_msb" == ON && -f BUILD-INFO.txt ]]; then
    prepare_msb_runtime
fi
mkdir -p "$data" "$helper_dir" "${XDG_DATA_HOME:-$HOME/.local/share}/qmmp-pc88-pc98/rom"
for format in pmd fmp vgm; do
    install -m 755 "$bin_dir/qmmp-$format-helper" "$helper_dir/"
done
if [[ "$enable_msb" == ON ]]; then
    install -m 755 "$msb_script" "$helper_dir/msb-capture.py"
fi
module_paths=()
for module in "${modules[@]}"; do
    module_paths+=("$bin_dir/$module")
done
if [[ -d licenses ]]; then
    mkdir -p "$data/licenses"
    cp -a licenses/. "$data/licenses/"
fi

if "$system_install"; then
    sudo install -m 755 "${module_paths[@]}" "$plugins/Input/"
    if [[ "$enable_msb" == ON ]]; then
        echo "Installed PMD, FMP, VGM and MSB decoders. Restart Qmmp."
    else
        echo "Installed PMD, FMP and VGM decoders. Restart Qmmp."
    fi
    exit 0
fi

# Isolated install: keep system plugins untouched and expose the local suite.
mkdir -p "$HOME/.local/bin"
tree="$(mktemp -d "$data/plugins.XXXXXXXX")"
mkdir -p "$tree/Input"
shopt -s nullglob
for item in "$plugins"/*; do
    [[ "$(basename "$item")" == Input ]] && continue
    ln -s "$item" "$tree/$(basename "$item")"
done
for item in "$plugins/Input"/*; do
    case "$(basename "$item")" in
        libpmd.so|libfmp.so|libvgmopna.so) continue ;;
        libmsb.so) if [[ "$enable_msb" == ON ]]; then continue; fi ;;
    esac
    ln -s "$item" "$tree/Input/$(basename "$item")"
done
install -m 755 "${module_paths[@]}" "$tree/Input/"

launcher="$HOME/.local/bin/qmmp-pc88-pc98"
temporary="$(mktemp "$HOME/.local/bin/.qmmp-pc88-pc98.XXXXXXXX")"
{
    printf '#!/usr/bin/env bash\n'
    printf 'export QMMP_PLUGINS=%q\n' "$tree"
    printf 'export QMMP_PMD_HELPER=%q\n' "$helper_dir/qmmp-pmd-helper"
    printf 'export QMMP_FMP_HELPER=%q\n' "$helper_dir/qmmp-fmp-helper"
    printf 'export QMMP_VGM_HELPER=%q\n' "$helper_dir/qmmp-vgm-helper"
    printf 'exec %q "$@"\n' "$qmmp_bin"
} > "$temporary"
chmod 755 "$temporary"
mv -f "$temporary" "$launcher"
echo "Installed $launcher. Close Qmmp before using it."
