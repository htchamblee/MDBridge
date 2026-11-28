# workflow: the Project Planner's engine (docs/specs/m7-plan.md section 6): the step context and the
# generator interface (context.*), the plan (plan.*: resolution, writing, the master script and the
# summary, templates, the stand-alone wizard's plans, graph edits). No Qt. The Lua host is
# src/workflow/lua (mdbridge_lua_host).

add_library(mdbridge_workflow STATIC
    context.cpp
    include/mdbridge/workflow/context.hpp
    include/mdbridge/workflow/plan.hpp
    path_util.cpp
    path_util.hpp
    plan.cpp)
add_library(mdbridge::workflow ALIAS mdbridge_workflow)
target_include_directories(mdbridge_workflow PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(mdbridge_workflow PUBLIC mdbridge::core)
target_compile_features(mdbridge_workflow PUBLIC cxx_std_20)
mdbridge_target_warnings(mdbridge_workflow)
