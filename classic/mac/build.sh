#!/bin/bash
# Builds EO Verity's client for the classic Mac inside Retro68's container (ghcr.io/autc04/retro68):
#
#   docker run --rm --name mac68k-build -v <this repository>:/src:ro -v <a build folder>:/build \
#       ghcr.io/autc04/retro68 bash /src/classic/mac/build.sh [cmake -D options...]
#
# First the form generator (tools/dfm2cpp.cpp over Verity's tools/client/Dfm.cpp) is built with the container's host
# compiler and makes the form's code from client/game/TMainForm.dfm; then the client is built for each target.
# Writes /build/<target>/VerityClassic.bin (MacBinary), .dsk (an HFS disk holding it) and .APPL; the 68000 build
# also VerityInstaller.bin, the 800K disk set's installer.
#
# VERITY_TARGETS: any of 68000 (the SE and every 68k Mac), 68020 (68020 and later 68k Macs), ppc (Mac OS 8/9).
# Default: 68000.
set -euo pipefail
TOOLCHAIN=/Retro68-build/toolchain
mkdir -p /build/form
g++ -std=c++20 -O1 -I/src/tools/client -I/src/tools/lib/include /src/classic/mac/tools/dfm2cpp.cpp \
    /src/tools/client/Dfm.cpp /src/tools/client/Latin1.cpp /src/tools/lib/src/Text.cpp -o /build/form/dfm2cpp
(cd /src/client/game && /build/form/dfm2cpp TMainForm.dfm Tmainform.h /build/form/TMainForm_dfm.cpp)

for target in ${VERITY_TARGETS:-68000}; do
    case "$target" in
    68000 | 68020)
        file=$TOOLCHAIN/m68k-apple-macos/cmake/retro68.toolchain.cmake
        extra=(-DVERITY_CPU="$target")
        ;;
    ppc)
        file=$TOOLCHAIN/powerpc-apple-macos/cmake/retroppc.toolchain.cmake
        extra=()
        ;;
    *)
        echo "unknown target $target" >&2
        exit 2
        ;;
    esac
    cmake -S /src/classic/mac -B "/build/$target" -DCMAKE_TOOLCHAIN_FILE="$file" -DCMAKE_BUILD_TYPE=Release \
        -DVERITY_FORM_SOURCE=/build/form/TMainForm_dfm.cpp "${extra[@]}" "$@" > "/build/$target-configure.log"
    cmake --build "/build/$target" -j "${VERITY_JOBS:-4}" -- -k
    if [[ "$target" == ppc ]]; then
        python3 -I /src/classic/tests/ppc_cache_test.py /build/ppc/VerityClassic.xcoff
    fi
    ls -l "/build/$target" | grep -iE "VerityClassic|VerityInstaller"
done
