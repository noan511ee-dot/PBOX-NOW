# PBOX-NOW branding

**By PBOX-NOW. Updated 2026-12-05.**

The active artwork is the image supplied by PBOX-NOW, retained as `pbox-now-source.jpg`. It is re-encoded without cropping or redrawing by `tools/make-pbox-assets.py`.

Exports: `sce_sys/icon0.png` is 512×512 PNG. `sce_sys/pic0.dds` and `pic1.dds` are single-level 3840×2160 BC7_UNORM DX10 textures. `assets/logo.rgba` is 180×180, four-byte RGBA per pixel. `src/ui/pbox_logo.inc` embeds the same logo for the actual application UI. `docs/images/banner.png` is the README artwork.

The square source is contained in wider exports on a dark matte, preserving all supplied artwork. The interface uses a dark navy background with electric-blue/cyan accents following the latest supplied dashboard reference, while retaining the supplied logo.

Older OpenNOW artwork retained elsewhere in this folder belongs to upstream project history and is not the active PBOX-NOW launcher art. Its original design notes remain in the uploaded source snapshot identified in UPSTREAM.md. Original attribution and licenses remain in UPSTREAM.md and the unchanged notice files. The supplied artwork must only be distributed with the necessary rights under the fork's license.

Static Arabic label source: tools/make-pbox-arabic.py, assets/branding-fonts/DejaVuSans-Bold.ttf, generated src/ui/pbox_arabic.inc. Font notices are added separately without editing original license files.
