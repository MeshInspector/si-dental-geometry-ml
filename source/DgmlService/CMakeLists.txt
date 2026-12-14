# DgmlService console application: the entry point of the production side. It parses the command line
# and hands everything else to the Tasks library, so no UI code is linked into it
add_executable(DgmlService DgmlService.cpp)

target_include_directories(DgmlService PRIVATE ${DGML_INCLUDE_DIRS})
target_compile_definitions(DgmlService PRIVATE ${DGML_DEFINES})
target_link_libraries(DgmlService PRIVATE
  Tasks
  ArticulationTasks
  Jobs
  Geometry
  Io
  Utils
  MRMesh MRViewer imgui
)
