# ArticulationTasks shared library (mirrors ArticulationTasks.vcxproj): the production side of the
# articulation pipeline - one task reads its configuration, segments both jaws, sets the upper one down,
# asks the network for the correction that closes the bite and reports the whole transform
add_library(ArticulationTasks SHARED
  ArticulationReport.cpp
  ArticulationTask.cpp
  ArticulationTaskConfig.cpp
)

target_include_directories(ArticulationTasks PUBLIC ${DGML_INCLUDE_DIRS} ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(ArticulationTasks PRIVATE ARTICULATION_TASKS_EXPORTS PUBLIC ${DGML_DEFINES})
target_link_libraries(ArticulationTasks PRIVATE
  Utils
  Geometry
  Io
  Jobs
  Tasks
  Articulation
  MRMesh imgui
)
