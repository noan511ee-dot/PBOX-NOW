// SPDX-License-Identifier: GPL-3.0-or-later
// PBOX-NOW modification notice: 2026-12-11 — Telegram support channel in Settings.
#pragma once
#define PBOX_APP_NAME "PBOX-NOW"
#define PBOX_APP_CREDIT "By PBOX-NOW"
#define PBOX_CHANGE_DATE "2026-12-11"
#if defined(OPENNOW_PS4) && defined(OPENNOW_PS4_VERSION)
// The package version (ps4/CMakeLists.txt, from ps4/build.sh's OPENNOW_VERSION), e.g. "02.02".
#define OPENNOW_VERSION OPENNOW_PS4_VERSION
#else
#define OPENNOW_VERSION "02.02"
#endif
