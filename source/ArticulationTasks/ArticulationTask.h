#pragma once
#include <ArticulationTasks/exports.h>
#include <MRMesh/MRExpected.h>
#include <string>

// Runs one articulation task: reads the task.json at `taskPath`, downloads the two jaw scans, finds the
// teeth of each with the segmentation network, sets the upper jaw down on the lower one, draws the pair
// and asks the articulation network for the correction that closes the bite - then reports the whole
// transform into the status json and to the completion hook.
//
// The answer is the only output: there are no result files, so the report is what the caller reads. Its
// format, and the format of the task.json, are in ArticulationTaskConfig.h and in the README next to it.
//
// The task only orchestrates: the transfers belong to Io, the segmentation to Jobs and the geometry of
// the pair to Articulation.
namespace Tasks
{
ARTICULATION_TASKS_API MR::Expected<void> runArticulationTask( const std::string& taskPath );
}
