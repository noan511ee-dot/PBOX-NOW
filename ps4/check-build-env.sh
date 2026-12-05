#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Added for PBOX-NOW, 2026-12-05. Read-only checks; no downloads or publishing.
set -euo pipefail
KIT="${PS4_KIT:-$HOME/ps4-kit}"
missing=0
check_file() { if [ ! -s "$1" ]; then printf 'MISSING file: %s\n' "$1" >&2; missing=1; fi; }
check_command() { command -v "$1" >/dev/null || { printf 'MISSING command: %s\n' "$1" >&2; missing=1; }; }
check_file "$KIT/toolchain/env.sh"
check_file "$KIT/toolchain/ps4-kit-toolchain.cmake"
check_file "$KIT/ps4-kit.cmake"
check_file "$KIT/scripts/make-pkg.sh"
if [ "$missing" != 0 ]; then echo 'No PKG built. See ps4/README.md for PS4-only prerequisites.' >&2; exit 2; fi
source "$KIT/toolchain/env.sh"
for tool in cmake ninja python3 "$PS4_CC" "$PS4_CXX" "$PS4_LD" "$PS4_AR" "$PS4_RANLIB"; do check_command "$tool"; done
if ! command -v glslangValidator >/dev/null && [ ! -x "$PSB/host-tools/bin/glslangValidator" ]; then
    echo 'MISSING: glslangValidator (shader compiler)' >&2; missing=1
fi
check_file "$OPENORBIS/cmake/ps4.cmake"
check_file "$OPENORBIS/include/orbis/VideoOut.h"
check_file "$OPENORBIS/lib/libkernel.so"
check_file "$OPENORBIS/bin/create-fself"
check_file "$OPENORBIS/bin/linux/create-gp4"
if [ -z "${PKGTOOL:-}" ] && [ ! -x "$OPENORBIS/bin/linux/PkgTool.Core" ] && [ ! -x "$PSB/tools/pkgtool-fixed/PkgTool.Core" ]; then
    echo 'MISSING: PkgTool.Core packaging tool' >&2; missing=1
fi
check_file "$PS4_SYSROOT/include/c++/v1/string"
check_file "$PS4_SYSROOT/libc-overlay/sys/socket.h"
for lib in libc++ libc++abi libcurl libssl libcrypto libavcodec libswscale libavutil libz libsmb2 libnfs; do
    check_file "$PS4_SYSROOT/lib/$lib.a"
done
check_file "$PS4_MESA_BUILD/src/amd/vulkan/libvulkan_radeon.a"
check_file "$PS4_MESA_BUILD/src/compiler/nir/libnir.a"
if [ "$missing" != 0 ]; then
    echo 'No PKG built: complete the PS4 SDK/sysroot/Mesa toolchain first. A scripts-only clone is insufficient.' >&2
    exit 2
fi
printf 'Required PS4 toolchain inputs located. CMake/linking will validate compatibility.\n'
