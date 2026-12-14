cmake_minimum_required(VERSION 3.22)
project(DentalGeometryML CXX)

# ---------------------------------------------------------------------------
# Linux build of the open-source DGML service stack: the shared libraries
# (Utils / Geometry / Io / Jobs / Tasks / Articulation / ArticulationTasks)
# and the headless DgmlService executable, linked against a prebuilt MeshLib.
#
# MeshLib is a git submodule under thirdparty/MeshLib; it is built once by its
# own CMake into thirdparty/MeshLib/build/Release/bin and consumed here.
# There is no MeshInspector dependency any more - everything is MeshLib only.
#
# The interactive desktop app and plugins live in the private repository, which
# pulls this one as a submodule; they are not built here.
# ---------------------------------------------------------------------------

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# prebuilt MeshLib (built by its own CMake into build/Release/bin)
set(ML_DIR "${CMAKE_SOURCE_DIR}/thirdparty/MeshLib")
set(MR_BIN_DIR "${ML_DIR}/build/Release/bin" CACHE PATH "Prebuilt MeshLib libraries")
set(ML_THIRDPARTY_LIB "${ML_DIR}/lib" CACHE PATH "MeshLib thirdparty libraries (openvdb, ...)")

if(NOT EXISTS "${MR_BIN_DIR}")
  message(FATAL_ERROR "Prebuilt MeshLib not found at ${MR_BIN_DIR}.\n"
    "Build it first (its thirdparty, then the CMake in thirdparty/MeshLib).")
endif()

# -pthread everywhere, like MeshLib
add_compile_options(-pthread)
add_link_options(-pthread)

# include dirs shared by all our targets (mirrors common.props / vcxproj)
set(DGML_INCLUDE_DIRS
  ${CMAKE_SOURCE_DIR}/source
  ${ML_DIR}/source
  ${ML_DIR}/thirdparty/parallel-hashmap
  ${ML_DIR}/thirdparty/imgui
  ${ML_DIR}/thirdparty/mrbind-pybind11/include
  ${ML_DIR}/include
  /usr/include/jsoncpp   # libjsoncpp-dev headers live in a subdir; MeshLib public headers include <json/...>
  /usr/include/freetype2 # imgui built with freetype
)

# compile definitions needed to match the prebuilt imgui / spdlog ABI
set(DGML_DEFINES
  IMGUI_DISABLE_OBSOLETE_FUNCTIONS
  IMGUI_ENABLE_FREETYPE
  IMGUI_USER_CONFIG="imgui/MRCustomImGuiConfig.h"
  SPDLOG_COMPILED_LIB
  SPDLOG_SHARED_LIB
)

# let the linker find the prebuilt MeshLib .so and its thirdparty deps
link_directories(${MR_BIN_DIR} ${ML_THIRDPARTY_LIB})

# all our binaries go to build/bin; rpath finds prebuilt libs and our own colocated libs
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_BUILD_RPATH "$ORIGIN;${MR_BIN_DIR};${ML_THIRDPARTY_LIB}")

# level 1: the base libraries
add_subdirectory(source/Utils)
add_subdirectory(source/Geometry)
add_subdirectory(source/Io)
# level 2: the jobs built out of them
add_subdirectory(source/Jobs)
# level 3: the production tasks
add_subdirectory(source/Tasks)
# the articulation stack: its own libraries, reading the code above
add_subdirectory(source/Articulation)
add_subdirectory(source/ArticulationTasks)
# level 4: the executable
add_subdirectory(source/DgmlService)
