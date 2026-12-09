"""Draw MDBridge's icon: a D/L chimeric RNA duplex built from MDBridge's own A-form model.

    python -I -B packaging/art/make_mdbridge_icon.py
        write data/icons/mdbridge.png (256 px), mdbridge.ico (16-256 px, each size drawn for that
        size) and mdbridge.svg.  These committed files are exactly what this command writes; run it
        again only to change the icon.
    python -I -B packaging/art/make_mdbridge_icon.py --check
        write nothing; exit 1 if a committed file differs from what would be written
    python -I -B packaging/art/make_mdbridge_icon.py --sheet FILE
        also write a review sheet (every size on light and dark, 16 and 32 px magnified)

The drawing is rnadoart/chimera.py: D-RNA on the left, its mirror image (L-RNA) on the right.  It
uses the model of make_rnado_art.py (packaging/art/rnado-model.pdb) and RNAdo's palette.  Needs
Pillow and NumPy only; no randomness.
"""

from __future__ import annotations

import argparse
import io
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)  # run with -I: the package next to this script

from PIL import Image  # noqa: E402

from rnadoart import chimera  # noqa: E402
from rnadoart import model as M  # noqa: E402
from rnadoart import palette as P  # noqa: E402
from rnadoart.render import rasterise, to_svg  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(HERE))
ICONS = os.path.join(ROOT, "data", "icons")
MODEL = os.path.join(HERE, "rnado-model.pdb")
ICO_SIZES = (16, 24, 32, 48, 64, 128, 256)


def frame(chains, px: int) -> Image.Image:
    return rasterise(chimera.icon_scene(chains, px), px, supersample=16 if px <= 64 else 4)


def files(chains) -> dict:
    frames = {px: frame(chains, px) for px in ICO_SIZES}
    png = io.BytesIO()
    frames[256].save(png, format="PNG", optimize=True)
    ico = io.BytesIO()
    frames[256].save(ico, format="ICO", sizes=[(s, s) for s in ICO_SIZES],
                     append_images=[frames[s] for s in ICO_SIZES if s != 256])
    svg = to_svg(chimera.icon_scene(chains, 1024), "MDBridge").encode("utf-8")
    return {"mdbridge.png": png.getvalue(), "mdbridge.ico": ico.getvalue(), "mdbridge.svg": svg}


def sheet(chains) -> Image.Image:
    out = Image.new("RGBA", (1100, 640), (233, 237, 242, 255))
    for row, bg in enumerate((P.PAGE_LIGHT, P.PAGE_DARK)):
        panel = Image.new("RGBA", (1060, 290), bg + (255,))
        x = 16
        for px in (256, 64, 48, 32, 24, 16):
            panel.alpha_composite(frame(chains, px), (x, 16))
            x += px + 24
        for px, z in ((16, 6), (32, 3)):
            panel.alpha_composite(frame(chains, px).resize((px * z, px * z), Image.NEAREST), (x, 16))
            x += px * z + 24
        out.alpha_composite(panel, (20, 20 + row * 310))
    return out


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--out", default=ICONS, help="output directory (default: data/icons)")
    ap.add_argument("--check", action="store_true", help="compare; write nothing")
    ap.add_argument("--sheet", metavar="FILE", help="also write a review sheet (PNG)")
    args = ap.parse_args(argv)
    chains = M.read_pdb(MODEL)
    differ = []
    os.makedirs(args.out, exist_ok=True)
    for name, data in sorted(files(chains).items()):
        path = os.path.join(args.out, name)
        old = None
        if os.path.exists(path):
            with open(path, "rb") as fh:
                old = fh.read()
        if old != data:
            differ.append(name)
            if not args.check:
                with open(path, "wb") as fh:
                    fh.write(data)
    if args.check:
        for name in differ:
            print(f"differs: {os.path.join(args.out, name)}")
        if differ:
            return 1
        print("the files match")
    else:
        print(f"wrote {len(differ)} changed file(s) in {args.out}" +
              (": " + ", ".join(differ) if differ else ""))
    if args.sheet:
        sheet(chains).convert("RGB").save(args.sheet, optimize=True)
        print(f"wrote {args.sheet}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
