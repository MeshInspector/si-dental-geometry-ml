# Geometry shared library (mirrors Geometry.vcxproj; GeometryDumper.cpp is intentionally excluded).
# Dental/ is the tooth domain on top of the geometry, Learning/ is used to build training data only
add_library(Geometry SHARED
  MeshPartition.cpp
  OcclusalDirection.cpp
  Physics/CollisionSimulator.cpp
  Physics/RigidBody.cpp
  Dental/SegmentedJaw.cpp
  Dental/ToothClass.cpp
  Dental/ToothIdRecognition.cpp
  Dental/ToothNotation.cpp
  Dental/ToothNumbering.cpp
  Learning/MLSegmentationLearningUtils.cpp
  MLSegmentation/CylinderImageBuilder.cpp
  MLSegmentation/MLAutoSegmentation.cpp
  MLSegmentation/MLSegmentationPalette.cpp
)

# OcclusalDirection.cpp uses MR::QuadricApprox -> MRPch/MREigenCore.h -> <Eigen/Core>; the prebuilt
# MRMesh .so does not propagate its include dirs, so Eigen is found here the same way MeshLib does
find_package(Eigen3 REQUIRED)

target_include_directories(Geometry PUBLIC ${DGML_INCLUDE_DIRS} ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(Geometry PRIVATE GEOMETRY_EXPORTS PUBLIC ${DGML_DEFINES})
target_link_libraries(Geometry PRIVATE Utils MRMesh MRVoxels imgui Eigen3::Eigen)
