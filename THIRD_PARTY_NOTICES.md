# Third-party software in MDBridge builds

MDBridge itself is all rights reserved (see `LICENSE`). Its builds contain the following
third-party software, each under its own licence; the licence texts are in the `licenses` directory of
a build (`share/doc/mdbridge/licenses` in the AppImage and on Linux, `licenses` next to the
programs on Windows).

| Component | Version | Licence | Use | Source |
|---|---|---|---|---|
| Qt (Core, Gui, Svg, Widgets; the platform plugins; the image-format plugins JPEG, GIF, ICO and SVG) | 6.11 | LGPL v3 (`LGPL-3.0.txt`, which builds on `GPL-3.0.txt`) | user interface, figure drawing (raster, SVG with Qt Svg, PDF), JPEG figures; shared libraries you may replace | https://download.qt.io/official_releases/qt/ |
| libjpeg-turbo (inside Qt's JPEG image-format plugin) | 3.2.0 | IJG licence and BSD-3-Clause (`libjpeg-turbo-LICENSE.txt`). This software is based in part on the work of the Independent JPEG Group | reading and writing JPEG images (charts and previews as `.jpg`), part of Qt's plugin | https://libjpeg-turbo.org |
| toml++ | 3.4.0 | MIT (`tomlplusplus-LICENSE.txt`) | reading project files (compiled in) | https://github.com/marzer/tomlplusplus |
| CLI11 | 2.7.2 | BSD-3-Clause (`CLI11-LICENSE.txt`) | command line parsing (compiled in) | https://github.com/CLIUtils/CLI11 |
| Vulkan-Headers | 1.4.363 | Apache 2.0 or MIT (`Vulkan-Headers-*.txt`) | Vulkan API declarations (compiled in) | https://github.com/KhronosGroup/Vulkan-Headers |
| FFmpeg (libavcodec, libavformat, libavutil, libswscale) | 9.0.2 | LGPL v2.1 or later (`FFmpeg-LGPL-2.1.txt`, `FFmpeg-LICENSE.txt`; source: `FFmpeg-SOURCE-OFFER.txt`) | encoding videos (MP4); shared libraries you may replace, built without GPL or non-free parts (`FFmpeg-BUILDINFO.txt`) | https://ffmpeg.org |
| SVT-AV1 | 4.1.0 | BSD 3-Clause Clear (`SVT-AV1-LICENSE.txt`), parts BSD-2-Clause (`SVT-AV1-LICENSE-BSD2.txt`), Alliance for Open Media Patent License 1.0 (`SVT-AV1-PATENTS.txt`); contains fastfeat (BSD-3-Clause, `SVT-AV1-fastfeat-LICENSE.txt`) and, in the Linux build, safestringlib (MIT, `SVT-AV1-safestringlib-LICENSE.txt`) | the AV1 video encoder FFmpeg uses (shared library) | https://gitlab.com/AOMediaCodec/SVT-AV1 |
| zlib | 1.3.1 | zlib licence (`zlib-LICENSE.txt`) | reading gzip-compressed density maps, compressing and reading the analysis cache's `.npz` archives (compiled in) | https://github.com/madler/zlib |
| CPython (algorithms only) | 3.13 | Python Software Foundation License 2 (`Python-LICENSE.txt`) | textwrap and str.splitlines rules in `src/core/text.cpp`, the json.loads scanner in `src/core/json.cpp`, fnmatch / glob pattern handling in `src/core/atom_selection.cpp` and `src/io/cif.cpp`, ported to C++ (compiled in) | https://github.com/python/cpython |
| NumPy (interpolation, linspace, searchsorted and summation routines only) | 2.5.5 | BSD-3-Clause (`numpy-LICENSE.txt`) | `numpy.interp` ported to C++ in `src/io/external.cpp`, `numpy.linspace` and `searchsorted` in `src/render/core/colormap.cpp`, the pairwise summation of float32 / float64 arrays (`loops_utils.h.src`) in `src/core/include/mdbridge/core/detail/numpy_sum.hpp`, used by `src/io/mrc.cpp`, `src/numerics/ndimage.cpp`, `src/numerics/least_squares.cpp`, the density fit `src/chem/density_fit.cpp` and the analyses (`src/analysis/spatial.cpp`, `rmsd.cpp`, `rmsd_qcp.cpp`, `energy.cpp`) (compiled in) | https://github.com/numpy/numpy |
| NumPy random (SeedSequence, PCG64, normal / uniform / integers, MT19937 with RandomState's permutation only) | 2.5.5 | BSD-3-Clause / NCSA (Kevin Sheppard), with PCG (Melissa O'Neill, MIT), the ziggurat method derived from Julia (MIT) and MT19937 (Copyright (C) 1997 - 2002, Makoto Matsumoto and Takuji Nishimura, BSD-3-Clause; Copyright (c) 2003-2005, Jean-Sebastien Roy, MIT) (`numpy-random-LICENSE.txt`, `numpy-LICENSE.txt`) | `numpy.random.default_rng` (SeedSequence, the PCG64 bit generator, `Generator.uniform`, `normal` with its ziggurat tables, `integers`) ported to C++ in `src/render/core/numpy_random.cpp` and `ziggurat_constants.inc`, for the seeded example data of the figure preview (`src/render/core/example.cpp`); `RandomState(0).permutation` (MT19937, legacy seeding, `random_interval`, the shuffle) in `src/numerics/least_squares.cpp`, the column order of SciPy's finite-difference groups (compiled in) | https://github.com/numpy/numpy |
| Matplotlib (colour handling, colour data, tick, autoscaling and figure layout algorithms only) | 3.11.2 | Matplotlib licence, PSF-style (`Matplotlib-LICENSE.txt`) | `to_rgba` / `to_hex` and the colormap classes (`ListedColormap`, `LinearSegmentedColormap`, `from_list`, `with_extremes`, `reversed`) ported to C++ in `src/render/core/color.cpp` and `colormap.cpp`; MaxNLocator / AutoLocator / FixedLocator, ScalarFormatter, axis limits with margins and the colour-bar limits ported to C++ in `src/render/core/ticks.cpp`; the font manager's font choice (`findfont` scoring and the default font lists) in `src/render/core/text.cpp`, FT2Font's per-glyph font fallback in `src/render/core/font.cpp`; the constrained layout (`_constrained_layout.py`, `_layoutgrid.py`), text layout, axis decorations, title placement, legends (`legend.py`, `offsetbox.py` packers, `_path.h` path / rectangle intersection) and colour-bar placement ported to C++ in `src/render/core/figure.cpp`, `figure_layout.cpp` and `display_list.cpp`; the named colours, default colour cycle and bundled colormaps in the generated `src/render/core/mpl_colors.inc` (compiled in). Copyright (c) 2012- Matplotlib Development Team; Copyright (c) 2002-2011 John D. Hunter. Changes: rewritten in C++ for scalar inputs, data converted to RGBA tables. The table includes the xkcd colour survey names (Randall Munroe, CC0 1.0), the CSS4 colour names (W3C), the Tableau 10 / 20 colours as distributed with Matplotlib, viridis, plasma, inferno, magma (Nathaniel J. Smith, Stefan van der Walt, CC0 1.0) and cividis (Jamie R. Nunez, Christopher R. Anderton, Ryan S. Renslow) | https://github.com/matplotlib/matplotlib |
| IBM Plex fonts (IBM Plex Serif Regular, Bold, Italic, Bold Italic; IBM Plex Math Regular; IBM Plex Mono Regular, Bold) | IBM Plex Serif 3.006 (release `@ibm/plex-serif@2.0.0`), IBM Plex Math 1.000 (`@ibm/plex-math@1.1.0`), IBM Plex Mono 2.005 (`@ibm/plex-mono@2.5.0`); the release files unmodified (`data/fonts`, checksums in `data/sources/fonts/README.md`) | SIL Open Font License 1.1 (`IBM-Plex-OFL-1.1.txt`) | the fonts of the interface, figures, charts and videos (Plex Serif; Plex Math for the glyphs it lacks; Plex Mono for sequence text and the interface's fixed-width text), compiled into the programs unmodified. Copyright © 2017 IBM Corp. with Reserved Font Name "Plex" | https://github.com/IBM/plex |
| ColorBrewer colour schemes (via Matplotlib) | as in Matplotlib 3.11.2 | Apache License 2.0 (`ColorBrewer-LICENSE.txt`) | the Set1-3, Pastel1-2, Dark2, Accent and Paired colormaps in `src/render/core/mpl_colors.inc` (compiled in). Copyright (c) 2002 Cynthia Brewer, Mark Harrower, and The Pennsylvania State University | https://colorbrewer2.org |
| SciPy (ndimage filtering and interpolation, the Powell and Brent minimisers, least_squares' trust region reflective method and finite differences, LSMR) | 1.18.1 | BSD-3-Clause (`scipy-LICENSE.txt`, with the ndimage package's own notice, Travis E. Oliphant's notice of the optimize module and the BSD licence of LSMR / LSQR: Copyright (C) 2010 David Fong and Michael Saunders; Copyright (c) 2006, Systems Optimization Laboratory) | `gaussian_filter1d` / `gaussian_filter` (modes "constant" and "reflect", one sigma per axis), `uniform_filter1d` (mode "constant"), order-1 `map_coordinates` (modes "nearest" and "constant") and order-1 `affine_transform` (mode "constant") of `scipy.ndimage` ported to C++ in `src/numerics/ndimage.cpp`, used by the molecular surface `src/render/molecule/surface.cpp`, the density shadow `src/render/molecule/density_shadow.cpp`, the software renderer `src/render/molecule/software.cpp` and the Vulkan renderer's halo weights `src/render/vulkan/scene_renderer.cpp`; `minimize(method="Powell")` with its Brent line search (`scipy/optimize/_optimize.py`) in `src/numerics/powell.cpp`; `least_squares(method="trf")` with its 2-point finite-difference Jacobian and column grouping (`scipy/optimize/_lsq/least_squares.py`, `trf.py`, `common.py`, `_numdiff.py`, `_group_columns.pyx`) in `src/numerics/least_squares.cpp`; `scipy.sparse.linalg.lsmr` in `src/numerics/lsmr.cpp` (compiled in) | https://github.com/scipy/scipy |
| ducc0 FFT (as SciPy vendors it for `scipy.fft`) | 0.40.0 (SciPy 1.18.1's `subprojects/duccfft`; `third_party/ducc0`, unmodified, SHA-256 in `third_party/ducc0/SHA256SUMS`) | BSD-3-Clause (`ducc0-LICENSE.txt`; the sources offer BSD-3-Clause or GPL-2.0-or-later, MDBridge takes BSD-3-Clause). Copyright (C) 2010-2026 Max-Planck-Society, Copyright (C) 2019 Peter Bell; authors Martin Reinecke, Peter Bell | the real 3-D FFTs `rfftn` / `irfftn` of `src/numerics/fft.cpp` (the density fit's FFT translation search) (compiled in) | https://gitlab.mpcdf.mpg.de/mtr/ducc |
| Lua | 5.4.9 (`third_party/lua`, the release unmodified, SHA-256 in `third_party/lua/SHA256SUMS`) | MIT (`lua-LICENSE.txt`). Copyright (C) 1994-2026 Lua.org, PUC-Rio | the interpreter that runs the workflow step generators (`src/workflow/lua`), with the base, string, table, math and utf8 libraries only (compiled in); `src/workflow/lua/patterns.cpp` is a port of `lstrlib.c`'s pattern matcher (same licence) | https://www.lua.org |
| IBM Plex Sans SemiBold, outlines of the letters R, N, A, d, o only | IBM Plex Sans 3.006 (release `@ibm/plex-sans@2.0.0`); the glyph outlines as artwork, no font file shipped (`packaging/art/rnado-glyphs.json`) | SIL Open Font License 1.1 (`IBM-Plex-OFL-1.1.txt`) | the RNAdo wordmark (`data/icons/rnado-wordmark*`, milestone 7 W3-F; see "RNAdo's icon and wordmark" below). Copyright © 2017 IBM Corp. with Reserved Font Name "Plex" | https://github.com/IBM/plex |
| chemfiles (XTC decompression only) | commit 920a1347 | BSD-3-Clause (`chemfiles-LICENSE.txt`) | XTC coordinate decompression ported to C++ in `src/io/gromacs.cpp` (compiled in) | https://github.com/chemfiles/chemfiles |
| xdrfile (via chemfiles' port) | as in chemfiles | BSD-2-Clause (`xdrfile-LICENSE.txt`) | the XTC decompression routines chemfiles took from xdrfile, in `src/io/gromacs.cpp` (compiled in) | https://github.com/chemfiles/chemfiles (src/files/XDRFile.cpp) |
| OpenMM (force-field data only) | 8.1.2 | MIT (`OpenMM-LICENSE.txt`) | residue and atom names with their elements in `src/core/include/mdbridge/core/detail/data_tables_independent.inc`, used by the selection macros, element and mass guessing and the PDB writer, and the amber14 residue templates (atom names, partial charges, Lennard-Jones parameters) in `src/analysis/energy_lj_tables.inc`, used by the energy analysis (compiled in); the same tables also use the wwPDB Chemical Component Dictionary (CC0) and CIAAW/IUPAC atomic weights, see `data/sources/ATTRIBUTION.md` | https://github.com/openmm/openmm |

**File formats.** The analysis cache writes `.npy` / `.npz` files as numpy reads them; MDBridge
implements the format from numpy's published description (`numpy.lib.format`, NEP 1) and the ZIP
application note, without numpy code, so no further notice applies.

**Chemistry data.** The structure builder's and the restraint dictionaries' tables compiled into
MDBridge (`src/chem/helix_tables.inc`, `src/chem/component_tables.inc`, `src/chem/triplex_tables.inc`)
come from the wwPDB Chemical Component Dictionary (the components A, C, G, U, 0A, 0C, 0G, 0U and the
N3-protonated cytidine CH), PDB entry 4JRD (Safaee et al. 2013) and PDB entries 3P22, 4PLX, 6SVS and
7JNH (Mitton-Fry et al. 2010, Brown et al. 2014, Ruszkowska et al. 2020, Torabi et al. 2021), all CC0
1.0 (no notice required; credited as a courtesy), and from the published A-RNA fibre coordinates of
Arnott, Hukins & Dover (1972), used as facts. `data/sources/ATTRIBUTION.md` lists every source with
its licence.

**RNAdo's icon and wordmark.** The wordmark's letters (`data/icons/rnado-wordmark*.svg` / `.png`)
are outlines of IBM Plex Sans SemiBold (IBM Plex Sans 3.006, IBM's release `@ibm/plex-sans@2.0.0`),
SIL Open Font License 1.1 (`IBM-Plex-OFL-1.1.txt`), Copyright © 2017 IBM Corp. with Reserved Font
Name "Plex". Only the outlines of the letters are used, as artwork; no font file is shipped. The
icon is drawn from MDBridge's own ideal A-form RNA model (`packaging/art/make_rnado_art.py`).

**Qt (LGPL v3).** MDBridge links Qt dynamically. The Qt libraries are separate files: in the
AppImage under `usr/lib` (`./MDBridge-*.AppImage --appimage-extract` unpacks them), on Windows next
to `mdbridge.exe`. You may replace them with your own build of the same Qt version. Qt's own
third-party components (e.g. ICU, HarfBuzz, FreeType, libpng, PCRE2, zlib) are listed with their
licences at https://doc.qt.io/qt-6/licenses-used-in-qt.html; libjpeg-turbo, in the JPEG plugin, is listed above. The corresponding source of the Qt
version in these builds (6.11.3) is
https://download.qt.io/official_releases/qt/6.11/6.11.3/single/qt-everywhere-src-6.11.3.tar.xz.

**FFmpeg (LGPL v2.1 or later).** MDBridge links FFmpeg's libraries dynamically. They are separate
files: in the AppImage under `usr/lib` (`libavcodec.so.*`, `libavformat.so.*`, `libavutil.so.*`,
`libswscale.so.*`, with SVT-AV1's `libSvtAv1Enc.so.*`), on Windows next to `mdbridge.exe`
(`avcodec-*.dll`, ..., `SvtAv1Enc.dll`); you may replace them with your own build of a compatible
FFmpeg version. They are an LGPL-only build (configured with `--disable-gpl --disable-nonfree
--disable-version3`; no x264, x265 or other GPL encoder), and MDBridge refuses to encode with
FFmpeg libraries that report a GPL or non-free configuration. The complete corresponding source
(FFmpeg 9.0.2 at commit 946fcce0, with MDBridge's build scripts; for Windows also vcpkg's ffmpeg
port and its patches) is attached to every MDBridge release as `ffmpeg-9.0.2-source.tar.xz` and
`ffmpeg-9.0.2-vcpkg-source.zip`; `FFmpeg-SOURCE-OFFER.txt` has the details. AV1 is royalty-free
(Alliance for Open Media patent licence, `SVT-AV1-PATENTS.txt`); MPEG-4 Part 2 (`mpeg4`, the
fallback encoder) is FFmpeg's own LGPL code.

**System libraries.** The Vulkan loader and graphics drivers belong to the user's system and are
not bundled. The AppImage carries libraries of its build system (Rocky Linux 9) that Qt needs and
not every Linux system has (XCB utilities, xkbcommon, ...), and fallback copies of the OpenGL / EGL
dispatch (libglvnd), X11, fontconfig and FreeType libraries, used only on systems without them.
All are separate shared libraries under permissive licences (MIT / X11 style, FreeType's FTL,
D-Bus under AFL 2.1) or the LGPL 2.1 (libsystemd, libgcrypt, needed by Qt's D-Bus support); their
licence texts are in `licenses/system`.

Unit-test tools (GoogleTest, BSD-3-Clause) and the test-only Vulkan driver of CI (Mesa's lavapipe,
MIT; on Windows MSYS2's build with the Khronos Vulkan loader and its runtime libraries, fetched by
`tools/get_lavapipe.py`) are used only to build and test MDBridge and are not part of any build.
MDBridge never needs an `ffmpeg` executable: videos are encoded by the bundled libraries above.
