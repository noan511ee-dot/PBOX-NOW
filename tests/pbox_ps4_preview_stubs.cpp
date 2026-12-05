// SPDX-License-Identifier: GPL-3.0-or-later
// PBOX-NOW, 2026-12-05. HOST-PREVIEW ONLY: never linked into the PS4 application.
// These values represent a baseline PS4 UI capability scenario, not a real device probe.
namespace opennow {
bool ps4HevcAvailable() noexcept { return false; }
bool ps4GpuPresentation() noexcept { return true; }
bool ps4NeoMode() noexcept { return false; }
}
