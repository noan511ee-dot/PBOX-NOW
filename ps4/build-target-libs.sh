#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# PBOX-NOW: target-only static dependency bootstrap. Never uses host .a files.
set -euo pipefail
KIT="${PS4_KIT:?PS4_KIT is required}"
SYSROOT="${PS4_SYSROOT:?PS4_SYSROOT is required}"
BUILD="${PS4_TARGET_BUILD:-$HOME/pbox-build/target-libs}"
JOBS="${JOBS:-2}"
source "$KIT/toolchain/env.sh"
export CC="${PS4_CC}" CXX="${PS4_CXX}" AR="${PS4_AR}" RANLIB="${PS4_RANLIB}" STRIP="${PS4_STRIP:-llvm-strip-21}"
export CFLAGS="--sysroot=$PS4_SYSROOT -isystem $PS4_SYSROOT/include -isystem $PS4_SYSROOT/libc-overlay -isystem ${OPENORBIS:-$HOME/openorbis}/include -fPIC -O2"
export CXXFLAGS="$CFLAGS"
export LDFLAGS="--sysroot=$PS4_SYSROOT"
mkdir -p "$BUILD/src" "$SYSROOT/include" "$SYSROOT/lib"
fetch(){ local url="$1" dir="$2"; if [ ! -d "$BUILD/src/$dir" ]; then curl -fL --retry 5 "$url" -o "$BUILD/$dir.tar"; mkdir -p "$BUILD/src/$dir"; tar -xf "$BUILD/$dir.tar" --strip-components=1 -C "$BUILD/src/$dir"; fi; }
# PacBrew is preferred by the workflow; this script only fills absent ABI-compatible files.
fetch https://github.com/madler/zlib/archive/refs/tags/v1.3.1.tar.gz zlib
if [ ! -s "$SYSROOT/lib/libz.a" ]; then cmake -S "$BUILD/src/zlib" -B "$BUILD/zlib" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$KIT/toolchain/ps4-kit-toolchain.cmake" -DCMAKE_INSTALL_PREFIX="$SYSROOT" -DZLIB_BUILD_TESTING=OFF -DBUILD_SHARED_LIBS=OFF; cmake --build "$BUILD/zlib" -j"$JOBS"; cmake --install "$BUILD/zlib"; cp -f "$SYSROOT/lib/libzlib.a" "$SYSROOT/lib/libz.a"; fi
fetch https://github.com/openssl/openssl/releases/download/openssl-3.2.4/openssl-3.2.4.tar.gz openssl
if [ ! -s "$SYSROOT/lib/libcrypto.a" ] || [ ! -s "$SYSROOT/lib/libssl.a" ]; then cd "$BUILD/src/openssl"; make clean >/dev/null 2>&1 || true; ./Configure linux-generic64 no-shared no-tests no-apps no-afalgeng no-capieng no-padlockeng no-dso no-zlib no-asm --prefix="$SYSROOT" --openssldir="$SYSROOT"; make -j"$JOBS" build_sw; make install_sw; fi
fetch https://curl.se/download/curl-8.10.1.tar.xz curl
# PacBrew's prebuilt libcurl.a is linked against its own mbedTLS, while this app's mbedTLS
# is the DTLS-only libpeer build. Mixing them makes every HTTPS request fail in
# mbedtls_ssl_setup() ("mbedTLS: ssl_init failed"). Detect that archive and rebuild curl
# against the OpenSSL 3.2.4 above instead of silently linking the incompatible one.
if [ -s "$SYSROOT/lib/libcurl.a" ] && strings "$SYSROOT/lib/libcurl.a" | grep -q "mbedTLS: ssl_init failed"; then
    echo "Replacing PacBrew's mbedTLS-backed libcurl.a with a curl/OpenSSL build" >&2
    rm -f "$SYSROOT/lib/libcurl.a" "$SYSROOT/lib/pkgconfig/libcurl.pc"
    rm -rf "$BUILD/curl"
fi
if [ ! -s "$SYSROOT/lib/libcurl.a" ]; then cmake -S "$BUILD/src/curl" -B "$BUILD/curl" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$KIT/toolchain/ps4-kit-toolchain.cmake" -DCMAKE_INSTALL_PREFIX="$SYSROOT" -DBUILD_SHARED_LIBS=OFF -DBUILD_CURL_EXE=OFF -DBUILD_TESTING=OFF -DCURL_USE_OPENSSL=ON -DCURL_USE_MBEDTLS=OFF -DCURL_ZLIB=ON -DHTTP_ONLY=OFF -DCMAKE_USE_LIBSSH2=OFF; cmake --build "$BUILD/curl" -j"$JOBS"; cmake --install "$BUILD/curl"; fi
if strings "$SYSROOT/lib/libcurl.a" | grep -q "mbedTLS: ssl_init failed"; then
    echo "libcurl.a is still an mbedTLS build; refusing to produce a PKG that cannot sign in" >&2
    exit 1
fi
fetch https://ffmpeg.org/releases/ffmpeg-7.0.2.tar.xz ffmpeg
if [ ! -s "$SYSROOT/lib/libavcodec.a" ] || [ ! -s "$SYSROOT/lib/libswscale.a" ] || [ ! -s "$SYSROOT/lib/libavutil.a" ]; then cd "$BUILD/src/ffmpeg"; ./configure --cc="$PS4_CC" --ld="$PS4_CC" --cxx="$PS4_CXX" --ar="$PS4_AR" --ranlib="$PS4_RANLIB" --strip="$STRIP" --sysroot="$PS4_SYSROOT" --extra-ldflags="-nostdlib -fuse-ld=lld -L$SYSROOT/lib -L${OPENORBIS:-$HOME/openorbis}/lib" --extra-libs="-lc" --prefix="$SYSROOT" --target-os=none --arch=x86_64 --enable-cross-compile --disable-programs --disable-doc --disable-shared --enable-static --disable-everything --disable-avformat --disable-avdevice --disable-postproc --disable-swresample --disable-runtime-cpudetect --enable-avcodec --enable-avutil --enable-swscale --enable-decoder=h264 --enable-decoder=hevc --enable-parser=h264 --enable-parser=hevc; make -j"$JOBS"; make install; fi
fetch https://github.com/sahlberg/libsmb2/archive/refs/tags/v6.0.0.tar.gz libsmb2
if [ ! -s "$SYSROOT/lib/libsmb2.a" ] || [ ! -f "$SYSROOT/.pbox-libsmb2-abi2" ]; then rm -rf "$BUILD/libsmb2"; CFLAGS="$CFLAGS -D__isoc23_strtol=strtol -Dfcntl64=fcntl" cmake -S "$BUILD/src/libsmb2" -B "$BUILD/libsmb2" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$KIT/toolchain/ps4-kit-toolchain.cmake" -DCMAKE_INSTALL_PREFIX="$SYSROOT" -DBUILD_SHARED_LIBS=OFF -DSMB2_BUILD_TESTS=OFF -DSMB2_BUILD_EXAMPLES=OFF; cmake --build "$BUILD/libsmb2" -j"$JOBS"; cmake --install "$BUILD/libsmb2"; touch "$SYSROOT/.pbox-libsmb2-abi2"; fi
fetch https://github.com/sahlberg/libnfs/archive/refs/tags/libnfs-5.0.2.tar.gz libnfs
if [ ! -s "$SYSROOT/lib/libnfs.a" ]; then cmake -S "$BUILD/src/libnfs" -B "$BUILD/libnfs" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$KIT/toolchain/ps4-kit-toolchain.cmake" -DCMAKE_INSTALL_PREFIX="$SYSROOT" -DBUILD_SHARED_LIBS=OFF -DBUILD_TESTING=OFF; cmake --build "$BUILD/libnfs" -j"$JOBS"; cmake --install "$BUILD/libnfs"; fi
for lib in z ssl crypto curl avcodec swscale avutil smb2 nfs; do test -s "$SYSROOT/lib/lib$lib.a"; done
