#pragma once
#include <Jobs/exports.h>
#include <Geometry/Dental/SegmentedJaw.h>
#include <MRMesh/MRMeshFwd.h>
#include <MRMesh/MRVector3.h>
#include <string>
#include <vector>

// Rules of thumb about what a tooth segment looks like, applied to a finished answer before the arch
// numbering. None of them comes from a network: they cut away what a network drew and no tooth can be.
// All of them run under one switch (CylindricalStageParams::empiricalFilter), on by default - the
// service runs them, and reports every cut in the status json (see Tasks/TaskReport.h):
//   1. a tooth is one piece - a segment in several components keeps its largest one;
//   2. a tooth faces the opposing jaw - a segment whose summed face normal points against the occlusal
//      direction is dropped;
//   3. a tooth is tooth-sized - a segment whose bounding box diagonal exceeds maxBoxDiagonal is dropped.
struct EmpiricalFilterParams
{
    // mm; 0 disables the size rule. 21 mm is deliberately tight: the largest real teeth exceed it and are
    // lost here too. What it buys is a clean cut of the non-teeth, and a large tooth dropped here can come
    // back from the reference teeth (ReferenceTeeth.h), when the stage is given some
    float maxBoxDiagonal = 30.f;
};

// Applies the rules to `jaw` in place: some teeth are cut down to one component, some are removed.
// Returns one line per action, in the order they were taken, for the dialog and the task report; every
// line also goes to the log. Empty when nothing was touched. `occlusal` points out of the jaw, in the
// scan's coordinate space.
JOBS_API std::vector<std::string> applyEmpiricalFilter(
    const MR::Mesh& scan, const MR::Vector3f& occlusal, SegmentedJaw& jaw, const EmpiricalFilterParams& params = {} );
