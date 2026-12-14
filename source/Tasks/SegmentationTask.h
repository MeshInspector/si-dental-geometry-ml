#pragma once
#include <Tasks/exports.h>
#include <MRMesh/MRExpected.h>
#include <string>

// Runs one segmentation task: reads the task.json at `taskPath`, downloads the inputs, segments the scan
// with the method the task asks for and uploads the results, then reports the outcome into the status
// json and to the completion hook. The whole task is described by that one file - see its format in
// SegmentationTask.cpp; some of the case parameters may be overridden by the metadata json it refers to.
// The task only orchestrates: the transfers belong to Io, the segmentation itself to the jobs.
namespace Tasks
{
TASKS_API MR::Expected<void> runSegmentationTask( const std::string& taskPath );
}
