# Milestone 9: MDATK 0.1.4.1's tests that v0.0.4.1 lacks, and their planned counterparts

The test-audit appendix of `docs/specs/m9-plan.md` (wave A1, section 5.1), 2026-12-08: every test function of
MDATK 0.1.4.1's suite (`tests/test_*.py` at f346738, tag `v0.1.4.1`) that MDATK v0.0.4.1 (9875bb6) does not
have, with the feature it tests, what MDBridge has of it, its planned MDBridge counterpart and the wave that
writes it. v0.0.4.1's own 342 functions are `docs/specs/m8-test-audit.md`'s (all covered, different or n/a).

**Method.** Test functions (top level `test*` and `Test*` class methods) by parsing each file; a function
v0.0.4.1 lacks is one whose file and name do not occur in v0.0.4.1's tests (a renamed or moved v0.0.4.1 test
counts as new). "First in" is the first MDATK release whose tests hold the function (tags, and the version
commits of 0.0.5, 0.0.5.1, 0.0.6, 0.0.10, 0.0.17, 0.1.1, 0.1.3). Parametrisations are not expanded. The
feature is the row of m9-plan section 2.1 (numbers) or 2.2 (P1 ... P27); "MDBridge now" is that row's
state (**has**, **partly**, **lacks**, **n/a**). Waves are those of m9-plan 5.1 (A2, R, B1, C1, C2, D1, E1 ...
E4, F1) and **G**: the rest of 0.0.x, a milestone 10 of its own (D12); **none** marks a function whose
feature MDBridge already has (or that does not apply).

**Counterparts.** For a feature MDBridge has, the counterpart named is the MDBridge test or record that
covers it (the bug report's MDBridge ref for the 0.1.2 bug-report tests, the DIFFERENCES ids of the 0.1.x
fixes), taken from MDBridge's records, not confirmed function by function: the milestone's closing audit
confirms each (m9-plan section 7: "every 0.1.4.1 test of the A1 appendix has its counterpart"). For the
features milestone 9 adds, the planned counterpart follows 5.3: C++ tests in the named file, MDATK's own
helper tests run against the helper text MDBridge writes in a regenerate step on 0.1.4.1
(`make_openmm_cases.py`, planned), and the runs with OpenMM in `tests/cli/test_openmm_tools.cpp`, gated by
`MDBRIDGE_TEST_OPENMM` on the md-tools job. A package that writes a counterpart replaces its group's line
here by the test names and status, as `m8-test-audit.md` did.

**The suite in the reference environment.** MDATK 0.1.4.1's whole suite in a Python 3.13 environment with
`tests/parity/requirements-regenerate.txt` (v0.0.4.1's pinned dependencies plus pytest; no OpenMM, GTK or
AmberTools): 2022 passed, 108 skipped (OpenMM, PyGObject / GTK, AmberTools, pycairo), 29 errors (GUI fixtures
importing `gi`), 0 failed.

## Counts

1314 functions in 92 files (0.1.4.1 has 1656 test functions in 101 files).

| Wave | functions | has | partly | lacks | n/a |
|---|---|---|---|---|---|
| A2 | 7 | 7 | 0 | 0 | 0 |
| R | 84 | 44 | 40 | 0 | 0 |
| B1 | 42 | 42 | 0 | 0 | 0 |
| C1 | 15 | 15 | 0 | 0 | 0 |
| C2 | 22 | 4 | 1 | 17 | 0 |
| D1 | 32 | 0 | 5 | 27 | 0 |
| E1 | 43 | 1 | 0 | 42 | 0 |
| E2 | 31 | 0 | 1 | 30 | 0 |
| E3 | 7 | 0 | 0 | 7 | 0 |
| E4 | 34 | 0 | 1 | 33 | 0 |
| F1 | 55 | 0 | 25 | 30 | 0 |
| G | 608 | 1 | 155 | 452 | 0 |
| - (none: MDBridge has it or n/a) | 334 | 324 | 0 | 0 | 10 |
| **total** | **1314** | **438** | **228** | **638** | **10** |

By the MDATK version whose tests first hold the function: 0.0.5 12, 0.0.5.1 5, 0.0.6 1, 0.0.7 11, 0.0.8 59, 0.0.10 118, 0.0.11 47, 0.0.12 315, 0.0.13 195, 0.0.14 19, 0.0.15 26, 0.0.16 3, 0.0.18 12, 0.0.19 2, 0.1.0 112, 0.1.1 7, 0.1.2 154, 0.1.3 39, 0.1.4 177.

### Files

| File | functions | first in | waves |
|---|---|---|---|
| test_openmm_md.py | 29 | 0.1.4 | E1 |
| test_openmm_run.py | 12 | 0.1.4 | E1 |
| test_openmm_implicit.py | 18 | 0.1.4 | E2 |
| test_openmm_implicit_run.py | 13 | 0.1.4 | E2 |
| test_openmm_amoeba.py | 23 | 0.1.4 | E4 |
| test_openmm_amoeba_run.py | 11 | 0.1.4 | E4 |
| test_cluster_profiles.py | 21 | 0.1.0 (20), 0.1.4 (1) | C1 (8), C2 (13) |
| test_cluster_job.py | 9 | 0.1.0 | C2 |
| test_cluster_namd.py | 4 | 0.1.4 | G |
| test_cluster_gui.py | 7 | 0.1.0 | C1 |
| test_hygiene.py | 21 | 0.1.4 | F1 |
| test_hygienestep.py | 13 | 0.1.4 | F1 |
| test_hygiene_gui.py | 1 | 0.1.4 | F1 |
| test_amber_ions_labels.py | 15 | 0.1.4 | D1 |
| test_pdb_large_systems.py | 3 | 0.1.4 | A2 (1), E1 (2) |
| test_plan_consumers.py | 5 | 0.1.4 | A2 |
| test_workflow_gui.py | 10 | 0.0.6 (1), 0.0.7 (3), 0.0.10 (2), 0.0.12 (1), 0.0.13 (1), 0.1.0 (1), 0.1.4 (1) | A2 (1), B1 (2), G (6), - (1) |
| test_launchers.py | 24 | 0.0.12 | R |
| test_packaging.py | 15 | 0.0.11 (12), 0.1.3 (3) | R (9), - (6) |
| test_planner_editing_gui.py | 16 | 0.0.13 (10), 0.1.0 (6) | R |
| test_rnado.py | 28 | 0.0.11 (23), 0.0.13 (3), 0.0.14 (1), 0.1.0 (1) | R (26), G (2) |
| test_rnado_cli.py | 9 | 0.0.11 | R |
| test_amber_stages.py | 36 | 0.0.13 (32), 0.1.0 (4) | B1 |
| test_projectfile.py | 5 | 0.0.11 (1), 0.0.13 (1), 0.1.0 (3) | B1 (1), - (4) |
| test_workflows.py | 24 | 0.0.5 (4), 0.0.5.1 (3), 0.0.10 (1), 0.0.12 (1), 0.0.13 (4), 0.1.0 (11) | B1 (3), D1 (6), G (1), - (14) |
| test_topcheck.py | 11 | 0.0.5 (8), 0.0.5.1 (2), 0.0.10 (1) | D1 |
| test_add_hydrogens.py | 7 | 0.1.4 | E3 |
| test_basepairs.py | 3 | 0.0.13 | F1 |
| test_pdbtools.py | 29 | 0.0.13 (27), 0.1.0 (2) | F1 (16), - (13) |
| test_refine.py | 2 | 0.0.13 (1), 0.1.0 (1) | F1 (1), - (1) |
| test_budget.py | 14 | 0.0.12 | G |
| test_builder.py | 2 | 0.0.13 (1), 0.1.0 (1) | G (1), - (1) |
| test_builder_dna.py | 16 | 0.0.13 | G |
| test_builder_gui.py | 12 | 0.0.13 (10), 0.0.18 (1), 0.1.0 (1) | G (11), - (1) |
| test_buildstep.py | 13 | 0.0.13 | G |
| test_chimera.py | 26 | 0.0.13 | G |
| test_chimera_linked.py | 11 | 0.0.18 | G |
| test_chimerax_qscore.py | 22 | 0.0.12 | G |
| test_commands.py | 14 | 0.0.12 | G |
| test_decoy_validity.py | 12 | 0.0.12 | G |
| test_decoyset.py | 10 | 0.0.12 (9), 0.1.0 (1) | G |
| test_decoyset_gui.py | 1 | 0.0.12 | G |
| test_docs_claims.py | 4 | 0.0.12 | G |
| test_dssr.py | 14 | 0.0.12 | G |
| test_ensemble.py | 58 | 0.0.12 (54), 0.1.0 (4) | G |
| test_folder_tags.py | 22 | 0.0.13 | G |
| test_folder_tags_gui.py | 5 | 0.0.13 (4), 0.1.0 (1) | G |
| test_interfaces.py | 27 | 0.0.12 | G |
| test_interfacestep.py | 9 | 0.0.12 | G |
| test_ldna_library.py | 19 | 0.0.14 (13), 0.0.19 (1), 0.1.0 (5) | G |
| test_lrna_library.py | 16 | 0.0.10 (15), 0.0.19 (1) | G |
| test_lrna_naming.py | 14 | 0.0.10 (13), 0.0.13 (1) | G |
| test_modelcheck.py | 50 | 0.0.12 (41), 0.0.13 (8), 0.1.0 (1) | G |
| test_namd_mdff_prep.py | 40 | 0.0.8 (34), 0.0.15 (4), 0.1.0 (2) | G |
| test_namd_mdff_tool.py | 31 | 0.0.8 (24), 0.0.15 (6), 0.1.0 (1) | G |
| test_planner_layout_gui.py | 6 | 0.0.15 | G |
| test_programs_check.py | 11 | 0.0.15 (10), 0.1.0 (1) | G |
| test_rosetta_frames.py | 32 | 0.0.12 (26), 0.1.0 (6) | G |
| test_rosetta_provenance.py | 8 | 0.0.12 | G |
| test_run_budget_gui.py | 4 | 0.0.12 | G |
| test_runner.py | 21 | 0.0.7 (8), 0.0.11 (2), 0.0.12 (5), 0.0.13 (5), 0.1.0 (1) | G (12), - (9) |
| test_runstate.py | 12 | 0.0.10 | G |
| test_supersede.py | 22 | 0.0.12 (17), 0.0.13 (4), 0.1.0 (1) | G |
| test_supersede_gui.py | 5 | 0.0.12 (3), 0.0.13 (2) | G |
| test_userscript.py | 22 | 0.0.10 (21), 0.0.13 (1) | G |
| test_userscript_gui.py | 1 | 0.0.10 | G |
| test_analyses.py | 8 | 0.1.0 | - |
| test_bugreport_analysis.py | 35 | 0.1.2 | - |
| test_bugreport_builder_geometry.py | 10 | 0.1.3 | - |
| test_bugreport_builder_hydrogens.py | 7 | 0.1.3 | - |
| test_bugreport_builder_rules.py | 15 | 0.1.3 | - |
| test_bugreport_gui.py | 37 | 0.1.2 | - |
| test_bugreport_pdb.py | 8 | 0.1.2 | - |
| test_bugreport_readers.py | 38 | 0.1.2 | - |
| test_bugreport_render.py | 36 | 0.1.2 | - |
| test_citations.py | 1 | 0.1.3 | - |
| test_cleaning.py | 1 | 0.1.0 | - |
| test_cli.py | 1 | 0.1.0 | - |
| test_cursors.py | 4 | 0.0.10 | - |
| test_generic_lj.py | 7 | 0.1.1 | - |
| test_golden.py | 1 | 0.0.8 | - |
| test_groups.py | 19 | 0.0.10 | - |
| test_groups_gui.py | 10 | 0.0.10 (9), 0.1.0 (1) | - |
| test_gui.py | 6 | 0.0.10 (3), 0.1.0 (3) | - |
| test_helix_dist_dna.py | 3 | 0.0.16 | - |
| test_nbfix19.py | 3 | 0.1.3 | - |
| test_pipeline.py | 3 | 0.1.0 | - |
| test_problems.py | 17 | 0.0.10 | - |
| test_process_lifetime.py | 5 | 0.0.12 | - |
| test_render_cache.py | 3 | 0.1.0 | - |
| test_seqpanels.py | 1 | 0.1.0 | - |
| test_shell_env.py | 5 | 0.0.14 | - |

### Functions by file

Each group: wave · feature (m9-plan row) · MDBridge now · planned counterpart, then the functions (the MDATK version that first has each in brackets).

#### test_openmm_md.py (29)

- **E1** · 4-11 openmm-md · lacks · tests/workflow/test_openmm.cpp; make_openmm_cases.py (MDATK's test on the helper text MDBridge writes, regenerate step on 0.1.4.1): `test_the_step_is_registered_in_the_openmm_category_and_cites_openmm` (0.1.4), `test_default_stages_mirror_the_amber_md_step` (0.1.4), `test_time_step_rules_follow_amber_md` (0.1.4), `test_stage_checks` (0.1.4), `test_topology_facts_from_the_amber_build` (0.1.4), `test_checks_with_the_topology_on_disk` (0.1.4), `test_generated_scripts_and_helper_settings` (0.1.4), `test_a_main_script_that_only_waits_needs_no_openmm` (0.1.4), `test_the_previous_reference_follows_the_runs` (0.1.4), `test_the_generated_helper_runs_without_openmm_for_masks` (0.1.4), `test_the_energy_check_and_sander` (0.1.4), `test_compare_with_sander_terms` (0.1.4), `test_scripts_resume_and_wait_for_the_separate_script` (0.1.4), `test_without_resume_every_run_runs_again` (0.1.4), `test_finish_marks_and_the_runs_of_the_separate_script` (0.1.4), `test_the_cluster_job_estimate_uses_openmm_speeds` (0.1.4), `test_run_resources` (0.1.4), `test_plan_amber_build_to_openmm_to_analysis_and_on` (0.1.4), `test_a_project_file_round_trip_keeps_the_stages` (0.1.4), `test_amber_masks_select_what_mdanalysis_selects` (0.1.4), `test_amber_masks_on_the_rna_fixture` (0.1.4), `test_flat_bottom_potential_is_amber_s` (0.1.4), `test_disang_files` (0.1.4), `test_box_vectors_and_the_cutoff_limit` (0.1.4), `test_amber_restarts_ascii_and_netcdf` (0.1.4), `test_tempi_counts_only_for_new_velocities_or_a_ramp` (0.1.4), `test_the_npt_stages_follow_the_solvent` (0.1.4), `test_cuda_errors_of_the_machine_are_explained` (0.1.4)
- **E1** · 10 OpenMM speeds in the profiles · has · tests/workflow/test_cluster_profiles.cpp (C1; the OpenMM step's job estimate with E1 / C2): `test_cluster_profiles_learn_openmm_speeds_apart_from_pmemd` (0.1.4) `ClusterProfiles.OpenmmSpeedsAreLearntApartFromPmemdByEngine`

#### test_openmm_run.py (12)

- **E1** · 4-9 openmm-md runs · lacks · tests/cli/test_openmm_tools.cpp (MDBRIDGE_TEST_OPENMM, md-tools job): `test_every_stage_kind_runs_and_the_outputs_are_readable` (0.1.4), `test_an_interrupted_run_continues_from_its_checkpoint` (0.1.4), `test_positional_restraints_hold_their_atoms` (0.1.4), `test_the_restraint_reference_is_periodic` (0.1.4), `test_distance_restraint_energies_are_amber_s` (0.1.4), `test_an_off_diagonal_lennard_jones_pair_is_kept` (0.1.4), `test_12_6_4_c_coefficients_are_applied` (0.1.4), `test_nbfix_and_12_6_4_in_the_solvated_system_match_a_hand_sum` (0.1.4), `test_an_nbfix_topology_runs_with_pme` (0.1.4), `test_four_site_water_becomes_virtual_sites` (0.1.4), `test_four_site_water_and_hmr_run` (0.1.4), `test_energy_terms_add_up_and_compare_with_sander_output` (0.1.4)

#### test_openmm_implicit.py (18)

- **E2** · 32-36, 39, 40 implicit solvent, AMOEBA ions, XTC · lacks · tests/workflow/test_openmm.cpp; make_openmm_cases.py (MDATK's test on the helper text MDBridge writes, regenerate step on 0.1.4.1): `test_the_new_options_and_their_defaults_keep_the_step_as_it_was` (0.1.4), `test_project_files_of_before_load_unchanged` (0.1.4), `test_generalized_born_on_a_dry_amber_topology` (0.1.4), `test_implicit_solvent_refuses_a_solvated_topology_and_constant_pressure` (0.1.4), `test_the_radii_set_of_the_topology_against_the_model` (0.1.4), `test_l_nucleotides_with_gbn2_are_noted_and_their_egb_not_compared_with_sander` (0.1.4), `test_compare_with_sander_includes_egb` (0.1.4), `test_the_amber_build_writes_the_gb_radii_and_reports_them` (0.1.4), `test_plan_dry_amber_build_to_gb_to_analysis_and_vmd_with_xtc` (0.1.4), `test_amoeba_in_generalized_kirkwood` (0.1.4), `test_a_structure_file_in_generalized_kirkwood` (0.1.4), `test_each_setting_cites_what_it_uses` (0.1.4), `test_every_salt_and_divalent_ion_is_counted_and_named` (0.1.4), `test_masks_leave_every_ion_of_the_system_out_of_the_solute` (0.1.4), `test_strontium_and_barium_note_the_openmm_version_they_need` (0.1.4), `test_xtc_trajectories_on_the_port_and_in_the_scripts` (0.1.4), `test_the_helper_counts_and_cuts_xtc_frames` (0.1.4)
- **E2** · 35 implicit-solvent engines · partly · tests/workflow/test_cluster_profiles.cpp (C1: the speeds learnt and used by engine, `ClusterProfiles.OpenmmSpeedsAreLearntApartFromPmemdByEngine`, `ClusterRecord.*`; the step's engine by its settings with E2): `test_implicit_solvent_speeds_are_learnt_and_used_as_engines_of_their_own` (0.1.4)

#### test_openmm_implicit_run.py (13)

- **E2** · 32-36 implicit solvent runs · lacks · tests/cli/test_openmm_tools.cpp (MDBRIDGE_TEST_OPENMM, md-tools job): `test_generalized_born_stages_run_through_the_generated_scripts` (0.1.4), `test_each_model_is_openmm_s_own_for_the_same_rna` (0.1.4), `test_gbn2_gives_every_nucleotide_name_the_nucleic_acid_parameters` (0.1.4), `test_a_mirrored_strand_with_l_names_has_the_same_gb_energy_and_mirrored_forces` (0.1.4), `test_off_diagonal_pairs_and_12_6_4_terms_stay_beside_the_gb_force` (0.1.4), `test_the_energy_check_writes_egb_for_the_sander_comparison` (0.1.4), `test_a_d_strand_and_its_mirror_image_in_generalized_kirkwood` (0.1.4), `test_generalized_kirkwood_in_the_mirror_check_the_groups_and_the_reference_check` (0.1.4), `test_an_l_strand_in_generalized_kirkwood_runs_every_stage_kind` (0.1.4), `test_every_ion_is_placed_and_matched_by_its_template` (0.1.4), `test_the_setup_places_the_chosen_ions_or_refuses_strontium_before_openmm_8_4` (0.1.4), `test_an_interrupted_xtc_run_continues_without_a_frame_twice` (0.1.4), `test_xtc_on_an_openmm_without_it_stops_before_anything_runs` (0.1.4)

#### test_openmm_amoeba.py (23)

- **E4** · 20-29 AMOEBA · lacks · tests/workflow/test_openmm_amoeba.cpp; make_openmm_cases.py (MDATK's test on the helper text MDBridge writes, regenerate step on 0.1.4.1): `test_ion_counts_follow_openmm_s_modeller` (0.1.4), `test_amoeba_defaults_follow_the_owner_s_choices` (0.1.4), `test_switching_to_amoeba_keeps_the_default_stages_valid` (0.1.4), `test_the_ports_follow_the_source` (0.1.4), `test_outputs_carry_the_hands_and_the_system` (0.1.4), `test_time_steps_of_an_amoeba_system` (0.1.4), `test_notes_and_warnings_of_the_amoeba_source` (0.1.4), `test_structures_amoeba_refuses_by_their_port_data` (0.1.4), `test_the_structure_builder_reports_hydrogens_and_5_phosphates` (0.1.4), `test_structure_files_amoeba_refuses` (0.1.4), `test_masks_of_an_amoeba_system` (0.1.4), `test_helix_restraints_are_found_by_the_disang_comments` (0.1.4), `test_generated_scripts_and_helper_settings` (0.1.4), `test_a_step_that_continues_another_amoeba_step` (0.1.4), `test_scripts_run_the_setup_once_and_resume` (0.1.4), `test_the_cluster_job_counts_the_atoms_of_the_amoeba_system` (0.1.4), `test_only_what_is_used_is_cited` (0.1.4), `test_plan_builder_to_amoeba_to_analysis_vmd_and_another_amoeba_step` (0.1.4), `test_nucleotide_names_of_every_scheme_map_onto_openmm_s_standard_names` (0.1.4), `test_hands_and_the_copy_openmm_reads` (0.1.4), `test_amoeba14_parameters_are_laury_s_table_1` (0.1.4), `test_the_helper_s_mask_topology_of_a_pdb` (0.1.4)
- **E4** · 29 AMOEBA speeds · partly · tests/workflow/test_cluster_profiles.cpp (C1: `openmm-amoeba` learnt and used apart, `ClusterProfiles.OpenmmSpeedsAreLearntApartFromPmemdByEngine`, `ClusterRecord.Estimates`; the step's `cluster_work` with E4): `test_amoeba_speeds_are_learnt_and_used_apart` (0.1.4)

#### test_openmm_amoeba_run.py (11)

- **E4** · 20-29 AMOEBA runs, mirror test (5.4.1) · lacks · tests/cli/test_openmm_tools.cpp (MDBRIDGE_TEST_OPENMM, md-tools job): `test_an_l_strand_runs_every_stage_kind_and_keeps_its_names_and_hands` (0.1.4), `test_a_cube_with_magnesium_at_2_fs_and_helix_restraints` (0.1.4), `test_an_interrupted_amoeba_run_continues_and_another_step_continues_the_state` (0.1.4), `test_a_d_strand_and_its_mirror_image_have_the_same_energy_and_mirrored_forces` (0.1.4), `test_parameters_that_are_not_mirror_symmetric_are_refused` (0.1.4), `test_the_reference_check_compares_a_platform_with_the_cpu_reference` (0.1.4), `test_the_mirror_check_knows_the_force_names_of_openmm_8_3` (0.1.4), `test_the_water_is_placed_with_fixed_charge_radii_on_every_openmm_version` (0.1.4), `test_the_helper_places_the_ions_seeded_and_counted_as_openmm_counts_them` (0.1.4), `test_amoeba14_water_is_converted_as_openmm_converted_amoeba03` (0.1.4), `test_the_setup_refuses_what_amoeba_cannot_describe` (0.1.4)

#### test_cluster_profiles.py (21)

- **C1** · 69, 70 profiles, speeds, estimate · has · tests/workflow/test_cluster_profiles.cpp (`ClusterProfiles.*`; MDATK 0.1.4.1's behaviour recorded by tests/parity/make_cluster_cases.py and replayed in `ClusterRecord.*`), tests/cli/test_cluster_commands.cpp (CL-01 ... CL-07): `test_profiles_are_kept_per_user_and_outside_projects` (0.1.0) `ProfilesAreKeptPerUserAndOutsideProjects`, `test_speeds_come_from_finished_pmemd_cuda_runs` (0.1.0) `SpeedsComeFromFinishedPmemdCudaRuns`, `test_the_time_step_is_the_one_pmemd_reports` (0.1.0) `TheTimeStepIsTheOnePmemdReports`, `test_the_wall_time_scales_with_atoms_time_step_and_ns` (0.1.0) `TheWallTimeScalesWithAtomsTimeStepAndNs`, `test_cli_cluster_learn_and_list` (0.1.0) `ClusterCommands.CliClusterLearnAndList` (and `ClusterCommands.MatchMdatk`), `test_a_profiles_file_edited_by_hand_still_loads` (0.1.0) `AProfilesFileEditedByHandStillLoads`, `test_learning_a_run_again_adds_nothing_and_short_time_options_are_wall_times` (0.1.0) `LearningARunAgainAddsNothingAndShortTimeOptionsAreWallTimes`, `test_a_profiles_file_that_is_no_text_or_no_list_gives_no_profiles` (0.1.0) `AProfilesFileThatIsNoTextOrNoListGivesNoProfiles`
- **C2** · 70 the profiles' functions behind the jobs · has · tests/workflow/test_cluster_profiles.cpp (written in C1): `test_queue_choice_and_jobs_in_a_row` (0.1.0) `ClusterProfiles.QueueChoiceAndJobsInARow`, `test_time_directives` (0.1.0) `TimeDirectives`, `test_a_queue_limit_in_tenths_of_an_hour_is_not_exceeded` (0.1.0) `AQueueLimitInTenthsOfAnHourIsNotExceeded`, `test_only_the_wall_time_leaves_a_resource_list` (0.1.0) `OnlyTheWallTimeLeavesAResourceList`
- **C2** · 15 module lines · partly · tests/workflow/test_cluster_profiles.cpp `ClusterProfiles.ModuleLinesOfTheGraceExample` (C1: Grace's lines, kept in the file, `;`-separated, the header's module lines; the jobs that load them with C2): `test_a_job_loads_the_module_lines_of_the_programs_its_step_runs_only` (0.1.4)
- **C2** · 15, 68, 71 job files from profiles · lacks · tests/workflow/test_cluster_jobs.cpp: `test_a_profile_job_gets_the_queue_and_the_estimated_wall_time` (0.1.0), `test_without_atoms_or_speeds_the_job_asks_for_the_queue_limit` (0.1.0), `test_a_missing_profile_writes_no_job` (0.1.0), `test_a_job_longer_than_the_longest_queue_is_submitted_in_parts` (0.1.0), `test_refresh_learns_the_cluster_runs_and_writes_the_job_again` (0.1.0), `test_the_job_leaves_its_note_once` (0.1.0), `test_the_runner_writes_the_job_again_when_the_step_waits` (0.1.0), `test_the_scheduler_is_told_from_any_queue` (0.1.0)

#### test_cluster_job.py (9)

- **C2** · 68, 71, 72 cluster job section · lacks · tests/workflow/test_cluster_jobs.cpp: `test_no_job_header_writes_what_it_wrote_before` (0.1.0), `test_a_slurm_job_runs_the_step_and_the_submit_script_submits_it` (0.1.0), `test_other_schedulers_scope_and_checks` (0.1.0), `test_the_job_runs_main_separate_main_from_the_submit_folder` (0.1.0), `test_the_submit_script_chains_dependent_slurm_jobs` (0.1.0), `test_steps_that_share_a_number_keep_their_own_job_ids` (0.1.0), `test_a_slurm_job_waits_only_for_jobs_sbatch_submitted` (0.1.0), `test_shell_variables_of_the_header_are_not_placeholders` (0.1.0), `test_refreshing_one_step_keeps_every_job_in_the_submit_script` (0.1.0)

#### test_cluster_namd.py (4)

- **G** · 18 NAMD speeds · has · tests/workflow/test_cluster_profiles.cpp (written in C1, the engines table ready for NAMD): `test_the_speed_of_a_namd_run_is_read_from_its_log` (0.1.4) `ClusterProfiles.TheSpeedOfANamdRunIsReadFromItsLog`
- **G** · 18 NAMD MDFF jobs · lacks · tests/workflow/test_cluster_jobs.cpp: `test_a_namd_job_runs_the_step_with_its_modules_and_the_namd_speeds` (0.1.4), `test_a_namd_job_without_speeds_or_too_long` (0.1.4), `test_the_job_runs_the_step_and_its_runs_are_learnt` (0.1.4)

#### test_cluster_gui.py (7)

- **C1** · 17, 69 Cluster profiles window · has · tests/gui/test_settings.cpp (the Settings window's Clusters page, D16; CL-08): `test_new_duplicate_edit_learn_and_save` (0.1.0) `SettingsTests::newDuplicateEditLearnAndSave`, `test_names_are_checked_and_closing_saves` (0.1.0) `namesAreCheckedAndClosingSaves`, `test_what_is_being_typed_is_stored` (0.1.0) `whatIsBeingTypedIsStored`, `test_a_profiles_file_that_cannot_be_read_is_not_replaced_unseen` (0.1.0) `aProfilesFileThatCannotBeReadIsNotReplacedUnseen`, `test_a_profiles_file_edited_by_hand` (0.1.0) `aProfilesFileEditedByHand`, `test_closing_rnado_saves_the_cluster_profiles` (0.1.0) `closingRnadoSavesTheClusterProfiles`, `test_the_window_fits_a_small_screen_whatever_the_profile_holds` (0.1.0) `theWindowFitsASmallScreenWhateverTheProfileHolds`

#### test_hygiene.py (21)

- **F1** · 42 hygiene operations · partly · tests/chem/test_hygiene.cpp: `test_the_base_templates_are_the_builder_s` (0.1.4), `test_the_d_signs_of_the_placed_atoms_are_the_builder_s` (0.1.4), `test_superposition_finds_a_rotation` (0.1.4), `test_no_name_of_the_module_shadows_one_of_the_pdb_tools` (0.1.4), `test_missing_heavy_atoms_are_placed_for_the_residue_s_own_hand` (0.1.4), `test_a_placement_of_the_other_hand_would_be_wrong` (0.1.4), `test_atoms_that_cannot_be_placed_are_refused_or_listed` (0.1.4), `test_an_rna_residue_without_o2_stays_rna` (0.1.4), `test_modified_nucleotides_become_their_parent` (0.1.4), `test_thiouridine_unknown_modifications_and_free_nucleotides` (0.1.4), `test_protonated_cytidines_are_converted_only_when_asked` (0.1.4), `test_models_and_alternate_locations` (0.1.4), `test_microheterogeneity_keeps_the_more_occupied_residue` (0.1.4), `test_waters_ions_ligands_and_the_links_to_them` (0.1.4), `test_old_names_and_the_methylene_hydrogens_of_an_l_sugar` (0.1.4), `test_five_prime_phosphates_breaks_names_records_and_cryst1` (0.1.4), `test_d_l_chimeras_keep_their_junctions` (0.1.4), `test_refusals_of_a_d_only_target` (0.1.4), `test_facts_describe_the_result_like_the_builder_s_port_data` (0.1.4), `test_the_embedded_helper_is_the_module` (0.1.4), `test_the_helper_stops_on_refusals_and_passes_empty_slots_on` (0.1.4)

#### test_hygienestep.py (13)

- **F1** · 41, 43 pdb-hygiene step · lacks · tests/workflow/test_hygiene_step.cpp: `test_the_step_and_its_options` (0.1.4), `test_auto_takes_the_profile_of_the_connected_step` (0.1.4), `test_the_amber_profile_follows_the_build_s_settings` (0.1.4), `test_several_consumers_and_conflicts` (0.1.4), `test_nothing_connected_is_a_clean_pdb` (0.1.4), `test_settings_a_consumer_cannot_take_are_errors` (0.1.4), `test_the_planner_says_what_the_script_will_do` (0.1.4), `test_port_data_before_and_after_the_file_exists` (0.1.4), `test_the_script_prepares_for_the_amber_build` (0.1.4), `test_the_script_prepares_for_refinement_and_rosetta` (0.1.4), `test_the_script_prepares_an_l_model_for_amoeba` (0.1.4), `test_generated_files` (0.1.4), `test_protonated_cytidines_are_refused_for_amoeba_unless_converted_by_choice` (0.1.4)

#### test_hygiene_gui.py (1)

- **F1** · 41 hygiene step wizard · lacks · tests/gui/test_wizard.cpp (pdb-hygiene): `test_the_hygiene_step_between_a_file_and_its_consumers` (0.1.4)

#### test_amber_ions_labels.py (15)

- **D1** · 46-49 ions by concentration, L names · lacks · tests/cli/test_amber_commands.cpp; tests/workflow/test_amber.cpp: `test_prep_keeps_or_removes_the_input_ions_and_says_which` (0.1.4), `test_prep_finds_the_ions_mdatk_hygiene_finds` (0.1.4), `test_planner_warns_when_the_build_adds_ions_to_those_of_the_input` (0.1.4), `test_planner_uses_the_ion_count_of_an_earlier_step` (0.1.4), `test_counts_from_concentrations` (0.1.4), `test_concentration_build_runs_tleap_twice_and_reads_the_ion_lines` (0.1.4), `test_box_estimate_is_rough_but_sized_like_the_box` (0.1.4), `test_relabel_gives_l_names_and_changes_nothing_else` (0.1.4), `test_relabel_of_other_names_l_dna_and_mismatches` (0.1.4), `test_topcheck_reports_labels_whose_hand_disagrees_with_the_geometry` (0.1.4), `test_relabel_is_on_for_own_libraries_and_runs_after_parmed` (0.1.4), `test_namd_mdff_needs_no_l_residues_for_a_relabelled_topology` (0.1.4), `test_concentration_and_relabel_build_with_stand_ins` (0.1.4), `test_relabel_does_nothing_for_a_library_with_l_names_and_input_ions_can_go` (0.1.4), `test_two_pass_build_keeps_the_l_residues_l_with_stand_ins` (0.1.4)

#### test_pdb_large_systems.py (3)

- **A2** · 54 the reader's numbers past the field · has · tests/io/test_pdb.cpp `Pdb.ReadsNumbersPastTheField` (RD-B14; also `Loader.OpenmmResidueNumbersPastTheField`): `test_the_reader_reads_numbers_past_the_field` (0.1.4)
- **E1** · 53 the helper's renumbering of large systems · lacks · make_openmm_cases.py (MDATK's test on the helper text MDBridge writes, regenerate step on 0.1.4.1); tests/cli/test_openmm_tools.cpp: `test_the_writer_numbers_overflowing_chains_again` (0.1.4), `test_a_large_system_pdb_is_read_whole` (0.1.4)

#### test_plan_consumers.py (5)

- **A2** · 44 StepContext.consumers · has · tests/workflow/test_plan.cpp `StepConsumers.*` (WG-41; the Lua side `LuaStep.ContextNamesTheStepsItsOutputsFeed`, the wizards `WizardTests::feedingStepsCheckAgain`): `test_consumers_name_each_step_its_port_and_settings` (0.1.4) `NameEachStepItsPortAndSettings`, `test_consumers_follow_changes_of_the_plan` (0.1.4) `FollowChangesOfThePlan`, `test_consumer_settings_are_a_copy` (0.1.4) `SettingsAreACopy`, `test_no_consumers_without_a_plan` (0.1.4) `NoneWithoutAPlan`, `test_invalid_connections_feed_nothing` (0.1.4) `InvalidConnectionsFeedNothing`

#### test_workflow_gui.py (10)

- **A2** · 14 tempi greyed · has · tests/gui/test_wizard.cpp `WizardTests::tempiGreyedWhileAStageContinuesVelocities` (WG-36; the Amber MD step, the OpenMM step's half with E1): `test_tempi_is_greyed_out_when_a_stage_continues_the_velocities` (0.1.4)
- **B1** · P14 stage options in the wizard, waiting runs · has · tests/gui/test_wizard.cpp; tests/gui/test_rnado.cpp (WG-42, WG-46): `test_wizard_stage_editor_offers_the_dry_and_script_options_of_md_stages` (0.0.13) `WizardTests::stageEditorOffersTheDryAndScriptOptionsOfMdStages`, `test_run_scripts_waiting_and_the_separate_scripts_option` (0.0.10) `RnadoTests::runScriptsWaitingAndTheSeparateScriptsOption`
- **G** · P12 script wizard: commands · lacks · milestone 10 (wave G, D12): `test_wizard_commands_tab` (0.0.12)
- **G** · P2, P6 run a selection, parallel runs, previous runs · partly · milestone 10 (wave G, D12): `test_planner_run_selected_steps` (0.0.6), `test_planner_running_marks_and_parallel_setting` (0.0.7), `test_run_scripts_end_to_end_with_running_marks` (0.0.7), `test_planner_ignores_callbacks_of_an_older_run` (0.0.7), `test_planner_check_previous_runs_adopt_and_run_selected` (0.0.10)
- **none** · 80 RNAdo fixes · has · tests/gui/test_rnado.cpp: `test_open_folder_without_a_file_manager_says_so` (0.1.0)

#### test_launchers.py (24)

- **R** · P13 menu entries, `desktop install` · partly · tests/cli (desktop); packaging: `test_exec_arguments_are_quoted_per_the_specification` (0.0.12), `test_exec_lines_round_trip_through_glib` (0.0.12), `test_a_desktop_launch_passes_paths_with_spaces_as_one_argument` (0.0.12), `test_a_program_path_with_a_percent_sign_still_makes_an_entry` (0.0.12), `test_commands_from_the_appimage` (0.0.12), `test_commands_follow_the_launch_mode` (0.0.12), `test_commands_of_a_bundle_folder` (0.0.12), `test_commands_of_a_pip_installation` (0.0.12), `test_the_interpreter_of_a_script` (0.0.12), `test_commands_of_a_source_checkout_that_is_not_installed` (0.0.12), `test_installed_recognises_an_editable_installation` (0.0.12), `test_install_status_and_uninstall` (0.0.12), `test_files_mdatk_did_not_write_are_left_alone` (0.0.12), `test_the_marks` (0.0.12), `test_entry_text_from_a_template` (0.0.12), `test_xdg_data_home_must_be_absolute` (0.0.12), `test_cache_updates_run_when_present_and_never_fail` (0.0.12), `test_windows_gets_a_message_instead_of_files` (0.0.12), `test_mdatk_desktop_install_status_uninstall` (0.0.12), `test_mdatk_desktop_needs_no_gtk` (0.0.12), `test_rnado_gui_install_launchers_opens_no_window` (0.0.12), `test_the_templates_and_mdatk_icons_are_package_data` (0.0.12), `test_mdatk_icons_are_the_drawn_icon` (0.0.12), `test_the_menu_item_in_both_windows_calls_the_installer` (0.0.12)

#### test_packaging.py (15)

- **R** · P26, section 4 launchers and art · has · packaging tests (AppRun dispatch, desktop entries, icons): `test_apprun_dispatches_rnado` (0.0.11), `test_apprun_rnado_actions_in_a_mock_appdir` (0.0.11), `test_entry_rnado_starts_the_rnado_gui` (0.0.11), `test_smoke_test_starts_rnado` (0.0.11), `test_rnado_assets_exist_with_their_sizes` (0.0.11), `test_rnado_icons_stay_in_the_reference_colours` (0.0.11), `test_rnado_ico_from_the_drawn_pngs` (0.0.11), `test_rnado_desktop_entries` (0.0.11), `test_rnado_art_keeps_the_a_form_geometry` (0.0.11)
- **none** · P26 packaging (PyInstaller / pip) · n/a · - (MDBridge's own AppImage and installer): `test_child_env_gives_the_users_pythonpath_back` (0.0.11), `test_spec_builds_rnado_gui` (0.0.11), `test_pyproject_installs_the_assets` (0.0.11)
- **none** · macOS · n/a · - (macOS is ignored): `test_child_env_keeps_the_bundle_out_of_the_macos_library_paths` (0.1.3), `test_macos_build_script_runs_on_a_stock_mac` (0.1.3), `test_macos_release_job` (0.1.3)

#### test_planner_editing_gui.py (16)

- **R** · P21 planner editing and dialogs · partly · tests/gui/test_planner.cpp; tests/gui/test_rnado.cpp: `test_the_end_of_a_connection_moves_to_another_input_or_step` (0.0.13), `test_a_new_connection_dropped_on_a_step_takes_its_free_input` (0.0.13), `test_deleting_a_connection_from_its_menu_keeps_the_steps` (0.0.13), `test_dragging_at_the_edge_scrolls_the_canvas` (0.0.13), `test_a_new_step_appears_in_the_visible_area` (0.0.13), `test_close_project_returns_to_an_empty_unsaved_plan` (0.0.13), `test_selecting_a_step_is_no_edit_of_the_plan` (0.1.0), `test_the_title_keeps_a_space_and_the_cursor_while_it_is_typed` (0.1.0), `test_a_plan_that_replaces_another_has_no_selection` (0.1.0), `test_a_step_edited_in_its_wizard_and_in_the_details_pane` (0.1.0), `test_the_standalone_wizard_and_the_naming_bar_share_the_project_name` (0.1.0), `test_a_wizard_follows_the_connections_of_its_step` (0.1.0), `test_dialog_text_is_selectable_and_the_button_keeps_the_focus` (0.0.13), `test_every_dialog_of_the_gui_has_selectable_text` (0.0.13), `test_long_dialog_text_scrolls_and_the_dialog_fits_the_screen` (0.0.13), `test_the_run_question_for_many_steps_fits_the_screen` (0.0.13)

#### test_rnado.py (28)

- **R** · P26, P21 RNAdo window and co-editing · has · tests/gui/test_rnado.cpp (rewritten for one process in wave R): `test_rnado_opens_without_and_with_a_project_and_no_analysis_window` (0.0.11), `test_header_tools_and_about` (0.0.11), `test_a_custom_script_runs_from_rnado_into_the_log_panel` (0.0.11), `test_the_log_panel_stays_bounded_and_batches` (0.0.11), `test_a_flood_of_output_from_a_thread_keeps_the_main_loop_running` (0.0.11), `test_cancel_stays_reachable_while_a_step_floods_the_log` (0.0.11), `test_a_refused_run_leaves_the_running_runs_marks` (0.0.11), `test_a_separately_run_step_shows_its_waiting_line` (0.0.11), `test_open_in_rnado_from_the_analysis_window` (0.0.11), `test_use_the_plans_files_as_inputs` (0.0.11), `test_both_programs_keep_each_others_edits_in_either_order` (0.0.11), `test_rnado_offers_to_reload_a_plan_both_changed` (0.0.11), `test_group_renames_reach_the_plan_rnado_saved` (0.0.11), `test_the_analysis_window_offers_to_reload_its_settings` (0.0.11), `test_use_for_analysis_in_rnado_saves_the_plan_for_the_analysis_window` (0.0.11), `test_reloading_the_analysis_settings_drops_the_windows_group_renames` (0.0.11), `test_a_plan_rnado_saves_while_the_analysis_window_asks_is_kept` (0.0.11), `test_rnado_follows_group_renames_in_its_unsaved_plan` (0.0.11), `test_saving_without_edits_takes_the_newer_analysis_settings` (0.0.11), `test_rnado_takes_the_settings_its_save_merged_with` (0.0.11), `test_using_the_plans_files_keeps_a_pending_question` (0.0.11), `test_opening_a_script_wizard_is_no_edit_of_the_plan` (0.0.11), `test_a_start_watch_leaves_a_closed_analysis_window_alone` (0.0.11), `test_open_drop_down_is_filled_before_it_opens` (0.0.13), `test_the_plan_rows_wrap_instead_of_stretching_or_widening_the_window` (0.0.13), `test_a_project_file_that_cannot_be_opened_at_the_start_is_named_in_the_log` (0.1.0)
- **G** · P2, P21 select all / clear selection · lacks · milestone 10 (wave G, D12): `test_select_all_and_clear_selection_buttons` (0.0.13)
- **G** · P22 cat-proof mode · partly · milestone 10 (wave G, D12): `test_cat_proof_mode_ignores_the_keyboard_everywhere_but_not_the_mouse` (0.0.14)

#### test_rnado_cli.py (9)

- **R** · P26 rnado command line · has · tests/cli/test_commands.cpp; tests/gui/test_rnado.cpp: `test_rnado_command_from_source` (0.0.11), `test_rnado_command_of_a_frozen_build` (0.0.11), `test_launch_passes_this_mdatk_on` (0.0.11), `test_scripts_rnado_runs_see_the_users_pythonpath` (0.0.11), `test_watch_start_reports_a_start_that_fails_at_once` (0.0.11), `test_workflow_actions_match_the_parser` (0.0.11), `test_rnado_main_dispatches_workflow_actions` (0.0.11), `test_the_window_of_mdatk_rnado_is_named_rnado` (0.0.11), `test_rnado_help_needs_no_gtk_and_rnado_never_loads_the_analysis_window` (0.0.11)

#### test_amber_stages.py (36)

- **B1** · P14 per-stage options, waiting exit · has · tests/workflow/test_amber_stages.cpp (WG-42 ... WG-46): `test_criterion_1_a_dry_label_on_the_last_stage_dries_that_stage_only` (0.0.13) `AmberStagesRun.Criterion1ADryLabelOnTheLastStageDriesThatStageOnly`, `test_criterion_2_all_stages_separate` (0.0.13) `AmberStages.Criterion2AllStagesSeparate`, `test_criterion_3_dry_traj_without_stage_options_writes_the_scripts_of_0_0_12` (0.0.13) `AmberStages.Criterion3DryTrajWithoutStageOptionsWritesTheScriptsOf0012`, `test_criterion_4_check_has_no_errors_for_an_annealing_cycle` (0.0.13) `AmberStages.Criterion4CheckHasNoErrorsForAnAnnealingCycle`, `test_criterion_5_a_dry_label_without_trajectory_frames_is_an_error` (0.0.13) `AmberStages.Criterion5ADryLabelWithoutTrajectoryFramesIsAnError`, `test_separate_follows_production_unless_set` (0.0.13) `AmberStages.SeparateFollowsProductionUnlessSet`, `test_export_follows_production_unless_set` (0.0.13) `AmberStages.ExportFollowsProductionUnlessSet`, `test_a_main_stage_between_separately_run_stages_is_an_error` (0.0.13) `AmberStages.AMainStageBetweenSeparatelyRunStagesIsAnError`, `test_gromacs_a_stage_between_production_stages_is_an_error` (0.0.13) `AmberStages.GromacsAStageBetweenProductionStagesIsAnError`, `test_dry_labels_and_the_dry_production_trajectory` (0.0.13) `AmberStages.DryLabelsAndTheDryProductionTrajectory`, `test_dry_label_checks` (0.0.13) `AmberStages.DryLabelChecks`, `test_a_dry_copy_never_takes_the_name_of_a_stage_s_trajectory` (0.0.13) `AmberStages.ADryCopyNeverTakesTheNameOfAStagesTrajectory`, `test_a_label_the_check_refuses_is_no_label` (0.0.13) `AmberStages.ALabelTheCheckRefusesIsNoLabel`, `test_two_stages_of_one_name_give_one_port_per_output` (0.0.13) `AmberStages.TwoStagesOfOneNameGiveOnePortPerOutput`, `test_true_and_false_in_a_project_file_read_as_the_stage_options` (0.0.13) `AmberStages.TrueAndFalseInAProjectFileReadAsTheStageOptions`, `test_output_ports_agree_with_output_values` (0.0.13) `AmberStages.OutputPortsAgreeWithOutputValues`, `test_a_dry_label_feeds_a_visualisation_step` (0.0.13) `AmberStages.ADryLabelFeedsAVisualisationStep`, `test_each_dry_copy_follows_its_last_stage_in_that_stage_s_script` (0.0.13) `AmberStages.EachDryCopyFollowsItsLastStageInThatStagesScript`, `test_resume_never_keeps_a_dry_copy_of_a_stage_that_ran_again` (0.0.13) `AmberStagesRun.ResumeNeverKeepsADryCopyOfAStageThatRanAgain`, `test_a_waiting_main_script_does_not_redo_the_held_copies_of_skipped_stages` (0.0.13) `AmberStagesRun.AWaitingMainScriptDoesNotRedoTheHeldCopiesOfSkippedStages`, `test_the_dry_production_trajectory_of_stages_before_the_separate_script_is_held` (0.0.13) `AmberStagesRun.TheDryProductionTrajectoryOfStagesBeforeTheSeparateScriptIsHeld`, `test_a_dry_copy_cut_off_while_written_never_counts_as_made` (0.0.13) `AmberStagesRun.ADryCopyCutOffWhileWrittenNeverCountsAsMade` (its *Check previous runs* part with P6, wave G), `test_ramp_warning_compares_tempi_with_the_previous_temperature` (0.0.13) `AmberStages.RampWarningComparesTempiWithThePreviousTemperature`, `test_ramp_warning_knows_the_temperature_of_an_upstream_md_step` (0.0.13) `AmberStages.RampWarningKnowsTheTemperatureOfAnUpstreamMdStep`, `test_different_temperatures_are_warned_unless_each_change_is_a_ramp_from_the_last` (0.0.13) `AmberStages.DifferentTemperaturesAreWarnedUnlessEachChangeIsARampFromTheLast`, `test_waiting_file_mode_end_to_end` (0.0.13) `AmberStagesRun.WaitingFileModeEndToEnd`, `test_a_run_with_the_separate_scripts_runs_the_main_script_again` (0.0.13) `AmberStagesRun.ARunWithTheSeparateScriptsRunsTheMainScriptAgain` (its `<script>.log` part with P16, wave G), `test_the_main_script_run_again_decides_whether_its_step_waits` (0.0.13) `AmberStagesRun.TheMainScriptRunAgainDecidesWhetherItsStepWaits`, `test_the_master_script_stops_after_a_step_that_waits_with_exit_0` (0.0.13) `AmberStagesRun.TheMasterScriptStopsAfterAStepThatWaitsWithExit0`, `test_runner_treats_exit_0_with_the_waiting_file_as_waiting` (0.0.13) `AmberStagesRun.RunnerTreatsExit0WithTheWaitingFileAsWaiting`, `test_waiting_exit_option_of_the_steps_with_a_separate_script` (0.0.13) `AmberStages.WaitingExitOptionOfTheStepsWithASeparateScript`, `test_gromacs_waits_with_exit_0_and_its_file` (0.0.13) `AmberStagesRun.GromacsWaitsWithExit0AndItsFile`, `test_a_ramp_runs_once_in_a_stage_split_into_segments` (0.1.0) `AmberStages.ARampRunsOnceInAStageSplitIntoSegments`, `test_stages_without_a_ramp_keep_their_inputs_when_split_into_segments` (0.1.0) `AmberStages.StagesWithoutARampKeepTheirInputsWhenSplitIntoSegments`, `test_a_stage_named_like_another_stages_segment_files_is_an_error` (0.1.0) `AmberStages.AStageNamedLikeAnotherStagesSegmentFilesIsAnError`, `test_starting_files_in_a_folder_with_spaces_run` (0.1.0) `AmberStagesRun.StartingFilesInAFolderWithSpacesRun`

#### test_projectfile.py (5)

- **B1** · P14 stage option comments · has · tests/core/test_project_io.cpp (WG-47): `test_a_step_option_and_a_stage_option_of_one_key_keep_their_own_comments` (0.0.13) `ProjectIo.AStepOptionAndAStageOptionOfOneKeyKeepTheirOwnComments`
- **none** · 78 project files · has · tests/core/test_project_file.cpp (PRJ items): `test_the_log_marker_inside_the_settings_is_not_the_log` (0.1.0), `test_a_missing_separate_log_file_starts_again` (0.1.0), `test_a_key_that_ends_with_a_line_break_is_quoted` (0.1.0), `test_a_locked_read_merge_write_keeps_other_programs_out` (0.0.11)

#### test_workflows.py (24)

- **B1** · P17 MDATK_LOCAL · has · tests/workflow/test_amber_stages.cpp (WG-45): `test_a_separate_production_script_activates_conda_only_when_run_here` (0.0.13) `AmberStages.ASeparateProductionScriptActivatesCondaOnlyWhenRunHere`, `test_gromacs_separate_production_script_activates_conda_only_when_run_here` (0.0.13) `AmberStages.GromacsSeparateProductionScriptActivatesCondaOnlyWhenRunHere`, `test_scripts_run_by_mdatk_have_mdatk_local` (0.0.13) `AmberStagesRun.ScriptsRunByMdbridgeHaveMdatkLocal`
- **D1** · P1, P27 Mg2+ pairs of non-standard types, topology check · partly · tests/workflow/test_amber.cpp; tests/cli/test_amber_commands.cpp: `test_mg_pair_type_mapping_checks` (0.0.5), `test_mg_pair_type_mapping_lines` (0.0.5), `test_amber_build_topology_check_step` (0.0.5), `test_mg_pairs_without_lrna_naming_and_library_types` (0.0.5), `test_mg_cl_pair_matches_verified_build` (0.0.5.1)
- **D1** · 75 solute residue count · lacks · tests/workflow/test_amber.cpp (drift: port data): `test_solute_residue_count_follows_the_residues_tleap_reads` (0.1.0)
- **G** · P9 decoy-validation template · lacks · milestone 10 (wave G, D12): `test_decoy_validation_template_follows_the_users_order` (0.0.12)
- **none** · 75, 76 modelling / VMD fixes · has · tests/workflow/test_modelling.cpp, test_gromacs_vmd.cpp (workflow cases: drift 'converged'): `test_simrna_secondary_structure_file_without_a_sequence` (0.1.0), `test_simrna_step_fails_when_a_run_fails` (0.1.0), `test_simrna_without_clustering_writes_its_trajectory_output` (0.1.0), `test_simrna_start_pdb_in_a_folder_with_a_space` (0.1.0), `test_simrna_cluster_script_with_many_runs_and_after_another_threshold` (0.1.0), `test_rnamake_script_runs_again_and_takes_a_scaffold_in_a_folder_with_a_space` (0.1.0), `test_vmd_movie_rendered_again_has_no_frame_of_the_earlier_run` (0.1.0), `test_vmd_reads_the_selections_of_chain_groups` (0.0.10)
- **none** · P27 HO / O2 types by default · has · tests/workflow/test_amber.cpp (workflow cases): `test_dry_pass_drops_mg_lines_and_split_types_warning` (0.0.5.1), `test_split_types_on_by_default` (0.0.5.1)
- **none** · 42 phosphate-only residues · has · tests/chem/test_prep.cpp (`pdb prep`): `test_prep_pdb_keeps_a_phosphate_only_residue` (0.0.13)
- **none** · 75, 78 Amber / plan fixes · has · tests/workflow/test_plan_cases.cpp (WG-01, WG-11): `test_hand_picked_inputs_in_a_folder_with_spaces_stay_one_argument` (0.1.0), `test_amber_restraints_secondary_structure_file_without_a_sequence` (0.1.0)
- **none** · 75 posre on DNA / L-DNA · has · tests/workflow/test_gromacs_vmd.cpp: `test_gmx_posre_restrains_dna_and_l_dna` (0.1.0)

#### test_topcheck.py (11)

- **D1** · P1 topology check · lacks · tests/cli/test_amber_commands.cpp (`amber topcheck`): `test_good_system_passes` (0.0.5), `test_missing_pair_term_is_reported` (0.0.5), `test_uncharged_ion_and_net_charge` (0.0.5), `test_ion_without_published_lj` (0.0.5), `test_ion_count` (0.0.5), `test_main_exit_codes` (0.0.5), `test_embedded_script_runs` (0.0.5), `test_mapped_type_sharing_an_lj_type_is_reported` (0.0.5), `test_shared_solute_water_lj_type_is_noted` (0.0.5.1), `test_solvent_is_classified_by_residue` (0.0.5.1), `test_residue_named_as_a_nucleotide_must_have_a_nucleotides_atoms` (0.0.10)

#### test_add_hydrogens.py (7)

- **E3** · 19 add hydrogens · lacks · tests/workflow/test_openmm.cpp; runs: tests/cli/test_openmm_tools.cpp (MDBRIDGE_TEST_OPENMM, md-tools job): `test_the_step_and_its_ports` (0.1.4), `test_builder_without_hydrogens_to_add_hydrogens_to_amoeba_plans_cleanly` (0.1.4), `test_checks_of_a_pdb_on_disk` (0.1.4), `test_the_amoeba_step_points_to_this_step_for_a_pdb_without_hydrogens` (0.1.4), `test_the_hydrogens_get_the_builder_s_names_and_places` (0.1.4), `test_kept_rebuilt_and_refused` (0.1.4), `test_the_generated_script_runs` (0.1.4)

#### test_basepairs.py (3)

- **F1** · P20 detergent LDA, CCD atom names · partly · tests/chem/test_secstruct.cpp; tests/analysis/test_basepairs.cpp: `test_a_detergent_named_lda_is_no_nucleotide` (0.0.13), `test_ccd_atom_names_are_read_as_the_standard_ones` (0.0.13), `test_the_analysis_and_the_sequence_panel_leave_a_detergent_named_lda_out` (0.0.13)

#### test_pdbtools.py (29)

- **F1** · P20 LINK records follow the residues · lacks · tests/chem/test_hygiene.cpp; tests/chem/test_pdbtools.cpp: `test_link_line_columns_and_round_trip` (0.0.13), `test_models_without_link_records_are_written_as_before` (0.0.13), `test_link_records_follow_the_names_of_every_scheme` (0.0.13), `test_link_records_follow_numbers_and_chain_ids` (0.0.13), `test_link_records_through_hydrogen_and_phosphate_removal` (0.0.13), `test_a_phosphate_residue_is_a_5prime_phosphate_unless_bonded_to_another_strand` (0.0.13), `test_a_metal_on_a_5prime_phosphate_oxygen_does_not_keep_the_phosphate` (0.0.13), `test_link_records_that_name_no_atom_stay_as_they_were` (0.0.13), `test_link_records_after_the_coordinates_are_read_and_follow` (0.0.13), `test_link_lines_are_rewritten_in_place` (0.0.13), `test_operations_on_their_own_and_in_one_block` (0.0.13), `test_to_lrna_and_the_command_line_follow_link_records` (0.0.13), `test_clean_names_a_chimera_as_the_structure_builder_does` (0.0.13), `test_a_strand_bonded_on_and_a_lone_phosphate_cap_at_the_segment_ends` (0.0.13), `test_link_records_with_symmetry_operators` (0.0.13), `test_sequences_leave_out_residues_made_only_of_phosphate_atoms` (0.0.13)
- **none** · P19 DNA / L-DNA names, CCD components · has · tests/chem/test_pdbtools.cpp (NA-01, CH-07): `test_parse_residue_name_l_dna` (0.0.13), `test_lda_detergent_is_no_nucleotide` (0.0.13), `test_scheme_name_dna` (0.0.13), `test_convert_names_dna` (0.0.13), `test_l_dna_names_are_l_nucleotides` (0.0.13), `test_the_ccd_component_atom_names_are_what_the_tables_say` (0.0.13), `test_0da_and_0dt_are_read_and_written_with_their_components_atom_names` (0.0.13), `test_every_atom_of_an_l_dna_build_is_an_atom_of_its_ccd_component` (0.0.13), `test_analyses_of_0da_files_and_of_the_same_model_named_lda_agree` (0.0.13), `test_dna_kept_by_a_scheme_gets_a_note_of_its_own` (0.0.13)
- **none** · P20 SEQRES names · has · tests/chem/test_pdbtools.cpp (CH-07): `test_seqres_names_have_three_characters` (0.0.13)
- **none** · 77 PDB tools fixes · has · tests/chem/test_pdbtools.cpp (CH-05, CH-06): `test_dna_under_names_that_also_mean_rna_is_not_renamed_as_rna` (0.1.0), `test_a_nucleotide_bonded_to_a_residue_of_another_name_is_no_chain_end` (0.1.0)

#### test_refine.py (2)

- **F1** · P19 DNA names in refinement · partly · tests/workflow/test_refine.cpp: `test_dna_names_l_dna_components_and_a_fix_that_works` (0.0.13)
- **none** · 76 refinement fixes · has · tests/workflow/test_refine.cpp (workflow cases: drift 'converged'): `test_phenix_secondary_structure_file_without_a_sequence` (0.1.0)

#### test_budget.py (14)

- **G** · P2 CPU / GPU budgets · partly · milestone 10 (wave G, D12): `test_cpu_only_jobs_fill_the_cores_in_plan_order` (0.0.12), `test_gpu_jobs_get_their_own_gpu` (0.0.12), `test_namd_uses_its_cores_and_a_gpu` (0.0.12), `test_a_pinned_gpu_is_used_as_named_and_kept_from_others` (0.0.12), `test_a_job_larger_than_the_budget_runs_alone` (0.0.12), `test_gpu_steps_without_a_gpu_run_one_at_a_time` (0.0.12), `test_all_cores_steps_and_the_scripts_at_once_cap` (0.0.12), `test_dependencies_and_determinism` (0.0.12), `test_run_resources_of_every_step_type` (0.0.12), `test_gromacs_gpu_id_among_the_extra_flags_names_the_gpu` (0.0.12), `test_resource_texts_and_gpu_settings` (0.0.12), `test_gpu_detection_and_budget` (0.0.12), `test_old_project_files_keep_their_parallel_setting` (0.0.12), `test_cli_budget_options` (0.0.12)

#### test_builder.py (2)

- **G** · P18, P20 chimera LINK records · lacks · milestone 10 (wave G, D12): `test_mutations_of_a_chimera_junction_keep_its_link_records` (0.0.13)
- **none** · 77 builder fixes · has · tests/chem/test_mutate.cpp (CH-08): `test_a_mutation_without_a_chain_id_reads_the_whole_residue_number` (0.1.0)

#### test_builder_dna.py (16)

- **G** · P18 B-form DNA helices · lacks · milestone 10 (wave G, D12): `test_b_dna_fiber_geometry` (0.0.13), `test_templates_and_atom_order` (0.0.13), `test_dna_hydrogens` (0.0.13), `test_l_dna_is_the_exact_mirror_image` (0.0.13), `test_dna_names_per_scheme_and_hand` (0.0.13), `test_dna_terminal_names_single_residues_and_phosphate` (0.0.13), `test_dna_sequences_checks_and_errors` (0.0.13), `test_dna_mismatches_keep_the_watson_crick_frame` (0.0.13), `test_g_t_wobble_turns_are_derived_as_the_g_u_turns` (0.0.13), `test_g_t_wobble_pairs_of_an_explicit_partner` (0.0.13), `test_dna_mutations_keep_names_hand_and_frame` (0.0.13), `test_dna_mutation_options_and_errors` (0.0.13), `test_dna_cli_logs_title_and_citations` (0.0.13), `test_dna_citation` (0.0.13), `test_model_check_of_dna_duplexes` (0.0.13), `test_dna_phosphate_turn_is_the_smallest_whole_turn_clear_of_the_heavy_atom_clash` (0.0.13)

#### test_builder_gui.py (12)

- **G** · P18 builder window: DNA, chimeras · lacks · milestone 10 (wave G, D12): `test_the_pages_in_order_and_their_buttons` (0.0.13), `test_dna_leaves_the_pairing_controls_insensitive_and_builds_the_b_form` (0.0.13), `test_check_reports_a_bad_design_and_the_output_name_follows_the_design` (0.0.13), `test_a_suggested_name_per_design_sequences_and_partners_included` (0.0.13), `test_check_validates_the_chain_ids_as_the_build_and_the_planner_do` (0.0.13), `test_the_link_partners_check_box` (0.0.18), `test_write_pdb_asks_before_it_replaces_a_suggested_file_and_logs_the_design` (0.0.13), `test_the_mutate_page_asks_before_it_replaces_its_suggestion` (0.0.13), `test_write_pdb_fits_a_chimera_in_the_worker` (0.0.13), `test_cancel_stops_a_running_chimera_fit` (0.0.13), `test_cancel_stops_a_running_density_fit` (0.0.13)
- **none** · 80 builder window fixes · has · tests/gui/test_tools.cpp: `test_check_of_a_file_that_is_not_text_says_so` (0.1.0)

#### test_buildstep.py (13)

- **G** · P18 builder step with DNA and chimeras · lacks · milestone 10 (wave G, D12): `test_options_rna_only_pairings_shared_names_and_projects_written_before` (0.0.13), `test_rna_command_lines_are_as_before` (0.0.13), `test_dna_helix_command_checks_ports_data_describe_and_files` (0.0.13), `test_chimera_ports_data_describe_citations_and_files` (0.0.13), `test_chimera_checks_on_the_design_and_the_chain_ids` (0.0.13), `test_chimera_command_line_and_the_design_through_bash` (0.0.13), `test_steps_fed_by_the_builder_ask_for_l_rna_dictionaries_and_library_only_with_l_rna` (0.0.13), `test_the_builders_l_dna_model_is_read_as_ccd_names_and_no_l_rna` (0.0.13), `test_a_producer_that_does_not_say_l_rna_falls_back_to_the_hand` (0.0.13), `test_the_model_check_expects_the_builders_hand_from_its_port_data` (0.0.13), `test_the_generated_chimera_script_builds_the_design` (0.0.13), `test_the_generated_dna_helix_script_builds_b_dna` (0.0.13), `test_a_first_chain_id_dash_is_one_word_and_the_scripts_build` (0.0.13)

#### test_chimera.py (26)

- **G** · P18 D/L chimeras · lacks · milestone 10 (wave G, D12): `test_designs_are_read_with_their_hands_nucleic_acids_partners_and_directions` (0.0.13), `test_design_errors_name_the_token` (0.0.13), `test_build_errors_chains_scheme_size_and_nucleic_acid` (0.0.13), `test_check_chimera_reports_the_design_pairs_and_size` (0.0.13), `test_chain_count_and_the_chain_check_for_the_planner_and_the_window` (0.0.13), `test_the_phosphate_criteria_are_the_builders_own_helices` (0.0.13), `test_every_link_closes_and_passes_the_model_check` (0.0.13), `test_junction_phosphates_are_sound` (0.0.13), `test_a_design_read_from_either_end_gives_the_same_junction` (0.0.13), `test_rna_six_pair_junctions_close_with_sound_phosphates` (0.0.13), `test_fresh_chimeras_have_no_model_check_clash` (0.0.13), `test_a_junction_that_misses_its_targets_is_named_in_a_warning` (0.0.13), `test_a_one_pair_segment_closes_or_warns_and_the_nick_ends_keep_a_hydroxyl` (0.0.13), `test_hydrogens_are_carried_with_their_atoms` (0.0.13), `test_the_fit_keeps_the_hydrogens_of_the_two_segments_apart` (0.0.13), `test_the_model_is_centred_on_its_heavy_atoms_and_a_long_design_is_refused_before_the_fit` (0.0.13), `test_a_design_and_its_mirror_twin_are_exact_mirror_images` (0.0.13), `test_a_3_3_bridge_splits_strand_1_into_chains_with_a_po2_link_and_conect_records` (0.0.13), `test_a_5_5_bridge_and_the_order_of_runs_and_partners` (0.0.13), `test_three_segments_two_links` (0.0.13), `test_names_per_scheme_with_internal_names_at_the_junction` (0.0.13), `test_dna_names_phosphate5_and_the_ccd_l_component` (0.0.13), `test_l_dna_components_carry_their_own_atom_names` (0.0.13), `test_mixed_and_same_hand_designs` (0.0.13), `test_cli_builds_logs_title_and_citations` (0.0.13), `test_progress_and_cancel` (0.0.13)

#### test_chimera_linked.py (11)

- **G** · P18 linked partner strands · lacks · milestone 10 (wave G, D12): `test_off_by_default_and_then_the_builds_of_before` (0.0.18), `test_the_partner_strands_become_one_chain_with_continuous_phosphodiesters` (0.0.18), `test_both_links_close_without_clashes_and_pass_the_model_check` (0.0.18), `test_a_design_read_3_to_5_and_its_partner_chain` (0.0.18), `test_three_segments_one_partner_chain` (0.0.18), `test_a_design_and_its_mirror_twin_are_exact_mirror_images` (0.0.18), `test_the_junction_ends_of_the_partner_strands` (0.0.18), `test_bridges_and_single_strands_cannot_be_linked` (0.0.18), `test_chain_count_and_ids` (0.0.18), `test_cli_link_partners` (0.0.18), `test_planner_step_option_command_issues_and_secondary_structure` (0.0.18)

#### test_chimerax_qscore.py (22)

- **G** · P10 map-model scores (Q-score) · lacks · milestone 10 (wave G, D12): `test_reads_the_users_log_format` (0.0.12), `test_log_variants_are_read_tolerantly` (0.0.12), `test_qscore_options_are_checked` (0.0.12), `test_commands_keep_the_model_numbering` (0.0.12), `test_one_run_per_model_on_the_models_as_they_are` (0.0.12), `test_chimerax_log_styles` (0.0.12), `test_batch_runs_open_the_map_once_and_resume_after_a_failing_model` (0.0.12), `test_per_model_runs_report_each_failure` (0.0.12), `test_same_named_decoys_and_blank_chains` (0.0.12), `test_virtual_residues_are_left_out` (0.0.12), `test_fatal_problems_stop_at_once` (0.0.12), `test_the_executable_may_be_a_path_with_spaces_or_a_command_line` (0.0.12), `test_a_time_limit_fails_the_model` (0.0.12), `test_a_time_limit_ends_chimerax_behind_a_launcher_regression` (0.0.12), `test_stopping_the_script_ends_chimerax_too` (0.0.12), `test_ensemble_regions_leaves_out_tables_chimerax_stopped_inside_regression` (0.0.12), `test_map_score_ranks_on_dq_by_default` (0.0.12), `test_map_score_lists_the_models_it_could_not_score` (0.0.12), `test_ensemble_regions_reads_chimerax_logs` (0.0.12), `test_hybrids_scored_with_chimerax` (0.0.12), `test_step_options_checks_and_citations` (0.0.12), `test_step_script_runs_chimerax_and_ranks_on_dq` (0.0.12)

#### test_commands.py (14)

- **G** · P12 script wizard: commands · lacks · milestone 10 (wave G, D12): `test_header_environment_checks_and_messages_are_left_out` (0.0.12), `test_continued_lines_are_joined_but_not_after_a_comment` (0.0.12), `test_quotes_brackets_and_pipelines_spanning_lines` (0.0.12), `test_here_documents_stay_with_their_command` (0.0.12), `test_control_structure_functions_and_error_handling` (0.0.12), `test_a_long_list_of_models_stays_quick` (0.0.12), `test_nothing_to_run` (0.0.12), `test_case_patterns_are_not_commands` (0.0.12), `test_steps_that_take_a_set_show_only_their_program` (0.0.12), `test_amber_build` (0.0.12), `test_amber_md_with_separate_production` (0.0.12), `test_farfar2` (0.0.12), `test_namd_mdff` (0.0.12), `test_user_script` (0.0.12)

#### test_decoy_validity.py (12)

- **G** · P9 validity filters · lacks · milestone 10 (wave G, D12): `test_validity_before_clustering_and_quality_after` (0.0.12), `test_validity_alone_clusters_the_valid_set_and_score_cut_before_only_when_chosen` (0.0.12), `test_defaults_have_no_filter_and_old_settings_migrate` (0.0.12), `test_planner_checks_of_the_validity_options` (0.0.12), `test_hand_counts_and_ranges_on_a_mixed_model` (0.0.12), `test_bases_against_the_sequence` (0.0.12), `test_base_identity_takes_the_numbering_of_the_farfar2_steps_own_fasta` (0.0.12), `test_closure_by_term_and_geometry` (0.0.12), `test_pairs_counted_as_the_register_census_counts_them` (0.0.12), `test_pairs_without_a_residue_fail_with_the_reason` (0.0.12), `test_keep_runs_limits_and_validity_columns` (0.0.12), `test_the_modules_copied_into_the_validity_helper_do_not_shadow_each_other` (0.0.12)

#### test_decoyset.py (10)

- **G** · P11 the full set of decoys · lacks · milestone 10 (wave G, D12): `test_collection_flag` (0.0.12), `test_connecting_the_set_switches_the_extraction_on` (0.0.12), `test_the_set_into_a_table_input_connects_the_decoy_table` (0.0.12), `test_the_set_connects_only_to_inputs_that_take_a_set` (0.0.12), `test_farfar2_without_the_set_is_unchanged` (0.0.12), `test_farfar2_with_the_set_writes_the_extraction_and_the_table` (0.0.12), `test_every_step_that_takes_the_set_reads_its_list` (0.0.12), `test_farfar2_decoys_feed_a_model_check` (0.0.12), `test_farfar2_step_fails_when_a_run_fails` (0.1.0), `test_without_step_folders_every_step_extracts_into_a_folder_of_its_own` (0.0.12)

#### test_decoyset_gui.py (1)

- **G** · P11 sets in the planner · lacks · milestone 10 (wave G, D12): `test_collection_port_is_larger_and_connects_a_model_check` (0.0.12)

#### test_docs_claims.py (4)

- **G** · P9, P10 README claims · lacks · milestone 10 (wave G, D12): `test_the_decoy_validation_template_as_the_readme_describes_it` (0.0.12), `test_the_project_layout_names_folders_that_exist` (0.0.12), `test_whats_new_does_not_call_the_appimage_leftover_process_fixed` (0.0.12), `test_the_help_names_chimerax_for_q_scores` (0.0.12)

#### test_dssr.py (14)

- **G** · P10 DSSR engine · lacks · milestone 10 (wave G, D12): `test_dssr_ids_of_every_grammar_are_read` (0.0.12), `test_lw_codes_follow_the_remark_950_convention` (0.0.12), `test_json_mapped_back_through_the_nts_table_and_either_atom_order` (0.0.12), `test_renamed_copy_keeps_nucleotides_only_and_one_model` (0.0.12), `test_interface_pairs_found_with_per_chain_numbering_in_every_id_grammar` (0.0.12), `test_dssr_hydrogen_bonds_give_the_same_phosphate_contacts_as_the_geometry` (0.0.12), `test_annotate_engine_dssr` (0.0.12), `test_cli_pdb_interface_with_dssr_and_annotate` (0.0.12), `test_hand_of_mixed_d_and_l_partners` (0.0.12), `test_dssr_2_9_json_of_a_file_without_chain_ids` (0.0.12), `test_dssr_2_9_stacking_inside_stems_comes_from_the_stems` (0.0.12), `test_annotate_dssr_writes_the_stacking_inside_stems` (0.0.12), `test_a_relative_executable_runs_although_dssr_runs_in_a_temporary_folder` (0.0.12), `test_pdb_interface_keeps_models_with_the_same_file_name_apart` (0.0.12)

#### test_ensemble.py (58)

- **G** · P10 decoy ensembles · lacks · milestone 10 (wave G, D12): `test_fisher_exact_known_values_and_scipy` (0.0.12), `test_clopper_pearson_large_n_regression` (0.0.12), `test_wilson_and_binomial_tails` (0.0.12), `test_mann_whitney_against_scipy` (0.0.12), `test_fisher_power_matches_brute_force` (0.0.12), `test_detectable_rates_replace_the_wilson_band_regression` (0.0.12), `test_percentile_and_median` (0.0.12), `test_registers_selections_and_offsets` (0.0.12), `test_group_residues_are_read_as_the_project_reads_them_regression` (0.1.0), `test_reference_forms` (0.0.12), `test_base_names_and_atom_inference` (0.0.12), `test_chains_located_in_the_reference` (0.0.12), `test_decoy_table_reader_and_index` (0.0.12), `test_embedded_scores` (0.0.12), `test_closure_by_o3p_within_chain_segments_only` (0.0.12), `test_heavy_atoms_by_element_column` (0.0.12), `test_occupancy_and_contour` (0.0.12), `test_nearest_voxel_of_atoms_past_the_last_voxel_centre_regression` (0.1.0), `test_secstruct_verdict_needs_the_defining_pairs_regression` (0.0.12), `test_condition_from_a_rosetta_log_with_flags_files` (0.0.12), `test_condition_details_from_the_command_line` (0.0.12), `test_condition_without_a_source_is_unknown` (0.0.12), `test_condition_only_from_rna_denovo_logs_regression` (0.0.12), `test_seeds_compared_as_rosetta_used_them_regression` (0.0.12), `test_census_groups_conditions_and_matched_pairs` (0.0.12), `test_census_counts_registers_of_any_size_regression` (0.0.12), `test_census_keeps_chains_apart_regression` (0.0.12), `test_census_base_check_and_uncountable_decoys` (0.0.12), `test_census_score_deciles_within_one_weight_set` (0.0.12), `test_census_score_deciles_are_tenths_regression` (0.1.0), `test_census_pools_only_within_one_condition` (0.0.12), `test_census_cli_with_scores_and_parallel_workers` (0.0.12), `test_census_takes_the_decoys_from_the_table_and_logs_beside_the_runs` (0.0.12), `test_census_counts_a_decoy_listed_twice_once_regression` (0.0.12), `test_compare_arms_report_and_table` (0.0.12), `test_compare_counts_decoys_without_atoms_and_empty_arms_regression` (0.0.12), `test_compare_best_score_with_a_nan_score_listed_first_regression` (0.1.0), `test_compare_cli_pilot_matched_runs_geometry` (0.0.12), `test_matched_runs_without_runs_fail_regression` (0.0.12), `test_parse_score_tables` (0.0.12), `test_residue_cc` (0.0.12), `test_regions_reference_excludes_named_regions_regression` (0.0.12), `test_regions_cli_on_headless_csvs` (0.0.12), `test_map_score_cli_cc` (0.0.12), `test_map_score_skips_the_empty_slots_of_a_model_check` (0.0.12), `test_map_score_of_empty_slots_only_says_why_regression` (0.0.12), `test_hybrids_per_chain_numbering_and_common_atoms_regression` (0.0.12), `test_hybrids_match_by_number_when_chain_ids_differ` (0.0.12), `test_body_effects` (0.0.12), `test_hybrids_cli_with_map` (0.0.12), `test_steps_registered_with_their_categories_and_ports` (0.0.12), `test_step_checks` (0.0.12), `test_plan_writes_scripts_that_pass_bash_and_run` (0.0.12), `test_census_step_with_a_typed_fasta_reference_regression` (0.0.12), `test_census_step_with_a_dashed_pair_suffix_regression` (0.0.12), `test_qscore_work_folder_moves_with_a_superseded_run_regression` (0.0.12), `test_qscore_work_folder_is_the_steps_own_without_step_folders_regression` (0.0.12), `test_census_never_reads_superseded_runs_regression` (0.0.12)

#### test_folder_tags.py (22)

- **G** · P15 folder tags, manifest, status · partly · milestone 10 (wave G, D12): `test_folder_names_with_and_without_a_tag` (0.0.13), `test_two_tagged_branches_get_folders_of_their_own_and_a_third_changes_neither` (0.0.13), `test_untagged_plans_keep_their_names_and_steps_that_write_nothing_have_no_folder` (0.0.13), `test_a_step_whose_generator_writes_nothing_leaves_no_folder` (0.0.13), `test_folder_tag_checks` (0.0.13), `test_previous_and_superseded_runs_are_found_in_tagged_folders` (0.0.13), `test_manifest_and_identity_files_are_rewritten_on_every_write` (0.0.13), `test_cells_of_the_manifest_stay_on_their_line` (0.0.13), `test_a_renumbered_plan_is_matched_to_the_tree_it_wrote` (0.0.13), `test_matching_without_node_ids_by_folder_tag_title_or_names_alone` (0.0.13), `test_cli_write_dry_run_lists_the_records_and_check_and_status_see_tags` (0.0.13), `test_a_plan_made_again_with_branches_in_front_is_not_matched_by_its_recycled_node_ids` (0.0.13), `test_tagged_branches_made_again_match_by_folder_tag_not_by_recycled_ids` (0.0.13), `test_folder_tag_then_title_tell_a_folder_the_node_id_only_confirms_and_disagreements_are_ambiguous` (0.0.13), `test_a_deleted_step_never_gives_its_id_to_a_new_one_and_its_folder_warns` (0.0.13), `test_folders_written_under_another_project_name_are_another_plans` (0.0.13), `test_manifest_says_what_each_folder_holds_after_a_partial_write` (0.0.13), `test_titles_with_line_breaks_keep_the_records_valid` (0.0.13), `test_steps_sharing_a_number_have_titles_and_a_step_selection_of_their_own` (0.0.13), `test_a_record_that_cannot_be_written_does_not_fail_the_write` (0.0.13), `test_project_files_without_folder_tags_load_and_save_as_before` (0.0.13), `test_a_folder_tag_is_saved_with_its_comment_and_read_back` (0.0.13)

#### test_folder_tags_gui.py (5)

- **G** · P15 folder tags in RNAdo · partly · milestone 10 (wave G, D12): `test_the_folder_tag_entry_names_the_folder_and_the_planner_uses_it` (0.0.13), `test_a_folder_tag_on_a_step_that_writes_nothing_can_be_cleared` (0.0.13), `test_a_folder_holding_another_steps_files_is_never_offered_and_the_question_says_so` (0.0.13), `test_steps_sharing_a_number_keep_their_own_step_log` (0.0.13), `test_a_run_found_is_not_shown_for_a_step_that_writes_somewhere_else_now` (0.1.0)

#### test_interfaces.py (27)

- **G** · P10 decoy interfaces · lacks · milestone 10 (wave G, D12): `test_side_syntax_groups_and_overlap` (0.0.12), `test_census_of_a_duplex_and_fingerprint_round_trip` (0.0.12), `test_mismatches_and_trans_pairs_are_not_watson_crick` (0.0.12), `test_chains_with_the_same_numbers_stay_apart` (0.0.12), `test_ions_water_and_hydrogens_never_count` (0.0.12), `test_mg_bridgeable_phosphates_without_a_contact` (0.0.12), `test_base_phosphate_donors_and_the_c_h_option` (0.0.12), `test_stacking_needs_an_offset_along_the_normal` (0.0.12), `test_fingerprint_keeps_chains_negative_numbers_and_insertion_codes` (0.0.12), `test_unknown_and_l_names_from_the_atoms` (0.0.12), `test_decoy_table_rows_match_by_path_not_by_tag` (0.0.12), `test_clusters_find_the_two_families_and_score_references` (0.0.12), `test_reference_shares_are_normalised_and_use_both_sides` (0.0.12), `test_shares_tally_every_recurring_cluster_from_all_members` (0.0.12), `test_clusters_do_not_depend_on_input_order_and_the_medoid_is_exact` (0.0.12), `test_no_reference_lines_without_references_and_block_bins` (0.0.12), `test_old_census_tables_are_refused` (0.0.12), `test_support_sequence_separation_counts_within_a_chain_only` (0.0.12), `test_ions_never_hold_a_rebuilt_residue` (0.0.12), `test_pair_credit_is_a_class_of_its_own_and_a_bifurcated_bond_counts_once` (0.0.12), `test_auto_threshold_and_longest_runs` (0.0.12), `test_cli_census_clusters_and_support` (0.0.12), `test_score_filters_are_written_with_the_threshold_as_typed` (0.0.12), `test_fingerprints_exactly_at_the_cut_join_the_cluster` (0.0.12), `test_medoid_ties_go_to_the_seed` (0.0.12), `test_support_keeps_the_strands_of_a_file_without_chain_ids_apart` (0.0.12), `test_model_folders_are_searched_outside_superseded_regression` (0.0.12)

#### test_interfacestep.py (9)

- **G** · P10 decoy-interface step · lacks · milestone 10 (wave G, D12): `test_registered_with_ports_that_follow_the_settings` (0.0.12), `test_checks` (0.0.12), `test_filter_terms_are_checked_against_an_existing_table` (0.0.12), `test_groups_become_ranges_in_the_script_and_the_first_model_is_checked` (0.0.12), `test_in_a_farfar2_plan` (0.0.12), `test_rebuilt_residues_from_the_fixed_residues_of_the_models_upstream` (0.0.12), `test_unreadable_fixed_residues_upstream_are_an_error_of_the_step_not_a_crash_of_the_write` (0.0.12), `test_scores_table_from_a_plan_step_and_every_decoy` (0.0.12), `test_the_written_script_runs` (0.0.12)

#### test_ldna_library.py (19)

- **G** · P23 DNA force fields, L-DNA library · lacks · milestone 10 (wave G, D12): `test_generator_in_dna_mode_twins_o3_and_mirrors_phases` (0.0.14), `test_dna_twin_map_and_refusals` (0.0.14), `test_embedded_helper_uses_the_l_dna_settings` (0.0.14), `test_build_with_l_dna_sources_dna_mirrors_and_names` (0.0.14), `test_microMg_pair_terms_cover_the_l_dna_types` (0.0.14), `test_d_dna_loads_the_dna_force_field_without_mirroring` (0.0.14), `test_rna_only_builds_are_unchanged_and_dna_needs_a_force_field` (0.0.14), `test_dna_from_the_structure_builder_is_known_before_the_pdb_exists` (0.0.14), `test_rna_force_field_none_builds_dna_without_an_rna_leaprc` (0.1.0), `test_rna_force_field_none_refuses_rna_and_rna_only_settings` (0.1.0), `test_titles_name_the_force_fields` (0.1.0), `test_scripts_that_read_ambertools_files_find_amberhome` (0.1.0), `test_a_chain_of_one_l_dna_residue_is_reported` (0.1.0), `test_every_l_unit_has_the_dihedral_energy_of_its_d_unit` (0.0.14), `test_l_dna_duplex_has_the_energy_of_its_mirror_image` (0.0.14), `test_nbfix19_pairs_name_rna_atoms_only_when_the_structure_has_dna` (0.0.14), `test_without_dna_the_nbfix19_lines_are_as_before` (0.0.14), `test_parmed_changes_no_dna_pair_for_nbfix19` (0.0.14), `test_d_l_junction_dihedrals_take_the_hand_of_their_inner_oxygen` (0.0.19)

#### test_lrna_library.py (16)

- **G** · P4 generated L-RNA library · partly · milestone 10 (wave G, D12): `test_generator_mirrors_units_and_dihedral_phases` (0.0.10), `test_generator_refuses_types_the_parameters_already_have` (0.0.10), `test_twin_map_adds_le_when_o4_differs_from_o5` (0.0.10), `test_automatic_library_for_a_structure_with_l_residues` (0.0.10), `test_plain_ol3_twins_and_own_parameter_files` (0.0.10), `test_own_library_or_d_structure_is_not_generated` (0.0.10), `test_generated_library_needs_ol3_and_terminal_names` (0.0.10), `test_topology_check_counts_residues_with_the_l_types` (0.0.10), `test_mirror_image_has_the_same_energy` (0.0.10), `test_generator_refuses_odd_phases_it_cannot_mirror` (0.0.10), `test_equivalences_come_from_the_block_before_the_lennard_jones_terms` (0.0.10), `test_l_residues_are_counted_like_tleap_reads_them` (0.0.10), `test_automatic_leaves_own_l_rna_set_ups_alone` (0.0.10), `test_generated_library_refuses_an_own_cp_residue_library` (0.0.10), `test_no_stale_addatomtypes_hint_with_the_generated_library` (0.0.10), `test_l_rna_backbone_dihedrals_stay_mirrored` (0.0.19)

#### test_lrna_naming.py (14)

- **G** · P5 L-RNA names before tleap · partly · milestone 10 (wave G, D12): `test_unmapped_l_names_are_an_error_naming_the_lanthanide_trap` (0.0.10), `test_lanthanum_and_lutetium_are_named` (0.0.10), `test_mapped_or_matching_libraries_pass` (0.0.10), `test_names_are_checked_at_plan_time_when_an_earlier_step_makes_the_structure` (0.0.10), `test_runtime_check_missing_mapped_and_present_names` (0.0.10), `test_runtime_check_finds_libraries_in_leaps_search_path` (0.0.10), `test_build_script_checks_the_names_before_tleap_only_with_own_libraries` (0.0.10), `test_generated_check_runs_on_its_own` (0.0.10), `test_d_builds_with_a_ligand_library_are_written_as_before` (0.0.10), `test_l_rna_set_ups_get_both_checks` (0.0.10), `test_dudek_library_gets_the_check_and_passes_it` (0.0.10), `test_declared_l_residues_replace_the_names_and_the_geometry_must_agree` (0.0.10), `test_declared_l_residues_reach_the_planner_and_the_script` (0.0.10), `test_an_l_dna_input_is_no_l_rna` (0.0.13)

#### test_modelcheck.py (50)

- **G** · P8 model checks · lacks · milestone 10 (wave G, D12): `test_infer_base` (0.0.12), `test_nucleotide_recognised_from_atoms_when_the_name_is_unknown` (0.0.12), `test_residue_hands_epimers_flat_centres_and_expectations` (0.0.12), `test_residue_hands_first_model_and_insertion_codes` (0.0.12), `test_check_cli_expectations_strict_and_table` (0.0.12), `test_clean_replaces_to_amber_and_q_prep` (0.0.12), `test_prep_pdb_drops_virtual_residues` (0.0.12), `test_ideal_helices_are_clean` (0.0.12), `test_chains_are_kept_apart` (0.0.12), `test_neighbouring_and_intra_residue_atoms_are_checked` (0.0.12), `test_hbond_window_two_acceptors_and_the_lower_limit` (0.0.12), `test_shadow_contacts_are_atom_based` (0.0.12), `test_terminal_hydroxyls_protonation_and_old_names` (0.0.12), `test_ions_waters_and_elements` (0.0.12), `test_builder_places_h2_from_the_sugar_geometry` (0.0.12), `test_hydrogens_stay_out_of_the_clash_check_and_are_reported_apart` (0.0.12), `test_hydrogen_check_cli` (0.0.12), `test_link_records_are_bonds_of_the_clash_check` (0.0.13), `test_link_records_are_bonds_of_the_hydrogen_check` (0.0.13), `test_an_oxygen_bonded_through_a_link_record_is_no_donor` (0.0.13), `test_a_link_bond_longer_than_the_break_length_is_a_warning` (0.0.13), `test_the_links_check_measures_the_link_bonds_too` (0.0.13), `test_link_records_to_symmetry_mates_are_no_bonds` (0.0.13), `test_link_records_of_ions_and_of_atoms_not_checked_change_nothing` (0.0.13), `test_link_records_in_the_command_line_and_the_step_helper` (0.0.13), `test_links_follow_ter_segments_not_numbers` (0.0.12), `test_short_missing_links_and_pp_spacing` (0.0.12), `test_strained_links_warn_with_their_strain_and_breaks_fail` (0.0.12), `test_link_bond_read_from_the_force_field_tleap_loads` (0.0.12), `test_link_bond_of_the_installed_amber_force_fields` (0.0.12), `test_kinks_flagged_allowed_and_gated` (0.0.12), `test_compaction_from_ranges_and_dotbrackets` (0.0.12), `test_decoy_table_reader` (0.0.12), `test_qc_cli_report_filter_stop_and_outputs` (0.0.12), `test_order_by_score_with_a_nan_score_regression` (0.1.0), `test_helper_bundle_runs_standalone` (0.0.12), `test_model_check_step_runs_filters_and_stops` (0.0.12), `test_model_check_step_options_and_checks` (0.0.12), `test_model_check_step_links_kinks_hydrogens_and_slots` (0.0.12), `test_model_check_reads_the_decoy_table_contract` (0.0.12), `test_amber_build_link_check_and_virtual_residues` (0.0.12), `test_amber_link_check_runs_before_every_tleap_and_helper` (0.0.12), `test_empty_slots_stop_single_structure_builds_before_tleap` (0.0.12), `test_model_readers_skip_empty_slots` (0.0.12), `test_report_and_stop_write_every_planned_slot` (0.0.12), `test_a_set_listing_fewer_decoys_fills_its_planned_slots` (0.0.12), `test_qc_cli_slots_and_a_failed_filter_claim_no_files` (0.0.12), `test_amber_link_check_reads_a_structure_path_with_spaces` (0.0.12), `test_amber_link_check_needs_the_shortest_link_below_the_longest` (0.0.12), `test_empty_slot_claims_name_the_readers_that_skip_them` (0.0.12)

#### test_namd_mdff_prep.py (40)

- **G** · P3 NAMD MDFF helper · lacks · milestone 10 (wave G, D12): `test_topology_reader_and_l_residues` (0.0.8), `test_chirality_targets_follow_each_residue_hand` (0.0.8), `test_name_geometry_mismatch_stops` (0.0.8), `test_prep_without_model_writes_every_file` (0.0.8), `test_potential_is_the_mdff_griddx_formula` (0.0.8), `test_mrc_reader_matches_mdatk_for_permuted_axes` (0.0.8), `test_dx_roundtrip` (0.0.8), `test_frame_recovered_after_tleap_style_move` (0.0.8), `test_pure_translation_moves_the_grid_without_resampling` (0.0.8), `test_topology_problems` (0.0.8), `test_mass_repartitioned_water_is_refused` (0.0.8), `test_netcdf_restart_is_refused_with_a_hint` (0.0.8), `test_basepair_walls` (0.0.8), `test_dna_topologies_get_their_base_pair_walls_and_hands` (0.1.0), `test_superpose_and_cell_helpers` (0.0.8), `test_secondary_structure_dihedrals_keep_each_hand` (0.0.8), `test_prep_writes_secondary_structure_dihedrals` (0.0.8), `test_pdb_records_use_the_standard_columns` (0.0.8), `test_frame_check_reads_the_density_whatever_the_threshold` (0.0.8), `test_only_ions_near_the_rna_are_coupled` (0.0.8), `test_translation_branch_applies_and_records_the_shift_it_used` (0.0.8), `test_gzipped_dx_and_non_ascii_file_names` (0.0.8), `test_ambiguous_sugar_does_not_hide_centres_of_the_other_hand` (0.0.8), `test_inverted_c2_of_a_d_residue_stops` (0.0.8), `test_c_nucleoside_restraints_use_the_atom_bonded_to_c1` (0.0.8), `test_geometry_hand_message_does_not_suggest_a_rename` (0.0.8), `test_damaged_inputs_end_with_an_error_line` (0.0.8), `test_grid_reach_is_namds_cell_test` (0.0.8), `test_prep_stops_when_namd_would_refuse_the_grid` (0.0.8), `test_models_written_by_other_programs_keep_their_strands` (0.0.8), `test_chain_ids_reused_beyond_62_strands_continue_their_numbers` (0.0.8), `test_pdb_coordinates_of_a_periodic_system_take_the_cryst1_box` (0.0.8), `test_octahedral_cryst1_angles_become_the_topologys_exact_ones` (0.0.8), `test_chimerax_repair_keeps_negative_numbers_and_large_coordinates` (0.0.8), `test_strands_joined_by_tleap_stop_the_run` (0.0.8), `test_atom_and_residue_selections_parse` (0.0.15), `test_extra_walls_resolve_atoms_by_topology_number_or_by_chain` (0.0.15), `test_prep_writes_the_extra_walls_and_restrains_only_the_selected_residues` (0.0.15), `test_final_writes_the_whole_system_for_a_continuation` (0.0.15), `test_topology_reader_skips_format_lines_of_sections_it_does_not_read` (0.1.0)

#### test_namd_mdff_tool.py (31)

- **G** · P3 NAMD MDFF step · lacks · milestone 10 (wave G, D12): `test_generated_configuration_uses_the_amber_topology_natively` (0.0.8), `test_no_base_pair_files_without_secondary_structure` (0.0.8), `test_planner_checks` (0.0.8), `test_vacuum_run_on_the_dry_topology` (0.0.8), `test_vacuum_needs_dry_coordinates_too` (0.0.8), `test_pdb_coordinates_are_converted_in_topology_order` (0.0.8), `test_missing_frame_model_is_flagged_for_solvated_runs` (0.0.8), `test_full_run_with_stand_in_programs` (0.0.8), `test_energy_mismatch_stops_before_fitting` (0.0.8), `test_preparation_problems_stop_the_script` (0.0.8), `test_energy_parsers_and_comparison` (0.0.8), `test_resume_reuses_only_runs_made_from_the_same_inputs` (0.0.8), `test_input_paths_with_spaces` (0.0.8), `test_run_names_must_not_meet_other_files` (0.0.8), `test_hand_picked_topology_is_read_for_four_site_water_and_hmr` (0.0.8), `test_coupling_warnings_follow_each_stage` (0.0.8), `test_cpptraj_is_cited` (0.0.8), `test_example_generator` (0.0.8), `test_run_keys_follow_the_outputs_whatever_the_resume_setting` (0.0.8), `test_planner_checks_pdb_atom_order_before_reading_coordinates` (0.0.8), `test_stage_names_differing_in_letter_case` (0.0.8), `test_planner_warns_about_octahedral_boxes_and_needs_cryst1_for_solvated_pdbs` (0.0.8), `test_amber_mdff_template_builds_a_rectangular_box` (0.0.8), `test_planned_octahedral_build_is_flagged_before_anything_runs` (0.0.8), `test_defaults_add_nothing_to_the_generated_files` (0.0.15), `test_extra_restraints_and_positional_residues_are_plan_settings` (0.0.15), `test_own_restraint_settings_are_checked` (0.0.15), `test_planner_resolves_the_restraints_on_the_files` (0.0.15), `test_continuation_step_continues_the_fit_of_the_step_before` (0.0.15), `test_continuation_wiring_is_checked` (0.0.15), `test_every_run_has_whole_cycles_of_steps` (0.1.0)

#### test_planner_layout_gui.py (6)

- **G** · P24 planner layout · lacks · milestone 10 (wave G, D12): `test_free_position_stops_at_a_tile_and_slides_along_it` (0.0.15), `test_free_position_between_two_tiles` (0.0.15), `test_edge_casing_contrasts_with_the_wire` (0.0.15), `test_a_dragged_step_does_not_land_on_another` (0.0.15), `test_duplicate_and_arrange_keep_steps_apart` (0.0.15), `test_connections_are_drawn_with_an_outline` (0.0.15)

#### test_programs_check.py (11)

- **G** · P25 missing programs, setup file · lacks · milestone 10 (wave G, D12): `test_amber_md_declares_its_engine_and_the_tools_it_calls` (0.0.15), `test_a_missing_engine_stops_the_step_before_its_script_runs` (0.0.15), `test_found_programs_are_reported_and_the_script_runs` (0.0.15), `test_the_setup_file_puts_the_engine_on_path` (0.0.15), `test_no_setup_file_leaves_the_environment_lines_as_they_were` (0.0.15), `test_a_setup_file_with_a_quote_in_its_path_is_sourced` (0.1.0), `test_the_planner_warns_about_a_setup_file_that_is_not_here` (0.0.15), `test_a_main_script_whose_stages_all_run_separately_needs_no_engine` (0.0.15), `test_exit_127_names_the_command_that_was_not_found` (0.0.15), `test_a_script_that_exits_127_reports_the_program` (0.0.15), `test_namd_mdff_declares_namd_python_and_sander` (0.0.15)

#### test_rosetta_frames.py (32)

- **G** · P9 decoy table, run audit, frames · lacks · milestone 10 (wave G, D12): `test_runs_of_mdatk_files_do_not_collide` (0.0.12), `test_terms_by_name_when_columns_move` (0.0.12), `test_missing_term_is_reported_not_a_crash` (0.0.12), `test_duplicate_tags_and_short_lines_are_reported` (0.0.12), `test_unique_run_labels` (0.0.12), `test_filter_keeps_every_line_of_the_passing_decoys` (0.0.12), `test_decoy_table_reader` (0.0.12), `test_rosetta_scores_cli` (0.0.12), `test_farfar2_models_defaults_unchanged_and_table_port` (0.0.12), `test_farfar2_models_extract_every_model` (0.0.12), `test_farfar2_models_table_names_the_ranked_models` (0.0.12), `test_farfar2_models_run_again_leaves_no_model_of_the_earlier_run` (0.1.0), `test_farfar2_models_silent_files_in_a_folder_with_a_space` (0.1.0), `test_farfar2_models_dssr_annotates_the_models_from_100_on` (0.1.0), `test_farfar2_models_filter_after_clustering` (0.0.12), `test_parse_command_expands_flags_files` (0.0.12), `test_audit_finds_different_maps_behind_one_path` (0.0.12), `test_audit_controlled_residues_are_chain_aware` (0.0.12), `test_audit_controlled_residues_of_a_fasta_tagged_in_part_regression` (0.1.0), `test_audit_runs_disagree_and_restarts` (0.0.12), `test_audit_of_mdatk_plan_and_step` (0.0.12), `test_audit_step_takes_a_pair_suffix_that_starts_with_a_hyphen` (0.1.0), `test_selections_and_groups` (0.0.12), `test_group_residues_are_read_as_the_project_reads_them_regression` (0.1.0), `test_frame_check_is_chain_aware` (0.0.12), `test_frame_check_verdicts_skip_models_without_the_fit_body` (0.0.12), `test_model_map_pairs_differently_numbered_models` (0.0.12), `test_reframe` (0.0.12), `test_frame_check_step` (0.0.12), `test_frame_check_of_the_farfar2_set_with_its_table` (0.0.12), `test_gather_models_reads_each_file_once_and_never_superseded_runs` (0.0.12), `test_frame_check_warns_about_density_sampled_models` (0.0.12)

#### test_rosetta_provenance.py (8)

- **G** · P9 run audit · lacks · milestone 10 (wave G, D12): `test_provenance_lines_before_the_command` (0.0.12), `test_runs_of_one_comparison_built_with_different_rosetta_versions` (0.0.12), `test_every_part_keeps_its_seed_from_expanded_command_lines` (0.0.12), `test_two_parts_with_the_same_seed_are_duplicates` (0.0.12), `test_duplicates_need_constant_seed_and_the_same_inputs` (0.0.12), `test_same_seed_across_conditions` (0.0.12), `test_audit_step_writes_the_runs_table` (0.0.12), `test_runs_moved_aside_into_superseded_are_not_runs_of_the_condition` (0.0.12)

#### test_run_budget_gui.py (4)

- **G** · P2 budgets in RNAdo · partly · milestone 10 (wave G, D12): `test_cores_gpus_and_at_once_controls` (0.0.12), `test_an_old_project_keeps_its_parallel_value` (0.0.12), `test_stop_scripts_stops_every_running_script` (0.0.12), `test_the_stop_button_on_a_running_box_stops_that_step_only` (0.0.12)

#### test_runner.py (21)

- **G** · P2 independent steps at the same time · partly · milestone 10 (wave G, D12): `test_independent_steps_run_concurrently_and_dependents_wait` (0.0.7), `test_parallel_one_keeps_plan_order` (0.0.7), `test_failure_skips_only_dependent_steps` (0.0.7), `test_jobs_without_step_ids_run_strictly_in_order` (0.0.7), `test_plan_jobs_dependencies` (0.0.7)
- **G** · P2 budgets, stop buttons · partly · milestone 10 (wave G, D12): `test_gpus_are_handed_out_in_cuda_visible_devices` (0.0.12), `test_a_budget_of_one_core_runs_the_steps_in_plan_order` (0.0.12), `test_a_stopped_step_skips_its_dependents_and_the_others_finish` (0.0.12), `test_a_step_stopped_before_it_starts` (0.0.12), `test_a_stopped_run_counts_as_partial` (0.0.12)
- **G** · P16 output log of each step · partly · milestone 10 (wave G, D12): `test_each_run_leaves_an_output_log_with_a_timestamped_end` (0.0.13), `test_a_stopped_step_says_so_in_its_output_log` (0.0.13)
- **none** · runner (0.0.7, 0.0.11) · has · tests/workflow/test_runner.cpp: `test_cancel_stops_every_running_script` (0.0.7), `test_cancel_ends_a_program_the_script_left_running` (0.1.0), `test_broken_output_stops_every_script_and_does_not_hang` (0.0.7), `test_failure_message_keeps_the_reason` (0.0.7), `test_step_marks_and_stderr_apart` (0.0.11), `test_a_broken_stderr_callback_stops_the_script` (0.0.11)
- **none** · P21 conda for scripts · has · tests/workflow/test_runner.cpp; tests/core/test_conda.cpp: `test_a_script_finds_conda_that_is_not_on_path` (0.0.13), `test_without_conda_the_script_fails_with_a_hint` (0.0.13), `test_scripts_without_conda_keep_their_environment` (0.0.13)

#### test_runstate.py (12)

- **G** · P6 previous runs · partly · milestone 10 (wave G, D12): `test_status_with_the_current_and_earlier_stamps` (0.0.10), `test_files_written_with_the_scripts_are_not_a_run` (0.0.10), `test_adopting_points_later_steps_at_the_existing_files` (0.0.10), `test_without_adoption_nothing_changes_and_the_field_round_trips` (0.0.10), `test_cli_status_adopt_run_and_forget` (0.0.10), `test_all_production_step_waits_for_its_production_script` (0.0.10), `test_stages_after_production_run_once_it_has_finished` (0.0.10), `test_dry_pdb_asked_for_after_production_is_still_written` (0.0.10), `test_mixed_step_runs_its_part_then_waits_and_never_redoes_it` (0.0.10), `test_gromacs_step_waits_for_its_production_script` (0.0.10), `test_runner_reports_waiting_and_runs_separate_scripts_on_request` (0.0.10), `test_cli_run_waits_then_include_separate_runs_everything` (0.0.10)

#### test_supersede.py (22)

- **G** · P6 completed runs move aside · partly · milestone 10 (wave G, D12): `test_a_complete_run_moves_with_its_scripts_and_logs_and_nothing_else` (0.0.12), `test_a_partial_run_stays_and_the_option_turns_moving_off` (0.0.12), `test_only_the_runs_the_caller_asked_about_move` (0.0.12), `test_adopted_steps_are_never_written_or_moved` (0.0.12), `test_stamp_free_custom_outputs_move_with_their_marker` (0.0.12), `test_a_plan_without_time_stamps_or_step_folders` (0.0.12), `test_files_chosen_by_hand_that_a_step_passes_on_stay` (0.0.12), `test_farfar2_sub_folders_keep_their_layout` (0.0.12), `test_farfar2_extracted_decoys_move_with_their_run` (0.0.12), `test_frame_check_moved_decoys_move_with_their_run` (0.0.12), `test_repeated_writes_get_folders_of_their_own` (0.0.12), `test_a_failed_move_puts_everything_back_and_skips_the_step` (0.0.12), `test_cli_write_dry_run_then_write_and_the_step_log` (0.0.12), `test_cli_generate_moves_the_steps_completed_run` (0.0.12), `test_flat_plans_move_the_steps_own_decoy_folders` (0.0.12), `test_a_flat_folder_of_a_shared_step_number_stays` (0.0.12), `test_a_decoy_folder_moves_after_its_option_was_turned_off` (0.0.12), `test_a_run_can_be_deleted_instead_of_moved` (0.0.13), `test_deleting_a_run_leaves_the_other_empty_folders` (0.1.0), `test_a_link_in_a_deleted_run_is_removed_not_followed` (0.0.13), `test_cli_write_delete_old_runs` (0.0.13), `test_the_output_log_of_a_run_moves_aside_with_it` (0.0.13)

#### test_supersede_gui.py (5)

- **G** · P6 in RNAdo · partly · milestone 10 (wave G, D12): `test_write_all_asks_lists_and_logs_the_runs_it_moves` (0.0.12), `test_run_step_asks_before_it_writes` (0.0.12), `test_a_run_that_completes_during_the_question_is_neither_moved_nor_written` (0.0.12), `test_the_question_can_delete_the_run_instead` (0.0.13), `test_check_marks_stay_after_other_runs_and_come_back_after_reopening` (0.0.13)

#### test_userscript.py (22)

- **G** · P7 user-script step · partly (Lua user step types) · milestone 10 (wave G, D12): `test_registered_in_its_own_category_without_citations` (0.0.10), `test_declared_ports_and_any_type` (0.0.10), `test_builder_to_custom_script_to_amber_build` (0.0.10), `test_run_script_exports_placeholders_and_output_checks` (0.0.10), `test_interpreters_custom_command_and_script_file` (0.0.10), `test_planner_errors` (0.0.10), `test_planner_checks_files_warnings_and_infos` (0.0.10), `test_wrong_records_do_not_break_the_ports` (0.0.10), `test_bash_and_python_steps_run_end_to_end` (0.0.10), `test_a_missing_output_fails_the_step_and_stops_its_dependents` (0.0.10), `test_a_failed_output_check_stops_the_steps_that_read_it` (0.0.10), `test_an_output_left_by_an_earlier_run_does_not_pass` (0.0.10), `test_only_a_run_that_passed_its_checks_counts_as_done` (0.0.10), `test_a_fixed_output_name_belongs_to_the_stamp_of_its_run` (0.0.10), `test_two_steps_must_not_write_the_same_file` (0.0.10), `test_an_output_must_not_be_one_of_the_steps_inputs` (0.0.10), `test_names_that_bash_would_read_as_options` (0.0.10), `test_an_optional_input_for_several_files_without_any_gives_no_word` (0.0.10), `test_project_file_round_trip` (0.0.10), `test_cli_lists_and_generates_a_custom_step` (0.0.10), `test_cli_generate_and_run` (0.0.10), `test_help_texts_show_placeholders_with_real_names` (0.0.13)

#### test_userscript_gui.py (1)

- **G** · P7 user-script wizard · partly (Lua user step types) · milestone 10 (wave G, D12): `test_custom_script_in_palette_planner_and_wizard` (0.0.10)

#### test_analyses.py (8)

- **none** · 74, 78 fixes of analyses, pipeline, command line · has · tests/analysis, tests/render, tests/cli (DIFFERENCES 'Fixes adopted from MDATK 0.1.x', AN-04): `test_minimum_image_vectors_in_a_triclinic_box` (0.1.0), `test_minimum_image_vectors_in_a_triclinic_box_are_the_shortest_images` (0.1.0), `test_hbond_angle_and_mg_geometry_across_a_triclinic_box_face` (0.1.0), `test_analyses_are_registered_in_their_run_order` (0.1.0), `test_contacts_of_a_group_with_itself` (0.1.0), `test_hbond_nitrogen_carrying_hydrogen_is_no_acceptor` (0.1.0), `test_hbond_distance_only_counts_an_atom_pair_once` (0.1.0), `test_chains_of_a_pdb_with_conect_records_for_ligands_only` (0.1.0)

#### test_bugreport_analysis.py (35)

- **none** · 61-65 MDATK-BUG-011 · has · DIFFERENCES SEL-13: `test_bug011_an_atoms_element_does_not_depend_on_the_group_it_is_evaluated_in` (0.1.2)
- **none** · 61-65 MDATK-BUG-012 · has · DIFFERENCES PRJ-01, PRJ-14 (0.1.2's checks and words since A2; edit-model/edit_model_cases.json on 0.1.4.1): `test_bug012_cutoffs_radii_and_the_dielectric_must_be_finite_and_positive` (0.1.2), `test_bug012_angles_must_lie_between_0_and_180_degrees` (0.1.2), `test_bug012_a_wrong_cutoff_stops_the_run_instead_of_giving_numbers` (0.1.2)
- **none** · 61-65 MDATK-BUG-013 · has · DIFFERENCES PRJ-03: `test_bug013_two_rmsd_targets_with_the_same_data_key_are_refused` (0.1.2)
- **none** · 61-65 MDATK-BUG-014 · has · DIFFERENCES LD-04: `test_bug014_a_negative_or_non_finite_time_step_override_is_refused` (0.1.2)
- **none** · 61-65 MDATK-BUG-015 · has · DIFFERENCES AN-16, AN-17: `test_bug015_rmsd_of_one_atom_is_zero_and_of_two_atoms_exact` (0.1.2), `test_bug015_rigid_copies_have_rmsd_zero` (0.1.2)
- **none** · 61-65 MDATK-BUG-016 · has · DIFFERENCES AN-18: `test_bug016_a_fit_selection_that_defines_no_rotation_only_translates_and_says_so` (0.1.2), `test_bug016_points_on_one_line_are_recognised` (0.1.2)
- **none** · 61-65 MDATK-BUG-067 · has · DIFFERENCES PRJ-02: `test_bug067_an_rmsd_reference_frame_outside_the_run_is_reported` (0.1.2)
- **none** · 61-65 MDATK-BUG-017 · has · DIFFERENCES AN-01, AN-02, AN-03: `test_bug017_a_pair_at_the_cutoff_is_kept_whatever_the_size_of_the_box` (0.1.2), `test_bug017_contacts_do_not_depend_on_the_box_size` (0.1.2), `test_bug017_points_far_outside_the_cell_get_their_exact_distance` (0.1.2)
- **none** · 61-65 MDATK-BUG-029 · has · DIFFERENCES AN-20: `test_bug029_points_without_coordinates_are_in_no_pair_with_or_without_a_box` (0.1.2), `test_bug029_a_blown_up_frame_does_not_stop_the_analyses` (0.1.2), `test_bug029_a_ring_with_a_missing_atom_does_not_stop_the_stacking_analysis` (0.1.2)
- **none** · 61-65 MDATK-BUG-018 · has · DIFFERENCES SEL-17, AN-13: `test_bug018_distance_selections_use_the_first_analysed_frame_and_follow_use_pbc` (0.1.2), `test_bug018_guessed_bonds_of_the_atoms_analysis_come_from_the_first_analysed_frame` (0.1.2)
- **none** · 61-65 MDATK-BUG-027 · has · DIFFERENCES AN-19: `test_bug027_use_pbc_without_a_periodic_cell_is_reported_once` (0.1.2), `test_bug027_periodic_cell` (0.1.2)
- **none** · 61-65 MDATK-BUG-019 · has · DIFFERENCES AN-07: `test_bug019_no_bonds_in_the_topology_is_said_when_bonded_pairs_were_to_be_excluded` (0.1.2)
- **none** · 61-65 MDATK-BUG-020 · has · DIFFERENCES AN-08: `test_bug020_pairs_linked_through_atoms_of_neither_group_are_excluded` (0.1.2), `test_bug020_a_linker_residue_between_the_groups` (0.1.2)
- **none** · 61-65 MDATK-BUG-021 · has · DIFFERENCES AN-26 (part): `test_bug021_virtual_sites_have_no_lennard_jones_term` (0.1.2), `test_bug021_an_atom_with_an_element_is_no_virtual_site_and_the_rule_is_documented` (0.1.2)
- **none** · 61-65 MDATK-BUG-070 · has · DIFFERENCES AN-05: `test_bug070_the_net_force_of_a_pair_closer_than_half_an_angstrom_is_that_of_half_an_angstrom` (0.1.2)
- **none** · 61-65 MDATK-BUG-022 · has · DIFFERENCES AN-09: `test_bug022_a_guessed_hydrogen_belongs_to_the_donor_nearest_by_the_periodic_distance` (0.1.2)
- **none** · 61-65 MDATK-BUG-024 · has · DIFFERENCES AN-12: `test_bug024_a_ring_split_by_wrapping_still_stacks` (0.1.2)
- **none** · 61-65 MDATK-BUG-025 · has · DIFFERENCES AN-15: `test_bug025_the_residues_of_the_proximity_set_are_at_distance_zero_when_no_other_residue_is_shown` (0.1.2)
- **none** · 61-65 MDATK-BUG-071 · has · DIFFERENCES AN-14: `test_bug071_guessed_bonds_include_sulfur_and_phosphorus_bonds_longer_than_1_95` (0.1.2), `test_bug071_the_ends_of_two_chains_are_only_linked_within_bonding_distance` (0.1.2)
- **none** · 61-65 MDATK-BUG-073 · has · DIFFERENCES SEL-15: `test_bug073_of_two_groups_with_one_name_the_first_is_meant_everywhere` (0.1.2)
- **none** · 61-65 MDATK-BUG-074 · has · DIFFERENCES SEL-14: `test_bug074_a_group_token_with_characters_no_group_name_has_is_named` (0.1.2), `test_bug074_valid_tokens_and_unknown_groups_are_read_as_before` (0.1.2)

#### test_bugreport_builder_geometry.py (10)

- **none** · 56-59 builder geometry (0.1.3) · has · tests/chem/test_builder.cpp (CH-23 ... CH-26; mdatk-0.1.3-audit.md): `test_experimental_constants_are_the_derived_ones` (0.1.3), `test_uniform_helices_are_stacked_like_the_crystal_structures` (0.1.3), `test_mixed_helices_are_stacked` (0.1.3), `test_triplex_links_of_the_watson_crick_strand_are_not_strained` (0.1.3), `test_c_plus_has_room_for_its_n3_proton` (0.1.3), `test_helix_fits_score_twelve_levels` (0.1.3), `test_fourteen_level_uniform_helices_have_no_close_contacts` (0.1.3), `test_stored_experimental_fits_are_converged` (0.1.3), `test_closure_is_insensitive_to_tiny_changes_of_its_start` (0.1.3), `test_closure_is_reproducible_with_other_blas_kernels` (0.1.3)

#### test_bugreport_builder_hydrogens.py (7)

- **none** · 56-59 builder hydrogens (0.1.3) · has · tests/chem/test_builder.cpp (CH-23 ... CH-26; mdatk-0.1.3-audit.md): `test_h2_h6_h8_and_c2_c6_c8_within_one_sd_of_crystal_a_rna` (0.1.3), `test_heavy_atoms_do_not_depend_on_hydrogens_and_single_strand_is_strand_one` (0.1.3), `test_links_pucker_chi_and_pairs_of_the_unit` (0.1.3), `test_screw_and_unit_match_the_recorded_derivation` (0.1.3), `test_template_bases_are_the_arnott_bases_moved_rigidly` (0.1.3), `test_wobble_pairs_keep_their_h_bonds` (0.1.3), `test_core_of_the_other_pairings_is_unchanged` (0.1.3)

#### test_bugreport_builder_rules.py (15)

- **none** · 59 refused builds, warnings, CH (0.1.3) · has · tests/chem/test_builder.cpp (CH-18 ... CH-25; mdatk-0.1.3-audit.md): `test_rna_forms_not_known_are_refused_by_the_library` (0.1.3), `test_dna_keeps_its_own_message` (0.1.3), `test_rna_forms_not_known_are_refused_by_the_command_line` (0.1.3), `test_rna_forms_not_known_are_errors_of_the_planner_step` (0.1.3), `test_rna_forms_not_known_are_greyed_out_in_the_builder_window` (0.1.3), `test_hh_levels_other_than_aa_are_refused` (0.1.3), `test_hoogsteen_strand_1_pyrimidines_are_refused` (0.1.3), `test_pairs_without_a_base_base_hbond_are_reported` (0.1.3), `test_ideal_watson_crick_builds_get_no_new_warning` (0.1.3), `test_strained_link_angles_are_reported` (0.1.3), `test_c_plus_is_n3_protonated_ch_with_hydrogens` (0.1.3), `test_c_plus_stays_plain_c_without_hydrogens_and_for_l` (0.1.3), `test_mdatk_reads_and_names_ch` (0.1.3), `test_prep_and_topology_check_know_ch` (0.1.3), `test_amber_build_refuses_ch_without_a_unit` (0.1.3)

#### test_bugreport_gui.py (37)

- **none** · 61-65 MDATK-BUG-069 · has · DIFFERENCES AP-17 (remaining part; 0.0.14 fixed the loss of other keys): `test_bug069_an_unreadable_settings_file_is_not_written_over` (0.1.2), `test_bug069_a_settings_file_cut_inside_a_character_is_no_error` (0.1.2), `test_bug069_the_settings_file_is_written_in_one_step` (0.1.2)
- **none** · 61-65 MDATK-BUG-001 · has · DIFFERENCES AP-01: `test_bug001_values_outside_a_spin_buttons_range_are_kept` (0.1.2), `test_bug001_a_problem_of_a_spin_button_field_is_flagged` (0.1.2), `test_bug001_digits_a_spin_button_does_not_show_are_kept` (0.1.2), `test_bug001_sliders_keep_values_beyond_their_range` (0.1.2)
- **none** · 61-65 MDATK-BUG-002 · has · DIFFERENCES AP-02: `test_bug002_optional_numbers_keep_every_digit` (0.1.2), `test_bug002_script_wizard_numbers_keep_every_digit` (0.1.2)
- **none** · 61-65 MDATK-BUG-003 · has · DIFFERENCES AP-03: `test_bug003_colours_are_kept_as_written` (0.1.2), `test_bug003_a_text_that_is_no_colour_is_kept_and_flagged` (0.1.2)
- **none** · 61-65 MDATK-BUG-004 · has · DIFFERENCES AP-04: `test_bug004_chart_formats_without_a_check_box_are_kept` (0.1.2)
- **none** · 61-65 MDATK-BUG-005 · has · DIFFERENCES AP-05: `test_bug005_an_unknown_choice_is_not_replaced_by_the_previous_projects` (0.1.2), `test_bug005_every_choice_keeps_a_value_that_is_not_in_its_list` (0.1.2)
- **none** · 61-65 MDATK-BUG-006 · has · DIFFERENCES AP-06: `test_bug006_saving_keeps_relative_paths` (0.1.2), `test_bug006_save_as_into_another_folder_keeps_naming_the_same_files` (0.1.2)
- **none** · 61-65 MDATK-BUG-007 · has · DIFFERENCES AP-07: `test_bug007_empty_slots_are_not_saved_as_panels` (0.1.2), `test_bug007_a_panel_without_data_stays_without` (0.1.2)
- **none** · 61-65 MDATK-BUG-008 · has · DIFFERENCES AP-08: `test_bug008_a_smaller_grid_preset_deletes_no_panel` (0.1.2)
- **none** · 61-65 MDATK-BUG-009 · has · DIFFERENCES AP-13: `test_bug009_an_untouched_project_has_no_unsaved_changes` (0.1.2), `test_bug009_new_open_close_and_quit_ask_about_unsaved_edits` (0.1.2), `test_bug009_a_save_that_fails_keeps_the_project` (0.1.2)
- **none** · 61-65 MDATK-BUG-010 · has · DIFFERENCES AP-10: `test_bug010_form_errors_name_the_field_in_words` (0.1.2)
- **none** · 61-65 MDATK-BUG-068 · has · DIFFERENCES AP-14: `test_bug068_closing_during_a_job_asks_and_waits_for_the_job` (0.1.2)
- **none** · 61-65 MDATK-BUG-086 · has · DIFFERENCES PRJ-09 (owner decision D9 of MDBridge milestone 5): `test_bug086_a_save_keeps_the_keys_it_does_not_know` (0.1.2), `test_bug086_the_version_of_a_newer_file_does_not_go_back` (0.1.2), `test_bug086_set_still_refuses_keys_the_model_does_not_know` (0.1.2), `test_bug086_the_analysis_window_saves_unknown_keys_back` (0.1.2). Since D17 (PRJ-16) `test_bug086_the_version_of_a_newer_file_does_not_go_back` is a recorded departure: MDBridge's stamp is always `mdbridge_version`, its own version, and an MDATK file's `mdatk_version` is replaced on save (counterparts `ProjectCompat.SavesAreStampedMdbridgeVersion`, `ProjectCompat.FileWriterAndVersions`)
- **none** · 61-65 MDATK-BUG-097 · has · DIFFERENCES LE-06: `test_bug097_slot_data_labels_follow_the_groups_of_their_analysis` (0.1.2)
- **none** · 61-65 MDATK-BUG-098 · has · DIFFERENCES WA-03: `test_bug098_open_video_is_about_the_current_project_and_folder` (0.1.2)
- **none** · 61-65 MDATK-BUG-102 · has · DIFFERENCES JB-02: `test_bug102_a_chatty_job_costs_one_callback_per_batch_not_per_line` (0.1.2), `test_bug102_messages_of_the_logging_handler_are_batched_and_in_order` (0.1.2)
- **none** · 61-65 MDATK-BUG-103 · has · DIFFERENCES AP-18, WA-07: `test_bug103_dialogs_show_the_whole_detail_text` (0.1.2), `test_bug103_a_still_fits_the_screen_in_both_directions` (0.1.2)
- **none** · 61-65 MDATK-BUG-104 · has · DIFFERENCES WA-05: `test_bug104_the_real_frame_is_loaded_again_after_cleaning` (0.1.2)
- **none** · 61-65 MDATK-BUG-105 · has · DIFFERENCES PRJ-13: `test_bug105_a_save_waits_while_another_program_holds_the_file` (0.1.2), `test_bug105_elsewhere_a_refused_rename_fails_at_once_and_leaves_no_tmp` (0.1.2)

#### test_bugreport_pdb.py (8)

- **none** · 61-65 MDATK-BUG-088 · has · DIFFERENCES CH-01: `test_bug088_residue_numbers_below_minus_999_are_refused` (0.1.2)
- **none** · 61-65 MDATK-BUG-089 · has · DIFFERENCES CH-03: `test_bug089_combine_into_needs_a_single_character` (0.1.2)
- **none** · 61-65 MDATK-BUG-090 · has · DIFFERENCES CH-04: `test_bug090_conect_note_says_when_the_records_are_dropped` (0.1.2)
- **none** · 61-65 MDATK-BUG-093 · has · DIFFERENCES CH-02: `test_bug093_build_helix_warns_when_numbers_wrap` (0.1.2)
- **none** · 61-65 MDATK-BUG-096 · has · DIFFERENCES CH-15: `test_bug096_reversed_ranges_are_an_error` (0.1.2)
- **none** · 61-65 MDATK-BUG-099 · has · DIFFERENCES CH-09: `test_bug099_a_model_with_hydrogens_keeps_them_on_the_new_base` (0.1.2), `test_bug099_a_heavy_atom_model_stays_without_hydrogens` (0.1.2)
- **none** · 61-65 MDATK-BUG-106 · has · DIFFERENCES PKG-01: `test_bug106_apprun_adds_only_the_missing_fallback_libraries` (0.1.2)

#### test_bugreport_readers.py (38)

- **none** · 61-65 MDATK-BUG-052 · has · DIFFERENCES SEL-01: `test_bug052_reversed_prop_comparison_is_mirrored_not_negated` (0.1.2)
- **none** · 61-65 MDATK-BUG-053 · has · DIFFERENCES SEL-02: `test_bug053_malformed_prop_operator_is_an_error` (0.1.2)
- **none** · 61-65 MDATK-BUG-054 · has · DIFFERENCES SEL-05: `test_bug054_atom_does_not_take_keywords_as_arguments` (0.1.2), `test_bug054_atom_still_selects` (0.1.2)
- **none** · 61-65 MDATK-BUG-055 · has · DIFFERENCES SEL-06: `test_bug055_negative_distance_is_an_error_whatever_the_atom_counts` (0.1.2)
- **none** · 61-65 MDATK-BUG-056 · has · DIFFERENCES SEL-03, SEL-09 (SEL-04 is partly addressed by 0.0.10's hint): `test_bug056_missing_arguments_name_the_keyword` (0.1.2), `test_bug056_float_range_bounds_take_any_float` (0.1.2), `test_bug056_upper_case_keywords_get_a_hint` (0.1.2)
- **none** · 61-65 MDATK-BUG-039 · has · DIFFERENCES RD-B01: `test_bug039_pdb_conect_records_with_hybrid36_serials` (0.1.2)
- **none** · 61-65 MDATK-BUG-040 · has · DIFFERENCES RD-A01: `test_bug040_one_frame_mdcrd_without_box_is_a_clear_error` (0.1.2)
- **none** · 61-65 MDATK-BUG-041 · has · DIFFERENCES RD-N01: `test_bug041_netcdf_with_zero_cell_lengths_has_no_cell` (0.1.2)
- **none** · 61-65 MDATK-BUG-042 · has · DIFFERENCES RD-P01: `test_bug042_parm7_unknown_section_after_pointers_is_named` (0.1.2)
- **none** · 61-65 MDATK-BUG-043 · has · DIFFERENCES RD-D01: `test_bug043_dcd_with_frame_interval_zero` (0.1.2)
- **none** · 61-65 MDATK-BUG-044 · has · DIFFERENCES LD-01: `test_bug044_chain_of_trajectories_with_different_extensions` (0.1.2)
- **none** · 61-65 MDATK-BUG-045 · has · DIFFERENCES RD-G01: `test_bug045_gro_with_coordinates_wider_than_their_columns` (0.1.2)
- **none** · 61-65 MDATK-BUG-046 · has · DIFFERENCES RD-G07: `test_bug046_multi_frame_gro_warns_that_one_frame_is_read` (0.1.2)
- **none** · 61-65 MDATK-BUG-047 · has · DIFFERENCES RD-A03: `test_bug047_one_atom_mdcrd_warns_that_box_lines_are_read_as_frames` (0.1.2)
- **none** · 61-65 MDATK-BUG-048 · has · DIFFERENCES RD-B10: `test_bug048_pdb_atoms_without_element_get_a_guessed_mass` (0.1.2), `test_bug048_masses_read_from_a_topology_are_left_alone` (0.1.2)
- **none** · 61-65 MDATK-BUG-049 · has · DIFFERENCES LD-03 (also RD-B13): `test_bug049_reader_warnings_are_logged_with_the_file` (0.1.2)
- **none** · 61-65 MDATK-BUG-050 · has · DIFFERENCES LD-02: `test_bug050_gromacs_top_is_not_read_as_parm7` (0.1.2)
- **none** · 61-65 MDATK-BUG-051 · has · DIFFERENCES RD-B05, RD-B06, RD-B07, RD-G02, RD-P11 (more in the appendix): `test_bug051_reader_errors_name_the_file_and_the_problem` (0.1.2)
- **none** · 61-65 MDATK-BUG-072 · has · DIFFERENCES RD-G05: `test_bug072_gro_box_line_with_run_together_negative_values` (0.1.2)
- **none** · 61-65 MDATK-BUG-028 · has · DIFFERENCES CLI-05, LD-06: `test_bug028_reader_failures_are_one_line_errors_on_the_command_line` (0.1.2), `test_bug028_unexpected_errors_are_one_line_unless_debugging` (0.1.2)
- **none** · 61-65 MDATK-BUG-030 · has · DIFFERENCES MRC-1, MRC-2, CLI-04: `test_bug030_density_info_on_damaged_maps` (0.1.2)
- **none** · 61-65 MDATK-BUG-065 · has · DIFFERENCES CLI-01: `test_bug065_keyerror_messages_are_printed_without_quotes` (0.1.2)
- **none** · 61-65 MDATK-BUG-066 · has · DIFFERENCES PRJ-04, PRJ-05: `test_bug066_frames_and_list_index_errors_name_the_option` (0.1.2)
- **none** · 61-65 MDATK-BUG-083 · has · DIFFERENCES CLI-03: `test_bug083_empty_frame_selection_says_end_not_none` (0.1.2)
- **none** · 61-65 MDATK-BUG-084 · has · DIFFERENCES CLI-02: `test_bug084_external_data_files_are_read_before_the_analyses` (0.1.2)
- **none** · 61-65 MDATK-BUG-085 · has · DIFFERENCES CLI-08: `test_bug085_pdb_export_checks_every_frame_before_writing` (0.1.2)
- **none** · 61-65 MDATK-BUG-087 · has · DIFFERENCES CH-12: `test_bug087_density_fit_save_keeps_the_paths_as_written` (0.1.2)
- **none** · 61-65 MDATK-BUG-092 · has · DIFFERENCES CMD-01: `test_bug092_demo_refuses_impossible_arguments_before_writing` (0.1.2)
- **none** · 61-65 MDATK-BUG-094 · has · DIFFERENCES CH-10: `test_bug094_resolution_and_spacing_are_checked_before_any_work` (0.1.2)
- **none** · 61-65 MDATK-BUG-095 · has · DIFFERENCES CH-13: `test_bug095_missing_input_file_is_named` (0.1.2)
- **none** · 61-65 MDATK-BUG-100 · has · DIFFERENCES CMD-03: `test_bug100_cancel_ends_cpptraj_and_its_children_at_once` (0.1.2), `test_bug100_cpptraj_output_and_exit_status_are_still_passed_on` (0.1.2)
- **none** · 61-65 MDATK-BUG-101 · has · DIFFERENCES CMD-04: `test_bug101_utf8_characters_split_between_chunks_are_decoded` (0.1.2)

#### test_bugreport_render.py (36)

- **none** · 61-65 MDATK-BUG-031 · has · DIFFERENCES RN-02: `test_031_panels_of_a_dataset_without_frames_show_no_data` (0.1.2), `test_031_rendering_without_frames_stops_with_a_message` (0.1.2)
- **none** · 61-65 MDATK-BUG-032 · has · DIFFERENCES RN-03: `test_032_a_non_finite_coordinate_does_not_break_the_structure_view` (0.1.2)
- **none** · 61-65 MDATK-BUG-035 · has · DIFFERENCES (rendering ticks, no register id; "thin_ticks"): `test_035_fewer_than_one_tick_counts_as_one` (0.1.2), `test_035_max_ticks_below_one_is_drawn_and_warned_about` (0.1.2)
- **none** · 61-65 MDATK-BUG-036 · has · DIFFERENCES RN-15, RN-40: `test_036_an_unusable_panel_option_is_reported_and_shown_not_raised` (0.1.2), `test_036_usable_panel_options_stay_accepted` (0.1.2)
- **none** · 61-65 MDATK-BUG-076 · has · DIFFERENCES RN-41: `test_076_an_unknown_source_of_the_secondary_panel_is_not_taken_as_dynamic` (0.1.2)
- **none** · 61-65 MDATK-BUG-057 · has · DIFFERENCES RN-01: `test_057_heatmap_columns_sit_at_their_frame_times` (0.1.2), `test_057_evenly_spaced_frames_keep_the_image` (0.1.2)
- **none** · 61-65 MDATK-BUG-058 · has · DIFFERENCES RN-14: `test_058_running_mean_skips_frames_without_a_value` (0.1.2)
- **none** · 61-65 MDATK-BUG-059 · has · DIFFERENCES RN-18: `test_059_every_class_of_an_ordinal_scale_has_its_own_colour` (0.1.2)
- **none** · 61-65 MDATK-BUG-034 · has · DIFFERENCES RN-05: `test_034_a_matrix_chart_of_thousands_of_rows_is_limited_in_height` (0.1.2)
- **none** · 61-65 MDATK-BUG-063 · has · DIFFERENCES RN-10: `test_063_a_matrix_asked_for_by_name_is_charted_and_a_residue_map_is_named` (0.1.2)
- **none** · 61-65 MDATK-BUG-064 · has · DIFFERENCES RN-11, RN-12: `test_064_chart_formats_are_checked_before_the_run` (0.1.2), `test_064_colours_are_checked_before_the_run` (0.1.2), `test_064_a_bad_colour_or_format_stops_the_run_before_the_analyses` (0.1.2)
- **none** · 61-65 MDATK-BUG-082 · has · DIFFERENCES RN-50: `test_082_chart_title_and_colour_bar_follow_the_theme` (0.1.2)
- **none** · 61-65 MDATK-BUG-033 · has · DIFFERENCES RN-19: `test_033_the_surface_grid_of_a_blown_up_frame_is_refused_up_front` (0.1.2), `test_033_a_blown_up_frame_leaves_the_surface_out_with_a_warning` (0.1.2)
- **none** · 61-65 MDATK-BUG-038 · has · DIFFERENCES RN-28: `test_038_an_unusable_3d_view_is_a_value_error` (0.1.2), `test_038_an_unusable_view_does_not_break_the_panel` (0.1.2)
- **none** · 61-65 MDATK-BUG-080 · has · DIFFERENCES RN-27: `test_080_fast_quality_fills_and_registers_odd_sizes` (0.1.2)
- **none** · 61-65 MDATK-BUG-081 · has · DIFFERENCES RN-26, RN-29: `test_081_the_glow_halo_has_no_seam_at_the_molecule_box` (0.1.2), `test_081_the_halo_strength_does_not_depend_on_earlier_renders` (0.1.2)
- **none** · 61-65 MDATK-BUG-037 · has · DIFFERENCES RN-21: `test_037_example_base_pairs_are_a_consistent_map` (0.1.2), `test_037_the_preview_of_a_single_strand_draws_its_base_pair_map` (0.1.2)
- **none** · 61-65 MDATK-BUG-079 · has · DIFFERENCES RN-25: `test_079_example_residues_stop_at_400_without_expanding_the_range` (0.1.2), `test_079_the_schematic_trace_has_letters_for_groups_beyond_120_residues` (0.1.2)
- **none** · 61-65 MDATK-BUG-060 · has · DIFFERENCES RN-30, RN-33: `test_060_a_non_finite_voxel_does_not_remove_the_density_shadow` (0.1.2)
- **none** · 61-65 MDATK-BUG-091 · has · DIFFERENCES CH-11: `test_091_a_non_finite_voxel_is_not_smeared_over_the_density_fit` (0.1.2)
- **none** · 61-65 MDATK-BUG-062 · has · DIFFERENCES RN-09: `test_062_the_chain_legend_shows_the_chain_names` (0.1.2)
- **none** · 61-65 MDATK-BUG-075 · has · DIFFERENCES RN-22: `test_075_wrap_degrees_folds_only_minus_180` (0.1.2)
- **none** · 61-65 MDATK-BUG-077 · has · DIFFERENCES RN-07: `test_077_the_codec_fallback_keeps_the_crf_setting` (0.1.2)
- **none** · 61-65 MDATK-BUG-078 · has · DIFFERENCES RVE-1 (DIFFERENCES "Colours tagged BT.709"): `test_078_the_video_is_converted_and_tagged_as_bt709` (0.1.2), `test_078_colours_of_an_encoded_video_read_back_as_bt709` (0.1.2)

#### test_citations.py (1)

- **none** · 58 builder cites its crystal structures · has · tests/core/test_citations.cpp (CH-23): `test_the_builder_cites_the_crystal_structures_of_its_geometry` (0.1.3)

#### test_cleaning.py (1)

- **none** · 74, 78 fixes of analyses, pipeline, command line · has · tests/analysis, tests/render, tests/cli (DIFFERENCES 'Fixes adopted from MDATK 0.1.x', AN-04): `test_cleaned_files_of_other_settings_are_not_taken_for_the_preview` (0.1.0)

#### test_cli.py (1)

- **none** · 74, 78 fixes of analyses, pipeline, command line · has · tests/analysis, tests/render, tests/cli (DIFFERENCES 'Fixes adopted from MDATK 0.1.x', AN-04): `test_workflow_run_does_not_start_the_steps_after_a_step_with_errors` (0.1.0)

#### test_cursors.py (4)

- **none** · GTK cursors · n/a · - (GTK / GDK cursor themes; Qt's cursors): `test_names_map_to_cursor_types_with_win32_system_cursors` (0.0.10), `test_windows_uses_the_cursor_types_once_per_display` (0.0.10), `test_elsewhere_the_theme_names_with_the_type_as_fallback` (0.0.10), `test_canvas_sets_its_cursors_through_the_helper` (0.0.10)

#### test_generic_lj.py (7)

- **none** · 67 Lennard-Jones table · has, differently · tests/analysis/test_energy.cpp (lj_table; DIFFERENCES 'Energy metadata lj_table'): `test_every_row_is_the_line_of_its_source_file` (0.1.1), `test_the_document_shows_the_table_of_the_code` (0.1.1), `test_lookup_rules` (0.1.1), `test_parameters_of_a_small_system` (0.1.1), `test_a_hydrogen_bond_is_not_made_repulsive_by_its_hydrogen` (0.1.1), `test_an_element_without_parameters_is_reported` (0.1.1), `test_the_table_is_cited_when_it_is_used` (0.1.1)

#### test_golden.py (1)

- **none** · 52 released behaviour stays put · has · tests/workflow/test_plan_cases.cpp (make_workflow_cases.py, 0.1.2's golden.py design): `test_released_output_unchanged` (0.0.8)

#### test_groups.py (19)

- **none** · 0.0.10 group renames, groups from chains · has · tests/core/test_project_document.cpp (edit model, make_edit_model_cases.py): `test_rename_group_follows_every_reference` (0.0.10), `test_renamed_selections_still_select` (0.0.10), `test_rename_group_refuses_bad_names` (0.0.10), `test_group_references_of_a_deleted_group` (0.0.10), `test_a_group_list_with_empty_items_is_renamed` (0.0.10), `test_rename_group_tokens` (0.0.10), `test_fields_that_name_groups_are_marked` (0.0.10), `test_chain_groups_from_pdb_chain_ids` (0.0.10), `test_chain_groups_from_parm7_chain_ids_and_from_bonded_fragments` (0.0.10), `test_chain_groups_without_chain_ids_or_bonds` (0.0.10), `test_chain_groups_fall_back_to_atom_indices` (0.0.10), `test_chain_group_names_and_colours_avoid_existing_groups` (0.0.10), `test_untouched_defaults_are_replaced_and_their_references_follow` (0.0.10), `test_defaults_that_fit_the_chains_are_kept` (0.0.10), `test_one_chain_keeps_the_defaults` (0.0.10), `test_empty_groups_are_filled` (0.0.10), `test_user_groups_are_never_overwritten` (0.0.10), `test_the_button_keeps_untouched_defaults` (0.0.10), `test_vmd_keeps_chain_groups_apart` (0.0.10)

#### test_groups_gui.py (10)

- **none** · 0.0.10 group renames in the window · has · tests/gui/test_group_pages.cpp: `test_renaming_a_group_renames_it_everywhere` (0.0.10), `test_group_names_are_checked_and_leaving_the_cell_commits` (0.0.10), `test_leaving_any_cell_keeps_what_was_typed` (0.1.0), `test_deleting_a_used_group_says_where_it_is_used` (0.0.10), `test_groups_from_chains` (0.0.10), `test_choosing_a_topology_replaces_untouched_defaults` (0.0.10), `test_loading_a_project_drops_pending_chain_reads` (0.0.10), `test_chains_of_a_topology_replaced_while_read_are_dropped` (0.0.10), `test_a_new_project_offers_the_same_topology_again` (0.0.10), `test_renaming_keeps_default_panel_titles` (0.0.10)

#### test_gui.py (6)

- **none** · 62, 80 analysis window · has · tests/gui/test_pages.cpp, test_problems.cpp (AP / PRJ items): `test_grid_preset_with_slot_options_that_are_no_json` (0.1.0), `test_bad_selection_flags_its_field_and_badges_its_page` (0.0.10), `test_structure_view_settings_unused_by_render_are_flagged_as_warnings` (0.0.10), `test_run_time_selection_error_flags_the_setting_it_came_from` (0.0.10), `test_the_plans_files_with_an_invalid_setting_keep_the_unsaved_edits` (0.1.0), `test_save_as_asks_before_it_replaces_the_file_the_suffix_makes` (0.1.0)

#### test_helix_dist_dna.py (3)

- **none** · P27 helix restraints on DNA · has · tests/workflow/test_restraints.cpp (WG-23, WG-24): `test_base_letters_of_rna_dna_and_l_dna_names` (0.0.16), `test_dna_and_l_dna_pairs_are_restrained` (0.0.16), `test_a_wrong_base_is_still_refused` (0.0.16)

#### test_nbfix19.py (3)

- **none** · 60 NBfix19 source · has · tests/workflow/test_amber.cpp (AM-06): `test_the_written_pairs_are_the_documented_values` (0.1.3), `test_the_values_and_their_source_are_recorded` (0.1.3), `test_the_paper_the_values_come_from_is_cited_first` (0.1.3)

#### test_pipeline.py (3)

- **none** · 74, 78 fixes of analyses, pipeline, command line · has · tests/analysis, tests/render, tests/cli (DIFFERENCES 'Fixes adopted from MDATK 0.1.x', AN-04): `test_time_step_override_sets_the_time_axis` (0.1.0), `test_trace_cache_follows_groups_that_are_not_shown` (0.1.0), `test_results_cached_before_the_fixes_are_not_reused` (0.1.0)

#### test_problems.py (17)

- **none** · 0.0.10 located problems · has · tests/core/test_project_document.cpp; tests/gui/test_problems.cpp: `test_problem_is_its_full_text_and_carries_its_place` (0.0.10), `test_locations_are_readable_paths` (0.0.10), `test_unknown_group_names_it_lists_the_groups_and_suggests` (0.0.10), `test_parse_error_shows_original_expanded_and_mdanalysis_message` (0.0.10), `test_empty_match_names_the_group_or_clause_that_matched_nothing` (0.0.10), `test_validation_problems_carry_field_and_location` (0.0.10), `test_structure_view_settings_are_errors_only_while_the_view_is_rendered` (0.0.10), `test_structure_view_settings_do_not_block_what_does_not_render_it` (0.0.10), `test_a_broken_group_nothing_uses_is_only_a_warning` (0.0.10), `test_an_unused_broken_group_does_not_stop_the_structure_view` (0.0.10), `test_circular_group_definitions_are_reported_at_every_group_of_the_circle` (0.0.10), `test_pipeline_refuses_with_located_problems` (0.0.10), `test_run_time_errors_name_their_setting` (0.0.10), `test_run_time_errors_of_panel_group_pairs_point_at_the_panel` (0.0.10), `test_run_time_errors_of_rmsd_group_runs_never_name_the_projects_targets` (0.0.10), `test_pdb_export_selection_errors_are_located` (0.0.10), `test_a_pdb_subset_of_only_commas_is_a_located_error` (0.0.10)

#### test_process_lifetime.py (5)

- **none** · P26 programs end with their windows · has · tests/gui/test_rnado.cpp; packaging (M7 W3-A): `test_rnado_inherits_no_appimage_descriptors` (0.0.12), `test_rnado_is_reaped_when_it_ends` (0.0.12), `test_scripts_inherit_no_appimage_descriptors` (0.0.12), `test_desktop_programs_inherit_no_appimage_descriptors` (0.0.12), `test_a_hidden_window_does_not_keep_the_program_running` (0.0.12)

#### test_render_cache.py (3)

- **none** · 74, 78 fixes of analyses, pipeline, command line · has · tests/analysis, tests/render, tests/cli (DIFFERENCES 'Fixes adopted from MDATK 0.1.x', AN-04): `test_parm7_formats_of_chamber_and_cmap_topologies` (0.1.0), `test_external_files_of_one_name_keep_their_series_regression` (0.1.0), `test_time_step_override_replaces_the_time_stamps_of_a_netcdf_trajectory_regression` (0.1.0)

#### test_seqpanels.py (1)

- **none** · 74, 78 fixes of analyses, pipeline, command line · has · tests/analysis, tests/render, tests/cli (DIFFERENCES 'Fixes adopted from MDATK 0.1.x', AN-04): `test_residue_tags_keep_to_the_chain_named` (0.1.0)

#### test_shell_env.py (5)

- **none** · P26 interactive shell environment · has · tests/workflow/test_runner.cpp (interactiveShellEnvironment): `test_started_without_terminal` (0.0.14), `test_a_script_gets_what_bashrc_sets_up_when_mdatk_has_no_terminal` (0.0.14), `test_from_a_terminal_the_script_keeps_mdatk_s_environment` (0.0.14), `test_variables_mdatk_sets_win_over_the_shell_s` (0.0.14), `test_a_shell_that_cannot_answer_warns_and_keeps_the_environment` (0.0.14)

