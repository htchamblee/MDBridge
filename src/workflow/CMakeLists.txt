# workflow: milestone 7's workflow layer without Lua and without Qt (docs/specs/m7-plan.md section 6):
# the RNA sequence / secondary-structure helpers (rna.cpp, a port of MDATK's rna.py), Python's text
# formatting and the shell helpers of the generators (text.cpp), the generated tables
# (tables.cpp: tables.inc from tools/gen_workflow_tables.py) and the embedded helper scripts
# (helpers/*.py from tools/extract_workflow_helpers.py, compiled in). The Lua host and API are in
# workflow/lua.
include(EmbedTexts)

# The helper texts as tools/extract_workflow_helpers.py stored them; each is checked against
# helpers.sha256 here, so an edited copy stops the configuration (owner decision D4: byte for byte)
set(workflow_helper_dir "${CMAKE_CURRENT_SOURCE_DIR}/helpers")
file(STRINGS "${workflow_helper_dir}/helpers.sha256" helper_sums)
set(workflow_helpers)
foreach(line IN LISTS helper_sums)
    string(REGEX MATCH "^([0-9a-f]+)  (.+)$" matched "${line}")
    file(SHA256 "${workflow_helper_dir}/${CMAKE_MATCH_2}" actual)
    if(NOT actual STREQUAL CMAKE_MATCH_1)
        message(FATAL_ERROR "src/workflow/helpers/${CMAKE_MATCH_2} differs from helpers.sha256 "
                            "(recreate it with tools/extract_workflow_helpers.py)")
    endif()
    list(APPEND workflow_helpers "${workflow_helper_dir}/${CMAKE_MATCH_2}")
endforeach()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${workflow_helper_dir}/helpers.sha256")
mdbridge_embed_texts("${CMAKE_CURRENT_BINARY_DIR}/generated/helper_texts.inc" kHelperTexts
    FILES ${workflow_helpers} BASE "${workflow_helper_dir}")

add_library(mdbridge_workflow STATIC
    helpers.cpp
    include/mdbridge/workflow/rna.hpp
    include/mdbridge/workflow/tables.hpp
    include/mdbridge/workflow/text.hpp
    rna.cpp
    tables.cpp
    tables.inc
    text.cpp)
add_library(mdbridge::workflow ALIAS mdbridge_workflow)
target_include_directories(mdbridge_workflow PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
    PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(mdbridge_workflow PUBLIC mdbridge::core)
target_compile_features(mdbridge_workflow PUBLIC cxx_std_20)
mdbridge_target_warnings(mdbridge_workflow)
# the Mg2+ parameters are converted with Python's order of operations: no fused multiply-adds
if(MSVC)
    set_source_files_properties(tables.cpp PROPERTIES COMPILE_OPTIONS /fp:precise)
else()
    set_source_files_properties(tables.cpp PROPERTIES COMPILE_OPTIONS -ffp-contract=off)
endif()
