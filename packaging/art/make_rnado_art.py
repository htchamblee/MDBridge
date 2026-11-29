"""Draw RNAdo's icon and wordmark from a real A-form RNA model built by MDBridge's own builder.

    python -I -B packaging/art/make_rnado_art.py
        write data/icons/rnado.svg, rnado-<16|24|32|48|64|128|256|512>.png, rnado.ico (16-256 px)
        and the wordmark lockups rnado-wordmark.svg / .png (dark text, for light backgrounds) and
        rnado-wordmark-dark.svg / .png (light text, for dark backgrounds).  These committed files
        are exactly what this command writes; run it again only to change the art.
    python -I -B packaging/art/make_rnado_art.py --check
        write nothing; exit 1 if a committed file differs from what would be written
    python -I -B packaging/art/make_rnado_art.py --sheet FILE
        also write a review sheet (every size on light and dark, magnified, and the lockups)
    python -I -B packaging/art/make_rnado_art.py --build-model MDBRIDGE
        rebuild the model, packaging/art/rnado-model.pdb, with MDBridge's own builder
        (`MDBRIDGE build helix --seq GCAUGGCAUCGAUGCCAUGCAUGC -o ...`: the ideal right-handed
        A-form duplex, 11 pairs per turn)
    python -I -B packaging/art/make_rnado_art.py --extract-glyphs FONT
        record the wordmark's letters (outlines, advances, kerning) from FONT in
        packaging/art/rnado-glyphs.json (needs fontTools)

Needs Pillow and NumPy only (the project's venv, /opt/mdbridge-venv, has both); no randomness.

The mark (rnadoart/mark.py) is the model seen down its helix axis in perspective, a "vortex": the
two backbones as ribbons through the C1' atoms spiral in, and the bases are their real ring atoms
projected (purines: the six- and the five-membered ring; pyrimidines: the six-membered ring).
Nothing is distorted: the views are cameras on the model's coordinates.  128 px and up show one
turn with every other pair's bases; 48 and 64 px, and 32 px and down, keep the spiral and only the
nearest pair, with bolder lines (the far rings would be under a pixel wide).

The wordmark is set in IBM Plex Sans SemiBold (IBM Plex Sans 3.006 from IBM's release
`@ibm/plex-sans@2.0.0`, SIL Open Font License 1.1).  Only the outlines of its letters R, N, A, d
and o are kept, in rnado-glyphs.json; no font file is shipped and drawing needs neither the font
nor fontTools.  Each PNG is drawn supersampled and reduced with an exact box filter; the SVGs
hold the same shapes.
"""

from __future__ import annotations

import argparse
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)  # run with -I: the package next to this script

from rnadoart import glyphs as G  # noqa: E402
from rnadoart import model as M  # noqa: E402
from rnadoart import output  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(HERE))
ICONS = os.path.join(ROOT, "data", "icons")
MODEL = os.path.join(HERE, "rnado-model.pdb")
GLYPHS = os.path.join(HERE, "rnado-glyphs.json")
# 24 pairs, purines and pyrimidines on both strands
SEQUENCE = "GCAUGGCAUCGAUGCCAUGCAUGC"
WORD = "RNAdo"


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--out", default=ICONS, help="output directory (default: data/icons)")
    ap.add_argument("--check", action="store_true",
                    help="compare with the files in the output directory; write nothing")
    ap.add_argument("--sheet", metavar="FILE", help="also write a review sheet (PNG)")
    ap.add_argument("--build-model", metavar="MDBRIDGE", help="rebuild the model with MDBRIDGE")
    ap.add_argument("--extract-glyphs", metavar="FONT", help="record the wordmark's letters")
    args = ap.parse_args(argv)
    if args.build_model:
        subprocess.run([args.build_model, "build", "helix", "--seq", SEQUENCE, "-o", MODEL],
                       check=True)
        print(f"wrote {MODEL}")
    if args.extract_glyphs:
        G.save(G.extract(args.extract_glyphs, WORD), GLYPHS)
        print(f"wrote {GLYPHS}")
    chains = M.read_pdb(MODEL)
    differ = output.write(chains, G.load(GLYPHS), args.out, check=args.check)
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
        output.review_sheet(args.out).convert("RGB").save(args.sheet, optimize=True)
        print(f"wrote {args.sheet}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
