# Tasks shared library (mirrors Tasks.vcxproj): the production side of the third level - a task reads
# its configuration, runs the jobs of the requested method and reports what happened
add_library(Tasks SHARED
  CaseParams.cpp
  SegmentationMethods.cpp
  SegmentationTask.cpp
  TaskConfig.cpp
  TaskOutputs.cpp
  TaskReport.cpp
)

target_include_directories(Tasks PUBLIC ${DGML_INCLUDE_DIRS} ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(Tasks PRIVATE TASKS_EXPORTS PUBLIC ${DGML_DEFINES})
target_link_libraries(Tasks PRIVATE
  Utils
  Geometry
  Io
  Jobs
  MRMesh imgui
)
