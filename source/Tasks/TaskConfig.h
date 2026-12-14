#pragma once
#include <Tasks/CaseParams.h>
#include <Io/TaskMetadata.h>
#include <MRMesh/MRExpected.h>
#include <optional>
#include <string>

namespace Tasks
{

// All settings of one task, as its task.json states them.
//
// task.json format (relative paths are resolved against the task.json's own directory, so a case folder
// is self-contained; urls and absolute paths are used as-is. Every url may be an http(s) link or a local
// file path, optionally file://):
//   {
//     "scan":       "scan.ctm",                    // required
//     "output_ply": "o.ply",                       // at least one of output_ply / output_bin is required
//     "output_bin": "o.bin",                       // per-face tooth numbers, lzma-compressed
//     "output_status": "status.json",              // optional, default next to a local output
//     "occlusalAiUrl": "http://.../invocations",   // optional, default local endpoint
//     "cylindricalAiUrl": "http://.../invocations",// optional, default local ("cylindrical" only)
//     "hook":          "https://.../done",         // optional
//     "hookToken":     "secret",                   // optional, sent to the hook as X-Authorization
//
//     // the case parameters, all optional, all of them right here (see CaseParams.h):
//     "method": "occlusal", "occlusal": [x,y,z], "facial": [x,y,z], "caseName": "x", "jawType": "Upper",
//
//     "metadata": { ... }                          // optional: an object with the very same case parameters,
//     // which then override the ones above
//   }
// A field neither list knows - in the task.json or in the metadata - is ignored, and named in the report.
struct TaskConfig
{
    std::string scan;         // scan to segment (path/url)
    std::string outputPly;    // where to upload the colored .ply; empty -> no ply written
    std::string outputBin;    // where to upload the binary result; empty -> no bin written
    std::string outputStatus; // where to put the status json; empty -> next to a local output
    std::string method = "occlusal"; // segmentation method: "occlusal" or "cylindrical"
    std::string occlusalAiUrl;    // occlusal segmentation network endpoint (empty -> default)
    std::string cylindricalAiUrl; // cylindrical segmentation network endpoint (empty -> default)
    std::string hookUrl;          // optional completion webhook (empty -> none)
    std::string hookToken;        // optional webhook authorization, sent in X-Authorization
    bool hasMetadata = false;     // whether the task.json carried a metadata object

    // what the task says about the scan, with the metadata's overrides already applied
    CaseParams caseParams;
    // the fields of the task.json and of the metadata this task does not read
    Io::UnknownFields unknownFields;
};

// reads and validates a task.json; fails when "scan" or both outputs are missing
[[nodiscard]] MR::Expected<TaskConfig> loadTaskConfig( const std::string& taskPath );

// Where the status json goes: the explicitly requested target, or, when none was given, next to the
// first local output there is (ply before bin) - with every output uploaded somewhere remote there is no
// obvious folder left to drop it into, and it is then simply not written (an empty result).
[[nodiscard]] std::string statusTarget( const TaskConfig& cfg );

// echoes the settings of the task, so a log tells what it was actually asked to do
void printTaskConfig( const TaskConfig& cfg );

} // namespace Tasks
