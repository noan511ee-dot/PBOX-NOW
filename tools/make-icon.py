#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# PBOX-NOW fork change, 2026-12-05: preserve the supplied brand artwork.
"""Rebuild PBOX-NOW artwork. Optional argument: a new authorized source image."""
import runpy
from pathlib import Path

runpy.run_path(str(Path(__file__).with_name("make-pbox-assets.py")), run_name="__main__")
