#!/usr/bin/env bash
# Build against the distribution's matching player and headers, or the pinned upstream ABI.
set -euo pipefail

case "${1:-}" in
dependencies)
    mode="$2"
    jobs="$3"
    . /etc/os-release
    case "$ID" in
        ubuntu|debian)
            export DEBIAN_FRONTEND=noninteractive
            apt-get update
            packages=(build-essential cmake pkg-config ca-certificates python3 qt6-base-dev binutils zlib1g-dev)
            if [[ "$mode" == upstream ]]; then
                packages+=(curl bzip2 zlib1g-dev qt6-tools-dev qt6-tools-dev-tools libx11-dev)
            else
                packages+=(qmmp)
            fi
            apt-get install -y --no-install-recommends "${packages[@]}"
            rm -rf /var/lib/apt/lists/*
            ;;
        fedora)
            [[ "$mode" == native ]]
            dnf -y install gcc-c++ cmake make pkgconf-pkg-config python3 qt6-qtbase-devel qmmp qmmp-devel binutils zlib-devel
            dnf clean all
            ;;
        arch)
            [[ "$mode" == native ]]
            pacman -Syu --noconfirm --needed base-devel cmake pkgconf python qt6-base qmmp zlib
            pacman -Scc --noconfirm
            ;;
        *) echo "Unsupported build distribution: $ID" >&2; exit 1 ;;
    esac

    if [[ "$mode" == upstream ]]; then
        mkdir -p /tmp/qmmp-source
        cd /tmp/qmmp-source
        curl --fail --location --retry 3 --output qmmp.tar.bz2 \
            https://qmmp.ylsoftware.com/files/qmmp/2.3/qmmp-2.3.3.tar.bz2
        echo '51c964e9e685cf67266b2e8e3135ee4504b6bf6b2283f46bbfd4abe36ae3690d  qmmp.tar.bz2' | sha256sum --check
        tar -xjf qmmp.tar.bz2
        cmake -S qmmp-2.3.3 -B /tmp/qmmp-build -DCMAKE_BUILD_TYPE=Release -DUSE_SKINNED=OFF
        cmake --build /tmp/qmmp-build --target libqmmp --parallel "$jobs"
        printf '%s\n' /tmp/qmmp-build/src/qmmp/libqmmp.so.2.3.3 > /tmp/qmmp-library
        printf '%s\n' /tmp/qmmp-source/qmmp-2.3.3/src > /tmp/qmmp-include
    elif [[ "$mode" == native ]]; then
        library="$(ldd "$(command -v qmmp)" | awk '$1 == "libqmmp.so.2" && $2 == "=>" {print $3}')"
        [[ -f "$library" && -f /usr/include/qmmp/decoderfactory.h ]]
        printf '%s\n' "$library" > /tmp/qmmp-library
        printf '%s\n' /usr/include > /tmp/qmmp-include
    else
        exit 1
    fi
    printf '%s\n' "$mode" > /tmp/qmmp-mode
    ;;
build)
    jobs="$2"
    library="$(cat /tmp/qmmp-library)"
    headers="$(cat /tmp/qmmp-include)"
    mode="$(cat /tmp/qmmp-mode)"
    version_part() { awk -v key="QMMP_VERSION_$1" '$1=="#define" && $2==key {print $3; exit}' "$headers/qmmp/qmmp.h"; }
    qmmp_version="$(version_part MAJOR).$(version_part MINOR).$(version_part PATCH)"
    [[ "$qmmp_version" =~ ^2\.[234]\.[0-9]+$ ]]
    qt_version="$(pkg-config --modversion Qt6Core)"
    [[ "$qt_version" =~ ^6\.[0-9]+\.[0-9]+$ ]]
    if [[ "$mode" == native ]]; then
        actual="$(LC_ALL=C QT_QPA_PLATFORM=offscreen qmmp --version 2>&1)"
        printf '%s\n' "$actual"
        [[ "$(awk '/^QMMP version:/ {print $3; exit}' <<<"$actual")" == "$qmmp_version" ]]
        [[ "$(awk '/^Using Qt version:/ {print $NF; exit}' <<<"$actual")" == "$qt_version" ]]
    fi
    cmake -S . -B /build -DCMAKE_BUILD_TYPE=Release -DBUILD_QMMP_PLUGINS=ON \
        -DBUILD_TESTING=ON -DCMAKE_SKIP_RPATH=ON \
        -DQMMP_LIBRARY="$library" -DQMMP_INCLUDE_DIR="$headers"
    cmake --build /build --parallel "$jobs"
    export LD_LIBRARY_PATH="$(dirname "$library")${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
    export QT_QPA_PLATFORM=offscreen
    ctest --test-dir /build --output-on-failure
    for module in libpmd.so libfmp.so libvgmopna.so; do
        readelf -d "/build/$module" | grep -F 'Shared library: [libqmmp.so.2]'
        ldd -r "/build/$module" > /tmp/link-check.txt
        cat /tmp/link-check.txt
        if grep -E 'not found|undefined symbol' /tmp/link-check.txt; then exit 1; fi
    done

    . /etc/os-release
    if [[ "$ID" == arch ]]; then VERSION_ID=rolling; fi
    version="$(sed -nE 's/^project\(qmmp_pc88_pc98 VERSION ([0-9]+\.[0-9]+\.[0-9]+) .*/\1/p' CMakeLists.txt)"
    mkdir -p /artifacts/licenses
    cp /build/{libpmd.so,libfmp.so,libvgmopna.so,qmmp-pmd-helper,qmmp-fmp-helper,qmmp-vgm-helper} install.sh README.md COPYING /artifacts/
    cp vendor/README.md /artifacts/licenses/README.md
    cp vendor/pmdmini/LICENSE.md /artifacts/licenses/pmdmini-LICENSE.md
    cp vendor/pmdmini/src/ymfm/LICENSE /artifacts/licenses/ymfm-LICENSE
    cp vendor/98fmplayer/LICENSE /artifacts/licenses/98fmplayer-LICENSE
    cp vendor/qmmp-2.3.3/COPYING /artifacts/licenses/qmmp-COPYING
    cp vendor/qmmp-2.3.3/AUTHORS /artifacts/licenses/qmmp-AUTHORS
    printf 'plugin_version=%s\nqmmp_version=%s\nqt_version=%s\nos=%s\nos_version=%s\narchitecture=%s\nbuild_mode=%s\n' \
        "$version" "$qmmp_version" "$qt_version" "$ID" "${VERSION_ID:-rolling}" "$(uname -m)" "$mode" \
        > /artifacts/BUILD-INFO.txt
    ;;
*) exit 2 ;;
esac
