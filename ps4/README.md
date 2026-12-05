# PBOX-NOW PS4 build

**By PBOX-NOW. Modified 2026-12-05. Based on OpenNOW-PS4 (GPL-3.0-or-later).**

The PS4 package is built from the upstream PS4 implementation using [ps4-kit](https://github.com/iHaiDeeZ/ps4-kit), not the root PS5 Makefile. Original PS4 port: iHaiDeeZ; original PS5 port: Portablelle with zortos293. See [../UPSTREAM.md](../UPSTREAM.md) for complete attribution.

## Required target environment

A Linux/WSL host must have the complete ps4-kit build tree, not just a clone of its scripts. It includes OpenOrbis target headers/libraries, create-fself and package tools, clang 21, libc++ 21, the target sysroot containing curl/OpenSSL/FFmpeg, Mesa RADV and the host glslangValidator shader compiler. The kit default netfs runtime also requires PS4 libsmb2 and libnfs. Use the kit's own instructions and pinned sources for that environment. A desktop clang or a PS5 SDK is not an interchangeable replacement.

Some kit bootstrap scripts seed files from an existing local collection of ports/build products. If those inputs are unavailable, cloning ps4-kit alone cannot build this application. Obtain or build the required open-source target environment; do not replace missing binaries with placeholders or reuse an old upstream eboot and call it a recompiled fork.

## Build locally

```bash
# Default kit path: ~/ps4-kit. Default build/dependency prefix: ~/pbox-build.
bash ps4/check-build-env.sh
bash ps4/build-deps.sh
PBOX_VERSION=01.00 bash ps4/build.sh
```

A successful build produces **`out/PBOX-NOW.pkg`**, with **Title ID `PBOX00001`**, and `out/PBOX-NOW.pkg.sha256`. Build logs and matching symbol files are retained under `~/pbox-build`. Set `OB=/another/path` consistently for dependency and application builds if desired. Versions must use `XX.YY`.

`ps4/app.json` records the PS4 identity. `ps4/build.sh` passes it to the kit's package generator so the generated PS4 `param.sfo` has the correct name and identifier. Root `sce_sys/param.json` remains a separate legacy PS5-schema metadata file and is not staged into the PS4 package.

The package includes the PBOX-NOW icon and both replacement backgrounds, runtime assets, LICENSE, THIRD_PARTY_NOTICES.md, licenses/ and asset license directories. Decoder/GPU flags remain from upstream. The application data is isolated at `/data/pbox-now`; it does not import `/data/opennow/account.bin`.

## Validation and publication

```bash
bash -n ps4/build.sh ps4/build-deps.sh ps4/check-build-env.sh
bash tools/validate-assets.sh
python3 -m py_compile tools/make-pbox-assets.py
```

Host tests and previews exercise code/layout, not PS4 binary imports or firmware behavior. A successfully packaged PKG must still be tested on the intended PS4 model/firmware before making a runtime guarantee.

These scripts **do not upload, deploy or publish** anything. If you later distribute a binary, provide its matching Corresponding Source and required dependency sources under the applicable licenses.
