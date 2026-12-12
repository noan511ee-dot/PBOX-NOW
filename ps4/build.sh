#!/usr/bin/env bash
# PBOX-NOW fork changes: 2026-12-12, By PBOX-NOW.
# SPDX-License-Identifier: GPL-3.0-or-later
# Based on OpenNOW-PS4. Build locally; this script NEVER uploads or publishes.
#   PBOX_VERSION=02.55 bash ps4/build.sh [clean]
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"
KIT="${PS4_KIT:-$HOME/ps4-kit}"
if [ ! -f "$KIT/toolchain/env.sh" ]; then
    printf 'Missing PS4 toolchain: %s/toolchain/env.sh\nSee ps4/README.md. No PKG was built.\n' "$KIT" >&2
    exit 2
fi
source "$KIT/toolchain/env.sh"
VERSION="${PBOX_VERSION:-02.55}"
[[ "$VERSION" =~ ^[0-9]{2}\.[0-9]{2}$ ]] || { echo 'PBOX_VERSION must be XX.YY, e.g. 02.55' >&2; exit 2; }
OB="${OB:-${PBOX_BUILD_ROOT:-$HOME/pbox-build}}"
export OB
B="${PBOX_APP_BUILD:-$OB/build/app}"
[ "${1:-}" = clean ] && rm -rf "$B"
mkdir -p "$OB/logs" "$OB/oelf"
need cmake ninja python3
# ps4-kit runtime still uses the pre-5.x libnfs argument order; the target
# library built above exposes nfs_pread(nfs, fh, offset, count, buffer).
python3 - "$KIT/runtime/ps4_netfs.cpp" <<'PY'
import sys
from pathlib import Path
p = Path(sys.argv[1])
s = p.read_text()
s = s.replace('nfs_pread(m_nfs, static_cast<nfsfh*>(file), buffer, size, offset)',
              'nfs_pread(m_nfs, static_cast<nfsfh*>(file), offset, size, buffer)')
p.write_text(s)
PY
python3 - "$KIT/gpu/ps4_vk_wsi.cpp" <<'PY'
import sys
from pathlib import Path
p = Path(sys.argv[1])
s = p.read_text()
marker = '/* PBOX-NOW OpenOrbis VideoOut compatibility */'
if marker not in s:
    s = (marker + '\n#ifndef ORBIS_VIDEO_OUT_FLIP_HSYNC\n#define ORBIS_VIDEO_OUT_FLIP_HSYNC 2\n#endif\n'
          '#ifndef ORBIS_VIDEO_OUT_TILING_MODE_LINEAR\n#define ORBIS_VIDEO_OUT_TILING_MODE_LINEAR 1\n#endif\n\n' + s)
    p.write_text(s)
PY
# Read the PS4 manifest, never the legacy PS5 sce_sys/param.json.
TITLE_ID="$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["titleId"])' "$HERE/app.json")"
APP_TITLE="$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["title"])' "$HERE/app.json")"
CONTENT_SUFFIX="$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["contentSuffix"])' "$HERE/app.json")"
[[ "$TITLE_ID" =~ ^[A-Z]{4}[0-9]{5}$ ]] || { echo "Invalid PS4 Title ID: $TITLE_ID" >&2; exit 2; }
bash "$HERE/check-build-env.sh"
[ -f "$OB/deps/lib/libusrsctp.a" ] && [ -f "$OB/deps/lib/libopus.a" ] || bash "$HERE/build-deps.sh"
LOGS="$OB/logs/$(basename "$B")"
ps4_cmake -S "$HERE" -B "$B" -G Ninja -DPBOX_VERSION="$VERSION" -DOPENNOW_DEPS="$OB/deps" \
    > "$LOGS-configure.log" 2>&1 || { tail -40 "$LOGS-configure.log"; exit 1; }
ninja -C "$B" -j"$JOBS" > "$LOGS-build.log" 2>&1 || { tail -60 "$LOGS-build.log"; exit 1; }
STAGE="$B/stage"
rm -rf "$STAGE"
mkdir -p "$STAGE/sce_sys" "$STAGE/assets/fonts" "$STAGE/assets/audio"
cp "$B/pbox_now_eboot/eboot.bin" "$STAGE/eboot.bin"
cp "$ROOT/sce_sys/icon0.png" "$STAGE/sce_sys/"
cp "$ROOT/sce_sys/pic0.dds" "$ROOT/sce_sys/pic1.dds" "$STAGE/sce_sys/"
cp "$ROOT/assets/cacert.pem" "$ROOT/assets/banner.txt" "$ROOT/assets/logo.rgba" "$STAGE/assets/"
cp "$ROOT"/assets/fonts/*.ttf "$STAGE/assets/fonts/"
cp "$ROOT"/assets/audio/interface.pboxopus "$ROOT"/assets/audio/navigation.pcm "$STAGE/assets/audio/"
if [ -d "$ROOT/assets/licenses" ]; then cp -r "$ROOT/assets/licenses" "$STAGE/assets/"; fi
if [ -d "$ROOT/assets/fonts/licenses" ]; then cp -r "$ROOT/assets/fonts/licenses" "$STAGE/assets/fonts/"; fi
cp "$ROOT/LICENSE" "$ROOT/THIRD_PARTY_NOTICES.md" "$ROOT/UPSTREAM.md" "$ROOT/CHANGES_PBOX.md" "$ROOT/PBOX_ADDITIONAL_NOTICES.md" "$STAGE/"
cp -r "$ROOT/licenses" "$STAGE/"
# NEO mode and Cross-confirm flags unchanged from the upstream PS4 package.
PKG="$(SFO_ATTRIBUTE=0x800002 NO_RIGHT_SPRX=1 bash "$KIT/scripts/make-pkg.sh" \
    "$STAGE" "$TITLE_ID" "$APP_TITLE" "$VERSION" "$CONTENT_SUFFIX" "$OB/out" | tail -1)"
[ -s "$PKG" ] || { echo 'Packaging did not produce a PKG. Nothing copied.' >&2; exit 1; }
mkdir -p "$ROOT/out"
cp "$PKG" "$ROOT/out/PBOX-NOW.pkg"
cp "$B/pbox_now_eboot/pbox_now.oelf" "$OB/oelf/pbox-now-v$VERSION.oelf"
cp "$B/pbox_now" "$OB/oelf/pbox-now-v$VERSION.elf"
(cd "$ROOT/out" && sha256sum PBOX-NOW.pkg > PBOX-NOW.pkg.sha256)
ls -lh "$ROOT/out/PBOX-NOW.pkg"
