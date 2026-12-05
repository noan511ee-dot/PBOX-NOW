# PBOX-NOW modifications

**By PBOX-NOW — 2026-12-05**

Based on the uploaded OpenNOW-PS4 snapshot `099731268c328c829e56b88ba9ffef5ad2d14f0c`. This fork remains GPL-3.0-or-later; original copyright and third-party license notices are retained.

The fork replaces primary application branding with PBOX-NOW and By PBOX-NOW, centralizes display identity in src/version.hpp, changes the interface to a dark electric-blue/cyan dashboard theme with top navigation and wide hero/card layout, embeds the supplied logo in the welcome UI and exports it to the launcher icon/backgrounds/runtime asset.

Settings > About contains the exact summary `Based on OpenNOW-PS4 (GPL-3.0)`, the precise GPL version-3-or-later grant, upstream developer credits, no-warranty/redistribution notices and installed license locations. The README and UPSTREAM.md describe the fork rather than claiming the original project as exclusive PBOX-NOW work.

The PS4 build target is pbox_now and packages as out/PBOX-NOW.pkg, Title ID PBOX00001. The PS4 identity is recorded in ps4/app.json. The root metadata remains legacy PS5-schema metadata with a separate name and independent ID; it is not used for PS4 packaging.

Saved accounts, settings and cache move to /data/pbox-now on PS4. Automatic probing/import of the original app's /data/opennow/account.bin is disabled, so sign-out in the fork cannot erase the original app's login.

Streaming profiles for weak and balanced connections are appended without renumbering upstream preset enum values. Existing codec/capability qualification remains in place. Fixed Arabic heading masks are shaped at build time; full/dynamic Arabic RTL is not claimed.

The asset conversion source and the supplied original artwork are included so icon0.png, pic0.dds, pic1.dds, logo.rgba and the embedded logo can be regenerated. Both DDS backgrounds conform to the inherited BC7_UNORM DX10 validation profile. Build staging now includes the new artwork and preserves complete license folders.

Build scripts perform no publishing/deployment. PS4 cross-compilation and console validation are separate from host tests; a missing SDK produces an explicit error rather than a misleading PKG. See the accompanying build-status note for the actual outcome of this task.
