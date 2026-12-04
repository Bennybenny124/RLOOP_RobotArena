# pybind11 module `rloop_native`. Built only with -DRLOOP_BUILD_PYTHON=ON; never compiled by Unreal.
# pybind11 comes from an installed copy (find_package) or, if absent, from a pinned FetchContent
# download (v2.13.6). Offline: pass -DFETCHCONTENT_SOURCE_DIR_PYBIND11=<path to a pybind11 checkout>.
set(PYBIND11_FINDPYTHON ON)
find_package(pybind11 2.13 CONFIG QUIET)
if(NOT pybind11_FOUND)
    include(FetchContent)
    FetchContent_Declare(pybind11
        GIT_REPOSITORY https://github.com/pybind/pybind11.git
        GIT_TAG v2.13.6)
    FetchContent_MakeAvailable(pybind11)
endif()

add_library(rloop_vec_arena STATIC vec_arena.cpp)
target_include_directories(rloop_vec_arena PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(rloop_vec_arena PUBLIC rloop_core)
find_package(Threads REQUIRED)
target_link_libraries(rloop_vec_arena PUBLIC Threads::Threads)
set_target_properties(rloop_vec_arena PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_EXTENSIONS OFF)
if(MSVC)
    target_compile_options(rloop_vec_arena PRIVATE /W4)
else()
    target_compile_options(rloop_vec_arena PRIVATE -Wall -Wextra -Wpedantic)
endif()

pybind11_add_module(rloop_native module.cpp)
target_link_libraries(rloop_native PRIVATE rloop_vec_arena)
set_target_properties(rloop_native PROPERTIES LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/python"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/python")
foreach(config ${CMAKE_CONFIGURATION_TYPES})
    string(TOUPPER ${config} CONFIG_UPPER)
    set_target_properties(rloop_native PROPERTIES LIBRARY_OUTPUT_DIRECTORY_${CONFIG_UPPER} "${CMAKE_BINARY_DIR}/python"
        RUNTIME_OUTPUT_DIRECTORY_${CONFIG_UPPER} "${CMAKE_BINARY_DIR}/python")
endforeach()
