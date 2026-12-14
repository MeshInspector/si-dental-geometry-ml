#pragma once
#include <Tasks/CaseParams.h>
#include <Tasks/TaskConfig.h>
#include <Geometry/Dental/SegmentedJaw.h>
#include <MRMesh/MRExpected.h>
#include <MRMesh/MRMeshFwd.h>
#include <Utils/Timings.h>
#include <string>
#include <vector>

namespace Tasks
{

// what one run of a method produced
struct SegmentationOutcome
{
    SegmentedJaw jaw;     // the teeth of the scan; never empty on success
    std::string fallback; // why a simpler answer was reported instead; empty when all went as asked
    // what was done to the teeth beyond the networks themselves - the empirical filter's cuts, above
    // all - one line each, in order (see CylindricalStageResult::actions); empty for a method that does
    // nothing of the kind, and when nothing was touched
    std::vector<std::string> actions;
};

// Runs the segmentation method the task asks for. This is the only place that knows the method names,
// so a new method means one new branch here plus the jobs it is built of.
// `caseParams.occlusal` must be resolved by now; `details` collects the stages of the jobs, which the
// caller reports under its own "segmentation" stage.
[[nodiscard]] MR::Expected<SegmentationOutcome> segment(
    const TaskConfig& cfg, const MR::Mesh& mesh, const CaseParams& caseParams, Timings& details );

} // namespace Tasks
