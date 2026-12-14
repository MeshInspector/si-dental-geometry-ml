#pragma once
#include <Tasks/TaskConfig.h>
#include <Geometry/Dental/SegmentedJaw.h>
#include <MRMesh/MRExpected.h>
#include <filesystem>
#include <string>
#include <vector>

namespace Tasks
{

// one tooth of the report; the geometry itself goes to the output files, this is only what the caller
// needs to know about the segmentation without reading them back
struct ToothReport
{
    int fdi = 0;
    ToothClass toothClass = ToothClass::Unknown;
    float confidence = 0.f;
    size_t faceCount = 0;
    std::string origin; // which network(s) found the tooth
};

// Everything the task reports about itself, collected as it runs, so a task that fails halfway still
// reports whatever it managed to learn (the case name, in particular).
struct TaskReport
{
    std::string caseName = "Unknown";
    // set when the requested method could not be carried out to the end and a simpler answer was
    // reported instead: says what happened. Empty for a task that ran the way it was asked to
    std::string fallback;
    // what the method did to the teeth beyond the networks - the empirical filter's cuts, one line each
    // (SegmentationOutcome::actions); the caller sees from here why a tooth the network drew is not in
    // the answer. Empty when nothing was touched
    std::vector<std::string> actions;
    std::vector<ToothReport> teeth;
};

// fills the teeth of the report out of a finished answer
void addTeeth( TaskReport& report, const SegmentedJaw& jaw );

// logs the tooth -> predicted class correspondence
void printTeeth( const SegmentedJaw& jaw );

// The report json, sent to the hook and written to the status file verbatim; `error` is empty for a task
// that succeeded and holds the failure message otherwise.
[[nodiscard]] std::string buildReport(
    const TaskConfig& cfg, const TaskReport& report, const std::string& error );

// Delivers the report of a finished task - success or failure alike, so the caller never has to wait out
// a task that died halfway: into the status json (see statusTarget) and, when the task asked for one, to
// the completion hook. This picks the targets out of the config and nothing else; the delivery itself is
// Io::deliverReport, shared with every other task of the service.
MR::Expected<void> deliverReport(
    const TaskConfig& cfg, const std::string& body, const std::filesystem::path& tempFolder );

} // namespace Tasks
