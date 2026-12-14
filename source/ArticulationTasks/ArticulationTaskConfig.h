#pragma once
#include <Articulation/PairCanvas.h>
#include <Io/TaskMetadata.h>
#include <MRMesh/MRExpected.h>
#include <MRMesh/MRVector3.h>

#include <optional>
#include <string>

namespace Tasks
{

// All settings of one articulation task, as its task.json states them.
//
// A schema of its own, and not a variant of the segmentation task's: the two tasks share no field but
// the transport ones. Which of the two a file is in is said by the command line flag that names it, so
// each of them can be validated strictly on load rather than half way through the work.
//
//   {
//     "scan_upper": "upper.ctm",                   // required
//     "scan_lower": "lower.ctm",                   // required
//     "output_status": "status.json",              // required - it is the whole answer
//     "output_image": "pair.png",                  // optional: the picture the network was shown
//     "output_ply_upper": "upper.ply",             // optional: the segmentation of each jaw, the ply and
//     "output_bin_upper": "upper.bin",             //   the bin the segmentation task writes
//     "output_ply_lower": "lower.ply",             // optional
//     "output_bin_lower": "lower.bin",             // optional
//     "occlusalAiUrl":    "http://.../invocations",// optional, default local endpoint (9002)
//     "articulationAiUrl":"http://.../invocations",// optional, default local endpoint (9200),
//                                                  //   "none" asks no network - see below
//     "hook":      "https://.../done",             // optional
//     "hookToken": "secret",                       // optional, sent to the hook as X-Authorization
//     "caseName":  "some-case",                    // optional, for the log and the report
//     "occlusal_upper": [x, y, z],                 // optional, in the upper scan's own coordinates
//     "occlusal_lower": [x, y, z],                 // optional, in the lower scan's own coordinates
//     "postprocess": true,                         // optional, default true: settle the teeth after the network
//     "metadata": { ... }                          // optional: an object with the case parameters - caseName,
//                                                  //   postprocess, occlusal_upper, occlusal_lower - which override
//                                                  //   the ones above
//   }
//
// Relative paths are resolved against the task.json's own directory, so a case folder is
// self-contained; urls and absolute paths are used as-is, and every url may be an http(s) link or a
// local file path (optionally file://). A field neither list knows - in the task.json or in the
// metadata - is ignored, and named in the report.
struct ArticulationTaskConfig
{
    std::string scanUpper; // the upper jaw scan (path/url)
    std::string scanLower; // the lower jaw scan (path/url)

    // Where the report goes. Unlike the segmentation task this one has no output files to fall back to
    // a folder of, and the report *is* the answer - so a task that named none has asked for nothing and
    // is refused on load rather than running for a minute and dropping the result on the floor
    std::string outputStatus;

    // optional: the picture the network was shown, kept for looking at afterwards. It is not part of
    // the answer and nothing downstream reads it
    std::string outputImage;

    // optional: the teeth each jaw was segmented into, in the files the segmentation task answers with,
    // so that one run gives the case both answers
    std::string outputPlyUpper;
    std::string outputBinUpper;
    std::string outputPlyLower;
    std::string outputBinLower;

    std::string occlusalAiUrl;     // the segmentation network, asked once a jaw (empty -> default)
    std::string articulationAiUrl; // the articulation network (empty -> default, "none" -> not asked)
    std::string hookUrl;           // optional completion webhook
    std::string hookToken;         // optional webhook authorization, sent in X-Authorization

    std::string caseName = "Unknown"; // for the log and the report

    // The occlusal direction of each jaw, in that scan's own coordinates, pointing out of the jaw
    // towards the opposing one. Estimated from the scan itself when not given - which is the normal
    // case, and the one the whole scheme was measured on
    std::optional<MR::Vector3f> occlusalUpper;
    std::optional<MR::Vector3f> occlusalLower;

    // the picture the pair is drawn into; the defaults are the ones the training set was built with,
    // and the network can only be asked with the ones it was trained on
    Articulation::CanvasParams canvas;
    // The settling after the network: the upper teeth dropped onto the lower ones as a rigid body, so the
    // cusps find the fossae the network only got them near. On unless the task says "postprocess": false
    bool postprocess = true;

    bool hasMetadata = false; // whether the task.json carried a metadata object
    // the fields of the task.json and of the metadata this task does not read
    Io::UnknownFields unknownFields;

    // true when the task asked for no network at all, and the answer is the coarse alignment alone
    [[nodiscard]] bool asksNoNetwork() const { return articulationAiUrl == "none"; }
};

// reads and validates an articulation task.json; fails when either scan or the status target is missing
[[nodiscard]] MR::Expected<ArticulationTaskConfig> loadArticulationTaskConfig( const std::string& taskPath );

// echoes the settings of the task, so a log tells what it was actually asked to do
void printArticulationTaskConfig( const ArticulationTaskConfig& cfg );

} // namespace Tasks
