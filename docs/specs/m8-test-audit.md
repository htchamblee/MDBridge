# Milestone 8: MDATK v0.0.4.1's tests and their MDBridge counterparts

The audit behind `docs/specs/m8-plan.md` section 3 (2026-11-30, MDBridge at d33ce9c): every test of
MDATK v0.0.4.1's suite (`tests/*.py`, 342 functions; parametrizations split where their status
differs) against MDBridge's C++ tests, parity generators and recorded cases, and `docs/DIFFERENCES.md`.
Three parts, by MDATK test file. Status: **covered** (a counterpart asserts the same behaviour),
**partial** (the unchecked assertion is named), **missing**, **different** (MDBridge deliberately
behaves otherwise, DIFFERENCES id, and tests its own behaviour), **n/a**. Milestone 8 is done when no
row is partial or missing (m8-plan section 6); the rows are updated as the work lands.

**State after wave 1 W1-B** (counted from the rows; the per-file count tables below are the audit's, at
d33ce9c): part 1, 112 covered, 8 different (W1-A: test_amber_build_cp_library_and_tip4p2005 became
different, WG-29); part 2, 115 covered, 18 different, 1 n/a; part 3, 109 covered, 2 different, 2 n/a.
No row is partial or missing. The 7 rows that needed real AmberTools, GROMACS, cpptraj or tleap
(test_workflow_integration's five, test_cleaning::test_real_cpptraj_strips_solvent,
test_builder::test_tleap_finds_no_close_contacts) are covered by tests/cli/test_md_tools.cpp (W1-B),
which skip without MDBRIDGE_TEST_AMBERHOME / MDBRIDGE_TEST_GMX and run in the on-demand CI job
`md-tools` (D9; checked locally with AmberTools 26.0 and GROMACS 2026.3, the job not yet run on CI).

## Milestone 8 parity audit, part 1: MDATK v0.0.4.1 tests and their MDBridge counterparts

Files audited: `tests/test_workflows.py`, `tests/test_pdbtools.py`, `tests/test_dictionaries.py`,
`tests/test_workflow_gui.py`, `tests/test_workflow_integration.py`, `tests/test_cleaning.py`,
`tests/test_cli.py` (MDATK at v0.0.4.1, read only).
MDBridge at d33ce9c. Read-only audit; nothing was changed in either repository.

Status: **covered** (a counterpart asserts the same behaviour), **partial** (the unchecked
assertion is named), **missing** (no counterpart), **different** (MDBridge deliberately differs,
DIFFERENCES id, and tests its own behaviour), **n/a** (does not apply). A test whose
parametrizations differ in status is split into one row per parameter. Paths are relative to
the repository root. "cli case X" means a case of `tests/parity/cli_parity.py` recorded in
`tests/data/cli/cli_cases.json` and replayed by `tests/cli/test_commands.cpp:Commands.MatchMdatk`
(stdout, stderr and written files compared with MDATK's).

### Counts

| File | functions | covered | partial | missing | different | n/a | instances (params expanded) |
|---|---|---|---|---|---|---|---|
| test_workflows.py | 39 | 31 | 4 | 1 | 3 | 0 | 45 (37 / 4 / 1 / 3) |
| test_pdbtools.py | 32 | 30 | 1 | 0 | 1 | 0 | 69 (67 / 1 / 0 / 1) |
| test_dictionaries.py | 25 | 18 | 4 | 0 | 3 | 0 | 70 (62 / 4 / 0 / 4) |
| test_workflow_gui.py | 5 | 3 | 1 | 1 | 0 | 0 | 5 (3 / 1 / 1 / 0) |
| test_workflow_integration.py | 4 | 0 | 0 | 4 | 0 | 0 | 5 (0 / 0 / 5 / 0) |
| test_cleaning.py | 4 | 3 | 0 | 1 | 0 | 0 | 4 (3 / 0 / 1 / 0) |
| test_cli.py | 3 | 2 | 1 | 0 | 0 | 0 | 3 (2 / 1 / 0 / 0) |
| **total** | **112** | **87** | **11** | **7** | **7** | **0** | **201 (174 / 11 / 8 / 8)** |

A function's status is the worst of its parameters (missing > partial > different > covered).

### tests/test_workflows.py (39)

| MDATK file::test | status | MDBridge counterpart (path:test) | note |
|---|---|---|---|
| test_workflows.py::test_naming_convention | covered | tests/core/test_naming.cpp:Naming.LikeMdatk; tests/workflow/test_plan.cpp:StepContext.NamingConvention | naming_cases.json (python_cases.py, MDATK's naming.py) holds every input of the test: file_name with/without stamp, sanitize_tag("eq_free"/"a b/c"), sanitize_project("my apt 1"/""), step_folder, parse_name |
| test_workflows.py::test_option_coercion_and_requirements | covered | tests/core/test_step_types.cpp:StepTypeCoerce.MatchesMdatk, StepTypeCoerce.Messages, StepTypeSchema.RequirementsMatchMdatk | coerce_cases.json (every option shape of the 16 types + synthetic options: range, float to int, optional "", bool "yes", unknown choice); requirements_cases.json includes tuple wants and True vs 1. Not the test's ad-hoc `Option(min=0,max=5)` but the same behaviours |
| test_workflows.py::test_normalise_defaults_bad_values_and_records | covered | tests/core/test_step_types.cpp:StepTypeNormalise.MatchesMdatk | normalise_cases.json per type: "empty" (amber-md default stage names), "bad values and unknown keys", "stages: mixed records" (bad maxcyc -> default), issues compared |
| test_workflows.py::test_sequence_and_dotbracket_parsing | covered | tests/workflow/test_rna.cpp:Rna.ParseSequenceAsMdatk, Rna.ParseDotbracketAsMdatk, Rna.ModelsAsMdatk, Rna.StemsAsMdatk | rna_cases.json (make_lua_api_cases.py): lower case, T->U, chain labels, FASTA headers with chain ids, GGXAC error, spacers, unbalanced / invalid dot-brackets, length mismatch, stems, ranges; equivalent inputs, not the test's literal strings; RNA-01..03 |
| test_workflows.py::test_fasta_and_secstruct_files | covered | tests/workflow/test_rna.cpp:Rna.ModelsAsMdatk; tests/workflow/test_modelling.cpp:Farfar2.FilesAndFlags | the model "GGCAC GUGCC" / "((((( )))))": fasta_text and secstruct_text equal MDATK's |
| test_workflows.py::test_fortran_float_format | covered | tests/workflow/test_workflow_text.cpp:WorkflowText.BaseHelpersAsMdatk | text_cases.json fortran_float (10.0, 0.002, 1e-6, 0.0, -300, 1e-5, 1.25e-5 ...); LUA-09 for non-finite |
| test_workflows.py::test_amber_stage_files_reproduce_the_reference_protocol | covered | tests/workflow/test_amber.cpp:AmberMdatkTests.StageFilesReproduceTheReferenceProtocol | USER_HEAT / USER_EQ_FREE / USER_MIN1 byte for byte through the generator (mask via posres_mask), ramp, MC barostat |
| test_workflows.py::test_amber_plan_chains_file_names | covered | tests/workflow/test_amber.cpp:AmberMdatkTests.PlanChainsFileNames; tests/workflow/test_plan.cpp:PlanResolve.AmberPlanChainsFileNames | |
| test_workflows.py::test_amber_build_files | different (D3, D9, WG-29) | tests/workflow/test_amber.cpp:AmberMdatkTests.AmberBuildFiles | D3: `"$MDBRIDGE" pdb clean` instead of the embedded pdbtools.py (asserts no pdbtools.py written instead of `def main(`); WG-29 (M8 W1-A): `"$MDBRIDGE" pdb prep` instead of prep.py (no prep.py, no python3 in the script); D9: split_types default. All other assertions (leap lines, ion order, dry leap, ParmEd lines, script order, port data) checked |
| test_workflows.py::test_amber_build_errors[rna_ff=ol3] | covered | tests/workflow/test_amber.cpp:AmberMdatkTests.AmberBuildErrors | |
| test_workflows.py::test_amber_build_errors[tip4pd+1264] | covered | tests/workflow/test_amber.cpp:AmberMdatkTests.AmberBuildErrors | |
| test_workflows.py::test_amber_build_errors[lrna_ranges=45-x] | covered | tests/workflow/test_amber.cpp:AmberMdatkTests.AmberBuildErrors | W0-F: the whole text "L ranges: cannot read residue range" is asserted |
| test_workflows.py::test_amber_build_warnings | different (D9) | tests/workflow/test_amber.cpp:AmberMdatkTests.AmberBuildWarnings | D9: the HO/HW note is a warning with split_types=false (default on); "below 10" and "TIP4P-D" warnings checked |
| test_workflows.py::test_mg_parameter_table_is_internally_consistent | covered | tests/workflow/test_workflow_text.cpp:WorkflowText.MgParameterTableIsInternallyConsistent, WorkflowText.MgTextsAsMdatk; tools/gen_workflow_tables.py | W0-F: the lambda-consistency and published-value checks recomputed on MDBridge's own table (src/workflow/tables.inc from data/sources/mg): one (lambda_sigma, lambda_eps) per set, their ranges, the confirmed and published values, micro OPC = micro SPC/E but for its source, rmin_half / eps_kcal, the TIP4P/2005 lambdas |
| test_workflows.py::test_amber_build_optimised_mg_files | different (D9) | tests/workflow/test_amber.cpp:AmberMdatkTests.AmberBuildOptimisedMgFiles | D9: frcmod also defines `MG`, 27+2+2 pair lines (L-type twins). `frc.isascii()` / `pm.isascii()` not asserted (only implied by the byte cases tool:amber-build:mg_model=* in test_plan_cases.cpp) |
| test_workflows.py::test_amber_build_optimised_mg_checks (5 params) | covered | tests/workflow/test_amber.cpp:AmberMdatkTests.AmberBuildOptimisedMgChecks | all five (setting, level, text) rows |
| test_workflows.py::test_gromacs_keeps_optimised_mg_pairs | covered | tests/workflow/test_gromacs_vmd.cpp:Gromacs.KeepsOptimisedMgPairs | the build is a stub registry giving mg_pairs=microMg; the real build's port data is AmberBuildOptimisedMgFiles |
| test_workflows.py::test_amber_md_checks | covered | tests/workflow/test_amber.cpp:AmberMdatkTests.AmberMdChecks | |
| test_workflows.py::test_amber_md_segments_and_engines | covered | tests/workflow/test_amber.cpp:AmberMdatkTests.AmberMdSegmentsAndEngines | |
| test_workflows.py::test_restraints_from_topology_and_generated_script | covered | tests/workflow/test_amber.cpp:AmberMdatkTests.RestraintsFromTopologyAndGeneratedScript, AmberRestraintsCore.RestraintsFromTopology; tests/cli/test_restraints_command.cpp:RestraintsCases.* (W0-B) | M8 W1-A (WG-28): the step writes a pairs file and runs `workflow restraints --pairs`; the test reads the step's pairs file back and writes the DISANG text from the topology as the command does, equal to the plan-time file, on every platform; MDATK's helper texts (WG-23) run by the generator on RNA / DNA / L-DNA fixtures and on every recorded pairs file (tests/data/restraints), their output compared with `workflow restraints --pairs` (WG-23, WG-24, D7) |
| test_workflows.py::test_prep_pdb_script | covered | tests/chem/test_prep.cpp:PrepPdb.MdatkTestPrepPdbScript, PrepPdb.EveryCaseAsMdatkPreparesIt; tests/cli/test_pdb_prep.cpp:PdbPrepCommand.EveryCaseAsMdatkRunsIt | milestone 8 W0-C: `prepare()` runs as `chem::prepareForTleap` / `mdbridge pdb prep` on MDATK's PDB (kept atom names, 3 TER + END, rG renamed, the five stats) and on every case of tests/data/chem/prep_cases.json (make_prep_cases.py: MDATK's prepare() and main(), WG-25 patched in) |
| test_workflows.py::test_farfar2_files_and_flags | covered | tests/workflow/test_modelling.cpp:Farfar2.FilesAndFlags | |
| test_workflows.py::test_farfar2_models_script_runs_with_fake_rosetta | covered | tests/workflow/test_modelling.cpp:Farfar2Models.ScriptRunsWithFakeRosetta | plus WG-09 (earlier models removed) |
| test_workflows.py::test_simrna_files | covered | tests/workflow/test_modelling.cpp:SimRna.Files | plus MO-02 |
| test_workflows.py::test_rnamake_commands | covered | tests/workflow/test_modelling.cpp:Rnamake.Commands | plus MO-02 |
| test_workflows.py::test_gromacs_mdp_scripts_and_checks | covered | tests/workflow/test_gromacs_vmd.cpp:Gromacs.MdpScriptsAndChecks | the acpype/OPC part uses a stub build with nbfix facts |
| test_workflows.py::test_amber2gmx_pair_transfer | covered | tests/workflow/test_gromacs_vmd.cpp:GromacsHelpers.Amber2gmxPairTransfer | MDATK's assertions run with python3 on the written convert.py (WG-27, M8 W1-A: ConvertWithoutParmedGivesAdvice) |
| test_workflows.py::test_gmx_posre_insertion | covered | tests/workflow/test_gromacs_vmd.cpp:GromacsHelpers.GmxPosreInsertion | on the written posre.py (WG-21 also PosreRestrainsLDna; WG-26, M8 W1-A: the .itp names MDBridge, CH and the L-nucleotides restrained) |
| test_workflows.py::test_vmd_script_uses_groups | covered | tests/workflow/test_gromacs_vmd.cpp:Vmd.ScriptUsesGroups, Vmd.ResidueSelectionsOfGroups | `residue_selection("1-12, 20, A:30-40")` differs deliberately: chain qualifier kept (GV-02, MDATK 0.0.10), tested in ResidueSelectionsOfGroups |
| test_workflows.py::test_connect_validation_and_order | covered | tests/workflow/test_plan.cpp:PlanGraph.ConnectValidationAndOrder | |
| test_workflows.py::test_plan_collisions_cycles_and_unknown_tools | covered | tests/workflow/test_plan.cpp:PlanResolve.CollisionsCyclesAndUnknownTools | "same folder" -> "same directory" (TERM-01) |
| test_workflows.py::test_plan_write_master_summary_and_stamp | covered | tests/workflow/test_plan.cpp:PlanWrite.MasterSummaryAndStamp; tests/workflow/test_plan_cases.cpp case template:amber | stub generators + fake clock; the real generators' amber template written byte for byte in the case |
| test_workflows.py::test_all_generated_scripts_pass_bash_syntax_check | covered | tests/workflow/test_plan_cases.cpp:WorkflowCases.MatchesMdatk (case template:farfar2-amber:bash-syntax-check, mdatk_test recorded); GromacsVmd.GeneratedScriptsPassSyntaxChecks; ModellingScripts.EveryGeneratedScriptPassesBashSyntaxCheck; RefineCases.EveryGeneratedScriptPassesTheSyntaxChecks | issues and written files equal MDATK's, every .sh `bash -n`; this plan's .py files are byte-equal to MDATK's (D4) rather than py_compiled in that case |
| test_workflows.py::test_workflow_saved_in_project | covered | tests/workflow/test_plan.cpp:PlanGraph.WorkflowSavedInProject | |
| test_workflows.py::test_cli_workflow | covered | tests/cli/test_workflow_commands.cpp:WorkflowCommandsMdatk.test_cli_workflow | WC-01: the hint names `mdbridge workflow tools` |
| test_workflows.py::test_mg_pairs_cover_cp_types_and_warn | covered | tests/workflow/test_amber.cpp:AmberMdatkTests.MgPairsCoverCpTypesAndWarn | plus AM-03 |
| test_workflows.py::test_amber_build_cp_library_and_tip4p2005 | different (WG-29) | tests/workflow/test_amber.cpp:AmberMdatkTests.CpLibraryAndTip4p2005 | M8 W1-A: the script runs `"$MDBRIDGE" amber cp-lib` / `amber tip4p2005` (asserted in order, no helper files written) instead of compiling the helpers; the commands' output is AmberCommands.MatchMdatk's (W0-D) |
| test_workflows.py::test_cp_retype_helper_on_ambertools | covered | tests/io/test_amber_files.cpp:AmberToolsFiles.CpRetypeHelperOnAmberTools (MDATK's assertions on `amber cp-lib`'s io function), AmberHelpers.MatchMdatk (cp_retype's `main` on synthetic AmberTools files, tests/data/amber) | M8 W0-D: as MDATK's, skipped without AmberTools (MDBRIDGE_TEST_AMBERHOME or MDATK_TEST_AMBERHOME); run locally on AmberTools 26's files (byte-identical to the helper's); the AmberTools job (W1-B) runs it |
| test_workflows.py::test_amber_1264_with_cp_library_and_two_pass_ranges | covered | tests/workflow/test_amber.cpp:AmberMdatkTests.Amber1264WithCpLibraryAndTwoPassRanges; tests/io/test_amber_files.cpp:AmberHelpers.PolTableAsMdatk | M8 W0-D: MDATK's `pol_table` input and 11 more (tests/data/amber pol_table) against `amber::cp::polTable`; polfile line, two-pass `--no-detect`, no cpptraj resource checked |
| test_workflows.py::test_builder_and_cryoem_templates_write_valid_plans | covered | tests/workflow/test_modelling.cpp:Templates.BuilderAndCryoemRefineWriteValidPlans | W0-F: both templates in one plan with a built L helix GGCAUC (CCD names) as the model and a map simulated from it at 6 Å: no errors, >= 7 scripts, a .dist and a .secstruct written, every script `bash -n` |
| test_workflows.py::test_lrna_force_field_fixes_are_automatic | covered | tests/workflow/test_amber.cpp:AmberMdatkTests.LrnaForceFieldFixesAreAutomatic | |

### tests/test_pdbtools.py (32)

All in tests/chem/test_pdbtools_mdatk.cpp (suite PdbToolsMdatk, one TEST per MDATK test, same names) unless named.

| MDATK file::test | status | MDBridge counterpart (path:test) | note |
|---|---|---|---|
| test_pdbtools.py::test_chiral_volume_convention | covered | PdbToolsMdatk.test_chiral_volume_convention | |
| test_pdbtools.py::test_sugar_chirality_d_and_mirrored (A, C, G, U) | covered | PdbToolsMdatk.test_sugar_chirality_d_and_mirrored | loop over ACGU |
| test_pdbtools.py::test_sugar_chirality_missing_atoms_and_tie | covered | PdbToolsMdatk.test_sugar_chirality_missing_atoms_and_tie | |
| test_pdbtools.py::test_assign_chirality_detection_override_and_fallback | covered | PdbToolsMdatk.test_assign_chirality_detection_override_and_fallback | |
| test_pdbtools.py::test_parse_ranges | covered | PdbToolsMdatk.test_parse_ranges | plus CH-15 |
| test_pdbtools.py::test_parse_residue_name (24 params) | covered | PdbToolsMdatk.test_parse_residue_name | all 24 rows |
| test_pdbtools.py::test_scheme_name (8 params) | covered | PdbToolsMdatk.test_scheme_name | all 8 rows x 4 schemes |
| test_pdbtools.py::test_scheme_name_unknown | covered | PdbToolsMdatk.test_scheme_name_unknown | |
| test_pdbtools.py::test_convert_names_all_schemes_and_round_trip | covered | PdbToolsMdatk.test_convert_names_all_schemes_and_round_trip | |
| test_pdbtools.py::test_convert_names_mirrored_plain_names_and_terminal_mismatch | covered | PdbToolsMdatk.test_convert_names_mirrored_plain_names_and_terminal_mismatch | |
| test_pdbtools.py::test_to_lrna_renames_only_ranges_and_keeps_terminals | covered | PdbToolsMdatk.test_to_lrna_renames_only_ranges_and_keeps_terminals | |
| test_pdbtools.py::test_chimerax_repair | covered | PdbToolsMdatk.test_chimerax_repair | W0-F: all three coordinates of the shifted and the ragged line, and the fixture check (every damaged ATOM/TER line has ':' in column 22) |
| test_pdbtools.py::test_writer_columns_alignment_and_elements | covered | PdbToolsMdatk.test_writer_columns_alignment_and_elements | |
| test_pdbtools.py::test_models_header_trailer_and_anisou | covered | PdbToolsMdatk.test_models_header_trailer_and_anisou | CH-13: a missing file is a filesystem error (PdbSource::file), a path given as text a PdbError |
| test_pdbtools.py::test_record_policy | covered | PdbToolsMdatk.test_record_policy | |
| test_pdbtools.py::test_conect_strip_and_remap | covered | PdbToolsMdatk.test_conect_strip_and_remap | plus CH-04 |
| test_pdbtools.py::test_restore_chains_from_reference | covered | PdbToolsMdatk.test_restore_chains_from_reference | |
| test_pdbtools.py::test_restore_chains_mismatch_errors | covered | PdbToolsMdatk.test_restore_chains_mismatch_errors | |
| test_pdbtools.py::test_restore_chains_from_list_and_alphabetical | covered | PdbToolsMdatk.test_restore_chains_from_list_and_alphabetical | |
| test_pdbtools.py::test_split_and_combine_chains | covered | PdbToolsMdatk.test_split_and_combine_chains | plus CH-03 |
| test_pdbtools.py::test_order_chains | covered | PdbToolsMdatk.test_order_chains | |
| test_pdbtools.py::test_renumber_residues (5 params) | covered | PdbToolsMdatk.test_renumber_residues | all 5 option sets; plus CH-01 |
| test_pdbtools.py::test_seqres_records_and_placement | covered | PdbToolsMdatk.test_seqres_records_and_placement | |
| test_pdbtools.py::test_fasta | covered | PdbToolsMdatk.test_fasta | |
| test_pdbtools.py::test_clean_end_to_end_from_path | covered | PdbToolsMdatk.test_clean_end_to_end_from_path | |
| test_pdbtools.py::test_mdatk_pdb_cli_check_clean_and_log | covered | PdbToolsMdatk.test_mdatk_pdb_cli_check_clean_and_log (library side); cli cases pdb_check, pdb_clean_amber_renumber, pdb_clean_renumber_options, pdb_clean_ccd_seqres_fasta, pdb_clean_step_log, pdb_to_lrna | the command line and its step-log entry through Commands.MatchMdatk |
| test_pdbtools.py::test_embedded_copy_runs_standalone | different (D3) | tests/workflow/test_amber.cpp:AmberMdatkTests.AmberBuildFiles (the `"$MDBRIDGE" pdb clean` lines); cli case pdb_clean_* | no embedded pdbtools.py copy is written (D3); `pdb clean --scheme amber` of an L duplex is the cli cases' |
| test_pdbtools.py::test_terminal_names_can_be_left_to_leap | covered | PdbToolsMdatk.test_terminal_names_can_be_left_to_leap | |
| test_pdbtools.py::test_split_at_several_positions_in_file_order | covered | PdbToolsMdatk.test_split_at_several_positions_in_file_order | |
| test_pdbtools.py::test_single_residue_l_segment_has_no_false_terminal_warning | covered | PdbToolsMdatk.test_single_residue_l_segment_has_no_false_terminal_warning | |
| test_pdbtools.py::test_strip_5prime_phosphates_for_amber | covered | PdbToolsMdatk.test_strip_5prime_phosphates_for_amber | |
| test_pdbtools.py::test_strip_5p_keeps_internal_phosphates_and_drops_lone_phosphates | covered | PdbToolsMdatk.test_strip_5p_keeps_internal_phosphates_and_drops_lone_phosphates | |

### tests/test_dictionaries.py (25)

tests/chem/test_dictionaries.cpp unless named; DictionaryCases.* replay tests/data/chem/dict_cases.json (make_dict_cases.py runs MDATK's code on MDATK's test fixtures: synthetic_dictionary with the tests' seeds).

| MDATK file::test | status | MDBridge counterpart (path:test) | note |
|---|---|---|---|
| test_dictionaries.py::test_component_table_and_variant_conventions | covered | Dictionaries.ComponentTableAndVariantConventions; DictionaryCases.ComponentsEqualMdatk | |
| test_dictionaries.py::test_builtin_smiles_match_reference_graph_and_stereo (12 params) | covered | Dictionaries.BuiltinSmilesMatchReferenceGraphAndStereo | loop over all 12 components |
| test_dictionaries.py::test_smiles_checks_reject_wrong_stereo_and_compounds | covered | Dictionaries.SmilesChecksRejectWrongStereoAndCompounds | |
| test_dictionaries.py::test_smiles_parser_details | covered | Dictionaries.SmilesParserDetails; DictionaryCases.SmilesParser | |
| test_dictionaries.py::test_graph_matching_recovers_names_deterministically | covered | Dictionaries.GraphMatchingRecoversNamesDeterministically; DictionaryCases.GraphMatching | MDATK's permutation (Random(3)) from the cases |
| test_dictionaries.py::test_rdkit_smiles_formula_graph_and_l_configuration (12 params) | covered | Dictionaries.SmilesAgreeWithTheCcd; Dictionaries.HydrogenNamesFollowTheLConventions | an independent reference in place of RDKit (optional in MDATK): SMILES graphs matched to the CCD graphs, the CCD's own isomeric SMILES accepted as the same L molecule; the chiral-volume sign convention checked on builder coordinates. RDKit's CIP labels and InChI are not computed |
| test_dictionaries.py::test_cif_parser_quotes_text_fields_pairs_and_round_trip | covered | tests/io/test_cif.cpp:Cif.MdatkParserRoundTrip; Cif.ParseWriteAndLookups | MdatkParserRoundTrip uses EXPECT_THROW for the two errors; their texts ("values for", "unterminated") are compared in the parse cases of ParseWriteAndLookups |
| test_dictionaries.py::test_rename_round_trip (9 codes x 2 styles) | covered | Dictionaries.RenameRoundTrip; DictionaryCases.FinishDictionary | bond values and angle counts are not asserted one by one; the whole finished text equals MDATK's for the same inputs (CHD-01 for the guanine variants) |
| test_dictionaries.py::test_rename_group_name_source_id_and_keep_names | covered | Dictionaries.RenameGroupNameSourceIdAndKeepNames | |
| test_dictionaries.py::test_rename_refuses_wrong_compound_and_d_stereo | covered | Dictionaries.RenameRefusesWrongCompoundAndDStereo | |
| test_dictionaries.py::test_rename_phosphate_protonation_and_other_hydrogens | covered | Dictionaries.RenamePhosphateProtonationAndOtherHydrogens | |
| test_dictionaries.py::test_hydrogen_names_follow_the_l_conventions[0A5] | covered | Dictionaries.HydrogenNamesFollowTheLConventions | coordinates from the structure builder instead of RDKit; seeds 1, 2 (MDATK 1, 2, 3) |
| test_dictionaries.py::test_hydrogen_names_follow_the_l_conventions[0C3] | covered | Dictionaries.HydrogenNamesFollowTheLConventions | as above |
| test_dictionaries.py::test_hydrogen_names_follow_the_l_conventions[0G3] | different (CHD-01) | Dictionaries.HydrogenNamesFollowTheLConventions | guanine's amino H cis to N1 is H22 (MDATK: H21) |
| test_dictionaries.py::test_ccd_style_dictionary_is_left_unchanged | covered | Dictionaries.CcdStyleDictionaryIsLeftUnchanged | |
| test_dictionaries.py::test_find_dictionary | covered | tests/io/test_cif.cpp:Cif.MdatkFindDictionary; Cif.FindDictionary | Linux only |
| test_dictionaries.py::test_fetch_pubchem_smiles_new_and_old_property_names | covered | tests/cli/test_commands.cpp:Commands.PubchemDefaultRootAndTheRetrysTimeout; cli cases dict_pubchem_cid, dict_pubchem_old_property | W0-F: the default root https://pubchem.ncbi.nlm.nih.gov/rest/pug (MDBRIDGE_PUBCHEM_URL empty), the URLs, the IsomericSMILES retry's timeout (3) and a name lookup with one request |
| test_dictionaries.py::test_fetch_pubchem_errors[404] | covered | cli case dict_pubchem_not_found | "PubChem has no compound 'nothing'"; the shared unreadable / " " checks: dict_pubchem_unreadable, dict_pubchem_empty_name |
| test_dictionaries.py::test_fetch_pubchem_errors[503] | covered | cli case dict_pubchem_server_error | with HTTP 500 |
| test_dictionaries.py::test_fetch_pubchem_errors[URLError] | covered | tests/cli/test_commands.cpp:Commands.PubchemUnreachableNamesTheReason; cli case dict_pubchem_unreachable (exit_only) | W0-F: stderr is "error: could not reach PubChem (<reason>); check the network connection / proxy", the recorded MDATK text's prefix and suffix with the stand-in's reason |
| test_dictionaries.py::test_fetch_pubchem_errors[TimeoutError] | covered | cli case dict_pubchem_timeout | "PubChem did not answer within 0.5 s" |
| test_dictionaries.py::test_cli_list_smiles_finish_and_pubchem | covered | cli cases dict_list_json, dict_smiles, dict_smiles_leaving, dict_finish_options, dict_finish_wrong_compound, dict_pubchem_cid, dict_pubchem_wrong_hand | |
| test_dictionaries.py::test_cli_finish_is_logged_in_the_project | covered | cli case dict_finish_options (with -p: the project's step log compared) | |
| test_dictionaries.py::test_step_codes_from_model_and_defaults | covered | tests/workflow/test_refine.cpp:DictionariesMdatk.test_step_codes_from_model_and_defaults | |
| test_dictionaries.py::test_step_checks_custom_smiles_and_pubchem_options | covered | tests/workflow/test_refine.cpp:DictionariesMdatk.test_step_checks_custom_smiles_and_pubchem_options | RF-01: "not in MDBridge's table" |
| test_dictionaries.py::test_step_never_uses_the_network_unless_asked | covered | tests/workflow/test_refine.cpp:DictionariesMdatk.test_step_never_uses_the_network_unless_asked | |
| test_dictionaries.py::test_step_pubchem_used_or_refused_when_writing | covered | tests/workflow/test_refine.cpp:DictionariesMdatk.test_step_pubchem_used_or_refused_when_writing | W0-F: the refused answer's 0G5 .smi holds the table's 0G5 SMILES (not the refused one) |
| test_dictionaries.py::test_step_script_contents (acedrg, phenix.elbow) | different (D3) | tests/workflow/test_refine.cpp:DictPrograms.test_step_script_contents | no dictionaries.py helper; `"$MDBRIDGE" dict finish ...` lines asserted instead; program lines, OP3 note, bash -n checked |
| test_dictionaries.py::test_generated_step_runs_end_to_end_with_a_fake_acedrg | different (D3) | tests/workflow/test_refine.cpp:DictionariesMdatk.test_generated_step_runs_end_to_end_with_a_fake_acedrg | the run with a stand-in acedrg and `mdbridge dict finish` is checked; MDATK's "the copied helper runs on its own (`smiles 0U5`)" has no counterpart because there is no copy (DIFFERENCES D3) |
| test_dictionaries.py::test_global_section_lower_case_code_and_wizard_preview | covered | tests/workflow/test_refine.cpp:DictionariesMdatk.test_global_section_lower_case_code_and_wizard_preview; finish case "global_ section lower-case code" (tests/chem/test_dictionaries.cpp:DictionaryCases.FinishDictionary) | W0-F: a finish case from make_dict_cases.py: the synthetic 0A3 dictionary (seed 3) after a global_ section, code "0a3": MDATK's result byte for byte, block comp_0A3, no "0a3" left |

### tests/test_workflow_gui.py (5)

The GUI cases are MDATK's scenarios recorded from its GTK windows by tests/parity/make_gui_cases.py (tests/data/gui/workflow/*.json, `mdatk_test` recorded) and replayed through the Qt windows.

| MDATK file::test | status | MDBridge counterpart (path:test) | note |
|---|---|---|---|
| test_workflow_gui.py::test_standalone_wizard_every_tool | covered | tests/gui/test_wizard.cpp:WizardTests::standaloneWizardEveryTool (case wizard_every_tool) | snapshots per step type (pages = 1 + sections), engine change, nproc sensitive, issues gone after inputs, Write sensitive, preview text, files written, scratch settings saved; also WizardTests checks pages per type (test_wizard.cpp:752). On Windows only the first 31 actions |
| test_workflow_gui.py::test_wizard_stage_editor | covered | tests/gui/test_wizard.cpp:WizardTests::wizardStageEditor (case wizard_stage_editor) | plus the radio buttons of the ensemble row checked visible |
| test_workflow_gui.py::test_planner_template_connect_and_write | covered | tests/gui/test_planner.cpp:PlannerTests::recordedCases (planner_template_connect_write; the canvas zoom after the template < 1: zoomed to fit); tests/gui/test_wizard.cpp:WizardTests::plannerStepWizard | template, drag-connect, refused connection, move (positions in snapshots), write, wizard "connected", title, Use for analysis, zoom to fit (M8 W0-E) |
| test_workflow_gui.py::test_planner_delete_and_project_roundtrip | covered | tests/gui/test_planner.cpp:PlannerTests::recordedCases (planner_delete_and_roundtrip) | |
| test_workflow_gui.py::test_selecting_a_step_keeps_the_scroll_position | covered | tests/gui/test_planner.cpp:PlannerTests::selectingAStepKeepsTheScrollPosition | MDATK's six note steps in a 1100 x 600 window: vertical range > 1500 px; scrolled to boxes 4, 5 and 2 and clicked: selected, both scroll bars unchanged; the canvas keeps the focus (M8 W0-E) |

### tests/test_workflow_integration.py (4; opt-in, need AmberTools)

| MDATK file::test | status | MDBridge counterpart (path:test) | note |
|---|---|---|---|
| test_workflow_integration.py::test_amber_chain_runs | covered | tests/cli/test_md_tools.cpp:MdTools.AmberChainRuns | M8 W1-B: gated on MDBRIDGE_TEST_AMBERHOME (+ MDBRIDGE_TEST_GMX for the GROMACS step), ctest label md-tools, the on-demand CI job md-tools (D9); run locally on AmberTools 26.0 / GROMACS 2026.3: the scripts call the commands program as `$MDBRIDGE` (pdb prep, amber cp-lib, workflow restraints on the real parm7: 31 `&rst`), sander for pmemd, HMR / NBfix ParmEd log, two segments, dry trajectory, convert.py + posre + grompp / mdrun. The duplex comes from MDBridge's builder (MDATK writes its demo with MDAnalysis) |
| test_workflow_integration.py::test_optimised_mg_pairs_reach_gromacs[nano-spce] | covered | tests/cli/test_md_tools.cpp:MdTools/MgPairs.OptimisedMgPairsReachGromacs/nano_spce | M8 W1-B: with gmx the whole plan, without it the step's convert.py (python3 + ParmEd of the AmberTools environment) on the real parm7; the set's values from `workflow::tables` |
| test_workflow_integration.py::test_optimised_mg_pairs_reach_gromacs[micro-tip3p] | covered | tests/cli/test_md_tools.cpp:MdTools/MgPairs.OptimisedMgPairsReachGromacs/micro_tip3p | as above |
| test_workflow_integration.py::test_amber_build_cp_library_tip4p2005_nanomg | covered | tests/cli/test_md_tools.cpp:MdTools.AmberBuildCpLibraryTip4p2005NanoMg | M8 W1-B: the script's `amber cp-lib` and `amber tip4p2005` on AmberTools 26.0's files, accepted by tleap (no "Could not find", no FATAL); OP, OR, EP in the topology |
| test_workflow_integration.py::test_amber_build_1264_with_cp_library | covered | tests/cli/test_md_tools.cpp:MdTools.AmberBuild1264WithCpLibrary | M8 W1-B: LENNARD_JONES_CCOEF in the ParmEd topology |

### tests/test_cleaning.py (4)

| MDATK file::test | status | MDBridge counterpart (path:test) | note |
|---|---|---|---|
| test_cleaning.py::test_script_generation | covered | tests/cli/test_cleaning.cpp:Cleaning.Script; cli cases clean_fake, clean_options, clean_verbose, clean_quiet_output_dir | the written cpptraj.in compared with MDATK's: strip with solvent and ion masks, trajin offset, frame reference `[mdatkref]` + `ref [mdatkref] mass`, `first mass`, no rms with fit off, autoimage anchor, run/quit |
| test_cleaning.py::test_clean_runs_once_and_reuses | covered | tests/cli/test_cleaning.cpp:Cleaning.RunsReusesAndForces, Cleaning.OutputDirNeedsTheKey; tests/analysis/test_pipeline.cpp (cleaning_key vs MDATK) | key change shown with offset instead of fit_mask |
| test_cleaning.py::test_missing_cpptraj_is_reported | covered | cli cases clean_cpptraj_missing_path, clean_cpptraj_named, analyze_clean_no_cpptraj; tests/cli/test_commands.cpp:Commands.ErrorsAreReportedAsMdatkReportsThem | |
| test_cleaning.py::test_real_cpptraj_strips_solvent | covered | tests/cli/test_md_tools.cpp:MdTools.RealCpptrajStripsSolvent | M8 W1-B: `analysis::clean` with $MDBRIDGE_TEST_AMBERHOME/bin/cpptraj on the wet demo (12 frames); read back with MDBridge's readers: fewer atoms, residues A C G U MG, same frames, reference PDB |

### tests/test_cli.py (3)

| MDATK file::test | status | MDBridge counterpart (path:test) | note |
|---|---|---|---|
| test_cli.py::test_apply_override | covered | tests/cli/test_commands.cpp:Commands.test_apply_override, Commands.OverridesFollowMdatk | plus TERM-02 |
| test_cli.py::test_cli_demo_render_and_tools | covered | tests/cli/test_demo_commands.cpp:DemoCommands.DemoRenderAndTools | a recording render backend; drawn files compared by cli case demo_run |
| test_cli.py::test_cli_errors | covered | tests/cli/test_commands.cpp:Commands.UsageErrorsExitWith2; cli case render_no_topology (Commands.MatchMdatk) | W0-F: `render -q -o out` without a project or topology: exit 1 and MDATK's stderr |

### Where the partial / missing items would go

- test_amber_build_errors[45-x]: tests/workflow/test_amber.cpp AmberBuildErrors, expected text "L ranges: cannot read residue range".
- test_prep_pdb_script: done (milestone 8 W0-C: tests/chem/test_prep.cpp, tests/cli/test_pdb_prep.cpp; DIFFERENCES WG-25).
- test_amber_1264_with_cp_library_and_two_pass_ranges: done in M8 W0-D (`amber::cp::polTable`, AmberHelpers.PolTableAsMdatk).
- test_builder_and_cryoem_templates_write_valid_plans: a "templates" case in tests/parity/make_workflow_cases.py (builder-amber + cryoem-refine with a built L helix and a simulated map as fixtures) replayed by test_plan_cases.cpp, or a test in test_modelling.cpp.
- test_cp_retype_helper_on_ambertools (M8 W0-D: AmberToolsFiles.*, run where AmberTools is) and test_workflow_integration.py (4): done in M8 W1-B (tests/cli/test_md_tools.cpp, the on-demand CI job md-tools).
- test_chimerax_repair: tests/chem/test_pdbtools_mdatk.cpp, compare all three coordinates; assert column 22.
- test_fetch_pubchem_smiles_new_and_old_property_names: tests/cli/test_commands.cpp (a backend that records the URL with MDBRIDGE_PUBCHEM_URL unset; assert the https root and the retry's timeout).
- test_fetch_pubchem_errors[URLError]: tests/cli/test_commands.cpp, assert stderr starts with "error: could not reach PubChem (" for dict_pubchem_unreachable (the stand-in already answers Failed / "Connection refused").
- test_step_pubchem_used_or_refused_when_writing: tests/workflow/test_refine.cpp, assert the 0G5 .smi content is the table's SMILES.
- test_global_section_lower_case_code_and_wizard_preview: a finish case with a `global_` prefix and code "0a3" in tests/parity/make_dict_cases.py (DictionaryCases.FinishDictionary), or in Dictionaries.*.
- test_planner_template_connect_and_write: tests/gui/test_planner.cpp, assert the zoom shrank after the template.
- test_selecting_a_step_keeps_the_scroll_position: tests/gui/test_planner.cpp, scroll the planner, click boxes, compare scroll bars and canvas focus.
- test_real_cpptraj_strips_solvent: done in M8 W1-B (MdTools.RealCpptrajStripsSolvent, cpptraj of MDBRIDGE_TEST_AMBERHOME).
- test_cli_errors: a `render_no_topology` case in tests/parity/cli_parity.py (or tests/cli/test_render_commands.cpp).

## M8 parity audit 2: test_builder, test_molecule_render, test_refine, test_density, test_basepairs, test_annotate

MDATK v0.0.4.1 against MDBridge at d33ce9c. One row per test, with a separate
row for each parametrization whose status differs from the others. How the audit counted things:

- Byte or bit parity on exactly the same input counts as covering MDATK's property assertions on that output.
  This applies to the recorded cases replayed by C++ tests: builder_cases.json "helices", secstruct
  "detector", the workflow plan texts and the CLI cases.
- Parity on other inputs does not count; such rows are marked partial.
- "different" means the MDATK behaviour is deliberately changed or refused (DIFFERENCES id given) and
  MDBridge tests its own behaviour.

Paths are relative to the repository root.

Counts (176 rows): covered 116, partial 11, missing 5, different 43, n/a 1.

| MDATK file::test | status | MDBridge counterpart (path:test) | note |
|---|---|---|---|
| **tests/test_builder.py** | | | |
| test_builder.py::test_ideal_duplex_geometry[D] | covered | tests/chem/test_helix.cpp:IdealDuplex.Geometry/D | W0-F: also (a) the builtin PairDetector finds exactly the 14 intended Watson-Crick pairs and no other, (b) no heavy-atom pair three or more bonds apart closer than 2.5 Å, (c) assignChirality's "Chirality (sugar geometry): 0 L and 28 D nucleotides" and every residue's chirality |
| test_builder.py::test_ideal_duplex_geometry[L] | covered | tests/chem/test_helix.cpp:IdealDuplex.Geometry/L | W0-F: as [D] ("28 L and 0 D nucleotides") |
| test_builder.py::test_l_helix_is_the_mirror_image_and_left_handed | covered | tests/chem/test_helix.cpp:HelixGeometry.LHelixIsTheMirrorImageAndLeftHanded | Run with hydrogens (a superset); twist and rise checked. |
| test_builder.py::test_single_strand_partner_and_validation_messages | covered | tests/chem/test_helix.cpp:HelixGeometry.SingleStrandPartnerAndValidationMessages; HelixCases.WatsonCrickHelices; HelixCases.CheckHelixMessages | The BuildErrors (same length, invalid letter, empty, different chain) come from the recorded helix cases with the same inputs. Mismatch warnings come from the check_helix cases. |
| test_builder.py::test_explicit_partner_with_wobble_and_mismatch | covered | tests/chem/test_helix.cpp:HelixGeometry.ExplicitPartnerWithWobbleAndMismatch; HelixCases.WatsonCrickHelices | The detector classification holds by byte parity on the same inputs (GGCAU/AAGCU, GGGG/CCAC). |
| test_builder.py::test_names_terminals_hydrogens_and_phosphate | covered | tests/chem/test_helix.cpp:HelixGeometry.NamesTerminalsHydrogensAndPhosphate; HelixCases.WatsonCrickHelices | The ccd/terminals=False names, A3 H61/H62/H2 and the P chiral volume come from byte parity on recorded cases. |
| test_builder.py::test_helix_sugars_are_c3_endo | covered | tests/chem/test_helix.cpp:HelixGeometry.SugarsAreC3Endo | Checks all four bases (MDATK: G only). |
| test_builder.py::test_backbone_matches_an_experimental_a_form_helix[HELICES] | covered | tests/chem/test_helix.cpp:HelixGeometry.PhosphatesMatchAnExperimentalAFormHelix | W0-F: D10: the public A-form RNA duplex [U(U-A)6A]2 of PDB 1RNA (X-ray 2.25 Å, CC0; data/sources/pdb/1rna_atoms.tsv, README and ATTRIBUTION rows, tools/extract_pdb_entry.py) replaces the private models: P RMSD of the ideal D duplex over the 26 P atoms 1.69 Å (< 2.0), the L duplex against the mirrored crystal structure < 2.0, the wrong hand > 5.0 |
| test_builder.py::test_backbone_matches_an_experimental_a_form_helix[HELICES_FIXED] | covered | tests/chem/test_helix.cpp:HelixGeometry.PhosphatesMatchAnExperimentalAFormHelix | W0-F: as [HELICES] (one public reference for both private models) |
| test_builder.py::test_sugar_stereocentres_with_rdkit | covered | tests/chem/test_helix.cpp:HelixCases.WatsonCrickHelices (AAA, partner none, hydrogens, D and L recorded byte for byte); IdealDuplex.Geometry (chiral-volume signs) | No CIP labels are computed (no RDKit). |
| test_builder.py::test_mutations_keep_the_frame_and_compensate | covered | tests/chem/test_mutate.cpp:Mutations.KeepTheFrameAndCompensate | CH-09/D11: the hydrogens are replaced, not dropped, so the note text differs on purpose. |
| test_builder.py::test_l_rna_mutation_keeps_l_names_and_chirality[amber] | covered | tests/chem/test_mutate.cpp:Mutations.LRnaKeepsLNamesAndChirality | |
| test_builder.py::test_l_rna_mutation_keeps_l_names_and_chirality[ccd] | covered | same | |
| test_builder.py::test_l_rna_mutation_keeps_l_names_and_chirality[None] | covered | same | |
| test_builder.py::test_mutation_options_and_errors | covered | tests/chem/test_mutate.cpp:Mutations.OptionsAndErrors; MutationCases.MutatedNames | CH-08: a spec without a chain is the blank chain. |
| test_builder.py::test_global_fit_recovers_the_pose | covered | tests/chem/test_mutate.cpp:FitToMap.GlobalFitRecoversThePose | |
| test_builder.py::test_local_fit_and_anisou_rotation | covered | tests/chem/test_mutate.cpp:FitToMap.LocalFitAndAnisouRotation; tests/io/test_pdb.cpp:Pdb.TransformText | The ANISOU rotation (90° about z) is in the transform cases of make_pdb_cases.py. |
| test_builder.py::test_build_cli_logs_to_the_project | covered | tests/parity/cli_parity.py: build_helix_step_log, build_mutate_l, build_fit_global, build_fit_local, build_mutate_not_found (tests/cli/test_commands.cpp) | Project file and stdout compared with MDATK's. |
| test_builder.py::test_planner_step_checks_and_script | covered | tests/workflow/test_modelling.cpp:StructureBuilder.PlannerStepChecksAndScript | D6: scripts run "$MDBRIDGE". |
| test_builder.py::test_builder_window_builds_and_writes_a_helix | covered | tests/parity/make_gui_cases.py tools/builder_helix and builder_mutate (mdbridge_gui_tests); tests/gui/test_tools.cpp:builderHelixWritesWhatTheCommandWrites, mutateAndFitWriteWhatTheCommandsWrite, closingDuringABuildAsks | Report, sensitivity (chain2 with partner none), suggested _mut name, files and step log compared with MDATK's windows. |
| test_builder.py::test_negative_start_empty_partner_dna_partner_and_altlocs | covered | tests/chem/test_mutate.cpp:Mutations.DnaPartnerAndAltlocs; helix cases start "-5,1" and partner ""; cli build_helix_chains_start; workflow case structure-builder helix-values (start1 -5) | |
| test_builder.py::test_l_ccd_names_match_pdb_clean_and_5prime_phosphates | covered | tests/chem/test_helix.cpp:HelixGeometry.NamesTerminalsHydrogensAndPhosphate | W0-F: the builder's L CCD build with hydrogens equals `pdb clean --scheme ccd` (chem::clean) of the Amber-named build: names, and coordinates of every common atom within 2e-3 Å per axis; no 0G5 with phosphate5 |
| test_builder.py::test_hh_duplex_matches_4jrd | covered | tests/chem/test_builder.cpp:BuilderMdatk.HhDuplexMatches4jrd | 4JRD from data/sources/pdb/4jrd_atoms.tsv. The Barnaba HHt codes are not checked (No Barnaba; MDATK skips them without barnaba). |
| test_builder.py::test_pairings_build_the_intended_pairs[reverse-wc] | different | tests/chem/test_builder.cpp:BuilderMdatk.PairingsBuildTheIntendedPairs (refusal); cli build_helix_reverse_wc | CH-18: RNA reverse-wc is refused. |
| test_builder.py::test_pairings_build_the_intended_pairs[hoogsteen] | covered | tests/chem/test_builder.cpp:BuilderMdatk.PairingsBuildTheIntendedPairs | CH-21: C+ is written CH, so bases are compared, not names. The LW codes (Barnaba) are not checked. |
| test_builder.py::test_pairings_build_the_intended_pairs[reverse-hoogsteen] | different | same (refusal); cli build_helix_reverse_hoogsteen | CH-18. |
| test_builder.py::test_pairings_build_the_intended_pairs[hh] | covered | same | |
| test_builder.py::test_triplex_third_strand[hoogsteen] | covered | tests/chem/test_builder.cpp:BuilderMdatk.TriplexThirdStrand | CH-21: the note says the C+ is "residue CH", not "plain C". The LW codes are not checked. |
| test_builder.py::test_triplex_third_strand[reverse-hoogsteen] | different | same (refusal); cli build_helix_purine_triplex | CH-18. |
| test_builder.py::test_l_pairings_are_mirror_images[hoogsteen] | covered | tests/chem/test_builder.cpp:BuilderMdatk.LPairingsAreMirrorImages | |
| test_builder.py::test_l_pairings_are_mirror_images[reverse-wc] | different | same (hh run instead) | CH-18. |
| test_builder.py::test_l_pairings_are_mirror_images[triplex=reverse-hoogsteen] | different | same (the pyrimidine triplex run instead) | CH-18. |
| test_builder.py::test_pairing_mismatches_messages_and_errors | covered | tests/chem/test_builder.cpp:BuilderMdatk.PairingMismatchesMessagesAndErrors; tests/chem/test_helix.cpp:HelixCases.CheckHelixMessages / ResolvePartner / HelixKind; BuilderGeometry.SequencesAKindCannotPairAreRefused | W0-F: check_helix("AAGAG", triplex hoogsteen, third "UUCUA") warns naming "5:A·G"; AUGA hoogsteen and AAUAG triplex are refused (CH-19/D19) |
| test_builder.py::test_pairing_cli_and_planner_step | covered | tests/chem/test_builder.cpp:BuilderMdatk.PairingCliBuilds; tests/workflow/test_modelling.cpp:StructureBuilder.PairingsAndTriplexesInThePlannerStep; cli build_helix_hoogsteen / build_helix_triplex | The purine-motif triplex is replaced by the pyrimidine one (CH-18). hh AAGAG is now an error (CH-19). |
| test_builder.py::test_rebuilt_helices_have_no_close_contacts[reverse-wc GAGGAUCA] | different | tests/chem/test_builder.cpp:BuilderMdatk.RebuiltHelicesHaveNoCloseContacts (on mixed() substitutes); FittedCase.WithinD10OfMdatk (refusals) | CH-18. |
| ...[reverse-wc AUGCAU] | different | same | CH-18. |
| ...[hoogsteen GAGGAUCA] | different | same; cli build_helix_hoogsteen_pyrimidines | CH-19: strand-1 pyrimidines are refused. |
| ...[reverse-hoogsteen GAAGAG] | different | same | CH-18. |
| ...[reverse-hoogsteen AUGCAU] | different | same | CH-18. |
| ...[hh GAGGAUCA] | different | same | CH-19: hh is A·A only. |
| ...[wc+hoogsteen GAGGAUCA] | different | same | CH-19. |
| ...[wc+reverse-hoogsteen AUGCAU] | different | same | CH-18. |
| test_builder.py::test_reverse_wc_bases_clear_their_own_sugars[UCUCAG] | different | tests/chem/test_builder.cpp:BuilderMdatk.ReverseWcBasesClearTheirOwnSugars (on the kinds still built) | CH-18. |
| ...[GAGGAUCA] | different | same | CH-18. |
| ...[AUGCAU] | different | same | CH-18. |
| test_builder.py::test_sugar_steps_keep_c2_away_from_the_next_c5[reverse-hoogsteen AAGAGG] | different | tests/chem/test_builder.cpp:BuilderMdatk.SugarStepsKeepC2AwayFromTheNextC5 (hoogsteen AAGAGG instead) | CH-18. |
| ...[reverse-hoogsteen GAAGAG] | different | same (hh AAAAAA instead) | CH-18. |
| ...[wc+hoogsteen GAGGAG] | covered | same | |
| test_builder.py::test_closed_strands_keep_the_pair_geometry[reverse-wc AUGCAU] | different | tests/chem/test_builder.cpp:BuilderMdatk.ClosedStrandsKeepThePairGeometry (GGAGGA, AAGAGAAGGA, A8 hh, triplex GAGGAG) | CH-18. The kinds still built use experimental tolerances (2.6-3.3 Å, 2.4 Å / 133°, 20°). |
| ...[reverse-wc GAGGAUCA] | different | same | CH-18. |
| ...[hoogsteen GAGGAUCA] | different | same | CH-19. |
| ...[reverse-hoogsteen GAGGAUCA] | different | same | CH-18. |
| ...[wc+hoogsteen GAGGAUCA] | different | same | CH-19. |
| ...[wc+reverse-hoogsteen GAAGAG] | different | same | CH-18. |
| test_builder.py::test_contact_report_includes_hydrogens_and_close_heavy_atoms | covered | tests/chem/test_builder.cpp:BuilderMdatk.ContactReportIncludesHydrogensAndCloseHeavyAtoms | The last part runs on mixed()[0:2] because MIXED[:2] is refused (CH-18). |
| test_builder.py::test_tleap_finds_no_close_contacts[hh AAAAAAAA] | covered | tests/cli/test_md_tools.cpp:MdTools/TleapContacts.TleapFindsNoCloseContacts/hh_AAAAAAAA | M8 W1-B: tleap (leaprc.RNA.OL3, check) on the amber-named hydrogenated build: "Checking 'm'", no close contact, no created atom. Also a WC duplex and the kinds still built (hoogsteen, the pyrimidine-motif triplex; all-A and MDATK-like G-containing sequences): tleap has no C+ template, so only the protonated cytidines' own atoms (CH, CH-21) may be reported there |
| ...[the 8 MIXED params, reverse-wc UCUCAG, reverse-hoogsteen AAGAGG] (10 rows) | different | refusals: FittedCase.WithinD10OfMdatk, BuilderGeometry.SequencesAKindCannotPairAreRefused | CH-18 / CH-19: refused kinds. Counted as 10 rows. The kinds still built (hoogsteen, the pyrimidine triplex) are checked with tleap in MdTools/TleapContacts (M8 W1-B). |
| test_builder.py::test_builder_window_pairings | different | tests/gui/test_tools.cpp:builderNonWcHelixBuildsInTheBackground, builderGreysOutWhatRnaDoesNotForm; GUI case tools/builder_helix (sensitivity) | CH-19: hh AAGAGA is refused. CH-18 / TW-07: the reverse-Hoogsteen triplex is greyed out and refused. |
| **tests/test_molecule_render.py** | | | |
| test_molecule_render.py::test_sphere_area_and_depth_are_exact | covered | tests/render/test_molecule_render.cpp:MoleculeRender.SphereAreaAndDepthAreExact | |
| test_molecule_render.py::test_stick_width_and_ends | covered | MoleculeRender.StickWidthAndEnds | |
| test_molecule_render.py::test_closed_mesh_has_no_pinholes[0..3] (4 rows) | covered | tests/render/test_molecule_render.cpp:MoleculeRender.ClosedMeshHasNoPinholes (MDATK's own atoms and views, numpy default_rng seeds 0-3, recorded in molecule_cases.json "pinholes" by make_molecule_cases.py: MDBridge's surface and renderer, MDATK's assertion fill_holes(cover) == cover exactly, coverage within 1 % of MDATK's); MoleculeRender.ClosedMeshHasNoPinholesOnMoreSurfaces (8 more seeds of MDBridge's RNG) | M8 W0-E: the relaxed assertion (a tunnel's hole outside every triangle accepted) is kept only for the extra seeds, where a real tunnel occurs; on MDATK's inputs the assertion is MDATK's, so no DIFFERENCES entry |
| test_molecule_render.py::test_primitive_order_does_not_change_the_image | covered | MoleculeRender.PrimitiveOrderDoesNotChangeTheImage | |
| test_molecule_render.py::test_geometry_beyond_the_panel_depth_range_keeps_its_order | covered | MoleculeRender.GeometryBeyondThePanelDepthRangeKeepsItsOrder | |
| test_molecule_render.py::test_image_registers_with_the_axes_and_keeps_handedness | covered | tests/render/test_figure_qt.cpp:FigureRaster.StageImageRegistersWithTheAxes; MoleculeRender.ImageKeepsHandedness; tests/render/test_structure_panel.cpp:StructurePanel.RotationNudgeAndFastQuality (stage size = axes box) | M8 W0-E: the sphere at model (4, 0, 0) rotated 90° about z lands, in the finished 300 x 300 figure (axes filling it, axis off), on the axes' data point (0, 4) within 1.5 px (image rows down, display y up) |
| test_molecule_render.py::test_fog_fades_distant_parts_toward_the_panel_colour | covered | MoleculeRender.FogFadesDistantPartsTowardThePanelColour | |
| test_molecule_render.py::test_glow_halo_only_with_glow | covered | MoleculeRender.GlowHaloOnlyWithGlow | |
| test_molecule_render.py::test_translucent_representation_blends_over_the_opaque_one | covered | MoleculeRender.TranslucentRepresentationBlendsOverTheOpaqueOne | |
| test_molecule_render.py::test_fast_quality_returns_the_requested_size | covered | MoleculeRender.FastQualityReturnsTheRequestedSize | |
| test_molecule_render.py::test_threads_render_like_serial | covered | MoleculeRender.ThreadsRenderLikeSerial | |
| test_molecule_render.py::test_surface_of_one_atom_is_a_closed_outward_sphere | covered | tests/render/test_molecule_geometry.cpp:MoleculeGeometry.SurfaceOfOneAtomIsAClosedOutwardSphere; MoleculeGeometry.SurfaceOfAnIsolatedAtomIsASphere; MoleculeGeometryParity.SurfacesMatchMdatk ("one atom", spacing 1.0) | M8 W0-E: at spacing 0.5, mean radius within 3 % of 1.4·sqrt(2 ln 2), every triangle wound outward, enclosed volume within 5 % of 4/3·π·r³, nearest == 0 |
| test_molecule_render.py::test_cartoon_shape_does_not_depend_on_the_selection | covered | tests/render/test_molecule_geometry.cpp:MoleculeGeometry.CartoonShapeDoesNotDependOnTheSelection | M8 W0-E: demo_dry (frame 3): the one-residue cartoon of residue 5 is owned by 5 only and has triangles, its vertices equal residue 5's stretch of the full cartoon (1e-9 Å), 2 rung sticks |
| test_molecule_render.py::test_build_scene_draws_other_residues_as_a_trace | covered | MoleculeGeometryParity.ScenesMatchMdatk (cartoon/tube on Aptamer, rest "trace" and "hide") | |
| test_molecule_render.py::test_headless_render_without_a_display[auto] | covered | tests/render/test_structure_panel.cpp:StructureCase.ContentsAsMdatk (rep_* cases, stage renderer and coverage, no display); StructurePanel.GpuRendererNote (auto = SoftwareRenderer) | |
| test_molecule_render.py::test_headless_render_without_a_display[vtk] | different | figure case rep_trace_vtk; StructurePanel.GpuRendererNote | RN-16: "vtk" means the GPU renderer; without one, the built-in renderer with MDBridge's note. |
| test_molecule_render.py::test_render_video_with_representations | covered | tests/render/test_video_qt.cpp:QtVideo.RepresentationsThroughTheStageRendererFactory | Cartoon only. MDATK's cartoon + translucent surf combination is not in a video. |
| test_molecule_render.py::test_sphere_culling_leaves_the_image_unchanged | covered | MoleculeRender.SphereCullingLeavesTheImageUnchanged | |
| test_molecule_render.py::test_many_items_render | covered | MoleculeRender.ManyItemsRender | |
| test_molecule_render.py::test_translucent_surfaces_resolve_front_most_once | covered | MoleculeRender.TranslucentSurfacesResolveFrontMostOnce | |
| test_molecule_render.py::test_translucent_glowing_residue_keeps_its_halo | covered | MoleculeRender.TranslucentGlowingResidueKeepsItsHalo | |
| test_molecule_render.py::test_sliver_behind_a_surface_stays_hidden | covered | MoleculeRender.SliverBehindASurfaceStaysHidden | |
| test_molecule_render.py::test_non_finite_atoms_do_not_break_depth_or_surfaces | covered | MoleculeRender.NonFiniteAtomsDoNotBreakDepthOrSurfaces | |
| test_molecule_render.py::test_vector_output_places_the_3d_layer_on_the_axes | covered | tests/render/test_figure_qt.cpp:FigureSvg.StageImageHasTheAxesBoxSize | M8 W0-E: the SVG's 3D <image> has the axes box' width and height within 2 % (user units are pixels in MDBridge's SVG, viewBox 0 0 w h; Matplotlib's are points, hence MDATK's 72/dpi) |
| test_molecule_render.py::test_colour_boundary_between_residues_is_straight | covered | MoleculeRender.ColourBoundaryBetweenResiduesIsStraight | |
| test_molecule_render.py::test_glow_helpers_for_other_backends | covered | MoleculeRender.GlowHelpersForOtherBackends | |
| test_molecule_render.py::test_failed_3d_render_falls_back_to_the_2d_trace | covered | tests/render/test_structure_panel.cpp:StructurePanel.FailedRenderFallsBackToThe2dTrace | |
| test_molecule_render.py::test_front_density_shadow_is_animated_above_the_3d_layer | covered | StructurePanel.FrontShadowIsAnimatedAboveThe3dLayer | |
| **tests/test_refine.py** | | | |
| test_refine.py::test_registered_in_refinement_category | covered | tests/workflow/test_refine.cpp:RefineMdatk.test_registered_in_refinement_category; tests/core/test_step_types.cpp:StepTypeRegistry.MatchesMdatkDump | The PHENIX_VERSIONS / COOT_VERSIONS sets are checked through the recorded phenix_version / coot_version choices in step_types.json. |
| test_refine.py::test_phenix_script_for_both_versions[1.21] | covered | PhenixVersions.test_phenix_script_for_both_versions/v1_21 | |
| test_refine.py::test_phenix_script_for_both_versions[2.x] | covered | .../v2_x | |
| test_refine.py::test_phenix_defaults_and_options_off | covered | RefineMdatk.test_phenix_defaults_and_options_off | |
| test_refine.py::test_phenix_script_passes_bash_syntax_check | covered | RefineMdatk.test_phenix_script_passes_bash_syntax_check | Skipped without bash. |
| test_refine.py::test_phenix_eff_from_dot_bracket | covered | RefineMdatk.test_phenix_eff_from_dot_bracket | |
| test_refine.py::test_phenix_eff_numbering_from_model | covered | RefineMdatk.test_phenix_eff_numbering_from_model | |
| test_refine.py::test_phenix_eff_from_annotation | covered | RefineMdatk.test_phenix_eff_from_annotation | RF-02 ("mdbridge pdb annotate"), RF-03 also tested, D13 header. |
| test_refine.py::test_phenix_checks | covered | RefineMdatk.test_phenix_checks | |
| test_refine.py::test_lrna_variants_need_dictionaries[phenix-rsr] | covered | RefineTools.test_lrna_variants_need_dictionaries/phenix | |
| test_refine.py::test_lrna_variants_need_dictionaries[coot-rsr] | covered | .../coot | |
| test_refine.py::test_amber_style_and_cpptraj_names_are_flagged[phenix-rsr] | covered | RefineTools.test_amber_style_and_cpptraj_names_are_flagged/phenix | RF-02. |
| test_refine.py::test_amber_style_and_cpptraj_names_are_flagged[coot-rsr] | covered | .../coot | RF-02. |
| test_refine.py::test_model_from_a_step_and_lrna_builder_data | covered | RefineMdatk.test_model_from_a_step_and_lrna_builder_data | |
| test_refine.py::test_coot_scripts_for_both_versions[0.9] | covered | CootVersions.test_coot_scripts_for_both_versions/v0_9; tests/workflow/test_plan_cases.cpp (coot-rsr cases, scripts byte for byte) | W0-F: the tautology is replaced by MDATK's check: text.splitlines()[3] == "from __future__ import print_function" |
| test_refine.py::test_coot_scripts_for_both_versions[1.x] | covered | .../v1_x | Same as [0.9]. |
| test_refine.py::test_coot_script_compiles_as_python2_syntax_subset | covered | RefineMdatk.test_coot_script_compiles_as_python2_syntax_subset | |
| test_refine.py::test_coot_script_runs_with_a_fake_coot[0.9-globals] | covered | CootStyles.test_coot_script_runs_with_a_fake_coot/globals | W0-F: also the calls ["set_refine_with_torsion_restraints", 1], ["write_pdb_file", 0, <the step's refined model>] and the last call ["coot_real_exit", 0] |
| test_refine.py::test_coot_script_runs_with_a_fake_coot[1.x-module] | covered | .../module | W0-F: as [0.9-globals] |
| test_refine.py::test_coot_script_reports_missing_functions | covered | RefineMdatk.test_coot_script_reports_missing_functions | W0-F: stdout and stderr captured apart: "Coot functions not found" on stderr, "ERROR: Coot refinement failed" on stdout |
| test_refine.py::test_coot_zones_and_ranges | covered | RefineMdatk.test_coot_zones_and_ranges | refinement_zones is checked through the scripts' ZONES. |
| test_refine.py::test_coot_checks | covered | RefineMdatk.test_coot_checks | |
| test_refine.py::test_planner_input_files_to_phenix_and_coot | covered | RefineMdatk.test_planner_input_files_to_phenix_and_coot | The restraint-dicts branch. |
| test_refine.py::test_describe_and_resources | covered | RefineMdatk.test_describe_and_resources | |
| test_refine.py::test_5prime_variant_with_a_phosphate_is_flagged | covered | RefineMdatk.test_5prime_variant_with_a_phosphate_is_flagged | RF-02. |
| test_refine.py::test_inline_comments_mmcif_numbering_and_coot_mmcif | covered | RefineMdatk.test_inline_comments_mmcif_numbering_and_coot_mmcif | extra_flags is checked through the script. |
| **tests/test_density.py** | | | |
| test_density.py::test_read_map_axis_orders_and_byte_order[4 mapcrs x 2 endian] (8 rows) | covered | tests/io/test_mrc.cpp:Mrc.MdatkAxisOrdersAndByteOrder | All 8 combinations in one loop. Data compared exactly. |
| test_density.py::test_read_map_nstart_origin_modes_and_errors | covered | Mrc.MdatkNstartOriginModesAndErrors | |
| test_density.py::test_write_read_roundtrip | covered | Mrc.MdatkWriteReadRoundtrip | |
| test_density.py::test_simulated_map_peak_and_width | covered | Mrc.MdatkSimulatedPeakAndWidth | |
| test_density.py::test_rotation_samples_cover_so3 | covered | tests/chem/test_density_fit.cpp:DensityFit.RotationSamplesCoverSo3; DensityFit.RotationSamplesAsMdatk | W0-F: det(R) = +1 for every sample (both tests, every step); the 20°, 15° and 10° samples compared with MDATK's at every stride-th matrix (about 80 each; density_fit_cases.json "sampled") |
| test_density.py::test_rigid_transform_algebra | covered | tests/core/test_rigid_transform.cpp:RigidTransform.MdatkAlgebraTest | |
| test_density.py::test_global_search_recovers_the_pose | covered | DensityFit.GlobalSearchRecoversThePose | |
| test_density.py::test_projected_shadow_lies_under_the_model | covered | tests/render/test_density_shadow.cpp:DensityShadow.ProjectDensityMatchesMdatk (demo_placed_* with MDATK's placement and views, images within 1e-6); DensityShadow.ShadowCentroidFollowsTheView | The property test compares with the map's density centroid, not the model's weighted atoms. The rgba shape is not asserted explicitly. |
| test_density.py::test_config_density_validation | covered | tests/core/test_project_model.cpp:ProjectModel.ConfigDensityValidation | |
| test_density.py::test_pipeline_fit_and_video_with_density | covered | tests/cli/test_render_commands.cpp:RenderCommands.FfmpegPathIsNotUsedAndTheDensityMapIsFitted; cli case render_density_auto_fit; tests/gui/test_actions.cpp:ActionTests::densityFit (cc > 0.9, 12 numbers, "global search"); tests/render/test_structure_panel.cpp:StructurePanel.RotationNudgeAndFastQuality; GUI canvas case map_move_rotate (the nudge's placement against MDATK's) | Spread over several tests. set_rotation is checked by the extent change, not the pixel array. |
| test_density.py::test_cli_density | covered | Mrc.MdatkDensityInfo; cli cases density_fit_save / density_fit_then_placed / density_fit_manual / density_simulate | |
| test_density.py::test_gzip_imod_bytes_and_nstart | covered | Mrc.MdatkGzipImodBytesAndNstart | |
| test_density.py::test_global_search_ignores_unrelated_density_and_validates_steps | covered | DensityFit.GlobalSearchIgnoresUnrelatedDensityAndValidatesSteps; ProjectModel.DensityAngularStepAndPlacement | |
| test_density.py::test_placement_follows_the_molecule_and_failures_degrade | covered | DensityShadow.AnchoredMatchesMdatk; tests/cli/test_render_commands.cpp:RenderCommands.AnchoredPlacementFitsALaterStartFrame; StructurePanel.MapPlacementFollowsALaterStartFrame (figure case density_anchor_start2: the map placed on frame 0's reference with its anchor, inputs.start = 2; the panel's placement equals anchored(transform, anchor, new reference) and MDATK's panel's _to_map within 1e-4), StructurePanel.ShadowFollowsTheLayoutAndAFollowedCentre / DensityPlacementsDegrade; ProjectModel.DensityAngularStepAndPlacement; RenderCommands (bad map: video still made); ActionTests::densityFit (anchor 24 points) | M8: (a) W0-F: a global fit of a noisy map simulated at a known pose (anchor > 3 points, CC > 0.9), then inputs.start = 2: the anchored placement has cc > 0.85 and > the raw transform's + 0.05; (b) W0-E: the structure panel's map placement |
| test_density.py::test_shadow_moves_with_a_followed_centre_residue | covered | StructurePanel.ShadowFollowsTheLayoutAndAFollowedCentre | |
| **tests/test_basepairs.py** | | | |
| test_basepairs.py::test_helper_builds_realistic_pairs | n/a | (make_secstruct_cases.py builds the detector geometries with this same helper) | Tests MDATK's own test fixture. The C++ port of partner() in tests/chem/test_annotate.cpp has no realism check. |
| test_basepairs.py::test_canonical_pairs_detected[7 params] (7 rows) | covered | tests/chem/test_secstruct.cpp:Secstruct.DetectorCases ("canonical (...)" cases, all 7 name pairs) | NA-01 applied to MDATK in the generator. |
| test_basepairs.py::test_wobble_optional_and_cutoff | covered | Secstruct.DetectorCases ("wobble off", "wobble far cutoff 3.5/4.0") | |
| test_basepairs.py::test_stacked_neighbours_are_not_pairs | covered | Secstruct.DetectorCases ("stacked", "stacked without C1'") | |
| test_basepairs.py::test_score_ties_go_to_the_ideal_c1_distance | covered | Secstruct.ScoreTiesGoToTheIdealC1Distance | |
| test_basepairs.py::test_gc_needs_two_of_three_bonds | covered | Secstruct.DetectorCases ("gc two of three") | |
| test_basepairs.py::test_conflicts_resolved_by_distance | covered | Secstruct.DetectorCases ("conflict", "conflict loser pairs elsewhere") | |
| test_basepairs.py::test_non_nucleotides_never_pair | covered | Secstruct.DetectorCases ("non-nucleotide ...", "lanthanum"); Secstruct.NonNucleotidesHaveNoRules | |
| test_basepairs.py::test_analysis_rows_align_with_trace_and_stride | covered | tests/analysis/test_basepairs.cpp:BasePairs.RowsAlignWithTraceAndStride | Checks the raw map arrays rather than Dataset.pairmap/series. |
| test_basepairs.py::test_analysis_uses_structure_residues_only | covered | BasePairs.StructureResiduesOnlyAndLRna; tests/analysis/test_pipeline.cpp:Pipeline.RequiredAnalysesAsMdatk | required_analyses for a contact_map series is checked with hbonds@.../map ("panels_series"), not basepairs/map; same rule. |
| test_basepairs.py::test_l_rna_residues_pair | covered | BasePairs.StructureResiduesOnlyAndLRna | |
| test_basepairs.py::test_barnaba_engine_mapping[False] | different | BasePairs.BarnabaFallsBackToBuiltin | DIFFERENCES "No Barnaba". |
| test_basepairs.py::test_barnaba_engine_mapping[True] | different | same | Same. |
| test_basepairs.py::test_barnaba_mapping_survives_skipped_residues | different | same | Same. |
| test_basepairs.py::test_barnaba_missing_is_a_clear_error | different | same | Same: a warning and the builtin detector, not RuntimeError. |
| test_basepairs.py::test_real_barnaba_on_ideal_pairs | different | same | Same (MDATK skips without barnaba). |
| **tests/test_annotate.py** | | | |
| test_annotate.py::test_builtin_records_and_placement | covered | tests/chem/test_annotate.cpp:AnnotateMdatk.test_builtin_records_and_placement | D13: "MDBridge BASE-PAIR ANNOTATION". CH-14: no pip hint. |
| test_annotate.py::test_options_and_l_rna | covered | AnnotateMdatk.test_options_and_l_rna | |
| test_annotate.py::test_dotbracket_wrapped_to_60_characters | covered | AnnotateMdatk.test_dotbracket_wrapped_to_60_characters | |
| test_annotate.py::test_barnaba_records | different | AnnotateMdatk.test_barnaba_records | CH-14. |
| test_annotate.py::test_cli_annotate_logs_step | covered | AnnotateMdatk.test_cli_annotate_logs_step; cli cases pdb_annotate_step_log, pdb_annotate_barnaba | `--engine barnaba` succeeds with the warning (CH-14). |
| test_annotate.py::test_real_barnaba_annotation | different | AnnotateMdatk.test_real_barnaba_annotation | CH-14. |
| test_annotate.py::test_strands_from_ter_segments_ions_and_verbatim_models | covered | AnnotateMdatk.test_strands_from_ter_segments_ions_and_verbatim_models | |
| test_annotate.py::test_clean_drops_stale_annotation_master_and_missing_barnaba | covered | AnnotateMdatk.test_clean_drops_stale_annotation_master_and_missing_barnaba | The last part follows CH-14. |

## M8 parity audit 3: MDATK v0.0.4.1 tests -> MDBridge counterparts

Scope: tests/test_projectfile.py, test_gui.py, test_seqpanels.py, test_molecule_geometry.py, test_analyses.py,
test_packaging.py, test_config_selections.py, test_v002.py, test_secstruct.py, test_render_cache.py,
test_pipeline.py, test_citations.py (113 test functions). One row per test function; parametrized cases
are named in the note (all cases of a function share its status unless the note says otherwise).
Paths are relative to the repository root. "cli_parity:<case>" is a case of tests/parity/cli_parity.py.
"GUI case <topic>/<name>" is tests/data/gui/<topic>/<name>.json (tests/parity/make_gui_cases.py), replayed by
tests/gui/test_gui.cpp GuiTests::cases.

Counts: covered 91, partial 17, missing 1, different 2, n/a 2.

| MDATK file::test | status | MDBridge counterpart (path:test) | note |
|---|---|---|---|
| test_projectfile.py::test_every_entry_is_commented | covered | tests/core/test_project_io.cpp:ProjectIo.EveryEntryIsCommented | same project; also byte-compared with golden_test_every_entry.mdatk.toml |
| test_projectfile.py::test_optional_values_and_round_trip | covered | tests/core/test_project_io.cpp:ProjectIo.OptionalValuesAndRoundTrip; tests/core/test_project_model.cpp:ProjectModel.OptionalValuesRoundTrip | `# stop =   (not set)` line, None kept, double round trip |
| test_projectfile.py::test_examples_load_and_rewrite_identically | covered | tests/core/test_project_io.cpp:ProjectIo.EmptyFileLoadsAsTheDefaults | v0.0.4.1's examples/*.mdatk.toml are empty files; the C++ test loads an empty file, saves, reloads equal. PlannerProjectsRewriteIdentically adds richer files |
| test_projectfile.py::test_step_log_append_keep_and_split | covered | tests/core/test_step_log.cpp:StepLog.AppendKeepAndSplit | every assertion ported (truncation, failed entry, save keeps log, split at 1000 bytes, log_file, marker) |
| test_projectfile.py::test_params_log_is_never_logged_into | covered | tests/core/test_step_log.cpp:StepLog.ParamsLogIsNeverLoggedInto | |
| test_projectfile.py::test_recent_projects | covered | tests/core/test_project_io.cpp:ProjectIo.RecentProjects | 12 saved, 10 kept, missing file skipped |
| test_projectfile.py::test_tomlio_values_round_trip | covered | tests/core/test_text.cpp:TomlWriter.MatchesMdatkTomlio, TomlWriter.ValuesRoundTripAsMdatk; tests/core/test_toml_writer.cpp:TomlWriterVectors.* | W0-F: read back: f (1e-7), the long list, t.v (array of tables), "k" dropped from t, "weird key" (the golden data and MDATK's own data of 60 items) |
| test_projectfile.py::test_runner_runs_logs_and_stops | covered | tests/workflow/test_runner.cpp:Runner.RunsLogsAndStops | |
| test_projectfile.py::test_params_log_is_never_overwritten_by_save | covered | tests/core/test_project_io.cpp:ProjectIo.ParamsLogIsNeverOverwrittenBySave | |
| test_projectfile.py::test_concurrent_saves_and_log_appends_keep_every_entry | covered | tests/core/test_step_log.cpp:StepLog.ConcurrentSavesAndAppendsKeepEveryEntry | |
| test_projectfile.py::test_undecodable_file_names_do_not_break_the_log | covered | tests/core/test_step_log.cpp:StepLog.UndecodableFileNamesDoNotBreakTheLog | |
| test_projectfile.py::test_runner_stops_the_script_on_keyboard_interrupt_and_keeps_output | covered | tests/workflow/test_runner.cpp:Runner.KeyboardInterruptStopsTheScriptAndKeepsOutput | |
| test_projectfile.py::test_cli_replay_of_a_params_log_uses_the_run_folders | covered | cli_parity:render_from_params_log (also init_from_params_log) | replays `render -p results/MDATK_params_log.toml` after a render and compares outputs in the run folder; MDATK's second command was `charts --from-cache`, here `render` |
| test_gui.py::test_widgets_roundtrip_project | covered | GUI cases roundtrip/open_save_{default,full,handwritten,datetimes,missing_log} (+ lossy_values, relative_paths) | saved file compared with MDATK's; AP-01..AP-06 improvements |
| test_gui.py::test_canvas_shows_layout_with_example_data | covered | tests/gui/test_canvas.cpp:CanvasTests::canvasShowsLayout (incl. the canvas's watermark "Example data", PreviewWidget::watermark); tests/gui/test_window.cpp:WindowTests::layoutAndShortcuts (side bar 520 px), pagesFitTheSideBar (nothing wider than the side bar) | slots == panels, structure slot 0, default page, openSection, watermark (M8 W0-E) |
| test_gui.py::test_drag_rotates_structure_and_swaps_panels | covered | tests/gui/test_canvas.cpp:CanvasTests::dragRotatesAndSwapsPanels; GUI case canvas/drag_rotate_swap | +20 deg for 40 px, slot swap |
| test_gui.py::test_panel_group_dropdowns_and_auto_title | covered | GUI case pages/layout_page (slots snapshots incl. titles, group_b_enabled); tests/gui/test_canvas.cpp:CanvasTests::groupedSeriesShowTheirGroups; tests/gui/test_group_pages.cpp (analysis group drop-downs) | contacts@Target+Aptamer key, automatic title, typed title kept: the case; a slot loaded with `rmsd@Aptamer/Backbone` shows data rmsd/Backbone, group A Aptamer, group B disabled (M8 W0-E) |
| test_gui.py::test_swatch_survives_selection | covered | tests/gui/test_forms.cpp:FormsTest::coloursAreKeptAsTyped; tests/gui/test_group_pages.cpp (swatch of the colour cell); GUI case pages/groups_page | valid colour -> swatch, invalid -> none; GTK's 26 px pixbuf width is widget detail |
| test_gui.py::test_real_frame_preview_and_render | covered | tests/gui/test_actions.cpp:ActionTests::realFramePreviewAndRender | 24 residues, sequence, two chains, one info message, one video remembered; the canvas's watermark ends with "(structure: reference frame)" once the frame is loaded (M8 W0-E) |
| test_gui.py::test_density_map_fit_shadow_and_drag | covered | tests/gui/test_actions.cpp:ActionTests::densityFit; GUI cases canvas/map_move_rotate, canvas/density_fit; tests/gui/test_pages.cpp:PagesTest::anotherMapForgetsThePlacementInOneStep | fit CC > 0.9, status, anchor, map-mode drag/shift-rotate (recorded transforms), refine, clear, centre, other map forgets |
| test_gui.py::test_representation_editor_and_3d_preview | covered | tests/gui/test_pages.cpp:PagesTest::representationEditorRowsRoundTrip; GUI case pages/structure_page; tests/gui/test_canvas.cpp:CanvasTests::threeDLayerIsFastWhileDragging; tests/render/test_structure_panel.cpp:StructurePanel.FailedRenderFallsBackToThe2dTrace (no 2D points when 3D draws) | editor rows; in the window, a cartoon's 3D layer is once among the canvas's moving artists, at "fast" quality during a drag and "high" after the release (PreviewWidget::stageQuality, movingStageImages; M8 W0-E) |
| test_gui.py::test_pdb_tools_window_checks_and_cleans | covered | tests/gui/test_tools.cpp:ToolTests::pdbToolsWindowChecksAndCleans; GUI case tools/* | every assertion ported |
| test_gui.py::test_citation_text_lists_project_resources | covered | tests/gui/test_actions.cpp:ActionTests::citationTextListsProjectResources | non-empty text |
| test_gui.py::test_slot_defaults_for_residue_panels_and_wheel_zoom | covered | tests/gui/test_canvas.cpp:CanvasTests::slotDefaultsAndWheelZoom; GUI case canvas/wheel_zoom | |
| test_gui.py::test_value_widgets_ignore_the_mouse_wheel | covered | tests/gui/test_forms.cpp:FormsTest::valueWidgetsIgnoreTheMouseWheel; tests/gui/test_pages.cpp:PagesTest::valueWidgetsIgnoreTheMouseWheel; tests/gui/test_tools.cpp:ToolTests::everyControlIsNamedAndReachable; tests/gui/test_wizard.cpp:WizardTests::valueWidgetsIgnoreTheMouseWheel (amber-build, every page; a wheel over a spin box keeps its value); tests/gui/test_planner.cpp:PlannerTests::valueWidgetsIgnoreTheMouseWheel | forms, pages, PDB tools, builder, step wizard and planner window walked (M8 W0-E) |
| test_gui.py::test_builder_non_wc_helix_builds_in_the_background | covered | tests/gui/test_tools.cpp:ToolTests::builderNonWcHelixBuildsInTheBackground | |
| test_seqpanels.py::test_one_letter_codes | covered | tests/render/test_seqpanels.cpp:SeqPanels.OneLetterCodes; tests/render/test_shading.cpp:Shading.OneLetterCodes | |
| test_seqpanels.py::test_residue_rows_by_chain_and_number | covered | tests/render/test_seqpanels.cpp:SeqPanels.ResidueRowsByChainAndNumber | |
| test_seqpanels.py::test_strip_layouts_put_the_last_slot_across_the_bottom | covered | tests/render/test_seqpanels.cpp:SeqPanels.StripLayoutsPutTheLastSlotAcrossTheBottom | loops over every *_strip preset (MDATK's parametrization); slot, ratio, height/width; every panel ok (M8 W0-E) |
| test_seqpanels.py::test_sequence_panel_wraps_and_warns | covered | tests/render/test_seqpanels.cpp:SeqPanels.SequenceWrapsAndWarns | |
| test_seqpanels.py::test_secondary_panel_pairs_change_with_the_frames | covered | tests/render/test_seqpanels.cpp:SeqPanels.SecondaryPanelPairsChangeWithTheFrames | |
| test_seqpanels.py::test_secondary_panel_from_dotbracket | covered | tests/render/test_seqpanels.cpp:SeqPanels.SecondaryPanelFromDotbracket | |
| test_seqpanels.py::test_secondary_panel_requires_the_basepair_analysis | covered | tests/render/test_seqpanels.cpp:SeqPanels.SecondaryPanelRequiresTheBasepairAnalysis | |
| test_seqpanels.py::test_structure_zoom_and_centre | covered | tests/render/test_structure_panel.cpp:StructurePanel.ZoomAndCentre | |
| test_seqpanels.py::test_followed_centre_moves_the_model_with_the_residue | covered | tests/render/test_structure_panel.cpp:StructurePanel.FollowedCentreMovesTheModelWithTheResidue | |
| test_seqpanels.py::test_long_chain_names_are_kept | covered | tests/core/test_topology.cpp:Topology.ChainIdsAndNamesMatchMdatk (case "Universe.empty (test_long_chain_names_are_kept)"); tests/render/test_seqpanels.cpp:SeqPanels.LongChainNamesAreKept | W0-F: an existing counterpart the audit missed: the topology case builds MDATK's topology (4 residues, chainIDs RNA_chain_A x2, RNA_chain_B x2, segid SYSTEM) and compares core::chainNames / chainIds with MDATK's recorded [RNA_chain_A x2, RNA_chain_B x2] and [0, 0, 1, 1] (tests/data/topology/golden_model.json) |
| test_seqpanels.py::test_labels_drawn_over_animated_layers_are_animated | covered | tests/render/test_seqpanels.cpp:SeqPanels.LabelsDrawnOverAnimatedLayersAreAnimated | |
| test_seqpanels.py::test_sequence_chain_label_never_ends_a_row | covered | tests/render/test_seqpanels.cpp:SeqPanels.SequenceChainLabelNeverEndsARow | |
| test_molecule_geometry.py::test_names_and_letters | covered | tests/render/test_molecule_geometry.cpp:MoleculeGeometry.NamesAndLetters | + CH (CH-22) and recorded MDATK cases |
| test_molecule_geometry.py::test_catmull_rom_interpolates_and_differentiates | covered | tests/render/test_molecule_geometry.cpp:MoleculeGeometry.CatmullRomInterpolatesAndDifferentiates | own random points (mt19937), same checks |
| test_molecule_geometry.py::test_sweep_faces_close_and_frames_are_orthonormal | covered | tests/render/test_molecule_geometry.cpp:MoleculeGeometry.SweepFacesCloseAndFramesAreOrthonormal | |
| test_molecule_geometry.py::test_ring_slab_is_closed_with_outward_normals | covered | tests/render/test_molecule_geometry.cpp:MoleculeGeometry.RingSlabIsClosedWithOutwardNormals | |
| test_molecule_geometry.py::test_topology_roles | covered | tests/render/test_molecule_geometry.cpp:MoleculeGeometry.TopologyRoles, MoleculeGeometryParity.TopologyRoles | rings and glycosidic atoms also equal MDATK's recorded arrays |
| test_molecule_geometry.py::test_styles_build_outward_meshes_for_selected_residues | covered | tests/render/test_molecule_geometry.cpp:MoleculeGeometry.StylesBuildOutwardMeshesForSelectedResidues | parametrization sorted(STYLES): loops over styleNames() |
| test_molecule_geometry.py::test_banded_spline_matches_dense | covered | tests/render/test_molecule_geometry.cpp:MoleculeGeometry.BandedSplineMatchesDense | |
| test_molecule_geometry.py::test_charmm_names_and_bases_told_by_their_atoms | covered | tests/render/test_molecule_geometry.cpp:MoleculeGeometry.CharmmNamesAndBasesToldByTheirAtoms | topology from make_molecule_geometry_cases.py |
| test_molecule_geometry.py::test_undrawable_residues_fall_back | covered | tests/render/test_molecule_geometry.cpp:MoleculeGeometry.UndrawableResiduesFallBack | |
| test_molecule_geometry.py::test_protein_segments_get_a_round_tube | covered | tests/render/test_molecule_geometry.cpp:MoleculeGeometry.ProteinSegmentsGetARoundTube | |
| test_molecule_geometry.py::test_cartoon_rungs_are_closed_by_balls | covered | tests/render/test_molecule_geometry.cpp:MoleculeGeometry.CartoonRungsAreClosedByBalls | |
| test_analyses.py::test_pairs_within_matches_brute_force_and_pbc | covered | tests/analysis/test_spatial.cpp:PairsWithin.MdatkTestMatchesBruteForce, PairsWithin.MdatkTestPeriodic | |
| test_analyses.py::test_kabsch_recovers_rotation | covered | tests/analysis/test_spatial.cpp:Kabsch.MdatkTestRecoversRotation | |
| test_analyses.py::test_contacts_counts_and_native_fraction | covered | tests/analysis/test_contacts_hbonds.cpp:ContactsHBonds.ContactsCountsAndNativeFraction | |
| test_analyses.py::test_hbond_distance_and_angle | covered | tests/analysis/test_contacts_hbonds.cpp:ContactsHBonds.HBondDistanceAndAngle | with_bonds True/False both looped |
| test_analyses.py::test_mg_bridges_geometry_and_occupancy | covered | tests/analysis/test_mg_stacking.cpp:MgStackingParity.MatchesMdatk (micro_cases mg_default, mg_geometry, mg_outer_shell) | MDATK's micro system (make_analysis_cases.py micro_cases), arrays compared exactly |
| test_analyses.py::test_stacking_criteria | covered | tests/analysis/test_mg_stacking.cpp:MgStackingParity.MatchesMdatk (stacking_default, stacking_offset_3) | same rings |
| test_analyses.py::test_energy_matches_analytic_coulomb_and_lj | different | tests/analysis/test_energy.cpp:Energy.AnalyticCoulombAndLennardJones | AN-25: NA/CL use the TIP3P ion templates (Joung-Cheatham), lj_source "templates" instead of MDATK's generic table; same analytic Coulomb/LJ/force/eps=4r checks on MDBridge's parameters |
| test_analyses.py::test_parm7_lj_table_roundtrip | covered | tests/io/test_parm7.cpp:Parm7.LjTableDemoRoundTrip | |
| test_analyses.py::test_rmsd_superposition | covered | tests/analysis/test_rmsd_analysis.cpp:RmsdAnalysis.SuperpositionRemovesRigidMotion; micro_cases rmsd_* | |
| test_analyses.py::test_demo_system_signals | covered | tests/analysis/test_contacts_hbonds.cpp:ContactsHBonds.DemoSystemSignals; demo_dry_cases default in MgStackingParity / StructureAnalyses.DemoDefault | hbonds and q_native asserted directly; mg inter_bridges, stacking counts and trace shape equal MDATK's demo values |
| test_analyses.py::test_energy_excludes_bonded_pairs_across_groups | covered | tests/analysis/test_energy.cpp:Energy.BondedExclusionPairsAcrossGroups, Energy.MicroCases (energy_exclude_0..4, n_excluded_pairs) | |
| test_packaging.py::test_frozen_helpers_from_source | n/a | - | PyInstaller frozen-app detection (is_frozen, bundle_dir, tools_dir, bundled ffmpeg); MDBridge is a native binary linking FFmpeg |
| test_packaging.py::test_frozen_setup_and_child_env | different | tests/cli/test_cleaning.cpp:Process.ChildEnvironmentLeavesTheAppImageOut, Process.ChildEnvironmentRestoresTheUsersQtPlatform | CMD-07: MDBridge's AppImage child environment (APPDIR entries of LD_LIBRARY_PATH / FONTCONFIG_FILE dropped); PATH/GI_TYPELIB/GDK_PIXBUF/_MEIPASS parts are PyInstaller/GTK-only |
| test_packaging.py::test_runner_guard | covered | tests/workflow/test_runner.cpp:RunnerEnvironment.RunnerProblemWithoutBash; Runner.WindowsDoesNotRunScripts (runJobs raises ScriptFailed when runnerProblem is set) | refusal of a run without bash is asserted on the Windows path only |
| test_packaging.py::test_runner_guard_windows | covered | tests/workflow/test_runner.cpp:Runner.WindowsDoesNotRunScripts | D12 / WR-06 message (WSL, Linux); compiled for Windows only |
| test_packaging.py::test_runner_runs_with_bash | covered | tests/workflow/test_runner.cpp:RunnerEnvironment.RunnerProblemWithoutBash (no problem with bash), Runner.RunsLogsAndStops, Runner.OutputLines | |
| test_packaging.py::test_apprun_dispatch | covered | tests/cli/test_cleaning.cpp:Process.AppRunRecordsTheQtPlatformAndStartsRnado | W0-F: all five of MDATK's cases: [] -> gui, a project file -> gui FILE, ARGV0 /somewhere/mdbridge-gui with --help -> gui --help, --version and demo out passed through |
| test_packaging.py::test_apprun_fallback_libraries | covered | packaging/smoke_test.py --expect-fallback (.github/workflows/ci.yml: none on the build machine, named copies on the bare Rocky system) | both cases (lib the host lacks is supplied, a host lib is not); MDBridge's per-library fallback folders and glvnd unit |
| test_packaging.py::test_trim_lists | n/a | - | PyInstaller bundle trim lists (packaging/trim.py); no equivalent in the C++ AppImage build |
| test_packaging.py::test_spec_and_scripts_parse | covered | .github/workflows/ci.yml (runs build_appimage.sh, check_glibc.sh, build_windows.ps1); Process.AppRunRecordsTheQtPlatformAndStartsRnado (runs AppRun) | mdatk.spec is n/a; the scripts are executed, not only parsed |
| test_packaging.py::test_gui_run_explains_where_scripts_run | covered | tests/gui/test_rnado.cpp:RnadoTests::runsWithoutBashSayWhere | "Scripts written, not run" + runnerProblem text + script path; runs where runnerProblem is set (Windows CI), QSKIP on Linux |
| test_config_selections.py::test_project_roundtrip | covered | tests/core/test_project_io.cpp:ProjectIo.ProjectRoundTrip; tests/core/test_project_model.cpp:ProjectModel.ProjectRoundTrip | incl. stable_hash |
| test_config_selections.py::test_relative_paths_and_aliases | covered | tests/core/test_project_io.cpp:ProjectIo.RelativePathsAndAliases; tests/core/test_project_model.cpp:ProjectModel.RelativePathsAndAliases | warning names not_a_key; PRJ-09 keeps the key (MDBridge's wording asserted) |
| test_config_selections.py::test_type_errors_are_reported | covered | tests/core/test_project_model.cpp:ProjectModel.TypeErrorsAreReported | |
| test_config_selections.py::test_params_log_can_be_replayed | covered | tests/core/test_project_io.cpp:ProjectIo.ParamsLogCanBeReplayed | |
| test_config_selections.py::test_json_presets_are_rejected | covered | tests/core/test_project_io.cpp:ProjectIo.JsonPresetsAreRejected | |
| test_config_selections.py::test_validate_flags_problems | covered | tests/core/test_project_model.cpp:ProjectModel.ValidateFlagsProblems | |
| test_config_selections.py::test_residue_ranges | covered | tests/core/test_selections.cpp:Selections.MdatkExamples, Selections.ResidueRanges | "3:1" and "1-x" in make_selections_cases.py RANGES |
| test_config_selections.py::test_group_expansion_nested_and_errors | covered | tests/core/test_selections.cpp:Selections.MdatkExamples, Selections.GroupsExpandAndResolve | "unknown residue group" / "nested" errors via recorded group:Nope, group:Loop1 cases |
| test_config_selections.py::test_frame_and_time_specs | covered | tests/core/test_selections.cpp:Selections.MdatkExamples, Selections.FrameAndTimeSpecs | "5 parsecs" in TIME_SPECS |
| test_config_selections.py::test_guess_element | covered | tests/core/test_selections.cpp:Selections.Elements (ELEMENT_NAMES: C4', HO2', MG, CA/GLY, Na+) | |
| test_v002.py::test_instance_keys_and_labels | covered | tests/analysis/test_framework.cpp:AnalysisFramework.InstanceKeysAndLabels, AnalysisFramework.Projects (recorded error texts) | W0-F: a group renamed "Bad+Name": core::validate reports "Group name 'Bad+Name' may only contain ..." |
| test_v002.py::test_panel_group_pairs_are_computed_and_cached_separately | covered | tests/analysis/test_pipeline.cpp:Pipeline.RequiredAnalysesAsMdatk (instances, "skipping data source" log), PipelineSequence/AsMdatk.reuse (keys, cache entries, labels, cached re-run logs); contacts@Target+Aptamer values in make_analysis_cases (micro_cases, demo instances) | swapped-group value equality holds by equality with MDATK's values |
| test_v002.py::test_default_backbone_rmsd_and_integer_count_axes | covered | tests/render/test_figure.cpp:FigureCase (ts_counts, dual_axis_counts, ts_two_same_unit: locators, ticks, titles vs Matplotlib); demo RMSD in analysis cases | |
| test_v002.py::test_residue_tags_and_rotation | covered | tests/render/test_shading.cpp:Residues.RowsTagsAndShading (TAGS (5, "1, 12-13")); FigureCase structure_tags; tests/render/test_structure_panel.cpp:StructurePanel.RotationKeepsTheFraming, StructurePanel.RotationNudgeAndFastQuality | tags; set_rotation([0, 90, 0]) changes the view, keeps each view point's norm and leaves the axes limits exactly as they were (M8 W0-E) |
| test_v002.py::test_timestamps_can_be_disabled | covered | tests/cli/test_render_commands.cpp:RenderPipeline.StampedNames, RenderCommands.PdbExportWithoutTimestamps; cli_parity:render_no_stamp | W0-F: export_pdbs end to end with timestamp_files = false and times "" (frames "0, last") writes MDATK_frame_00000.pdb and MDATK_frame_00023.pdb |
| test_v002.py::test_conda_detection_by_cpptraj_binary | covered | tests/core/test_conda.cpp:Conda.EnvironmentsWithCpptrajUnderGivenRoots, Conda.DetectResolveCondaExeAndRunCommand; cli_parity:list_conda, clean_conda_detected, clean_conda_env | W0-F: detectAmbertoolsEnv().prefix, resolveEnv("AmberTools26").root, findCondaExe from the environment's root with CONDA_EXE unset (<root>/bin/conda), runCommand for micromamba (run -n env cpptraj, no --no-capture-output) and for conda |
| test_v002.py::test_cpptraj_runs_inside_conda_env | covered | cli_parity:clean_conda_env, clean_conda_detected, clean_conda_missing, clean_conda_env_missing | fake `conda run --no-capture-output -p PREFIX` and cpptraj; auto-detected env; "not found" |
| test_v002.py::test_example_dataset_matches_layout | covered | tests/render/test_shading.cpp:ExampleDataset.MdatkV002Layout; tests/render/test_plot_panels.cpp:ExampleFigure.V002LayoutAllPanelsDrawn | dataset assertions; build_figure of that large_plus_4 layout at 640 x 360, dpi 40, watermark "Example": all five panels ok, the watermark drawn (M8 W0-E) |
| test_v002.py::test_latest_video | covered | tests/gui/test_actions.cpp:ActionTests::latestVideo | |
| test_secstruct.py::test_parse_simple_hairpin | covered | tests/chem/test_secstruct.cpp:Secstruct.ParseSimpleHairpin | |
| test_secstruct.py::test_parse_pseudoknot_levels_and_letters | covered | tests/chem/test_secstruct.cpp:Secstruct.ParsePseudoknotLevelsAndLetters | |
| test_secstruct.py::test_chain_separators | covered | tests/chem/test_secstruct.cpp:Secstruct.ChainSeparators | all 4 texts |
| test_secstruct.py::test_unbalanced_messages | covered | tests/chem/test_secstruct.cpp:Secstruct.UnbalancedMessages | full messages |
| test_secstruct.py::test_round_trip | covered | tests/chem/test_secstruct.cpp:Secstruct.RoundTrip | all 6 texts |
| test_secstruct.py::test_round_trip_normalises_levels | covered | tests/chem/test_secstruct.cpp:Secstruct.RoundTripNormalisesLevels | both cases |
| test_secstruct.py::test_longest_helix_gets_round_brackets | covered | tests/chem/test_secstruct.cpp:Secstruct.LongestHelixGetsRoundBrackets | |
| test_secstruct.py::test_pairs_to_dotbracket_validation | covered | tests/chem/test_secstruct.cpp:Secstruct.PairsToDotbracketValidation | |
| test_secstruct.py::test_unique_pairs | covered | tests/chem/test_secstruct.cpp:Secstruct.UniquePairs | |
| test_render_cache.py::test_glow_modes | covered | tests/render/test_shading.cpp:Shading.MdatkGlowTest, Shading.GlowModes (input "mdatk_test", every mode incl. disco) | |
| test_render_cache.py::test_static_colors_modes | covered | tests/render/test_shading.cpp:Shading.StaticAndFrameColors | the test's chain/group arrays in make_shading_cases.py color_cases |
| test_render_cache.py::test_euler_roundtrip_and_drag | covered | tests/render/test_shading.cpp:Orientation.EulerRoundTripAndDrag | numpy default_rng(0) reproduced |
| test_render_cache.py::test_layout_slots_tile_without_overlap | covered | tests/core/test_panels.cpp:Panels.LayoutPresets (bounds); tests/render/test_figure.cpp:FigureCase preset_* (every preset's axes positions vs MDATK) | parametrized over all 16 presets; non-overlap/equal sizes follow from position equality with MDATK, not asserted on their own |
| test_render_cache.py::test_cache_roundtrip_and_manifest | covered | tests/analysis/test_pipeline.cpp:Cache.ResultRoundTripAndUnreadableEntries, Cache.NpzRoundTrip, PipelineSequence (manifest, reloaded dataset); tests/core/test_dataset.cpp:Dataset.MdatkCases (pair-map dense) | own cache file names (DIFFERENCES "Own cache files") |
| test_render_cache.py::test_external_table_and_interpolation | covered | tests/io/test_external.cpp:External.MdatkTableAndInterpolation | |
| test_pipeline.py::test_full_run_and_cache_reuse | covered | tests/cli/test_render_commands.cpp:RenderCommands.FullRunStampsEveryFileLogsTheStepAndWritesTheParamsLog; cli_parity:render, render_full; tests/analysis/test_pipeline.cpp:PipelineSequence/AsMdatk.reuse; tests/core/test_project_io.cpp:ProjectFileGolden.ReplaysMdatkSequence | W0-F: the reuse sequence (make_pipeline_cases.py) has a run with visual.rotation and visual.proximity_cutoff changed: every analysis from the cache, no "Analysing" line (MDATK's log, and MDBridge's equal to it) |
| test_pipeline.py::test_rerender_from_cache_without_trajectory | covered | tests/cli/test_render_commands.cpp:RenderCommands.FromCacheRendersWithoutTheTrajectory | |
| test_pipeline.py::test_cancellation | covered | tests/analysis/test_pipeline.cpp:Pipeline.CancellationStoresNothing | incl. an already-cancelled reporter stopping a later run |
| test_pipeline.py::test_frame_selection_and_external | covered | PipelineSequence/AsMdatk.frames_external (start 2, stop 20, step 3 frames); tests/io/test_external.cpp:External.LoadExternal (values on frame axes) | |
| test_pipeline.py::test_invalid_parameters_are_reported | covered | cli_parity:analyze_no_topology; PipelineSequence/AsMdatk.errors (check()) | |
| test_citations.py::test_registry_is_consistent_and_bibtex_parses | covered | tests/core/test_citations.cpp:Citations.TableInvariants, Citations.ReferenceTable, Citations.ResourceTable | W0-A: the invariants asserted (every resource has keys, all in the reference table; text and verified non-empty; "@type{key," with the table's key, balanced braces; ids and keys unique; bibtex of all keys has an entry each), so the CIT-01 / CIT-04 / CIT-06 references are checked; tables equal MDATK's with CIT-01's changes |
| test_citations.py::test_every_resource_a_tool_can_report_is_known | covered | tests/cli/test_citations.cpp:ProjectCitations.EveryResourceAToolCanReportIsKnown | W0-A: every bundled step type that writes files with its defaults and each choice / switch of its options varied; amber-build over every water x Mg2+ model with HMR and L-RNA (MDATK's grid), each option varied on that grid; the Mg2+ sets' resources; pipelineResources: every id must be in the resource table (keysFor / grouped drop unknown ids silently, so this test is the guard) |
| test_citations.py::test_only_used_resources_are_cited | covered | tests/workflow/test_plan_cases.cpp:PlanCases (amber-build variants rna_ff=ol3, nbfix19=False, bph0=False, water=tip4p2005, mg_model=nano+water=tip4p2005: resources vs MDATK); tests/core/test_citations.cpp:Citations.PipelineResources, Citations.MethodsByTheirOriginators | one change per case rather than MDATK's combination |
| test_citations.py::test_script_header_cites_its_own_step_only | covered | tests/cli/test_citations.cpp:ProjectCitations.TheProjectCitesEveryPlannerStep; tests/workflow/test_plan_cases.cpp:PlanCases; tests/workflow/test_plan.cpp:PlanWrite; cli_parity:citations_workflow* | W0-A (CIT-07): the project's keys from a real plan (amber-build TIP4P/2005 + gromacs: abascal2005, abraham2015, case2023, steps in plan order then the pipeline; michaudagrawal2011 not cited, CIT-01), the script header of each step its own, the parameter log's citation_keys; `mdbridge citations` with a plan against MDATK's project_resources |

### Finding (not only a test gap)

src/app/commands/citations.cpp `projectCitations` (About, Export citations, `mdbridge citations`) and
src/app/commands/render_pipeline.cpp:241 (the params log's `citation_keys`) call
`core::citations::projectResources(project, {})`, an empty step list. MDATK's `project_resources(project)`
(mdatk/citations.py:97, used by gui/app.py:1654 and pipeline.py:313) resolves the project's plan when the
workflow has nodes and adds every planner step's resources. So a MDBridge project with planner steps does not
cite AmberTools, GROMACS, the water/ion models etc. in About, `mdbridge citations` or the params log. No
DIFFERENCES entry describes this, and no test has a workflow in its citations project (cli_parity's
citations_* cases, Citations.SettingsAndRunKeys). Read from the code; not run.

Fixed in milestone 8 W0-A (docs/DIFFERENCES.md CIT-07): `app::projectResourceIds` / `app::planStepResources`
(src/app/commands/citations.cpp) resolve the plan with the project's step types and pass every step's
resources; the `citations` command, the parameter log, the analysis window and RNAdo use it; cli_parity's
`citations_workflow*` cases compare `mdbridge citations` with MDATK's for projects with a plan.
