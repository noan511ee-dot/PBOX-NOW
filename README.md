# PBOX-NOW

**By PBOX-NOW**

![PBOX-NOW logo](docs/images/banner.png)

PBOX-NOW is an open-source fork of [OpenNOW-PS4](https://github.com/iHaiDeeZ/OpenNOW-PS4), designed for **PS4** and licensed under **GNU GPL version 3 or later**. It is a cloud-gaming client for NVIDIA GeForce NOW—not a PlayStation emulator—and does not provide games, subscriptions or accounts.

The `By PBOX-NOW` credit identifies this fork and its modifications; it does not claim authorship of all upstream code. Original developers are credited in **Settings > About / Credits & licenses** and [UPSTREAM.md](UPSTREAM.md), alongside a preserved copy of the [original README](UPSTREAM_README.md).

## PS4 application identity

The application name is **PBOX-NOW** and its PS4 package Title ID is **`PBOX00001`**, distinct from the upstream `ONOW00001`. A successful build produces **`out/PBOX-NOW.pkg`**; the first release version is `01.00`.

Fork data is stored in **`/data/pbox-now/`**, separately from the upstream `/data/opennow/` directory. Automatic import of the original application's account file is disabled, so changing accounts or signing out of this fork will not affect the upstream application.

`ps4/app.json` describes the PS4 identity, and `ps4/build.sh` applies the name and identifier to the actual `param.sfo` when it is generated. The project's root `sce_sys/param.json` follows the original PS5 schema; its name and identifier were updated independently, but it is **not the source of the PS4 package identity and is not used for PS4 packaging**. Use the tools in `ps4/`, not the original PS5 `make app` command.

`PBOX00001` is a locally chosen homebrew identifier, not an identifier officially registered with Sony. Check that no other homebrew application uses it on your console before installing.

## Interface and additions

The interface uses a black theme with neon-green accents inspired by the supplied UI reference image, while retaining the supplied PBOX-NOW logo. The application name and fork credit appear on the main screen. Real game artwork from NVIDIA is used in the Hero and library cards instead of placeholder images or bundled games.

Two streaming presets are available under **Settings > Streaming > Preset**: a weak-connection preset at **720p / 30fps / 5Mbps**, and a balanced-connection preset at **720p / 60fps / 10Mbps**. Decoder compatibility and device capabilities still apply. These are target video bitrates, not a guarantee that a connection at exactly that speed is sufficient; additional bandwidth is needed for audio, network overhead, latency and packet loss. A wired connection is recommended.

Fixed Arabic headings, including labels such as “My Library” and “Play Without Limits,” are shaped at source-generation time using shaped font masks. The PS4 does not need an additional shaping library at runtime. This is partial support for static headings, not full Arabic localization or dynamic Arabic search/input. Font sources and notices are documented in `PBOX_ADDITIONAL_NOTICES.md`.

## Building a PS4 PKG

Linux or WSL and a **complete, compatible** [ps4-kit](https://github.com/iHaiDeeZ/ps4-kit) environment are required: OpenOrbis tools and libraries, clang 21, PS4 libc++ 21, curl, OpenSSL, FFmpeg and zlib libraries, a PS4 build of Mesa RADV, and `glslangValidator`. The default ps4-kit setup also requires SMB/NFS libraries. Copying the scripts alone or installing ordinary desktop libraries is not sufficient.

```bash
bash ps4/check-build-env.sh
bash ps4/build-deps.sh
PBOX_VERSION=01.00 bash ps4/build.sh
```

The default build directory is `~/pbox-build`; set `OB=/path/to/pbox-build` to use a different one. After compilation, linking and packaging succeed, the build produces `out/PBOX-NOW.pkg` and a SHA-256 checksum. Detailed build instructions are in [ps4/README.md](ps4/README.md).

**The source archive is not an installable package.** If an actual `PBOX-NOW.pkg` file is not included, the binary has not been delivered. A successful build is required before claiming installation or runtime success; the intended PS4 hardware and system software version must also be tested.

## Artwork and asset regeneration

The original artwork supplied for this fork is saved at `docs/branding/pbox-now-source.jpg`. It is exported without cropping its content or redrawing its text as a 512×512 PNG icon, two BC7 DDS backgrounds, a 180×180 RGBA logo, and a UI logo include file.

```bash
python3 -m pip install Pillow ispc_texcomp
python3 tools/make-pbox-assets.py
python3 tools/make-pbox-arabic.py  # requires Pillow with RAQM
```

The complete square image is preserved when adapting it to wider backgrounds. The person supplying the image is responsible for ensuring that the required distribution rights are available.

## Tests and controls

Storage and assets can be checked locally:

```bash
bash tools/test-app-storage.sh
bash tools/validate-assets.sh
bash tools/preview-pbox-ps4.sh
```

The last command generates preview images using the UI renderer itself and test substitutes for PS4 capabilities. **These are not screenshots from a real console, a console emulator, or a PKG.** Test substitutes remain under `tests/` and are not included in the production application.

L1/R1 switches between Library, Recent, Store and Settings. Cross confirms and Circle returns, with the inherited system-setting button swap applied where applicable. Options + touchpad ends the cloud session. Options + Triangle opens the keyboard, and Options + R3 toggles mouse mode. Sign-in uses an NVIDIA device code on a phone or computer; the app does not receive the NVIDIA password.

Upstream limitations remain: no HDR or 4K, and no PS5-only individual game tiles. HEVC support depends on the upstream PS4 Pro implementation. The fork does not claim to change NVIDIA queues or guarantee improved decoding performance.
