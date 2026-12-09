# Licensing plan (not yet in effect)

MDBridge is all rights reserved until its licence is chosen (see `LICENSE`). MDATK, the Python
predecessor, stays GPL v3; its own code (same copyright holder) may be ported into MDBridge
freely, but no third-party GPL code may be copied or bundled.

## Intended licensing

Not adopted yet; it takes effect only after legal review and a formal change of `LICENSE`.

- **Non-commercial use:** free, under a standard source-available non-commercial licence
  (candidate: PolyForm Noncommercial 1.0.0) with a notice prohibiting biological-weapons use.
- **Commercial use:** a paid commercial licence (draft held by the author; to be reviewed by a
  lawyer). Licensor to be the author's LLC once formed, with the copyright assigned to it.

## Rules until then

1. **Copyright:** all code must be owned by the author. Outside contributions require a
   contributor licence agreement that permits relicensing.
2. **Resources:** no third-party or institutional resources (equipment, networks, funded time)
   go into MDBridge.
3. **Dependencies bundled in binaries must allow proprietary use** (permissive or LGPL):

   | Dependency | Licence | Rule | Used since |
   |---|---|---|---|
   | Qt 6 (Qt Svg and the image-format plugins since milestone 4: SVG and JPEG figures) | LGPL v3 | link dynamically; ship the licence and a source pointer | milestone 1 |
   | libjpeg-turbo 3.2.0 (inside Qt's JPEG plugin, as Qt ships it) | IJG licence + BSD-3-Clause | OK (licence in `packaging/licenses/libjpeg-turbo-LICENSE.txt`; the IJG acknowledgement in `THIRD_PARTY_NOTICES.md`) | milestone 4 (JPEG figures) |
   | toml++ | MIT | OK | milestone 1 |
   | CLI11 | BSD-3-Clause | OK | milestone 1 |
   | Vulkan-Headers | Apache 2.0 / MIT | OK (headers only; the Vulkan loader is the user's) | milestone 1 |
   | zlib | zlib licence (permissive) | OK | milestone 2 (density maps) |
   | chemfiles | BSD-3 | not used: dropped in milestone 2 for MDBridge's own readers (its XTC decompression is ported, below) | - |
   | Eigen | MPL 2.0 | OK | planned |
   | nanoflann | BSD-2 | OK | planned |
   | FFmpeg (libavcodec, libavformat, libavutil, libswscale) | LGPL v2.1+ | own LGPL-only build (`packaging/ffmpeg`: `--disable-gpl --disable-nonfree --disable-version3`, no x264 / x265 or other GPL parts), linked dynamically, shipped with its licence and the corresponding source on each release; the GPL / non-free check runs at configure time (`cmake/FindFFmpegLGPL.cmake`) and at run time | milestone 4 (video) |
   | SVT-AV1 | BSD 3-Clause Clear + AOM Patent License 1.0 | OK (the AV1 encoder; shared library) | milestone 4 (video) |
   | IBM Plex Serif, Plex Math, Plex Mono (IBM's releases `@ibm/plex-serif@2.0.0`, `@ibm/plex-math@1.1.0`, `@ibm/plex-mono@2.5.0`) | SIL Open Font License 1.1 (permissive; modified fonts must not use the reserved name "Plex"; may be bundled and embedded) | OK (unmodified, compiled in; licence in `packaging/licenses/IBM-Plex-OFL-1.1.txt`; replaced the DejaVu fonts of milestone 4) | milestone 5 (interface and figures) |
   | ducc0 FFT 0.40.0, as SciPy 1.18.1 vendors it (`third_party/ducc0`, pinned by SHA-256 and checked at configure time; `tools/vendor_ducc0.py`) | BSD-3-Clause (offered as BSD-3-Clause or GPL-2.0-or-later; MDBridge takes BSD-3-Clause) | OK (compiled in, unmodified; licence in `packaging/licenses/ducc0-LICENSE.txt`; owner decision D3 of milestone 6) | milestone 6 (density fit) |
   | Lua 5.4.9 (PUC-Rio's release, `third_party/lua`, pinned by SHA-256 and checked at configure time; `tools/vendor_lua.py`) | MIT | OK (compiled in as C++, unmodified; only the core and the base, string, table, math and utf8 libraries; licence in `packaging/licenses/lua-LICENSE.txt`; owner decision D1 of milestone 7; `src/workflow/lua/patterns.cpp` ports the pattern matcher of its `lstrlib.c` under the same licence, DIFFERENCES LUA-03) | milestone 7 (workflow generators) |
   | IBM Plex Sans SemiBold, the outlines of five letters (`@ibm/plex-sans@2.0.0`) | SIL Open Font License 1.1 | OK (outlines used as artwork in the RNAdo wordmark; no font file shipped; see the paragraph on RNAdo's wordmark below) | milestone 7 (W3-F) |
   | Python, NumPy, SciPy | PSF / BSD-3 | not bundled: no Python interpreter is embedded (the interim plan of `docs/ARCHITECTURE.md` was not needed); what MDBridge uses of NumPy and SciPy is ported (rows below) or vendored (ducc0, above). Scripts MDBridge writes that run Python use the user's own `python3` (`docs/specs/m7-plan.md` 4.6) | - |
   | MDAnalysis | LGPL | not bundled: its behaviour is reimplemented without its code (clean room, below); the parity jobs run it only to record expected data | - |
   | Barnaba | GPL v3 | never bundled; replaced by MDBridge's own base-pair annotation | - |

   Code ported from permissive projects keeps its notice in the source file, in
   `THIRD_PARTY_NOTICES.md` and in `packaging/licenses/`:

   | Source | Licence | Ported into | Since |
   |---|---|---|---|
   | NumPy | BSD-3 | `numpy.interp` (`src/io/external.cpp`), `numpy.linspace` and `searchsorted` (`src/render/core/colormap.cpp`, milestone 4), pairwise summation of float32 / float64 arrays (`src/core/include/mdbridge/core/detail/numpy_sum.hpp`, used by `src/io/mrc.cpp` and the analyses (`src/analysis/spatial.cpp`, `rmsd.cpp`, `rmsd_qcp.cpp`, `energy.cpp`), `src/numerics/ndimage.cpp`, `src/numerics/least_squares.cpp` and the density fit `src/chem/density_fit.cpp`) | milestone 2 (summation shared since milestone 3) |
   | NumPy 2.5.5 `numpy.random` | BSD-3 / NCSA; PCG (MIT); ziggurat from Julia (MIT); MT19937 (BSD-3, Matsumoto and Nishimura; MIT, Jean-Sebastien Roy) | SeedSequence, PCG64, `Generator.uniform` / `normal` / `integers` and the ziggurat tables (`src/render/core/numpy_random.cpp`, `ziggurat_constants.inc`; `packaging/licenses/numpy-random-LICENSE.txt`); MT19937 with `RandomState`'s legacy seeding and `permutation` (`src/numerics/least_squares.cpp`: the column order of SciPy's finite-difference groups) | milestone 4 (MT19937: milestone 6) |
   | SciPy 1.18.1 | BSD-3 (and the ndimage package's BSD-style notice; the optimize module's notice by Travis E. Oliphant; LSMR / LSQR's BSD licence, Fong and Saunders, Systems Optimization Laboratory) | `scipy.ndimage` Gaussian filter (modes "constant" and "reflect", one sigma per axis), `uniform_filter1d` (mode "constant"), order-1 interpolation (modes "nearest" and "constant") and order-1 `affine_transform` (mode "constant") (`src/numerics/ndimage.cpp`, moved from `src/render/molecule` in milestone 6; used by the molecular surface `src/render/molecule/surface.cpp`, the density shadow `src/render/molecule/density_shadow.cpp`, the software renderer `src/render/molecule/software.cpp` and the Vulkan renderer's halo weights `src/render/vulkan/scene_renderer.cpp`); `minimize(method="Powell")` and Brent's line search (`src/numerics/powell.cpp`), `least_squares(method="trf")` with its finite-difference Jacobian and column groups (`src/numerics/least_squares.cpp`) and `lsmr` (`src/numerics/lsmr.cpp`) (milestone 6, owner decision D4) | milestone 4 (ndimage), milestone 6 (optimize) |
   | CPython | PSF 2 | textwrap / splitlines (`src/core/text.cpp`), json.loads scanner (`src/core/json.cpp`), fnmatch / glob (`src/core/atom_selection.cpp`, `src/io/cif.cpp`) | milestone 2 |
   | Matplotlib 3.11.2 | Matplotlib licence (PSF-style); its ColorBrewer schemes Apache 2.0 | `to_rgba` / `to_hex`, colormaps (`src/render/core/color.cpp`, `colormap.cpp`), tick locators and formatters, autoscaling and colour-bar limits (`src/render/core/ticks.cpp`), the font manager's font choice (`src/render/core/text.cpp`), the figure layout (constrained layout, text boxes, axis decorations, legends, colour-bar placement; `src/render/core/figure.cpp`, `figure_layout.cpp`, `display_list.cpp`) and the colour tables of `src/render/core/mpl_colors.inc` (`tools/gen_mpl_tables.py`; xkcd names and viridis family CC0, CSS4 names W3C) | milestone 4 |
   | chemfiles, based on xdrfile 1.1.4 | BSD-3, BSD-2 | XTC decompression (`src/io/gromacs.cpp`); xdrfile releases before 1.1.4 were LGPL and must not be used | milestone 2 |
   | OpenMM 8.1.2 force-field files | MIT | residue / atom names and elements in `src/core/include/mdbridge/core/detail/data_tables_independent.inc` (with the wwPDB CCD, CC0, and CIAAW atomic weights; `data/sources/ATTRIBUTION.md`); the amber14 residue templates' charges and Lennard-Jones parameters in `src/analysis/energy_lj_tables.inc` (energy analysis, since AN-25) | milestone 2 |

   Formats implemented from their published descriptions, without porting code (no notice
   needed): the TrueType / OpenType tables of the bundled fonts (`src/render/core/font.cpp`: cmap,
   glyf, hmtx, name, GDEF, GSUB ligatures, GPOS kerning) follow the OpenType specification, with the
   fixed-point rounding FreeType (FTL / GPL 2) and HarfBuzz (MIT) document for scaling, checked
   against Matplotlib's output (no FreeType or HarfBuzz code used); the `.npy` / `.npz` files of
   the analysis cache (`src/analysis/cache.cpp`) follow numpy's documented format
   (`numpy.lib.format`, NEP 1) and the ZIP application note; zlib does the compression.

   Published parameters and program names used by the workflow generators (milestone 7) are
   recorded as facts in `data/sources/amber`, `nbfix` and `mg` with their sources (rows in
   `data/sources/ATTRIBUTION.md`: the NBfix19 and 0BPh pair terms from the 2026 and 2023 articles'
   Supporting Information, the CP and TIP4P/2005 constants, the microMg / nanoMg sets, AmberTools'
   file names, the CHARMM22 ions TIP4P-D water loads, WG-22); no AmberTools or ParmEd file is copied. The microMg / nanoMg Mg²⁺
   parameter files of github.com/bio-phys state no licence: they are not copied; their numbers are
   recorded as facts with file and line, and the papers cited (owner's decision of 2026-11-28,
   `data/sources/mg/README.md`). The helper scripts the generated
   workflows carry (`src/workflow/helpers/`) are MDATK's own code, written byte for byte (one patched
   by WG-21 with MDATK 0.1.0's own text); so are the 16 bundled step generators
   (`src/workflow/lua/steps/*.lua`), ported from MDATK's Python. User step types (`.lua` files of a
   user or a project) are the user's; MDBridge runs them, it does not distribute them.

   MDBridge's icon (`data/icons/mdbridge.*`, milestone 9: a D/L chimeric duplex, MDBridge's own
   A-form model and its mirror image) is drawn by `packaging/art/make_mdbridge_icon.py`.
   RNAdo's wordmark (`data/icons/rnado-wordmark*`, milestone 7) is drawn by
   `packaging/art/make_rnado_art.py` from MDBridge's own A-form model (`mdbridge build helix`); the
   wordmark's letters are glyph outlines of IBM Plex Sans SemiBold (`@ibm/plex-sans@2.0.0`, SIL
   OFL 1.1, which allows its glyphs in artwork; no font file shipped; notice in
   `THIRD_PARTY_NOTICES.md`).

   MDAnalysis (LGPL) defines the behaviour MDBridge reproduces, but none of its code may be
   copied or translated: reimplement from observed behaviour or from behaviour-only descriptions
   written by someone else (clean room). Its data tables are not used either: residue, atom-name,
   element and mass tables are built from independent public sources (`data/sources/`), so
   MDBridge deliberately differs from MDAnalysis where those tables differ.

   Test-only tools are not bundled: GoogleTest (BSD-3); Mesa's lavapipe Vulkan driver (MIT), on
   Linux CI the distribution's package and on Windows CI MSYS2's build with the Khronos Vulkan
   loader (Apache 2.0) and the MSYS2 runtime libraries it needs (LLVM: Apache 2.0 with the LLVM
   exception; libstdc++ / libgcc with the GCC runtime exception; libiconv and gettext: LGPL; zlib,
   zstd, libxml2, libffi: permissive), fetched with their licence directories by
   `tools/get_lavapipe.py` (pinned by SHA-256) for the Vulkan tests only and never shipped; the
   `ffmpeg` / `ffprobe` executables of the parity and regenerate jobs (Ubuntu's package, which may
   be GPL) run MDATK's video and read metadata, and are never part of a build. External programs MDBridge writes scripts
   for (cpptraj, Amber, GROMACS, Rosetta, Phenix, Coot, ...) are not distributed with it and keep
   their own licences.
