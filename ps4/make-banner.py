#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# PBOX-NOW fork change, 2026-12-05.
"""Export the supplied PBOX-NOW artwork without redrawing its branding.

Also regenerates icon0.png, BC7 backgrounds, runtime RGBA and the compiled logo.
The original OpenNOW-PS4 banner generator is available in the uploaded source
snapshot identified in UPSTREAM.md. No upstream license notice is removed.
"""
import runpy
from pathlib import Path

root = Path(__file__).resolve().parents[1]
runpy.run_path(str(root / "tools/make-pbox-assets.py"), run_name="__main__")
