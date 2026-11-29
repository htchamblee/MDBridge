"""Draw RNAdo's logo, icon and wordmark from a real A-form RNA model (work in progress: concepts).

    python -I -B packaging/art/make_rnado_art.py --concepts DIR
        the three concepts for the owner's choice: one preview sheet per concept and a
        comparison sheet (PNG) in DIR
    python -I -B packaging/art/make_rnado_art.py --build-model MDBRIDGE
        rebuild the model, packaging/art/rnado-model.pdb, with MDBridge's own builder
        (`MDBRIDGE build helix --seq ...`, an ideal right-handed A-form duplex)
    python -I -B packaging/art/make_rnado_art.py --extract-glyphs FONT
        record the wordmark's letters (outlines, advances, kerning) from FONT in
        packaging/art/rnado-glyphs.json (needs fontTools); drawing then needs neither the font
        nor fontTools.  The committed file is from IBM Plex Sans SemiBold (IBM's release
        `@ibm/plex-sans@2.0.0`, SIL Open Font License 1.1); no font file is shipped.

Everything is drawn from the model's atom coordinates: the backbone ribbons are splines through the
C1' atoms, the bases are their real ring atoms projected (purines: the six- and five-membered rings,
pyrimidines: the six-membered ring), the pairs as the model pairs them.  The views are cameras on
that model; nothing is distorted.  No randomness.  Needs Pillow and NumPy.
"""

from __future__ import annotations

import argparse
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)  # run with -I: the package next to this script

from rnadoart import concepts as C  # noqa: E402
from rnadoart import glyphs as G  # noqa: E402
from rnadoart import model as M  # noqa: E402
from rnadoart import sheets  # noqa: E402

MODEL = os.path.join(HERE, "rnado-model.pdb")
GLYPHS = os.path.join(HERE, "rnado-glyphs.json")
# 24 pairs: purines and pyrimidines on both strands; pair 0 is a G-C pair (the monogram's)
SEQUENCE = "GCAUGGCAUCGAUGCCAUGCAUGC"
WORD = "RNAdo"


def build_model(mdbridge: str) -> None:
    subprocess.run([mdbridge, "build", "helix", "--seq", SEQUENCE, "-o", MODEL], check=True)
    print(f"wrote {MODEL}")


def extract_glyphs(font: str) -> None:
    G.save(G.extract(font, WORD), GLYPHS)
    print(f"wrote {GLYPHS}")


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--concepts", metavar="DIR", help="write the concept sheets to DIR")
    ap.add_argument("--build-model", metavar="MDBRIDGE", help="rebuild the model with MDBRIDGE")
    ap.add_argument("--extract-glyphs", metavar="FONT", help="record the wordmark's letters")
    ap.add_argument("--label-font", metavar="FONT",
                    help="font for the sheets' captions (not part of the art)")
    args = ap.parse_args(argv)
    if args.build_model:
        build_model(args.build_model)
    if args.extract_glyphs:
        extract_glyphs(args.extract_glyphs)
    if args.concepts:
        chains = M.read_pdb(MODEL)
        glyphs = G.load(GLYPHS)
        sheets.write_concepts(chains, glyphs, args.concepts, args.label_font)
    if not (args.build_model or args.extract_glyphs or args.concepts):
        ap.print_help()
    return 0


if __name__ == "__main__":
    sys.exit(main())
