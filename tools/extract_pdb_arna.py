"""Cut data/sources/pdb/<id>_arna_atoms.tsv, <id>_entry.tsv and arna_symmetry.tsv out of the wwPDB files
of the 13 RNA duplex crystal structures the structure builder's Watson-Crick A-RNA unit is derived from
(tools/derive_arna_unit.py; docs/DIFFERENCES.md CH-26; MDATK 0.1.3 tools/derive_arna_unit.py, MDATK-BUG-115).

    for id in 1qcu 2v7r 2vuq 3gvn 3nj6 434d 5ay3 5da6 6xur 7qua 8pfq 9en6 9ydi; do
        curl -O https://files.wwpdb.org/pub/pdb/data/structures/divided/mmCIF/${id:1:2}/$id.cif.gz
    done
    for id in 1qcu 2v7r 2vuq 3gvn 3nj6 434d 5ay3 5da6 6xur 7qua 8pfq 9ydi; do  # 9EN6 has no PDB-format file
        curl -O https://files.wwpdb.org/pub/pdb/data/structures/divided/pdb/${id:1:2}/pdb$id.ent.gz
    done
    python3 -I tools/extract_pdb_arna.py DIRECTORY   # the directory holding the downloaded files

PDB entries are released by the wwPDB under CC0 1.0. The SHA-256 of every file is checked, so the extract
is the one data/sources/pdb/README.md describes. Kept, as the files write them:

* <id>_arna_atoms.tsv: the `_atom_site` records (ATOM and HETATM) of model 1 without hydrogens of every
  residue whose first such record is A, C, G or U (author names; alternate locations kept), the fields
  derive_arna_unit.py reads (MDATK's reader: model 1, no H / D, author chain / number / insertion code,
  author residue and atom names, alternate location) and the atom id, occupancy and B.
* <id>_entry.tsv: the entry's id, title, method, resolution, deposition date, latest revision, primary
  citation, cell and space group.
* arna_symmetry.tsv: the Cartesian symmetry operators (REMARK 290 SMTRY of the PDB-format file, as it writes
  them; 9EN6, which has none: its space group's operators, below, on its cell, in the same format).
"""

from __future__ import annotations

import gzip
import hashlib
import importlib.util
import math
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "data", "sources", "pdb")
ENTRIES = ("1QCU", "2V7R", "2VUQ", "3GVN", "3NJ6", "434D", "5AY3", "5DA6", "6XUR", "7QUA", "8PFQ", "9EN6", "9YDI")
SHA256 = {  # <id>.cif.gz and pdb<id>.ent.gz of 2026-12-05 (data/sources/pdb/README.md)
    "1qcu.cif.gz": "5b37722d7003cde6fce470862ad7b678deab619a37f43750aaa583e87dead698",
    "2v7r.cif.gz": "1ed000df3354b9b47b0fc0cfd6e678656d6c1187c7a39e301f28b7831a334364",
    "2vuq.cif.gz": "2d310b32f52ad8fa3bb217fb368bc2fe715354205c493e5619ef3591492747d7",
    "3gvn.cif.gz": "4322316a137c62ce6bacaaca9017d7bdc13fa8b1fdbfe3dca1d969e07bf54430",
    "3nj6.cif.gz": "de9ee8455a12c166814aae84612282ca5137eba77f4b1a86e169cccaa774647e",
    "434d.cif.gz": "cf9f464f0c014a35e8545beef76af16461302f0411f0a3c77079181c66a23670",
    "5ay3.cif.gz": "b5551e27102fe66e1a1c0b8807bb11bd4052acc391558e840b10f63a441c0ff8",
    "5da6.cif.gz": "65c8001a5fb1c11c76dbdadd124eca017a6549424cf891f759243e173d497a26",
    "6xur.cif.gz": "8bd553cc1193576dfada75b04c8252dc26f9a8feb2ba894732edc99c707ef501",
    "7qua.cif.gz": "1380bc6875e83353b6ff753e30191c988acffb7ffe490a5c8ebb9c88a45e4400",
    "8pfq.cif.gz": "29f923391ed70281ee5c92a2820195352b13cea0506077279fff6ee10b3150d3",
    "9en6.cif.gz": "e771fba525e3a432792bf2b634757936be3c01263e1eaad5d6d11171410548d2",
    "9ydi.cif.gz": "a79e1a295e87080d0dbd30c59a9d196c0607f4822107dbfadf681878fec8c4fa",
    "pdb1qcu.ent.gz": "91b69bb3a30d4f0945c964b18f21b92a7997753232ad7fe5a2d77825ba6cb4e4",
    "pdb2v7r.ent.gz": "70ef92498679c3d240e442ae755fa17ee9154c0114b5290ad674c8c41d54868d",
    "pdb2vuq.ent.gz": "79fe4c10d3493758247d844bf543d6f4992e9cad1dc1a75002f1675154532059",
    "pdb3gvn.ent.gz": "db2faa30f9e95662c21ba66295c242534d5a0ea0394326a03303222166e21645",
    "pdb3nj6.ent.gz": "ebfaf01943ac4830ff6d4770f57ac5f1315706d3af7fff74f30ea6657a47537e",
    "pdb434d.ent.gz": "a77a5f7d68e726e7d89c75661904102e491e350c893f6bd515a044008e831d7c",
    "pdb5ay3.ent.gz": "0fc8b8735543dfa8a76e4e43f58b5234dd929e3d97ab50a7bbed47c81889db07",
    "pdb5da6.ent.gz": "4e90a64af7d8e82fc8009513dec751c8bc66d1e61f5e067f2f3321f1e8dde302",
    "pdb6xur.ent.gz": "e571b333c470b9497772aed925d705806e18bda58303f3aa43daafceee97ad2e",
    "pdb7qua.ent.gz": "b42e5534888a42fd6f4b264706c17f8c7a64611668d3735ae41555c4d337db9d",
    "pdb8pfq.ent.gz": "afd5586a0f1e89ec17a2b12d79a952c13a818197a5992d1124c7d51f1f65c6fd",
    "pdb9ydi.ent.gz": "06ca5231e46c14b584f376f48a598153b8974e04ab1a5531c3cd1b7fe258a9e6",
}
# the general positions of space group C 2 2 21 (No. 20; International Tables for Crystallography, Vol. A),
# fractional rotation rows and translation, in the order of the PDB's REMARK 290: (0, 0, 0) then (1/2, 1/2, 0) +
SPACE_GROUP_OPS = {
    "C 2 2 21": [(((1, 0, 0), (0, 1, 0), (0, 0, 1)), (0.0, 0.0, 0.0)),
                 (((-1, 0, 0), (0, -1, 0), (0, 0, 1)), (0.0, 0.0, 0.5)),
                 (((-1, 0, 0), (0, 1, 0), (0, 0, -1)), (0.0, 0.0, 0.5)),
                 (((1, 0, 0), (0, -1, 0), (0, 0, -1)), (0.0, 0.0, 0.0))],
}
CENTRING = {"C": [(0.0, 0.0, 0.0), (0.5, 0.5, 0.0)]}
ATOM_FIELDS = ("id", "type_symbol", "auth_atom_id", "label_alt_id", "auth_comp_id", "auth_asym_id", "auth_seq_id",
               "pdbx_PDB_ins_code", "Cartn_x", "Cartn_y", "Cartn_z", "occupancy", "B_iso_or_equiv",
               "pdbx_PDB_model_num")
CELL_FIELDS = ("_cell.length_a", "_cell.length_b", "_cell.length_c", "_cell.angle_alpha", "_cell.angle_beta",
               "_cell.angle_gamma", "_symmetry.space_group_name_H-M")
RNA = ("A", "C", "G", "U")


def _tool(name):
    spec = importlib.util.spec_from_file_location(name, os.path.join(ROOT, "tools", name + ".py"))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def checked(directory, name):
    path = os.path.join(directory, name)
    with open(path, "rb") as fh:
        digest = hashlib.sha256(fh.read()).hexdigest()
    if digest != SHA256[name]:
        raise SystemExit(f"{path}: SHA-256 {digest}, expected {SHA256[name]} (another release of the file?)")
    return path


def nucleotide_rows(atoms):
    """The rows derive_arna_unit.py reads: model 1, no hydrogens, the residues whose first such row is RNA."""
    rows, comp = [], {}
    for a in atoms:
        if a["pdbx_PDB_model_num"] != "1" or a["type_symbol"] in ("H", "D"):
            continue
        key = (a["auth_asym_id"], a["auth_seq_id"], a["pdbx_PDB_ins_code"])
        comp.setdefault(key, a["auth_comp_id"])
        if comp[key] in RNA:
            rows.append(tuple(a[k] for k in ATOM_FIELDS))
    return rows


def smtry_lines(path):
    with gzip.open(path, "rt", encoding="utf-8") as fh:
        return [ln.rstrip("\n").rstrip() for ln in fh if ln.startswith("REMARK 290   SMTRY")]


def space_group_lines(items):
    """REMARK 290 SMTRY lines of a space group's operators on the entry's cell (orthogonal cells only)."""
    group = items["_symmetry.space_group_name_H-M"]
    cell = [float(items[k]) for k in CELL_FIELDS[:6]]
    if group not in SPACE_GROUP_OPS or any(abs(x - 90.0) > 1e-9 for x in cell[3:]):
        raise SystemExit(f"no operators for space group {group!r} with cell {cell}")
    lines, n = [], 0
    for centre in CENTRING[group[0]]:
        for rot, shift in SPACE_GROUP_OPS[group]:
            n += 1
            for row in range(3):
                t = (shift[row] + centre[row]) % 1.0 * cell[row]
                values = "".join(f"{float(v):10.6f}" for v in rot[row])
                lines.append(f"REMARK 290   SMTRY{row + 1}{n:4d}{values}{t:15.5f}")
    return lines


def main() -> int:
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    directory = sys.argv[1]
    entry_tool = _tool("extract_pdb_entry")
    triplex_tool = _tool("extract_pdb_triplexes")
    token, unquote = entry_tool._tokens()
    symmetry = []
    for entry in ENTRIES:
        name = entry.lower()
        cif = checked(directory, f"{name}.cif.gz")
        _items, atoms, revisions = entry_tool.read_cif(cif)
        items = triplex_tool.single_items(cif, token, unquote)
        rows = nucleotide_rows(atoms)
        if not rows:
            raise SystemExit(f"{cif}: no nucleotides")
        with open(os.path.join(OUT, f"{name}_arna_atoms.tsv"), "w", encoding="utf-8", newline="\n") as fh:
            fh.write("\t".join(ATOM_FIELDS) + "\n")
            for r in rows:
                fh.write("\t".join(r) + "\n")
        with open(os.path.join(OUT, f"{name}_entry.tsv"), "w", encoding="utf-8", newline="\n") as fh:
            fh.write("key\tvalue\n")
            for key in entry_tool.ENTRY_FIELDS:
                fh.write(f"{key}\t{items.get(key, '?')}\n")
            latest = max(revisions) if revisions else items["_pdbx_audit_revision_history.revision_date"]
            fh.write(f"_pdbx_audit_revision_history.revision_date (latest)\t{latest}\n")
            for key in CELL_FIELDS:
                fh.write(f"{key}\t{items[key]}\n")
        pdb = f"pdb{name}.ent.gz"
        lines = smtry_lines(checked(directory, pdb)) if pdb in SHA256 else space_group_lines(items)
        if not lines or len(lines) % 3:
            raise SystemExit(f"{entry}: no symmetry operators")
        for ln in lines:
            f = ln.split()
            symmetry.append((entry, f[2], f[3], f[4], f[5], f[6], f[7]))
        print(f"{name}_arna_atoms.tsv", len(rows), "operators", len(lines) // 3)
    with open(os.path.join(OUT, "arna_symmetry.tsv"), "w", encoding="utf-8", newline="\n") as fh:
        fh.write("entry\trow\toperator\tr1\tr2\tr3\tt\n")
        for row in symmetry:
            fh.write("\t".join(row) + "\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
