# Articulation shared library (mirrors Articulation.vcxproj).
# The geometry of the articulation pipeline and nothing else: the two chewing surfaces drawn into one
# metric picture, the disturbance the upper jaw is knocked out of place by, the seven numbers that put
# it back, and the training set built out of already articulated cases
add_library(Articulation SHARED
  Articulate.cpp
  Dataset.cpp
  Disturbance.cpp
  JawFrame.cpp
  PairCanvas.cpp
  Pipeline.cpp
  Pose.cpp
  Raster.cpp
  Segments.cpp
)

target_include_directories(Articulation PUBLIC ${DGML_INCLUDE_DIRS} ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(Articulation PRIVATE ARTICULATION_EXPORTS PUBLIC ${DGML_DEFINES})
# the 16 bit png writer talks to libpng directly; MeshLib's own writer is 8 bit RGBA only
find_package(PNG REQUIRED)
# Io is where the articulation network lives; the picture goes to it as bytes, never as a file
target_link_libraries(Articulation PRIVATE Geometry Io MRMesh imgui PNG::PNG)
