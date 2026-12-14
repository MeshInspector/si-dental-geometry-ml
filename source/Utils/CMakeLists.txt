# Utils shared library (mirrors Utils.vcxproj)
add_library(Utils SHARED
  BusyBlock.cpp
  DebugUtils.cpp
  FileIO.cpp
  JsonUtils.cpp
  LoadDll.cpp
  Logs.cpp
  LzmaCodec.cpp
  PathUtils.cpp
  SystemUtils.cpp
  WebLogger.cpp
)

target_include_directories(Utils PUBLIC ${DGML_INCLUDE_DIRS} ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(Utils PRIVATE UTILS_EXPORT PUBLIC ${DGML_DEFINES})
target_link_libraries(Utils PRIVATE
  MRMesh MRViewer imgui
  lzma # LzmaCodec.cpp; on Windows vcpkg links liblzma automatically
)
