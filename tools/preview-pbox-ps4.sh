#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# PBOX-NOW, 2026-12-05. Host-rendered UI preview, NOT a PS4 executable or emulator.
# Requires desktop C/C++20 compiler, curl headers and Python Pillow.
set -euo pipefail
cd "$(dirname "$0")/.."
B=build/pbox-preview
mkdir -p "$B" build/preview
${CC:-cc} -std=c11 -O2 -c src/platform/app_paths.c -o "$B/paths.o"
${CC:-cc} -O2 -c src/vendor/qrcodegen.c -o "$B/qrcode.o"
${CC:-cc} -O2 -c src/vendor/cJSON.c -o "$B/cjson.o"
${CXX:-c++} -std=c++20 -O2 -ffunction-sections -fdata-sections \
    -DOPENNOW_HOST_PREVIEW -DOPENNOW_PS4 -DOPENNOW_PS4_VERSION='"01.00"' -Isrc \
    -c src/ui/tv_ui.cpp -o "$B/tv-ui-ps4.o"
${CXX:-c++} -std=c++20 -O2 -ffunction-sections -fdata-sections \
    -DOPENNOW_HOST_PREVIEW -Isrc -Wl,--gc-sections \
    src/main.cpp src/demo_renderer.cpp src/ui/font.cpp "$B/tv-ui-ps4.o" src/ui/artwork.cpp \
    src/cloud.cpp src/gfn.cpp src/forwarder/launch_args.cpp tests/preview_stubs.cpp \
    tests/pbox_ps4_preview_stubs.cpp tests/host_entropy.cpp src/random.cpp \
    "$B/qrcode.o" "$B/cjson.o" "$B/paths.o" -pthread -o "$B/preview"
for scene in signin-idle library library-ar settings-language; do
    OPENNOW_PREVIEW_SCENE="$scene" "$B/preview"
    python3 - "$scene" <<'PY'
import sys
from PIL import Image
Image.open('build/preview.ppm').save('build/preview/pbox-' + sys.argv[1] + '.png')
PY
done
echo 'Host previews: build/preview/pbox-*.png. These are NOT console screenshots or a PKG.'
