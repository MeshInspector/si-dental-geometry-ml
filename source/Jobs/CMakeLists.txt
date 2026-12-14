# Jobs shared library (mirrors Jobs.vcxproj): units of work that combine the base libraries into
# something whole - a segmentation stage, a case load, a training data set
add_library(Jobs SHARED
  Case/BatchCases.cpp
  Case/CaseData.cpp
  Case/LoadScan.cpp
  Case/SegmentedPly.cpp
  Development/LabelRoundTrip.cpp
  Learning/CaseDatasets.cpp
  Segmentation/CylindricalStage.cpp
  Segmentation/CylindricalUnwrap.cpp
  Segmentation/EmpiricalFilter.cpp
  Segmentation/MergeAnswers.cpp
  Segmentation/OcclusalStage.cpp
  Segmentation/ReferenceTeeth.cpp
  Segmentation/TwoStageSegmentation.cpp
)

target_include_directories(Jobs PUBLIC ${DGML_INCLUDE_DIRS} ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(Jobs PRIVATE JOBS_EXPORTS PUBLIC ${DGML_DEFINES})
target_link_libraries(Jobs PRIVATE
  Utils
  Geometry
  Io
  MRMesh MRVoxels MRIOExtras imgui
)
