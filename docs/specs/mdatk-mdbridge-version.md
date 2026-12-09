# MDATK and `mdbridge_version`: the change MDATK needs (owner decision D17 of milestone 9)

For the MDATK maintainer. MDBridge's side is done (docs/DIFFERENCES.md PRJ-16); this note says what MDATK
needs so that the two programs keep sharing project files. Line numbers are those of MDATK 0.1.4.1
(`f346738`); MDATK's code is quoted (same owner).

## What changed in MDBridge

Until D17 MDBridge wrote `mdatk_version` into the files it saved (0.0.4.1, later the lowest MDATK version
that had every key of the file: D3, PRJ-15). The owner, told that this made projects with an amber-md or
gromacs step declare MDATK 0.0.13: "Should these just record mdbridge_version instead? MDATK can be updated
to accept this." So now every file MDBridge writes with a version stamp records **`mdbridge_version`**, the
MDBridge version that wrote it (what `mdbridge --version` reports), in the place where MDATK writes
`mdatk_version`, with the comment `MDBridge version that wrote this file.`:

```toml
# Molecular Dynamic Analysis Tool Kit (MDATK) project file.
# ...
format = "mdatk-project"
# Version of the project file layout.
format_version = 1
# MDBridge version that wrote this file.
mdbridge_version = "0.1.0"
# When the settings were last saved.
saved = 2026-12-09T10:00:00
```

MDBridge never writes `mdatk_version`. When it reads a file MDATK wrote, `mdatk_version` is an entry about
the file (no unknown setting); when it saves such a file, the file has `mdbridge_version` only. A file with
both entries counts as MDATK's (MDATK must have written it last, since MDBridge never writes
`mdatk_version`); MDBridge's `project show` says `Written by  MDATK 0.1.4.1, saved ...` or
`Written by  MDBridge 0.1.0, saved ...`.

The files MDBridge stamps (the others MDATK writes are MDATK's own or not yet written by MDBridge):

| File | MDBridge writes | MDATK's writer |
|---|---|---|
| project file `<name>.mdatk.toml` (settings part) | `mdbridge_version` after `format_version` | `projectfile.project_text` (`saved_version`) |
| parameter log `MDATK_params_log.toml` | `mdbridge_version` after `format` | `projectfile.write_params_log` |
| cleaning marker `MDATK_cache/cleaned/<key>/MDATK_clean.json` | `"project": "MDBridge", "mdbridge_version"` | `cleaning/cpptraj.py` (line 332) |
| analysis cache (`MDBridge_cache.json`, `*.mdbridge.json`) | `"project": "MDBridge", "mdbridge_version"` (since milestone 2) | `io/cache.py` (its own `MDATK_cache.json`) |
| step-folder identity `MDATK_step.toml`, moved-run `superseded/.../manifest.toml` | not yet (MDBridge has no step-folder manifests or superseding yet; when it has, `mdbridge_version`) | `workflows/manifest.py`, `workflows/supersede.py` |

## What MDATK should do

In each format: read `mdbridge_version` as an entry about the file, never as a setting (no "unknown key"
warning, not kept among the settings, not passed to `--set` or the GUI bindings).

1. **`config.py` `Project.from_dict`** (line 586): add it to the meta keys.

   ```python
   for meta_key in ("format", "format_version", "mdatk_version", "mdbridge_version", "saved", "log", "log_file"):
       data.pop(meta_key, None)
   ```

   Without this MDATK 0.1.4.1 says `project: 1 unknown key kept and saved back unchanged (from a newer
   MDATK, or misspelt?): mdbridge_version` for every project MDBridge saved, and writes the entry back at the
   end of the file's top-level keys (v0.0.4.1 says `project: ignoring unknown key 'mdbridge_version'` and drops it).
   `FILE_VERSION` stays MDATK's: a file MDBridge wrote has no `mdatk_version`, so `saved_version` writes
   MDATK's own `__version__`, which is right (an MDBridge version is no MDATK version and must not be
   compared with one).

2. **`projectfile.py` `read`** (line 477): pop it with the other meta entries (or leave it to
   `from_dict` as `mdatk_version` is left; either way it must not reach `_from_plain`).

3. **`projectfile.py` `project_text` / `saved_version`** (lines 308 ... 322): the save writes MDATK's own
   `mdatk_version` as now. For the `mdbridge_version` it read, see *Saving* below.

4. **`projectfile.py` `write_params_log`** (line 613): unchanged (`mdatk_version`). Opening a parameter log
   MDBridge wrote (`format = "mdatk-params-log"`, `mdbridge_version`) goes through `read`, whose
   `parameters` table has no meta entries: nothing to do beyond 1 and 2. A tool that shows a log's version
   (a future `project show`) should show which program wrote it, as MDBridge does.

5. **`gui/projectui.py`** (line 138): `FILE_VERSION` travels with the project as now; nothing for
   `mdbridge_version` (it is not kept on the project), unless *Saving* (b) is chosen below.

6. **`workflows/manifest.py`** (`read_identity`, line 235; `_IDENTITY_DOCS`, line 64) and
   **`workflows/supersede.py`** (`WRITTEN_BY`, line 309; `_manifest`, line 326): when MDBridge writes
   identity files and run manifests they will carry `mdbridge_version` in place of `mdatk_version`. MDATK
   reads these as plain data and matches folders by `format`, `node`, `tool`, `title` and `folder_tag`, so
   reading works already; add `"mdbridge_version"` to `WRITTEN_BY` (with the doc "The MDBridge version that
   wrote them.") so that a run moved aside by MDATK out of a folder MDBridge wrote keeps who wrote it, and
   show either version where the version is shown.

7. **`io/cache.py`** and **`cleaning/cpptraj.py`**: MDATK reads the cleaning marker for its `key` only
   (line 303) and reads its own cache only (`MDATK_cache.json`; MDBridge's is `MDBridge_cache.json`):
   nothing to do. A marker MDBridge wrote says `"project": "MDBridge"`; the cleaned files are reused by
   either program as before.

8. **Tests**: a project file and a parameter log with `mdbridge_version` (and none with `mdatk_version`)
   open without a warning and save with MDATK's `mdatk_version`; a file with both opens as MDATK's.

## Saving a file MDBridge wrote

MDATK writes its `mdatk_version` (as now). For the `mdbridge_version` it read, D17 as recorded in
docs/specs/m9-plan.md says MDATK should "keep it on save". Two ways:

- (a) **keep it**: the file then has both entries; `mdatk_version` says that MDATK wrote it last (MDBridge
  reads it so) and `mdbridge_version` that MDBridge wrote it before. MDATK needs to carry the value from
  `from_dict` to `project_text` (as `FILE_VERSION` is carried) and write it after `mdatk_version` with the
  comment `MDBridge version that last wrote this file before MDATK.`
- (b) **replace it**: MDATK writes its own `mdatk_version` and drops `mdbridge_version`, as MDBridge drops
  `mdatk_version` when it saves an MDATK file. The two programs then behave the same way: a file says which
  program wrote it last, and nothing else.

Recommended: (b), for the symmetry and because a stale `mdbridge_version` next to a newer `mdatk_version`
says little (an open question to the owner: see m9-status, D17). MDBridge reads either.
