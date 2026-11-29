"""RNAdo's colours: calm and muted, readable on light and dark backgrounds."""

from .render import hex_rgb

TILE = hex_rgb("#1d2738")        # deep slate: the icon tile (next to MDBridge's #1a1e27)
TILE_LIGHT = hex_rgb("#f3f5f8")  # the light tile variant
CORAL = hex_rgb("#ee8f78")       # strand 1 (RNAdo's red, softened)
BLUE = hex_rgb("#7eabdc")        # strand 2 (MDBridge's blue, softened)
CORAL_BASE = hex_rgb("#f6c7b9")  # strand 1 bases
BLUE_BASE = hex_rgb("#c3d8ef")   # strand 2 bases
INK = hex_rgb("#1d2738")         # wordmark on light backgrounds
PAPER = hex_rgb("#eef2f7")       # wordmark on dark backgrounds
MUTED_LIGHT = hex_rgb("#5d6b80")  # secondary text on light
MUTED_DARK = hex_rgb("#9aa8bc")   # secondary text on dark

PAGE_LIGHT = hex_rgb("#ffffff")
PAGE_DARK = hex_rgb("#16181d")
