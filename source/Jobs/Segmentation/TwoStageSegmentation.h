#pragma once
#include <Jobs/exports.h>
#include <Jobs/Segmentation/CylindricalStage.h>
#include <Jobs/Segmentation/OcclusalStage.h>
#include <Geometry/Dental/SegmentedJaw.h>
#include <Utils/Timings.h>
#include <string>

struct TwoStageParams
{
    // the borders of the occlusal answer are never refined by curvature here, whatever its parameters
    // say: that answer is an intermediate result, and the cylindrical stage refines the finished teeth
    OcclusalStageParams occlusal;
    CylindricalStageParams cylindrical;

    // what to do when the cylindrical network fails or finds nothing:
    // true  - report the occlusal answer instead (the service must return something),
    // false - report nothing, so that a failure is visible as an empty result (the debugging UI)
    bool fallbackToOcclusal = false;
};

struct TwoStageResult
{
    // the answer of the pipeline; empty when the occlusal stage found nothing, and also when the
    // cylindrical stage found nothing and fallbackToOcclusal is off
    SegmentedJaw jaw;

    bool cylindricalUsed = false; // false when `jaw` is the occlusal answer (see `notice`)
    std::string notice;           // why the cylindrical answer was not used; empty when it was

    // what the cylindrical stage did to its finished teeth beyond the pipeline itself (the empirical
    // filter, the reference teeth - see CylindricalStageResult::actions), one line each; empty when none
    // of it was asked for, none of it touched anything, or the answer is the occlusal one
    std::vector<std::string> actions;

    OcclusalDevelopment occlusalDev;
    CylindricalDevelopment cylindricalDev;
    Timings timings;
};

// The whole segmentation of one jaw: the occlusal stage, then the cylindrical stage on top of it.
// This is the pipeline both the service and the interactive plugin run - they differ only in the
// parameters, so that what is debugged in the UI is what runs in production.
// "occlusal" points out of the jaw, in the scan's coordinate space.
JOBS_API TwoStageResult runTwoStageSegmentation(
    const MR::Mesh& scan, const MR::Vector3f& occlusal, const TwoStageParams& params = {} );
