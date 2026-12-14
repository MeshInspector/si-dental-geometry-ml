# Io shared library (mirrors Io.vcxproj): everything that leaves the process - the AI networks and the
# transfers of the files a task works with
add_library(Io SHARED
  AiArticulation.cpp
  AiSegmentation.cpp
  FileTransfer.cpp
  ReportDelivery.cpp
  TaskMetadata.cpp
)

target_include_directories(Io PUBLIC ${DGML_INCLUDE_DIRS} ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(Io PRIVATE IO_EXPORTS PUBLIC ${DGML_DEFINES})
# MRViewer is where MeshLib keeps MR::WebRequest, so the transport comes from there
target_link_libraries(Io PRIVATE MRMesh MRViewer MRIOExtras imgui)
