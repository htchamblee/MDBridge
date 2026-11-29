"""The wordmark's letters as outlines.

`extract(font, text)` (needs fontTools and the font) records the outlines, advances and kerning of
the letters in a small JSON file; `layout(data, text)` sets them from that file, so drawing the art
again needs neither the font nor fontTools.  Outlines are kept as the font's segments (lines,
quadratic and cubic Béziers) in font units, y up.
"""

from __future__ import annotations

import json
from typing import Dict, List, Tuple

import numpy as np


def extract(font_path: str, text: str) -> dict:
    from fontTools.pens.basePen import BasePen
    from fontTools.ttLib import TTFont

    font = TTFont(font_path)
    gs = font.getGlyphSet()
    cmap = font.getBestCmap()

    class Rec(BasePen):
        def __init__(self, glyphset):
            super().__init__(glyphset)
            self.contours: List[list] = []

        def _moveTo(self, p):
            self.contours.append([["M", list(p)]])

        def _lineTo(self, p):
            self.contours[-1].append(["L", list(p)])

        def _curveToOne(self, p1, p2, p3):
            self.contours[-1].append(["C", list(p1), list(p2), list(p3)])

        def _qCurveToOne(self, p1, p2):
            self.contours[-1].append(["Q", list(p1), list(p2)])

        def _closePath(self):
            pass

    glyphs = {}
    names = {}
    for ch in sorted(set(text)):
        gname = cmap[ord(ch)]
        names[ch] = gname
        pen = Rec(gs)
        gs[gname].draw(pen)
        glyphs[ch] = {"advance": gs[gname].width, "contours": pen.contours}

    kern = _gpos_kerning(font, [names[c] for c in text])
    pairs = {}
    for a, b in zip(text, text[1:]):
        v = kern.get((names[a], names[b]), 0)
        if v:
            pairs[a + b] = v
    name = font["name"]
    return {
        "font": name.getDebugName(4),
        "version": name.getDebugName(5),
        "units_per_em": font["head"].unitsPerEm,
        "cap_height": getattr(font["OS/2"], "sCapHeight", 0),
        "x_height": getattr(font["OS/2"], "sxHeight", 0),
        "glyphs": glyphs,
        "kerning": pairs,
    }


def _gpos_kerning(font, glyph_names) -> Dict[Tuple[str, str], int]:
    """Pair adjustments (XAdvance of the first glyph) from GPOS lookups of type 2."""
    out: Dict[Tuple[str, str], int] = {}
    if "GPOS" not in font:
        return out
    wanted = set(glyph_names)
    for lookup in font["GPOS"].table.LookupList.Lookup:
        for st in lookup.SubTable:
            if lookup.LookupType == 9:
                st = st.ExtSubTable
            if getattr(st, "LookupType", 2) != 2 and lookup.LookupType != 9:
                continue
            if not hasattr(st, "Format") or not hasattr(st, "Coverage"):
                continue
            cov = st.Coverage.glyphs
            if st.Format == 1:
                for i, g1 in enumerate(cov):
                    if g1 not in wanted:
                        continue
                    for pvr in st.PairSet[i].PairValueRecord:
                        v = getattr(pvr.Value1, "XAdvance", 0) if pvr.Value1 else 0
                        if v and (g1, pvr.SecondGlyph) not in out:
                            out[(g1, pvr.SecondGlyph)] = v
            elif st.Format == 2:
                c1 = st.ClassDef1.classDefs
                c2 = st.ClassDef2.classDefs
                for g1 in cov:
                    if g1 not in wanted:
                        continue
                    for g2 in wanted:
                        rec = st.Class1Record[c1.get(g1, 0)].Class2Record[c2.get(g2, 0)]
                        v = getattr(rec.Value1, "XAdvance", 0) if rec.Value1 else 0
                        if v and (g1, g2) not in out:
                            out[(g1, g2)] = v
    return out


def save(data: dict, path: str) -> None:
    with open(path, "w", encoding="utf-8", newline="\n") as fh:
        json.dump(data, fh, indent=1, sort_keys=True)
        fh.write("\n")


def load(path: str) -> dict:
    with open(path, encoding="utf-8") as fh:
        return json.load(fh)


def _flatten(contour, steps=12) -> List[Tuple[float, float]]:
    pts: List[Tuple[float, float]] = []
    cur = None
    for seg in contour:
        op = seg[0]
        if op == "M":
            cur = np.array(seg[1], float)
            pts.append(tuple(cur))
        elif op == "L":
            cur = np.array(seg[1], float)
            pts.append(tuple(cur))
        elif op == "Q":
            p1, p2 = np.array(seg[1], float), np.array(seg[2], float)
            for k in range(1, steps + 1):
                t = k / steps
                q = (1 - t) ** 2 * cur + 2 * (1 - t) * t * p1 + t * t * p2
                pts.append(tuple(q))
            cur = p2
        elif op == "C":
            p1, p2, p3 = (np.array(seg[i], float) for i in (1, 2, 3))
            for k in range(1, steps + 1):
                t = k / steps
                q = ((1 - t) ** 3 * cur + 3 * (1 - t) ** 2 * t * p1 + 3 * (1 - t) * t * t * p2
                     + t ** 3 * p3)
                pts.append(tuple(q))
            cur = p3
    if len(pts) > 1 and np.allclose(pts[0], pts[-1]):
        pts.pop()
    return pts


def layout(data: dict, text: str, tracking: float = 0.0):
    """Contours of each letter (font units, y up, origin at the baseline start) and the advance.

    tracking: extra space between letters in units of the em."""
    upm = data["units_per_em"]
    x = 0.0
    letters = []
    for i, ch in enumerate(text):
        g = data["glyphs"][ch]
        contours = [[(px + x, py) for px, py in _flatten(c)] for c in g["contours"]]
        letters.append((ch, contours))
        x += g["advance"]
        if i + 1 < len(text):
            x += data["kerning"].get(ch + text[i + 1], 0) + tracking * upm
    return letters, x
