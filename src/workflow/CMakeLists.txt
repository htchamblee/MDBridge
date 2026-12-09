# workflow: the Project Planner's engine (docs/specs/m7-plan.md section 6): the step context and the
# generator interface (context.*), the plan (plan.*: resolution, writing, the master script and the
# summary, templates, the stand-alone wizard's plans, graph edits), the runner of the plan's scripts
# (runner.*: the checks before a run, the scripts' environment, the step-log entries); and what the
# generators share without Lua: the RNA sequence / secondary-structure helpers (rna.cpp, a port of MDATK's rna.py),
# Python's text formatting and the shell helpers (text.cpp), the helix restraints (restraints.cpp: MDATK's
# restraint_pairs and helix_dist.py, for amber-restraints and `workflow restraints`), the generated tables (tables.cpp:
# tables.inc from tools/gen_workflow_tables.py) and the embedded helper scripts (helpers/*.py from
# tools/extract_workflow_helpers.py, compiled in). No Qt. The Lua host and API are src/workflow/lua
# (mdbridge_lua_host, mdbridge_lua_api). Cluster mode (cluster.cpp, milestone 8 W1-D) reads and writes the
# stage tarballs with io's tarball.cpp.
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
    cluster.cpp
    clusters.cpp
    context.cpp
    helpers.cpp
    include/mdbridge/workflow/cluster.hpp
    include/mdbridge/workflow/clusters.hpp
    include/mdbridge/workflow/context.hpp
    include/mdbridge/workflow/outside_paths.hpp
    include/mdbridge/workflow/plan.hpp
    include/mdbridge/workflow/restraints.hpp
    include/mdbridge/workflow/rna.hpp
    include/mdbridge/workflow/runner.hpp
    include/mdbridge/workflow/tables.hpp
    include/mdbridge/workflow/text.hpp
    outside_paths.cpp
    path_util.cpp
    path_util.hpp
    plan.cpp
    restraints.cpp
    rna.cpp
    runner.cpp
    tables.cpp
    tables.inc
    text.cpp)
add_library(mdbridge::workflow ALIAS mdbridge_workflow)
target_include_directories(mdbridge_workflow PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
    PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(mdbridge_workflow PUBLIC mdbridge::core PRIVATE mdbridge::io)
target_compile_features(mdbridge_workflow PUBLIC cxx_std_20)
mdbridge_target_warnings(mdbridge_workflow)
# the Mg2+ parameters are converted with Python's order of operations: no fused multiply-adds
if(MSVC)
    set_source_files_properties(tables.cpp PROPERTIES COMPILE_OPTIONS /fp:precise)
else()
    set_source_files_properties(tables.cpp PROPERTIES COMPILE_OPTIONS -ffp-contract=off)
endif()
