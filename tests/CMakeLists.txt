set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)  # MSVC: the same runtime as MDBridge
FetchContent_MakeAvailable(googletest)
include(GoogleTest)
if(MDBRIDGE_BUILD_APP)
    # Qt Test, once, for every GUI test executable (mdbridge_gui_*_tests: label gui, offscreen platform)
    find_package(Qt6 REQUIRED COMPONENTS Test)
endif()

# core: project files read exactly as MDATK reads them (fixtures in data/, see data/README.md)
add_executable(mdbridge_core_tests
    core/test_atom_selection.cpp
    core/test_citations.cpp
    core/test_conda.cpp
    core/test_dataset.cpp
    core/test_hash.cpp
    core/test_json.cpp
    core/test_naming.cpp
    core/test_ntpath.cpp
    core/test_panels.cpp
    core/test_project_file.cpp
    core/test_project_document.cpp
    core/test_project_io.cpp
    core/test_progress.cpp
    core/test_project_model.cpp
    core/test_python.cpp
    core/test_rigid_transform.cpp
    core/test_selections.cpp
    core/test_step_log.cpp
    core/test_step_types.cpp
    core/test_text.cpp
    core/test_toml_writer.cpp
    core/test_topology.cpp)
target_link_libraries(mdbridge_core_tests PRIVATE mdbridge::core GTest::gtest_main)
target_compile_definitions(mdbridge_core_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")
mdbridge_target_warnings(mdbridge_core_tests)
gtest_discover_tests(mdbridge_core_tests DISCOVERY_MODE PRE_TEST)

# io: topologies, trajectories, PDB files and tables read and written as MDATK does
add_executable(mdbridge_io_tests
    io/amber_cases.hpp
    io/test_amber_files.cpp
    io/test_cif.cpp
    io/test_external.cpp
    io/test_loader.cpp
    io/test_mrc.cpp
    io/test_netcdf.cpp
    io/test_parm7.cpp
    io/test_pdb.cpp
    io/test_pdb_export.cpp
    io/test_trajectory.cpp)
target_include_directories(mdbridge_io_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")
target_link_libraries(mdbridge_io_tests PRIVATE mdbridge::io GTest::gtest_main)
target_compile_definitions(mdbridge_io_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data"
                           MDBRIDGE_SOURCE_DIR="${PROJECT_SOURCE_DIR}")  # data/sources/nbfix (the Amber helpers)
mdbridge_target_warnings(mdbridge_io_tests)
gtest_discover_tests(mdbridge_io_tests DISCOVERY_MODE PRE_TEST)

# chem: PDB hygiene, secondary structure (dot-bracket, builtin base pairs), annotation, SMILES,
# restraint dictionaries, the Watson-Crick helix builder and the density fit as MDATK computes them
add_executable(mdbridge_chem_tests chem/test_secstruct.cpp chem/test_reference_tables.cpp chem/test_pdbtools.cpp
    chem/test_pdbtools_mdatk.cpp chem/test_annotate.cpp chem/test_dictionaries.cpp chem/test_helix.cpp
    chem/test_density_fit.cpp chem/test_generator_api.cpp chem/test_mutate.cpp chem/test_builder.cpp
    chem/test_prep.cpp)
target_include_directories(mdbridge_chem_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")
target_link_libraries(mdbridge_chem_tests PRIVATE mdbridge::chem GTest::gtest_main)
target_compile_definitions(mdbridge_chem_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")
mdbridge_target_warnings(mdbridge_chem_tests)
gtest_discover_tests(mdbridge_chem_tests DISCOVERY_MODE PRE_TEST)


# numerics: the SciPy pieces of src/numerics (FFT, ndimage, Powell, least_squares, pairs) against
# SciPy 1.18.1 (data/numerics, tests/parity/make_numerics_cases.py)
add_executable(mdbridge_numerics_tests
    numerics/numerics_cases.hpp
    numerics/test_fft.cpp
    numerics/test_ndimage.cpp
    numerics/test_optimize.cpp
    numerics/test_pairs.cpp)
target_include_directories(mdbridge_numerics_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")
target_link_libraries(mdbridge_numerics_tests PRIVATE mdbridge::numerics GTest::gtest_main)
target_compile_definitions(mdbridge_numerics_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")
mdbridge_target_warnings(mdbridge_numerics_tests)
# the objectives round as the generator's Python does: no contraction into fused multiply-adds
if(MSVC)
    target_compile_options(mdbridge_numerics_tests PRIVATE /fp:precise)
else()
    target_compile_options(mdbridge_numerics_tests PRIVATE -ffp-contract=off)
endif()
gtest_discover_tests(mdbridge_numerics_tests DISCOVERY_MODE PRE_TEST)

# workflow/lua: the Lua host of the generators (milestone 7 W0-B; docs/specs/m7-plan.md 4.4, 4.5):
# sandbox, limits, errors with file and line, Value <-> Lua round trips, the same bytes under two
# string-hash seeds, the determinism lint; and the lint over the bundled generators (src/workflow/lua)
add_executable(mdbridge_lua_host_tests workflow/test_lua_host.cpp workflow/test_lua_lint.cpp)
target_link_libraries(mdbridge_lua_host_tests PRIVATE mdbridge::lua_host GTest::gtest_main)
mdbridge_target_warnings(mdbridge_lua_host_tests)
gtest_discover_tests(mdbridge_lua_host_tests DISCOVERY_MODE PRE_TEST)
add_test(NAME lua_lint_bundled_generators COMMAND mdbridge_lua_lint "${PROJECT_SOURCE_DIR}/src/workflow/lua")

# workflow: the plan engine (milestone 7 W1-A; docs/specs/m7-plan.md 4.3): the step context, graph
# edits, resolution, writing, master script, summary, templates and wizard plans with C++ stub
# generators, and every case of tests/data/workflow replayed through the engine (test_plan_cases.cpp)
# (and, since wave 2, each step type with a bundled Lua generator through that generator); the Amber
# step types and what they share (test_amber.cpp, milestone 7 W2-A)
add_executable(mdbridge_workflow_tests workflow/test_plan.cpp workflow/test_plan_cases.cpp workflow/test_amber.cpp
                                       workflow/test_plan_security.cpp
                                       workflow/test_restraints.cpp  # milestone 8 W0-B: WG-23, the pairs file
                                       workflow/test_amber_stages.cpp  # milestone 9 B1: the Amber MD stage model
                                       workflow/test_cluster_profiles.cpp workflow/cluster_test_support.hpp)  # C1: profiles
target_link_libraries(mdbridge_workflow_tests PRIVATE mdbridge::workflow mdbridge::lua_api GTest::gtest_main)
target_compile_definitions(mdbridge_workflow_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data"
                           MDBRIDGE_SOURCE_DIR="${PROJECT_SOURCE_DIR}")  # docs/NBFIX19.md (AM-06)
mdbridge_target_warnings(mdbridge_workflow_tests)
gtest_discover_tests(mdbridge_workflow_tests DISCOVERY_MODE PRE_TEST)

# workflow: the refinement and planning step types through their bundled Lua generators (milestone 7
# W2-D): MDATK's test_refine.py and the restraint-dicts tests of test_dictionaries.py, with a stand-in
# acedrg whose dictionaries the Qt-free commands program renames (`dict finish`, D3)
add_executable(mdbridge_workflow_refine_tests workflow/test_refine.cpp)
target_link_libraries(mdbridge_workflow_refine_tests PRIVATE mdbridge::lua_api mdbridge::workflow mdbridge::io
                      mdbridge::chem GTest::gtest_main)
target_compile_definitions(mdbridge_workflow_refine_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data"
                           MDBRIDGE_COMMANDS_CLI="$<TARGET_FILE:mdbridge_commands_cli>")
add_dependencies(mdbridge_workflow_refine_tests mdbridge_commands_cli)
mdbridge_target_warnings(mdbridge_workflow_refine_tests)
gtest_discover_tests(mdbridge_workflow_refine_tests DISCOVERY_MODE PRE_TEST)
# workflow: the GROMACS and VMD step types (milestone 7 W2-B; docs/specs/m7-plan.md 4.3): MDATK's tests of
# them, the helpers run with python3, the scripts checked with bash -n (their byte-for-byte cases run
# in mdbridge_workflow_tests)
add_executable(mdbridge_workflow_gromacs_vmd_tests workflow/test_gromacs_vmd.cpp)
target_link_libraries(mdbridge_workflow_gromacs_vmd_tests PRIVATE mdbridge::workflow mdbridge::lua_api GTest::gtest_main)
target_compile_definitions(mdbridge_workflow_gromacs_vmd_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")
mdbridge_target_warnings(mdbridge_workflow_gromacs_vmd_tests)
gtest_discover_tests(mdbridge_workflow_gromacs_vmd_tests DISCOVERY_MODE PRE_TEST)

# workflow: the runner of the plan's scripts (milestone 7 W1-C): MDATK's runner tests (test_projectfile.py),
# fake scripts that pass, fail, hang and leave programs running (WG-16), the scripts' environment, the
# checks before a run (WG-02, WG-13) with stub generators; Windows: the runner's message (D12)
add_executable(mdbridge_workflow_runner_tests workflow/test_runner.cpp)
target_link_libraries(mdbridge_workflow_runner_tests PRIVATE mdbridge::workflow GTest::gtest_main)
target_compile_definitions(mdbridge_workflow_runner_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")
mdbridge_target_warnings(mdbridge_workflow_runner_tests)
gtest_discover_tests(mdbridge_workflow_runner_tests DISCOVERY_MODE PRE_TEST)

# workflow: the Lua API of the generators and what it binds (milestone 7 W1-B; docs/specs/m7-plan.md 4.4,
# 4.5): rna.py's port, Python's formatting and the shell helpers, the Mg2+ texts, the helper scripts
# (tests/data/lua-api from tests/parity/make_lua_api_cases.py), the mdb.* functions, the sandbox's
# pattern limits and the registry of Lua steps; the defences of the sandbox (test_lua_security.cpp)
add_executable(mdbridge_lua_api_tests workflow/test_lua_api.cpp workflow/test_lua_security.cpp workflow/test_rna.cpp
    workflow/test_workflow_text.cpp)
target_include_directories(mdbridge_lua_api_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")
target_link_libraries(mdbridge_lua_api_tests PRIVATE mdbridge::lua_api mdbridge::workflow GTest::gtest_main)
target_compile_definitions(mdbridge_lua_api_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")
mdbridge_target_warnings(mdbridge_lua_api_tests)
gtest_discover_tests(mdbridge_lua_api_tests DISCOVERY_MODE PRE_TEST)

# workflow: user step types (milestone 7 W3-D; owner decision D8; DIFFERENCES US-01 ... US-05): one
# registry per project (security review finding 9), loading with D8's precedence and errors per file,
# the example step of docs/user-steps.md through the plan engine, the paths outside the project directory;
# the `workflow` commands with a project's user steps; the example passes the determinism lint
add_executable(mdbridge_user_steps_tests workflow/test_user_steps.cpp cli/test_user_step_commands.cpp)
target_include_directories(mdbridge_user_steps_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")
target_link_libraries(mdbridge_user_steps_tests PRIVATE mdbridge::lua_api mdbridge::workflow mdbridge::commands
                      GTest::gtest_main)
target_compile_definitions(mdbridge_user_steps_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data"
                           MDBRIDGE_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
mdbridge_target_warnings(mdbridge_user_steps_tests)
gtest_discover_tests(mdbridge_user_steps_tests DISCOVERY_MODE PRE_TEST)
add_test(NAME lua_lint_user_step_example COMMAND mdbridge_lua_lint "${PROJECT_SOURCE_DIR}/docs/user-steps")

# workflow: the modelling step types in Lua (milestone 7 W2-C: farfar2, farfar2-models, simrna, rnamake,
# structure-builder): MDATK's tests of them (test_workflows.py, test_builder.py's planner steps), every
# generated script through bash -n, the scripts run with stand-in programs (WG-07, WG-09, WG-19, WG-20,
# D6); their cases byte for byte are test_plan_cases.cpp's
add_executable(mdbridge_workflow_modelling_tests workflow/test_modelling.cpp)
target_link_libraries(mdbridge_workflow_modelling_tests PRIVATE mdbridge::lua_api mdbridge::workflow mdbridge::chem
                      mdbridge::io GTest::gtest_main)
target_compile_definitions(mdbridge_workflow_modelling_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")
mdbridge_target_warnings(mdbridge_workflow_modelling_tests)
gtest_discover_tests(mdbridge_workflow_modelling_tests DISCOVERY_MODE PRE_TEST)

# analysis: the framework (registry, instance ids, labels, cache keys, runner, common helpers) as
# MDATK computes it (data/analysis, tests/parity/make_analysis_framework_cases.py), the analyses
# against MDATK's runs (tests/parity/make_analysis_cases.py), MDATK's spatial helpers
# (data/analysis/spatial_extra_cases.json), the periodic pair search against MDAnalysis
# (data/analysis/distance_cases.json) and the optimal-superposition RMSD against MDAnalysis
# (data/analysis/rmsd_cases.json, docs/specs/m3-rmsd.md)
add_executable(mdbridge_analysis_tests
    analysis/test_basepairs.cpp
    analysis/test_contacts_hbonds.cpp
    analysis/test_energy.cpp
    analysis/test_framework.cpp
    analysis/test_improvements_analyses.cpp
    analysis/test_mg_stacking.cpp
    analysis/test_parallel.cpp
    analysis/test_periodic.cpp
    analysis/test_pipeline.cpp
    analysis/test_rmsd_analysis.cpp
    analysis/test_rmsd_qcp.cpp
    analysis/test_spatial.cpp
    analysis/test_structure.cpp)
target_include_directories(mdbridge_analysis_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")
target_link_libraries(mdbridge_analysis_tests PRIVATE mdbridge::analysis mdbridge::io GTest::gtest_main)
target_compile_definitions(mdbridge_analysis_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")
mdbridge_target_warnings(mdbridge_analysis_tests)
# the spatial tests compute their expected sums and products as numpy does: no fused multiply-adds
if(MSVC)
    set_source_files_properties(analysis/test_spatial.cpp analysis/test_periodic.cpp
                                PROPERTIES COMPILE_OPTIONS "/fp:precise")
else()
    set_source_files_properties(analysis/test_spatial.cpp analysis/test_periodic.cpp
                                PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
endif()
# every case twice: with the frame-parallel runner (4 threads, whatever the machine) and
# sequentially (MDBRIDGE_THREADS=1, tests named "<test>/threads1"); the numerics that do not go
# through the runner (spatial helpers, periodic pair search, QCP RMSD) only once
gtest_discover_tests(mdbridge_analysis_tests DISCOVERY_MODE PRE_TEST PROPERTIES ENVIRONMENT "MDBRIDGE_THREADS=4")
set(mdbridge_runner_free_suites
    Kabsch Linalg MinimumImageVectors NumpySum PairsWithin PairsWithinPeriodic UsableBox RmsdQcp)
list(TRANSFORM mdbridge_runner_free_suites APPEND ".*")
list(JOIN mdbridge_runner_free_suites ":" mdbridge_runner_free_filter)
gtest_discover_tests(mdbridge_analysis_tests DISCOVERY_MODE PRE_TEST TEST_SUFFIX "/threads1"
                     TEST_FILTER "-${mdbridge_runner_free_filter}"
                     PROPERTIES ENVIRONMENT "MDBRIDGE_THREADS=1")

# app/commands: MDATK's demo, init, info, list, clean, analyze, export-pdb, density info and workflow
# commands, run in-process against what MDATK printed and wrote (data/cli, tests/parity/cli_parity.py), the
# demo, cleaning, process runner and citations on their own (cli/test_cleaning.cpp), a project's
# citations with its plan (cli/test_citations.cpp, CIT-07), the workflow commands beyond the recorded
# cases (cli/test_workflow_commands.cpp), pdb prep (cli/test_pdb_prep.cpp), the amber commands on the
# cases of data/amber (cli/test_amber_commands.cpp, milestone 8), `cluster list / learn` on MDATK 0.1.4.1's
# record (cli/test_cluster_commands.cpp, milestone 9 C1); no Qt needed
add_executable(mdbridge_cli_tests cli/test_commands.cpp cli/test_cleaning.cpp cli/test_citations.cpp
                                  cli/test_workflow_commands.cpp
                                  cli/test_restraints_command.cpp  # milestone 8 W0-B: tests/data/restraints
                                  cli/test_pdb_prep.cpp cli/test_amber_commands.cpp
                                  cli/test_cluster_mode.cpp  # milestone 8 W1-D: cluster mode (WG-30 ... WG-32)
                                  cli/test_cluster_commands.cpp)  # milestone 9 C1: cluster list / learn
target_include_directories(mdbridge_cli_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")
target_link_libraries(mdbridge_cli_tests PRIVATE mdbridge::commands mdbridge::io mdbridge::workflow GTest::gtest_main)
target_compile_definitions(mdbridge_cli_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data"
                           MDBRIDGE_SOURCE_DIR="${PROJECT_SOURCE_DIR}")  # packaging/linux/AppRun (W3-A)
mdbridge_target_warnings(mdbridge_cli_tests)
gtest_discover_tests(mdbridge_cli_tests DISCOVERY_MODE PRE_TEST)

# milestone 8 W1-B (D9): the scripts with the real MD programs (AmberTools, GROMACS, cpptraj, tleap),
# cluster mode with them; every test skips without MDBRIDGE_TEST_AMBERHOME (and MDBRIDGE_TEST_GMX for
# the GROMACS parts): docs/BUILDING.md, Tests. Label md-tools (ctest -L md-tools); the on-demand CI job
# of the same name runs them.
add_executable(mdbridge_md_tools_tests cli/test_md_tools.cpp)
target_include_directories(mdbridge_md_tools_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")
target_link_libraries(mdbridge_md_tools_tests PRIVATE mdbridge::commands mdbridge::io mdbridge::workflow GTest::gtest_main)
target_compile_definitions(mdbridge_md_tools_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data"
                           MDBRIDGE_COMMANDS_CLI="$<TARGET_FILE:mdbridge_commands_cli>")
add_dependencies(mdbridge_md_tools_tests mdbridge_commands_cli)
mdbridge_target_warnings(mdbridge_md_tools_tests)
gtest_discover_tests(mdbridge_md_tools_tests DISCOVERY_MODE PRE_TEST PROPERTIES LABELS md-tools TIMEOUT 3600)

# render, charts and preview with a recording backend (the drawing is the Qt program's: cli_parity.py)
# and the interface's project data without Qt (src/app/commands/project_view.cpp)
add_executable(mdbridge_render_cli_tests cli/test_render_commands.cpp cli/test_project_view.cpp cli/test_demo_commands.cpp)
target_include_directories(mdbridge_render_cli_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")
target_link_libraries(mdbridge_render_cli_tests PRIVATE mdbridge::commands GTest::gtest_main)
target_compile_definitions(mdbridge_render_cli_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data"
                           MDBRIDGE_FONT_DIR="${PROJECT_SOURCE_DIR}/data/fonts")
mdbridge_target_warnings(mdbridge_render_cli_tests)
gtest_discover_tests(mdbridge_render_cli_tests DISCOVERY_MODE PRE_TEST)

# the same commands as a program, for tests/parity/cli_parity.py --mdbridge on builds without Qt
add_executable(mdbridge_commands_cli cli/commands_cli.cpp)
target_link_libraries(mdbridge_commands_cli PRIVATE mdbridge::commands)
mdbridge_target_warnings(mdbridge_commands_cli)

# render core (no Qt): colours, colormaps, chain palettes and themes (data/render/colors,
# tests/parity/make_color_cases.py); axis limits, ticks and tick labels (data/render/ticks,
# tests/parity/make_tick_cases.py); the bundled fonts and text metrics (data/render/text,
# tests/parity/make_text_cases.py; the fonts in data/fonts), against Matplotlib 3.11.2 and MDATK
add_executable(mdbridge_render_core_tests render/test_colors.cpp render/test_text.cpp render/test_ticks.cpp)
target_include_directories(mdbridge_render_core_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")
target_link_libraries(mdbridge_render_core_tests PRIVATE mdbridge::render_core mdbridge::core GTest::gtest_main)
target_compile_definitions(mdbridge_render_core_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data"
                           MDBRIDGE_FONT_DIR="${PROJECT_SOURCE_DIR}/data/fonts")
mdbridge_target_warnings(mdbridge_render_core_tests)
gtest_discover_tests(mdbridge_render_core_tests DISCOVERY_MODE PRE_TEST)

# render core: the figure framework (model, constrained layout, record writer, display list) on the
# chrome of MDATK's figures (data/render/figures, tests/parity/make_figure_cases.py); no Qt
add_executable(mdbridge_figure_tests render/test_figure.cpp)
target_include_directories(mdbridge_figure_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")
target_link_libraries(mdbridge_figure_tests PRIVATE mdbridge::render_core mdbridge::core GTest::gtest_main)
target_compile_definitions(mdbridge_figure_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data"
                           MDBRIDGE_FONT_DIR="${PROJECT_SOURCE_DIR}/data/fonts")
mdbridge_target_warnings(mdbridge_figure_tests)
gtest_discover_tests(mdbridge_figure_tests DISCOVERY_MODE PRE_TEST)

# render/panels: the figure's panels and build_figure against MDATK's figures (data/render/figures,
# tests/parity/make_figure_cases.py; figure_records.hpp reads the cases and their inputs); no Qt
add_executable(mdbridge_panel_tests render/test_plot_panels.cpp)
target_include_directories(mdbridge_panel_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")
target_link_libraries(mdbridge_panel_tests PRIVATE mdbridge::render_panels mdbridge::analysis mdbridge::core GTest::gtest_main)
target_compile_definitions(mdbridge_panel_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data"
                           MDBRIDGE_FONT_DIR="${PROJECT_SOURCE_DIR}/data/fonts")
mdbridge_target_warnings(mdbridge_panel_tests)
gtest_discover_tests(mdbridge_panel_tests DISCOVERY_MODE PRE_TEST)

# render/panels: the sequence and secondary-structure panels (counterparts of MDATK's
# tests/test_seqpanels.py; contents against data/render/figures, tests/parity/make_figure_cases.py); no Qt
add_executable(mdbridge_seqpanel_tests render/test_seqpanels.cpp)
target_include_directories(mdbridge_seqpanel_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")
target_link_libraries(mdbridge_seqpanel_tests PRIVATE mdbridge::render_panels mdbridge::analysis mdbridge::core GTest::gtest_main)
target_compile_definitions(mdbridge_seqpanel_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data"
                           MDBRIDGE_FONT_DIR="${PROJECT_SOURCE_DIR}/data/fonts")
mdbridge_target_warnings(mdbridge_seqpanel_tests)
gtest_discover_tests(mdbridge_seqpanel_tests DISCOVERY_MODE PRE_TEST)

# render/panels: the standalone charts against MDATK's render_charts (data/render/charts,
# tests/parity/make_chart_cases.py): paths, files, log, progress, warnings, figures; no Qt
add_executable(mdbridge_chart_tests render/test_charts.cpp)
target_include_directories(mdbridge_chart_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")
target_link_libraries(mdbridge_chart_tests PRIVATE mdbridge::render_panels mdbridge::analysis mdbridge::core GTest::gtest_main)
target_compile_definitions(mdbridge_chart_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data"
                           MDBRIDGE_FONT_DIR="${PROJECT_SOURCE_DIR}/data/fonts")
mdbridge_target_warnings(mdbridge_chart_tests)
gtest_discover_tests(mdbridge_chart_tests DISCOVERY_MODE PRE_TEST)

# render core: residue shading, orientation, the example dataset and numpy's PCG64 against MDATK and
# numpy (data/render/shading, tests/parity/make_shading_cases.py); no Qt
add_executable(mdbridge_shading_tests render/test_shading.cpp)
target_link_libraries(mdbridge_shading_tests PRIVATE mdbridge::render_core mdbridge::analysis mdbridge::core GTest::gtest_main)
target_compile_definitions(mdbridge_shading_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")
mdbridge_target_warnings(mdbridge_shading_tests)
gtest_discover_tests(mdbridge_shading_tests DISCOVERY_MODE PRE_TEST)

# render/molecule: the 3D representations' geometry (topology roles, styles, Gaussian surface,
# scene colours, the scipy filters) against MDATK (data/render/molecule_geometry,
# tests/parity/make_molecule_geometry_cases.py); no Qt
add_executable(mdbridge_molecule_tests render/test_molecule_geometry.cpp)
target_link_libraries(mdbridge_molecule_tests PRIVATE mdbridge::render_molecule mdbridge::core GTest::gtest_main)
target_compile_definitions(mdbridge_molecule_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")
mdbridge_target_warnings(mdbridge_molecule_tests)
gtest_discover_tests(mdbridge_molecule_tests DISCOVERY_MODE PRE_TEST)

# render/molecule: the software 3D renderer (counterparts of MDATK's tests/test_molecule_render.py;
# RGBA against MDATK's renders, data/render/molecule, tests/parity/make_molecule_cases.py); no Qt
add_executable(mdbridge_molecule_render_tests render/test_molecule_render.cpp)
target_link_libraries(mdbridge_molecule_render_tests PRIVATE mdbridge::render_molecule mdbridge::render_core
                      mdbridge::core GTest::gtest_main)
target_compile_definitions(mdbridge_molecule_render_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")
mdbridge_target_warnings(mdbridge_molecule_render_tests)
gtest_discover_tests(mdbridge_molecule_render_tests DISCOVERY_MODE PRE_TEST)

# render/panels: the structure view on the figure framework against MDATK's figures
# (data/render/figures, tests/parity/make_figure_cases.py): 2D trace, tags, legend, density shadow,
# 3D layer (software renderer); no Qt
add_executable(mdbridge_structure_panel_tests render/test_structure_panel.cpp)
target_include_directories(mdbridge_structure_panel_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")
target_link_libraries(mdbridge_structure_panel_tests PRIVATE mdbridge::render_panels mdbridge::analysis mdbridge::core
                      GTest::gtest_main)
target_compile_definitions(mdbridge_structure_panel_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data"
                           MDBRIDGE_FONT_DIR="${PROJECT_SOURCE_DIR}/data/fonts")
mdbridge_target_warnings(mdbridge_structure_panel_tests)
gtest_discover_tests(mdbridge_structure_panel_tests DISCOVERY_MODE PRE_TEST)

# render/molecule: the density shadow (project_density, shadow_rgba, anchored, scipy's
# affine_transform) against MDATK (data/render/density_shadow,
# tests/parity/make_density_shadow_cases.py); no Qt
add_executable(mdbridge_density_shadow_tests render/test_density_shadow.cpp)
target_link_libraries(mdbridge_density_shadow_tests PRIVATE mdbridge::render_molecule mdbridge::io mdbridge::core
                      GTest::gtest_main)
target_compile_definitions(mdbridge_density_shadow_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")
mdbridge_target_warnings(mdbridge_density_shadow_tests)
gtest_discover_tests(mdbridge_density_shadow_tests DISCOVERY_MODE PRE_TEST)

# render/video: MP4 encoding with the LGPL FFmpeg libraries (codec and quality map, LGPL-only check,
# encoded files checked by demuxing); the encoding tests skip in builds without FFmpeg. No Qt.
add_executable(mdbridge_video_tests render/test_video_encoder.cpp)
target_link_libraries(mdbridge_video_tests PRIVATE mdbridge::video GTest::gtest_main)
mdbridge_target_warnings(mdbridge_video_tests)
if(WIN32 AND MDBRIDGE_VIDEO_RUNTIME_FILES)  # the FFmpeg DLLs next to the test program
    add_custom_command(TARGET mdbridge_video_tests POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${MDBRIDGE_VIDEO_RUNTIME_FILES} $<TARGET_FILE_DIR:mdbridge_video_tests>
        VERBATIM)
endif()
gtest_discover_tests(mdbridge_video_tests DISCOVERY_MODE PRE_TEST)

# render/video: the frame loop (MDATK's render_video) with a test compositor: positions, order,
# threads, progress, cancellation, whole runs of data/render/cli's video cases through the encoder
# (tests/parity/make_render_cli_cases.py). No Qt.
add_executable(mdbridge_video_loop_tests render/test_video_loop.cpp)
target_include_directories(mdbridge_video_loop_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")
target_link_libraries(mdbridge_video_loop_tests PRIVATE mdbridge::video_loop mdbridge::commands mdbridge::analysis
                      mdbridge::core GTest::gtest_main)
target_compile_definitions(mdbridge_video_loop_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data"
                           MDBRIDGE_FONT_DIR="${PROJECT_SOURCE_DIR}/data/fonts")
mdbridge_target_warnings(mdbridge_video_loop_tests)
if(WIN32 AND MDBRIDGE_VIDEO_RUNTIME_FILES)  # the FFmpeg DLLs next to the test program
    add_custom_command(TARGET mdbridge_video_loop_tests POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${MDBRIDGE_VIDEO_RUNTIME_FILES} $<TARGET_FILE_DIR:mdbridge_video_loop_tests>
        VERBATIM)
endif()
gtest_discover_tests(mdbridge_video_loop_tests DISCOVERY_MODE PRE_TEST)

# render/vulkan: Vulkan without a window (loader, device, offscreen target and read-back, pipelines,
# pipeline cache) and the probe; no Qt. The GPU tests run on the machine's Vulkan 1.3 driver
# (lavapipe in CI) and skip without one, unless MDBRIDGE_REQUIRE_VULKAN=1 (tests/render/vulkan_harness.hpp)
add_executable(mdbridge_vulkan_tests render/test_vulkan_offscreen.cpp)
target_include_directories(mdbridge_vulkan_tests PRIVATE "${PROJECT_SOURCE_DIR}/src/render")  # shaders/spirv.hpp
target_link_libraries(mdbridge_vulkan_tests PRIVATE mdbridge::render_vulkan GTest::gtest_main)
mdbridge_target_warnings(mdbridge_vulkan_tests)
gtest_discover_tests(mdbridge_vulkan_tests DISCOVERY_MODE PRE_TEST PROPERTIES LABELS vulkan)

# render/vulkan: the molecule scene on the GPU against the software renderer (data/render/molecule:
# coverage IoU >= 0.99, SSIM >= 0.97), the GPU stage renderer and its renderer choice; no Qt. On
# lavapipe in CI (label vulkan); MDBRIDGE_VULKAN_BENCHMARK=1 prints frames/s
add_executable(mdbridge_vulkan_scene_tests render/test_vulkan_scene.cpp)
target_link_libraries(mdbridge_vulkan_scene_tests PRIVATE mdbridge::render_panels_vulkan mdbridge::render_core
                      mdbridge::core GTest::gtest_main)
target_compile_definitions(mdbridge_vulkan_scene_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")
mdbridge_target_warnings(mdbridge_vulkan_scene_tests)
gtest_discover_tests(mdbridge_vulkan_scene_tests DISCOVERY_MODE PRE_TEST PROPERTIES LABELS vulkan)

# the committed SPIR-V matches the shader sources (tools/compile_shaders.py)
add_test(NAME render.shaders_up_to_date
         COMMAND ${CMAKE_COMMAND} -DSHADER_DIR=${PROJECT_SOURCE_DIR}/src/render/shaders
                 -P ${PROJECT_SOURCE_DIR}/cmake/CheckShaders.cmake)

if(MDBRIDGE_BUILD_APP)
    add_executable(mdbridge_render_tests render/test_vulkan_probe.cpp)
    target_link_libraries(mdbridge_render_tests PRIVATE mdbridge::render Vulkan::Headers GTest::gtest_main)
    mdbridge_target_warnings(mdbridge_render_tests)
    gtest_discover_tests(mdbridge_render_tests DISCOVERY_MODE PRE_TEST)

    # the GUI's Vulkan 3D view drawing a molecule (GPU scene renderer on Qt's device); needs a
    # display with Vulkan (xvfb-run + lavapipe), skips without one
    add_executable(mdbridge_vulkan_window_tests render/test_vulkan_window.cpp)
    target_link_libraries(mdbridge_vulkan_window_tests PRIVATE mdbridge::render GTest::gtest)
    mdbridge_target_warnings(mdbridge_vulkan_window_tests)
    gtest_discover_tests(mdbridge_vulkan_window_tests DISCOVERY_MODE PRE_TEST)

    # the figure fonts in Qt: resources, registration, text drawn from outlines, the batch
    # application on the offscreen platform (no display needed)
    add_executable(mdbridge_text_qt_tests render/test_text_qt.cpp)
    target_link_libraries(mdbridge_text_qt_tests PRIVATE mdbridge::render GTest::gtest)
    mdbridge_target_warnings(mdbridge_text_qt_tests)
    gtest_discover_tests(mdbridge_text_qt_tests DISCOVERY_MODE PRE_TEST)

    # the figure framework's QPainter backends: raster images of exact size, SVG with text as text,
    # PDF pages of the figure's size, the frame loop's layers (offscreen platform)
    add_executable(mdbridge_figure_qt_tests render/test_figure_qt.cpp)
    target_link_libraries(mdbridge_figure_qt_tests PRIVATE mdbridge::render GTest::gtest)
    target_compile_definitions(mdbridge_figure_qt_tests PRIVATE MDBRIDGE_FONT_DIR="${PROJECT_SOURCE_DIR}/data/fonts")
    mdbridge_target_warnings(mdbridge_figure_qt_tests)
    gtest_discover_tests(mdbridge_figure_qt_tests DISCOVERY_MODE PRE_TEST)

    # the standalone charts' files from the Qt backend: every format MDATK's charts write, their
    # first bytes and sizes as MDATK's (data/render/charts), PostScript and TIFF (offscreen platform)
    add_executable(mdbridge_charts_qt_tests render/test_charts_qt.cpp)
    target_include_directories(mdbridge_charts_qt_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")
    target_link_libraries(mdbridge_charts_qt_tests PRIVATE mdbridge::render mdbridge::render_panels mdbridge::analysis GTest::gtest)
    target_compile_definitions(mdbridge_charts_qt_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data"
                               MDBRIDGE_FONT_DIR="${PROJECT_SOURCE_DIR}/data/fonts")
    mdbridge_target_warnings(mdbridge_charts_qt_tests)
    gtest_discover_tests(mdbridge_charts_qt_tests DISCOVERY_MODE PRE_TEST)

    # the video frame loop with the QPainter compositor: MDATK's full-run video (24 frames at
    # 320 x 180), frames identical for any thread count, decoded frames vs composed (PSNR)
    add_executable(mdbridge_video_qt_tests render/test_video_qt.cpp)
    target_include_directories(mdbridge_video_qt_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")
    target_link_libraries(mdbridge_video_qt_tests PRIVATE mdbridge::render mdbridge::commands mdbridge::analysis GTest::gtest)
    target_compile_definitions(mdbridge_video_qt_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data"
                               MDBRIDGE_FONT_DIR="${PROJECT_SOURCE_DIR}/data/fonts")
    mdbridge_target_warnings(mdbridge_video_qt_tests)
    if(WIN32 AND MDBRIDGE_VIDEO_RUNTIME_FILES)
        add_custom_command(TARGET mdbridge_video_qt_tests POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${MDBRIDGE_VIDEO_RUNTIME_FILES} $<TARGET_FILE_DIR:mdbridge_video_qt_tests>
            VERBATIM)
    endif()
    gtest_discover_tests(mdbridge_video_qt_tests DISCOVERY_MODE PRE_TEST)
endif()

if(MDBRIDGE_BUILD_APP)
    # The Qt Test programs' environment: the offscreen platform, and Qt's messages and Qt Test's
    # report on stdout / stderr. Without QT_FORCE_STDERR_LOGGING, Qt on Windows sends both to the
    # debugger (OutputDebugString) when the process has no console, as under the CI runner, and
    # ctest --output-on-failure showed nothing of a failing test.
    set(MDBRIDGE_QT_TEST_ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_FORCE_STDERR_LOGGING=1")

    # the main window driven by action scripts (tests/data/gui, format in tests/data/README.md "gui"):
    # saved files against MDATK's, screenshots to $MDBRIDGE_GUI_SCREENSHOTS (default
    # <build>/gui-screenshots; CI artifacts, never compared). Qt Test on the offscreen platform.
    add_executable(mdbridge_gui_tests gui/test_gui.cpp gui/gui_harness.cpp gui/gui_harness.hpp)
    set_target_properties(mdbridge_gui_tests PROPERTIES AUTOMOC ON)
    target_link_libraries(mdbridge_gui_tests PRIVATE mdbridge_app mdbridge::render_panels_vulkan Qt6::Test)
    target_compile_definitions(mdbridge_gui_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data"
                               MDBRIDGE_GUI_SCREENSHOT_DIR="${CMAKE_BINARY_DIR}/gui-screenshots")
    mdbridge_target_warnings(mdbridge_gui_tests)
    add_test(NAME gui.cases COMMAND mdbridge_gui_tests)
    set_tests_properties(gui.cases PROPERTIES LABELS gui ENVIRONMENT "${MDBRIDGE_QT_TEST_ENVIRONMENT}")

    # the figure canvas as layout editor and 3D view and the Layout & panels page (src/app/gui
    # preview_widget.cpp, pages/layout_page.cpp; milestone 5 W2-A): MDATK's canvas tests, one undo
    # step per drag, Esc, AP-20, the titles after a group rename
    add_executable(mdbridge_gui_canvas_tests gui/test_canvas.cpp)
    set_target_properties(mdbridge_gui_canvas_tests PROPERTIES AUTOMOC ON)
    target_link_libraries(mdbridge_gui_canvas_tests PRIVATE mdbridge_app mdbridge::analysis mdbridge::render_panels_vulkan Qt6::Test)
    target_compile_definitions(mdbridge_gui_canvas_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")
    mdbridge_target_warnings(mdbridge_gui_canvas_tests)
    add_test(NAME gui.canvas COMMAND mdbridge_gui_canvas_tests)
    set_tests_properties(gui.canvas PROPERTIES LABELS gui ENVIRONMENT "${MDBRIDGE_QT_TEST_ENVIRONMENT}")

    # the GUI's bound field widgets (src/app/gui/forms, milestone 5 W0-C): every field of the fixture
    # projects loaded and saved without an edit byte for byte, edits, undo / redo, AP-01 .. AP-05,
    # AP-15, the mouse wheel. Qt Test on the offscreen platform.
    add_executable(mdbridge_gui_forms_tests gui/test_forms.cpp)
    set_target_properties(mdbridge_gui_forms_tests PROPERTIES AUTOMOC ON)
    target_include_directories(mdbridge_gui_forms_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")
    target_link_libraries(mdbridge_gui_forms_tests PRIVATE mdbridge_app Qt6::Test)
    target_compile_definitions(mdbridge_gui_forms_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")
    mdbridge_target_warnings(mdbridge_gui_forms_tests)
    add_test(NAME gui.forms COMMAND mdbridge_gui_forms_tests)
    set_tests_properties(gui.forms PROPERTIES LABELS gui ENVIRONMENT "${MDBRIDGE_QT_TEST_ENVIRONMENT}")

    # the problems presentation (src/app/gui/problems, milestone 5 W1-D): every validate case's problem
    # on its field of a factory-built form with its location, page badges, jumps, checking as you type
    add_executable(mdbridge_gui_problems_tests gui/test_problems.cpp)
    set_target_properties(mdbridge_gui_problems_tests PROPERTIES AUTOMOC ON)
    target_include_directories(mdbridge_gui_problems_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")
    target_link_libraries(mdbridge_gui_problems_tests PRIVATE mdbridge_app Qt6::Test)
    target_compile_definitions(mdbridge_gui_problems_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")
    mdbridge_target_warnings(mdbridge_gui_problems_tests)
    add_test(NAME gui.problems COMMAND mdbridge_gui_problems_tests)
    set_tests_properties(gui.problems PROPERTIES LABELS gui ENVIRONMENT "${MDBRIDGE_QT_TEST_ENVIRONMENT}")

    # the settings pages Structure view and Outputs (src/app/gui/pages, milestone 5 W1-C): MDATK's
    # representation editor and mouse-wheel tests, the rotation sliders, chart format boxes (AP-04),
    # density buttons (D2), sections and revealField, a screenshot of each page. Qt Test, offscreen.
    add_executable(mdbridge_gui_pages_tests gui/test_pages.cpp gui/gui_harness.cpp gui/gui_harness.hpp)
    set_target_properties(mdbridge_gui_pages_tests PROPERTIES AUTOMOC ON)
    target_link_libraries(mdbridge_gui_pages_tests PRIVATE mdbridge_app mdbridge::render_panels_vulkan Qt6::Test)
    target_compile_definitions(mdbridge_gui_pages_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data"
                               MDBRIDGE_GUI_SCREENSHOT_DIR="${CMAKE_BINARY_DIR}/gui-screenshots")
    mdbridge_target_warnings(mdbridge_gui_pages_tests)
    add_test(NAME gui.pages COMMAND mdbridge_gui_pages_tests)
    set_tests_properties(gui.pages PROPERTIES LABELS gui ENVIRONMENT "${MDBRIDGE_QT_TEST_ENVIRONMENT}")

    # the analysis window's shell (src/app/gui/main_window.*, milestone 5 W1-A): layout and shortcuts,
    # every menu action, AP-11 .. AP-14, recovery copies (D6), external changes, drag and drop,
    # screenshots of the window. Qt Test, offscreen.
    add_executable(mdbridge_gui_window_tests gui/test_window.cpp gui/gui_harness.cpp gui/gui_harness.hpp)
    set_target_properties(mdbridge_gui_window_tests PROPERTIES AUTOMOC ON)
    target_link_libraries(mdbridge_gui_window_tests PRIVATE mdbridge_app mdbridge::commands mdbridge::render_panels_vulkan
                          Qt6::Test)
    target_compile_definitions(mdbridge_gui_window_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data"
                               MDBRIDGE_GUI_SCREENSHOT_DIR="${CMAKE_BINARY_DIR}/gui-screenshots")
    mdbridge_target_warnings(mdbridge_gui_window_tests)
    add_test(NAME gui.window COMMAND mdbridge_gui_window_tests)
    set_tests_properties(gui.window PROPERTIES LABELS gui ENVIRONMENT "${MDBRIDGE_QT_TEST_ENVIRONMENT}" TIMEOUT 900)
    # high-DPI (D10): the pages fit the side bar with nothing cut off, every focusable widget is named
    # and the canvas draws at 150 % and 200 % (Qt's scale factor); screenshots window-<page>-150.png ...
    foreach(scale 150 200)
        math(EXPR scale_whole "${scale} / 100")
        math(EXPR scale_part "${scale} % 100")
        add_test(NAME gui.window.scale${scale}
                 COMMAND mdbridge_gui_window_tests pagesFitTheSideBar everyFocusableWidgetIsNamed tabOrderVisitsEveryField
                         screenshots)
        set_tests_properties(gui.window.scale${scale} PROPERTIES LABELS gui TIMEOUT 600
                             ENVIRONMENT "${MDBRIDGE_QT_TEST_ENVIRONMENT};QT_SCALE_FACTOR=${scale_whole}.${scale_part}")
    endforeach()

    # the window's jobs and desktop actions (src/app/gui/actions, milestone 5 W2-B): Render, Render still,
    # Export PDBs, Re-render, Inspect system, Run cleaning, Centre on model, Open output directory / video,
    # Cancel and closing during a render (AP-14), the demo rendered from the window (needs FFmpeg for
    # the video parts), screenshots of the result dialogs, the density fit's Global search / Refine
    # and its Cancel (milestone 6 W3-A). Qt Test, offscreen.
    add_executable(mdbridge_gui_actions_tests gui/test_actions.cpp gui/gui_harness.cpp gui/gui_harness.hpp)
    set_target_properties(mdbridge_gui_actions_tests PROPERTIES AUTOMOC ON)
    target_link_libraries(mdbridge_gui_actions_tests PRIVATE mdbridge_app mdbridge::commands mdbridge::io mdbridge::numerics mdbridge::video
                          mdbridge::render_panels mdbridge::render_panels_vulkan Qt6::Test)
    target_compile_definitions(mdbridge_gui_actions_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data"
                               MDBRIDGE_GUI_SCREENSHOT_DIR="${CMAKE_BINARY_DIR}/gui-screenshots")
    mdbridge_target_warnings(mdbridge_gui_actions_tests)
    add_test(NAME gui.actions COMMAND mdbridge_gui_actions_tests)
    set_tests_properties(gui.actions PROPERTIES LABELS gui ENVIRONMENT "${MDBRIDGE_QT_TEST_ENVIRONMENT}" TIMEOUT 1200)

    # the settings pages Input & cleaning, Residue groups and Analyses (src/app/gui/pages, milestone 5
    # W1-B): MDATK's sections and fields, the group drop-downs, group renames, Groups from chains
    # (D15), reveal; a screenshot of each page (artifacts). Qt Test, offscreen.
    add_executable(mdbridge_gui_group_pages_tests gui/test_group_pages.cpp gui/gui_harness.cpp gui/gui_harness.hpp
                   gui/page_host.cpp gui/page_host.hpp)
    set_target_properties(mdbridge_gui_group_pages_tests PROPERTIES AUTOMOC ON)
    target_link_libraries(mdbridge_gui_group_pages_tests PRIVATE mdbridge_app mdbridge::render_panels_vulkan Qt6::Test)
    target_compile_definitions(mdbridge_gui_group_pages_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data"
                               MDBRIDGE_GUI_SCREENSHOT_DIR="${CMAKE_BINARY_DIR}/gui-screenshots")
    mdbridge_target_warnings(mdbridge_gui_group_pages_tests)
    add_test(NAME gui.group_pages COMMAND mdbridge_gui_group_pages_tests)
    set_tests_properties(gui.group_pages PROPERTIES LABELS gui ENVIRONMENT "${MDBRIDGE_QT_TEST_ENVIRONMENT}")

    # the PDB clean-up and structure builder windows (src/app/gui/tools, milestone 6 W3-B, D1): the
    # Workflow menu, the host interface, MDATK's two window tests, the files equal to the commands',
    # Cancel of a fit, closing during a build, names, Tab order, the forms fitting their column (also
    # at 150 % and 200 %), screenshots tools-*.png (artifacts). Qt Test, offscreen.
    add_executable(mdbridge_gui_tools_tests gui/test_tools.cpp gui/gui_harness.cpp gui/gui_harness.hpp)
    set_target_properties(mdbridge_gui_tools_tests PROPERTIES AUTOMOC ON)
    target_link_libraries(mdbridge_gui_tools_tests PRIVATE mdbridge_app mdbridge::commands mdbridge::chem mdbridge::io
                          mdbridge::render_panels_vulkan Qt6::Test)
    target_compile_definitions(mdbridge_gui_tools_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data"
                               MDBRIDGE_GUI_SCREENSHOT_DIR="${CMAKE_BINARY_DIR}/gui-screenshots")
    mdbridge_target_warnings(mdbridge_gui_tools_tests)
    add_test(NAME gui.tools COMMAND mdbridge_gui_tools_tests)
    set_tests_properties(gui.tools PROPERTIES LABELS gui ENVIRONMENT "${MDBRIDGE_QT_TEST_ENVIRONMENT}" TIMEOUT 900)
    foreach(scale 150 200)
        math(EXPR scale_whole "${scale} / 100")
        math(EXPR scale_part "${scale} % 100")
        add_test(NAME gui.tools.scale${scale}
                 COMMAND mdbridge_gui_tools_tests everyControlIsNamedAndReachable formsFitTheirColumn screenshots)
        set_tests_properties(gui.tools.scale${scale} PROPERTIES LABELS gui TIMEOUT 600
                             ENVIRONMENT "${MDBRIDGE_QT_TEST_ENVIRONMENT};QT_SCALE_FACTOR=${scale_whole}.${scale_part}")
    endforeach()

    # the Settings window and its Clusters page (src/app/gui/settings, milestone 9 C1, D16): the pages, RNAdo's
    # Settings… and Cluster profiles…, MDATK 0.1.4.1's tests/test_cluster_gui.py, screenshots settings-*.png.
    # Qt Test, offscreen.
    add_executable(mdbridge_gui_settings_tests gui/test_settings.cpp)
    set_target_properties(mdbridge_gui_settings_tests PROPERTIES AUTOMOC ON)
    target_link_libraries(mdbridge_gui_settings_tests PRIVATE mdbridge_app mdbridge::render_panels_vulkan Qt6::Test)
    target_compile_definitions(mdbridge_gui_settings_tests PRIVATE MDBRIDGE_GUI_SCREENSHOT_DIR="${CMAKE_BINARY_DIR}/gui-screenshots")
    mdbridge_target_warnings(mdbridge_gui_settings_tests)
    add_test(NAME gui.settings COMMAND mdbridge_gui_settings_tests)
    set_tests_properties(gui.settings PROPERTIES LABELS gui ENVIRONMENT "${MDBRIDGE_QT_TEST_ENVIRONMENT}")

    # RNAdo, the workflow planner and main window (src/app/rnado, milestone 7 W3-A, milestone 9 wave R):
    # the window, the host (runs with their confirmation, the output log's step marks, Cancel, closing
    # during a run), the output log panel (Step, Last run, bounded under 10^6 lines and `seq 1
    # 1000000`), the analysis window as its module (one document, Save, Analyse…, recovery copies), a
    # second program on the same project file, Use the plan's files, and what `mdbridge gui` / `rnado` /
    # `gui --analysis` (and on Windows mdbridge-gui.exe) start. Qt Test, offscreen.
    add_executable(mdbridge_gui_rnado_tests gui/test_rnado.cpp)
    set_target_properties(mdbridge_gui_rnado_tests PROPERTIES AUTOMOC ON)
    target_include_directories(mdbridge_gui_rnado_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/core")
    target_link_libraries(mdbridge_gui_rnado_tests PRIVATE mdbridge_app mdbridge::render_panels_vulkan Qt6::Test)
    target_compile_definitions(mdbridge_gui_rnado_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data"
                               MDBRIDGE_GUI_SCREENSHOT_DIR="${CMAKE_BINARY_DIR}/gui-screenshots"
                               MDBRIDGE_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
                               MDBRIDGE_PROGRAM="$<TARGET_FILE:mdbridge>")
    add_dependencies(mdbridge_gui_rnado_tests mdbridge)
    if(WIN32)
        target_compile_definitions(mdbridge_gui_rnado_tests PRIVATE MDBRIDGE_GUI_PROGRAM="$<TARGET_FILE:mdbridge-gui>")
        add_dependencies(mdbridge_gui_rnado_tests mdbridge-gui)
    endif()
    mdbridge_target_warnings(mdbridge_gui_rnado_tests)
    add_test(NAME gui.rnado COMMAND mdbridge_gui_rnado_tests)
    set_tests_properties(gui.rnado PROPERTIES LABELS gui ENVIRONMENT "${MDBRIDGE_QT_TEST_ENVIRONMENT}" TIMEOUT 900)
    foreach(scale 150 200)
        math(EXPR scale_whole "${scale} / 100")
        math(EXPR scale_part "${scale} % 100")
        add_test(NAME gui.rnado.scale${scale} COMMAND mdbridge_gui_rnado_tests layoutMenuAndShortcuts screenshots)
        set_tests_properties(gui.rnado.scale${scale} PROPERTIES LABELS gui TIMEOUT 600
                             ENVIRONMENT "${MDBRIDGE_QT_TEST_ENVIRONMENT};QT_SCALE_FACTOR=${scale_whole}.${scale_part}")
    endforeach()

    # the Project Planner (src/app/gui/workflow/planner, milestone 7 W3-B) hosted through tools::Host:
    # the recorded planner cases (tests/data/gui/workflow/planner_*), undo, the keyboard, layouts at 100,
    # 150 and 200 % (gui.planner.scale150 / scale200) and screenshots (artifacts). Qt Test, offscreen.
    add_executable(mdbridge_gui_planner_tests gui/test_planner.cpp gui/gui_harness.cpp gui/gui_harness.hpp)
    set_target_properties(mdbridge_gui_planner_tests PROPERTIES AUTOMOC ON)
    target_link_libraries(mdbridge_gui_planner_tests PRIVATE mdbridge_app mdbridge::render_panels_vulkan Qt6::Network Qt6::Test)
    target_compile_definitions(mdbridge_gui_planner_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data"
                               MDBRIDGE_GUI_SCREENSHOT_DIR="${CMAKE_BINARY_DIR}/gui-screenshots")
    mdbridge_target_warnings(mdbridge_gui_planner_tests)
    add_test(NAME gui.planner COMMAND mdbridge_gui_planner_tests)
    set_tests_properties(gui.planner PROPERTIES LABELS gui ENVIRONMENT "${MDBRIDGE_QT_TEST_ENVIRONMENT}" TIMEOUT 900)
    foreach(scale 150 200)
        math(EXPR scale_whole "${scale} / 100")
        math(EXPR scale_part "${scale} % 100")
        add_test(NAME gui.planner.scale${scale}
                 COMMAND mdbridge_gui_planner_tests everyControlIsNamedAndReachable boxesAndBarsFit screenshots)
        set_tests_properties(gui.planner.scale${scale} PROPERTIES LABELS gui TIMEOUT 600
                             ENVIRONMENT "${MDBRIDGE_QT_TEST_ENVIRONMENT};QT_SCALE_FACTOR=${scale_whole}.${scale_part}")
    endforeach()

    # the script wizard (src/app/gui/workflow/wizard, milestone 7 W3-C) hosted through tools::Host:
    # MDATK's two wizard tests replayed from tests/data/gui/workflow, every step type's form, preview
    # and written files equal to the plan engine's cases, the record editor, undo, the preview off the
    # interface thread, PubChem steps written as jobs, names and Tab, the pages fitting the window (also
    # at 150 % and 200 %), screenshots wizard-*.png (artifacts). Qt Test, offscreen.
    add_executable(mdbridge_gui_wizard_tests gui/test_wizard.cpp gui/gui_harness.cpp gui/gui_harness.hpp)
    set_target_properties(mdbridge_gui_wizard_tests PROPERTIES AUTOMOC ON)
    target_link_libraries(mdbridge_gui_wizard_tests PRIVATE mdbridge_app mdbridge::lua_api mdbridge::render_panels_vulkan Qt6::Test)
    target_compile_definitions(mdbridge_gui_wizard_tests PRIVATE MDBRIDGE_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data"
                               MDBRIDGE_GUI_SCREENSHOT_DIR="${CMAKE_BINARY_DIR}/gui-screenshots")
    mdbridge_target_warnings(mdbridge_gui_wizard_tests)
    add_test(NAME gui.wizard COMMAND mdbridge_gui_wizard_tests)
    set_tests_properties(gui.wizard PROPERTIES LABELS gui ENVIRONMENT "${MDBRIDGE_QT_TEST_ENVIRONMENT}" TIMEOUT 900)
    foreach(scale 150 200)
        math(EXPR scale_whole "${scale} / 100")
        math(EXPR scale_part "${scale} % 100")
        add_test(NAME gui.wizard.scale${scale}
                 COMMAND mdbridge_gui_wizard_tests everyControlIsNamedAndReachable pagesFitTheWindow screenshots)
        set_tests_properties(gui.wizard.scale${scale} PROPERTIES LABELS gui TIMEOUT 600
                             ENVIRONMENT "${MDBRIDGE_QT_TEST_ENVIRONMENT};QT_SCALE_FACTOR=${scale_whole}.${scale_part}")
    endforeach()

    # the interface's job runner and log view (src/app/gui/jobs; Qt Test, offscreen platform): job
    # texts, one job at a time, progress throttle, cancel paths, failures, close-while-running
    # (AP-14), a bounded batched log that keeps the event loop responsive under 10^6 lines
    add_executable(mdbridge_gui_jobs_tests gui/test_jobs.cpp)
    set_target_properties(mdbridge_gui_jobs_tests PROPERTIES AUTOMOC ON)
    target_link_libraries(mdbridge_gui_jobs_tests PRIVATE mdbridge_app Qt6::Test)
    mdbridge_target_warnings(mdbridge_gui_jobs_tests)
    add_test(NAME gui.jobs COMMAND mdbridge_gui_jobs_tests)
    set_tests_properties(gui.jobs PROPERTIES LABELS gui ENVIRONMENT "${MDBRIDGE_QT_TEST_ENVIRONMENT}" TIMEOUT 600)

    # `mdbridge gui --script` (src/app/gui/script_runner.*), the action scripts of the smoke test of
    # finished builds: an edit saved as exactly one changed line, screenshots of every page, failing
    # actions and malformed scripts. Qt Test, offscreen.
    add_executable(mdbridge_gui_script_tests gui/test_script.cpp)
    set_target_properties(mdbridge_gui_script_tests PROPERTIES AUTOMOC ON)
    target_link_libraries(mdbridge_gui_script_tests PRIVATE mdbridge_app mdbridge::render_panels_vulkan Qt6::Test)
    mdbridge_target_warnings(mdbridge_gui_script_tests)
    add_test(NAME gui.script COMMAND mdbridge_gui_script_tests)
    set_tests_properties(gui.script PROPERTIES LABELS gui ENVIRONMENT "${MDBRIDGE_QT_TEST_ENVIRONMENT}" TIMEOUT 600)

    # user step types in the interface (milestone 7 W3-D; DIFFERENCES US-03, US-04): the settings page
    # and the prompt about paths outside the project directory; a screenshot (artifact). Qt Test, offscreen.
    add_executable(mdbridge_gui_user_steps_tests gui/test_user_steps_gui.cpp)
    set_target_properties(mdbridge_gui_user_steps_tests PROPERTIES AUTOMOC ON)
    target_link_libraries(mdbridge_gui_user_steps_tests PRIVATE mdbridge_app mdbridge::lua_api Qt6::Test)
    target_compile_definitions(mdbridge_gui_user_steps_tests PRIVATE
                               MDBRIDGE_GUI_SCREENSHOT_DIR="${CMAKE_BINARY_DIR}/gui-screenshots")
    mdbridge_target_warnings(mdbridge_gui_user_steps_tests)
    add_test(NAME gui.user_steps COMMAND mdbridge_gui_user_steps_tests)
    set_tests_properties(gui.user_steps PROPERTIES LABELS gui ENVIRONMENT "${MDBRIDGE_QT_TEST_ENVIRONMENT}")
    if(WIN32 AND MDBRIDGE_VIDEO_RUNTIME_FILES)
        add_custom_command(TARGET mdbridge_gui_user_steps_tests POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${MDBRIDGE_VIDEO_RUNTIME_FILES}
                    $<TARGET_FILE_DIR:mdbridge_gui_user_steps_tests>
            VERBATIM)
    endif()

    # every GUI test program links mdbridge_app, which links the video encoder: the FFmpeg DLLs next to it
    if(WIN32 AND MDBRIDGE_VIDEO_RUNTIME_FILES)
        foreach(gui_test mdbridge_gui_tests mdbridge_gui_forms_tests mdbridge_gui_problems_tests mdbridge_gui_pages_tests mdbridge_gui_rnado_tests
                         mdbridge_gui_window_tests mdbridge_gui_group_pages_tests mdbridge_gui_jobs_tests
                         mdbridge_gui_script_tests mdbridge_gui_tools_tests
                         mdbridge_gui_planner_tests
                         mdbridge_gui_wizard_tests mdbridge_gui_settings_tests)
            add_custom_command(TARGET ${gui_test} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different ${MDBRIDGE_VIDEO_RUNTIME_FILES} $<TARGET_FILE_DIR:${gui_test}>
                VERBATIM)
        endforeach()
    endif()
endif()
