# PS4 build status — PBOX-NOW

**Blocked before compilation. No `pbox_now` executable, eboot, or `PBOX-NOW.pkg` was built.** The private fork `/home/ubuntu/work/PBOX-NOW` was read but not modified by this assessment. No user code was uploaded, published or sent to an external build service. No placeholder executable or dummy package was created. No PS4 was available to test installation or runtime.

Assessment date: 2026-12-05. The parent's updated identity was used: executable target `pbox_now`, title ID `PBOX00001`, package `PBOX-NOW.pkg`, version `01.00`, workspace `/home/ubuntu/pbox-build`.

## Actual guarded build attempt

After inspecting the parent's upgraded prerequisite guard, the real fork build was invoked **once**:

```bash
PBOX_VERSION=01.00 OB=/home/ubuntu/pbox-build \
  bash /home/ubuntu/work/PBOX-NOW/ps4/build.sh
```

It exited **2** at `check-build-env.sh`, before downloading fork dependencies, running application CMake, compiling, linking, converting an eboot or packaging. The complete output is saved at `/home/ubuntu/pbox-build/logs/build-attempt-prerequisites.log`. Its final message was:

```text
No PKG built: complete the PS4 SDK/sysroot/Mesa toolchain first. A scripts-only clone is insufficient.
```

The missing commands were `clang-21`, `clang++-21`, `ld.lld-21`, `llvm-ar-21` and `llvm-ranlib-21`. The guard also reported missing default OpenOrbis integration/package tools, libc++ headers and all required multimedia/SSL static libraries in the kit sysroot, plus PS4 RADV/NIR archives. Independent checks confirmed that `/home/ubuntu/pbox-build/build/app/pbox_now`, its eboot and `/home/ubuntu/work/PBOX-NOW/out/PBOX-NOW.pkg` do not exist.

## Seed script assumptions

The public ps4-kit source was cloned to `/home/ubuntu/ps4-kit` at revision `e06a0151b4cf139b4184152061d57d43a1476cd9`. Its current `scripts/seed-build-tree.sh` does **not** require an existing `/mnt/...` artifact. It requires an already-populated `$HOME/vita3k-build/sysroot`, or another compatible directory supplied as `SEED_SYSROOT`, and copies it to `$HOME/ps4kit-build/sysroot`. A `/mnt/e/PS4 Projects/...` command exists in historical documentation, not in the seed operation. [1]

Running the unmodified seed script exited **1**:

```text
no sysroot to seed from at /home/ubuntu/vita3k-build/sysroot (set SEED_SYSROOT)
```

The log is `/home/ubuntu/ps4kit-build/logs/seed-build-tree.log`. Both the default seed sysroot and target sysroot are absent. Empty build directories were created, not a usable SDK.

The seed script's source-rebuild comment is incomplete: `toolchain/prepare-sysroot.sh` generates a libc header overlay from an existing OpenOrbis installation, and `toolchain/build-libcxx.sh` builds patched libc++/libc++abi21. They do **not** rebuild the entire advertised FFmpeg/OpenSSL/curl/zlib/SMB/NFS dependency collection. No complete dependency bootstrap for that collection exists in this ps4-kit checkout. [2] [3]

## Public SDK alternatives checked

A Sony proprietary SDK is **not an established requirement**. OpenOrbis is a public open-source homebrew SDK explicitly intended to work without Sony's official SDK. The immediate blocker is a missing compatible assembled toolchain/dependency stack, not proof that private or leaked SDK files are intrinsically necessary. Public components remain usable subject to their licenses. [4]

The official OpenOrbis `v0.5.4` prebuilt release was downloaded and extracted to `/home/ubuntu/ps4kit-build/public-openorbis/OpenOrbis/PS4Toolchain`. It contains real PS4 CRT objects, libc, libunwind, compiler builtins and import stubs. It lacks `cmake/ps4.cmake`, which ps4-kit unconditionally includes from PacBrew's layout, and it lacks the custom modern multimedia/SSL/Mesa sysroot. Its Linux `create-fself`, `create-gp4` and `PkgTool.Core` are **x86-64 host executables**. [4] [5]

The public PacBrew `1.0.0` prebuilt bundle was also downloaded and inspected. It supplies the missing CMake integration, but its headers report `_LIBCPP_VERSION 11000` and `FFMPEG_VERSION "5.0"`, rather than libc++21 and the documented FFmpeg7.1 stack. Archive inventory confirms no `libssl.a`, `libcrypto.a`, `libsmb2.a`, `libnfs.a` or PS4 `libvulkan_radeon.a`. Its `create-fself` is x86-64. It is **not** an exact compatible seeded sysroot; renaming old libraries would not solve the gap. [6] [7]

The ps4-kit releases API returned an empty list. No verified complete ps4-kit prebuilt sysroot was found in the checked official materials. This does not establish that no such archive could exist elsewhere. [8]

## Exact remaining requirements

The sandbox is Ubuntu24.04 **ARM64**, with six visible CPUs and about8GiB memory. No x86-64 QEMU command or registered x86-64 binfmt handler was found. The downloaded SDK host tools therefore cannot run natively here. They require suitable emulation or rebuilding from public source; PkgTool also needs a compatible .NET runtime or ARM64 build.

Host clang21 packages are obtainable without compiling all LLVM: the public apt.llvm.org Noble LLVM21 **ARM64** package index was successfully downloaded and contains clang21, lld21 and llvm21 version21.1.8 packages. They are absent from the currently configured Ubuntu repositories and were not installed because the rest of the stack remained unready. Host Linux libc++ packages are not a substitute for a PS4-target libc++ runtime. [9]

A working assembly still needs these inputs:

- A PacBrew-compatible OpenOrbis layout selected by `OPENORBIS`, including `include/`, `lib/`, `link.x`, `cmake/ps4.cmake` and usable host linker/conversion/package tools. The default `/opt/pacbrew/ps4/openorbis` is absent. Public bundles were left as downloads/inspection trees, not installed as a validated SDK.
- PS4 libc++21 headers, corrected libc ABI overlay, `libc++.a` and `libc++abi.a` under `/home/ubuntu/ps4kit-build/sysroot`. The kit has a bounded runtime source build with an LLVM21.1.6 source-download fallback; this does not compile LLVM itself. [2] [3]
- Matching PS4 static `libcurl.a`, `libssl.a`, `libcrypto.a`, `libavcodec.a`, `libswscale.a`, `libavutil.a` and `libz.a` plus headers in the kit sysroot. The fork directly links these paths. The kit defaults `PS4_KIT_NETFS=ON`, additionally needing `libsmb2.a` and `libnfs.a`; disabling netfs could avoid only those latter two if acceptable to the parent. [10]
- Mesa26.0.8 with the current checked-in PS4 patch series, Vulkan headers and sixteen static archives in `/home/ubuntu/ps4kit-build/build/mesa`. This checkout has34 patches, despite an older README count of32. The public Mesa script builds with LLVM disabled, but no Mesa build exists yet; it still needs libdrm headers, Meson, Mako and PyYAML. [11]
- PS4 streaming dependency archives `libmbedtls.a`, `libmbedx509.a`, `libmbedcrypto.a`, `libsrtp2.a`, `libusrsctp.a` and `libopus.a` under `/home/ubuntu/pbox-build/deps`. The fork supplies pinned public-source builds for these once its SDK works; none was built here.

This cold environment does not justify a promise of a complete verified stack within approximately20minutes. Several target dependency builds, ARM64 host-tool adaptation and patched Mesa remain. A separately budgeted all-public source setup is possible in principle. The practical short path is a compatible legally obtained populated ps4-kit sysroot, built PS4 Mesa and working host tools, not a multi-hour build of all LLVM.

## Prerequisite-checker corrections — applied by the parent

The following two initial checker-path issues were identified and have now been corrected in the delivered source:

1. **`$OPENORBIS/lib/libkernel.a` is not the correct required filename for the inspected official OpenOrbis SDK.** That SDK has `libkernel.so`, and PacBrew's CMake links `-lkernel`. Check the expected import stub `libkernel.so` or permit the actual supported variants. Do not fabricate `libkernel.a` to satisfy the guard. [7]
2. **`$PS4_SYSROOT/libc-overlay/sys/types.h` is not provided by the current ps4-kit overlay.** The checked-in overlay has no such file, and `prepare-sysroot.sh` does not generate it. `sys/types.h` comes from underlying OpenOrbis headers. Validate actual overlay files, such as `libc-overlay/sys/socket.h`, plus generated `libc-overlay/math.h` after preparation. [2]

`$OPENORBIS/include/orbis/VideoOut.h` is correct, including its capitalization: that exact file exists in the official SDK archive. Lowercase `videoout.h` does not.

Also consider checking `llvm-strip-21`, all Mesa archives, default-enabled SMB/NFS dependencies and actual host-tool runnability rather than only file size. The earlier basic-check script exited0 because host CMake/Ninja/Python/glslang and cloned scripts existed; that earlier result is now superseded and was never SDK validation. No fork files were edited by this assessment to change either guard.

## Preparation and saved evidence

Ubuntu host packages installed successfully: CMake3.28.3, Ninja1.11.1, glslang-tools15.1.0, NASM and Python venv support, with package dependencies. `glslangValidator` is on the normal PATH, which the fork's shader lookup accepts. Installation log: `/home/ubuntu/ps4kit-build/logs/host-tools-install.log`.

Public assets retained outside the fork:

- `/home/ubuntu/ps4-kit` — inspected public source.
- `/home/ubuntu/ps4kit-build/downloads/openorbis-v0.5.4-toolchain-llvm-18.tar.gz` — SHA256 `3c7cd5bb593ca74fa1c13fd59f3938dc0fc07985167f7275063019e63abe4526`.
- `/home/ubuntu/ps4kit-build/downloads/pacbrew-ps4-openorbis-1.0.0.tar.xz` — SHA256 `38ab724d12a681fa905a0e917041432210da83c8c1e59ecb8415b382afd38954`.
- `/home/ubuntu/ps4kit-build/downloads/llvm21-arm64-Packages.gz` — public compiler package index, not an installed compiler.
- `/home/ubuntu/ps4kit-build/logs/pacbrew-archive-contents.txt` — bundle inventory.
- `/home/ubuntu/ps4kit-build/logs/sdk-prerequisite-check.log` — independent full missing-input check, exit2.
- `/home/ubuntu/pbox-build/logs/build-attempt-prerequisites.log` — actual guarded fork invocation, exit2.

Assessment stopped after the requested guarded attempt. Do not claim a PKG is ready until `pbox_now` links, the real generated eboot passes the kit's OELF checks, and packaging completes. Runtime remains untested regardless of any future build success.

## References

[1]: https://github.com/iHaiDeeZ/ps4-kit/blob/e06a0151b4cf139b4184152061d57d43a1476cd9/scripts/seed-build-tree.sh "ps4-kit seed script at inspected revision"
[2]: https://github.com/iHaiDeeZ/ps4-kit/blob/e06a0151b4cf139b4184152061d57d43a1476cd9/toolchain/prepare-sysroot.sh "ps4-kit libc overlay preparation"
[3]: https://github.com/iHaiDeeZ/ps4-kit/blob/e06a0151b4cf139b4184152061d57d43a1476cd9/toolchain/build-libcxx.sh "PS4 libc++21 runtime build"
[4]: https://github.com/OpenOrbis/OpenOrbis-PS4-Toolchain "OpenOrbis public SDK documentation and license"
[5]: https://github.com/OpenOrbis/OpenOrbis-PS4-Toolchain/releases/tag/v0.5.4 "OpenOrbis v0.5.4 official prebuilt release"
[6]: https://github.com/PacBrew/pacbrew-packages/releases/tag/1.0.0 "Public PacBrew prebuilt SDK bundle"
[7]: https://github.com/PacBrew/ps4-openorbis/blob/master/vars/ps4.cmake "PacBrew PS4 CMake integration"
[8]: https://api.github.com/repos/iHaiDeeZ/ps4-kit/releases "ps4-kit public release metadata"
[9]: https://apt.llvm.org/noble/dists/llvm-toolchain-noble-21/main/binary-arm64/Packages.gz "Public Noble LLVM21 ARM64 package index"
[10]: https://github.com/iHaiDeeZ/ps4-kit/blob/e06a0151b4cf139b4184152061d57d43a1476cd9/ps4-kit.cmake "Shared runtime and Mesa link dependencies"
[11]: https://github.com/iHaiDeeZ/ps4-kit/blob/e06a0151b4cf139b4184152061d57d43a1476cd9/gpu/build-mesa.sh "PS4 Mesa RADV source build"
