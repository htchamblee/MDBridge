"""Cut data/sources/pdb/<id>_atoms.tsv and <id>_entry.tsv out of the wwPDB mmCIF file of PDB entry 4JRD
or 1RNA.

    curl -O https://files.wwpdb.org/pub/pdb/data/structures/divided/mmCIF/jr/4jrd.cif.gz
    python3 -I tools/extract_pdb_entry.py 4jrd.cif.gz
    curl -O https://files.wwpdb.org/pub/pdb/data/structures/divided/mmCIF/rn/1rna.cif.gz
    python3 -I tools/extract_pdb_entry.py 1rna.cif.gz

PDB entries are released by the wwPDB under CC0 1.0. 4JRD is the parallel duplex of poly(rA)
(Safaee et al., Angew. Chem. Int. Ed. 52 (2013) 10370-10373), the source of the structure builder's
4JRD nucleotide and screw (tools/gen_chem_tables.py; MDATK builder.py `_JRD_NUCLEOTIDE`,
`JRD_TWIST`, `JRD_RISE`). 1RNA is the A-form RNA duplex [U(U-A)6A]2 (Dock-Bregeon et al., J. Mol.
Biol. 209 (1989) 459-474), the experimental A-form helix the builder's ideal duplex is compared with
(tests/chem/test_helix.cpp; docs/specs/m8-plan.md D10). The SHA-256 of each file is checked
(data/sources/pdb/README.md), so the extract is the one the README describes. Kept:

* <id>_atoms.tsv: every ATOM record of `_atom_site` (the RNA strands; the waters and ions, HETATM,
  are not used) as the file writes them: id, element, label atom / residue names, alternate
  location, author chain and residue number, x, y, z, occupancy, B, model number.
* <id>_entry.tsv: the entry's id, title, method, resolution, deposition date, latest revision and
  the primary citation (journal, volume, pages, year, DOI, PubMed id), as key / value rows.
"""

from __future__ import annotations

import gzip
import hashlib
import importlib.util
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "data", "sources", "pdb")
SHA256 = {  # the files of data/sources/pdb/README.md
    "4jrd": "fede84f06b2771793f447a598756aaab40c0f35a2611fdf8ede2bb016acbe408",  # 4jrd.cif.gz of 2026-11-26
    "1rna": "4f9aac744b08351a3799820b63b5e46e0e84ec5e20e39093308c73d6a32ab538",  # 1rna.cif.gz of 2026-11-30
}

ATOM_FIELDS = ("id", "type_symbol", "label_atom_id", "label_alt_id", "label_comp_id", "auth_asym_id",
               "auth_seq_id", "Cartn_x", "Cartn_y", "Cartn_z", "occupancy", "B_iso_or_equiv",
               "pdbx_PDB_model_num")
ENTRY_FIELDS = ("_entry.id", "_struct.title", "_exptl.method", "_refine.ls_d_res_high",
                "_pdbx_database_status.recvd_initial_deposition_date", "_citation.title",
                "_citation.journal_abbrev", "_citation.journal_volume", "_citation.page_first",
                "_citation.page_last", "_citation.year", "_citation.pdbx_database_id_DOI",
                "_citation.pdbx_database_id_PubMed")


def _tokens():
    spec = importlib.util.spec_from_file_location("extract_ccd", os.path.join(ROOT, "tools", "extract_ccd.py"))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module.TOKEN, module.unquote


def read_cif(path):
    """(key -> value of the single-valued items and the primary citation, atom_site rows, revision
    dates) of a small mmCIF file whose values fit on their lines (true of the items read here; a
    citation row may go on over several lines)."""
    token, unquote = _tokens()
    items: dict[str, str] = {}
    atoms: list[dict[str, str]] = []
    revisions: list[str] = []
    headers: list[str] = []
    pending: list[str] = []
    in_loop = reading = False
    with gzip.open(path, "rt", encoding="utf-8") as fh:
        for raw in fh:
            line = raw.rstrip("\n")
            if line.startswith("#"):
                in_loop = reading = False
                continue
            if line.startswith("loop_"):
                in_loop, reading, headers, pending = True, False, [], []
                continue
            if in_loop and not reading and line.startswith("_"):
                headers.append(line.split()[0])
                continue
            if in_loop:
                reading = True
                toks = [unquote(t) for t in token.findall(line)]
                if headers[0].startswith("_citation."):  # its rows may go on over several lines
                    pending += toks
                    if len(pending) < len(headers):
                        continue
                    toks, pending = pending, []
                if len(toks) != len(headers):
                    continue
                row = dict(zip(headers, toks))
                if headers[0].startswith("_atom_site."):
                    atoms.append({h.split(".", 1)[1]: v for h, v in row.items()})
                elif headers[0].startswith("_pdbx_audit_revision_history."):
                    revisions.append(row["_pdbx_audit_revision_history.revision_date"])
                elif headers[0].startswith("_citation.") and row.get("_citation.id") == "primary":
                    items.update(row)  # several citations (1RNA): the primary one
                continue
            if line.startswith("_"):
                parts = line.split(None, 1)
                if len(parts) == 2:
                    items[parts[0]] = unquote(parts[1].strip())
    return items, atoms, revisions


def main() -> int:
    src = sys.argv[1]
    entry = os.path.basename(src).split(".")[0].lower()
    if entry not in SHA256:
        raise SystemExit(f"{src}: not one of the entries {', '.join(SHA256)}")
    with open(src, "rb") as fh:
        digest = hashlib.sha256(fh.read()).hexdigest()
    if digest != SHA256[entry]:
        raise SystemExit(f"{src}: SHA-256 {digest}, expected {SHA256[entry]} (another release of the file?)")
    items, atoms, revisions = read_cif(src)
    rows = [tuple(a[k] for k in ATOM_FIELDS) for a in atoms if a["group_PDB"] == "ATOM"]
    if not rows:
        raise SystemExit(f"{src}: no ATOM records")
    os.makedirs(OUT, exist_ok=True)
    with open(os.path.join(OUT, f"{entry}_atoms.tsv"), "w", encoding="utf-8", newline="\n") as fh:
        fh.write("\t".join(ATOM_FIELDS) + "\n")
        for r in rows:
            fh.write("\t".join(r) + "\n")
    with open(os.path.join(OUT, f"{entry}_entry.tsv"), "w", encoding="utf-8", newline="\n") as fh:
        fh.write("key\tvalue\n")
        for key in ENTRY_FIELDS:
            fh.write(f"{key}\t{items[key]}\n")
        fh.write(f"_pdbx_audit_revision_history.revision_date (latest)\t{max(revisions)}\n")
    print(f"{entry}_atoms.tsv", len(rows))
    return 0


if __name__ == "__main__":
    sys.exit(main())
