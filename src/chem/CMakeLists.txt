# chem: nucleic-acid chemistry ported from MDATK: PDB hygiene (pdbtools.cpp), secondary structure
# (dot-bracket notation and the builtin base-pair detection), base-pair annotation (annotate.cpp),
# SMILES, molecular graphs and the restraint dictionaries (smiles.cpp, dictionaries.cpp), the
# structure builder's templates, sequence functions and Watson-Crick helices (helix.cpp), the other
# pairings and triplexes (helix_fit.cpp: least-squares fits and the strand closure, on src/numerics), base
# mutations (mutate.cpp) and the fit of a model into a map (fit_to_map.cpp), the
# rigid-body density fit (density_fit.cpp, on src/numerics) and the generated reference tables of
# the builder and the restraint dictionaries (reference_tables.cpp: helix_tables.inc,
# component_tables.inc from tools/gen_chem_tables.py, arna_unit_tables.inc from tools/derive_arna_unit.py), and the functions milestone 7's generators
# call (generator_api.cpp), and the Amber build's PDB preparation (prep.cpp, `pdb prep`). Residue
# names come from io's parseResidueName, mmCIF from io's cif.
add_library(mdbridge_chem STATIC
    annotate.cpp
    density_fit.cpp
    dictionaries.cpp
    fit_to_map.cpp
    generator_api.cpp
    helix.cpp
    helix_fit.cpp
    mutate.cpp
    pdbtools.cpp
    prep.cpp
    reference_tables.cpp
    secstruct.cpp
    smiles.cpp)
add_library(mdbridge::chem ALIAS mdbridge_chem)
target_include_directories(mdbridge_chem PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(mdbridge_chem PUBLIC mdbridge::core mdbridge::io PRIVATE mdbridge::numerics)
target_compile_features(mdbridge_chem PUBLIC cxx_std_20)
mdbridge_target_warnings(mdbridge_chem)
# distances (secstruct, pdbtools), chiral volumes / torsions (dictionaries) and helix coordinates
# (helix) reproduced bit for bit (numpy's and Python's order of operations), and the density fit's
# numbers the same with every compiler: no contraction into fused multiply-adds
if(MSVC)
    set_source_files_properties(secstruct.cpp pdbtools.cpp dictionaries.cpp helix.cpp helix_fit.cpp density_fit.cpp
        mutate.cpp fit_to_map.cpp PROPERTIES COMPILE_OPTIONS /fp:precise)
else()
    set_source_files_properties(secstruct.cpp pdbtools.cpp dictionaries.cpp helix.cpp helix_fit.cpp density_fit.cpp
        mutate.cpp fit_to_map.cpp PROPERTIES COMPILE_OPTIONS -ffp-contract=off)
endif()
