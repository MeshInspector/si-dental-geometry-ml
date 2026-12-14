#pragma once
#include <Geometry/exports.h>
#include <Geometry/Dental/SegmentedJaw.h>
#include <MRMesh/MRMeshFwd.h>
#include <MRMesh/MRVector3.h>

// Assigns FDI numbers to the teeth of one jaw: walks them along the dental arch
// (CylinderImageBuilder::orderClockwise), matches the resulting sequence of predicted classes against
// the arch template of the jaw (ToothIdRecognition) and writes the number of every recognized tooth into
// its `cls.fdi` (0 stays for a tooth the arch template found no slot for).
// "occlusal" points out of the jaw, in the scan's coordinate space. jaw.jawType selects the arch
// template (Unknown is numbered as the upper jaw, where the two incisor classes differ, because the
// sequence alone cannot tell the jaws apart).
// Returns false when there is nothing to number.
// Used by both ML stages, so a stage-2 answer is numbered exactly the way a stage-1 answer is.
GEOMETRY_API bool recognizeToothIDs( const MR::Mesh& scan, const MR::Vector3f& occlusal, SegmentedJaw& jaw );
