#pragma once
#include <Tasks/exports.h>
#include <Geometry/Dental/SegmentedJaw.h>
#include <MRMesh/MRExpected.h>
#include <MRMesh/MRMeshFwd.h>
#include <filesystem>
#include <string>

namespace Tasks
{

// The files a task produces out of a finished segmentation, and their upload. Both are written into
// `file` first, so that a local and a remote target take the very same path. The articulation task
// writes them too, one pair a jaw.
//
// The ply is the scan itself with per-face colors - one color per tooth, gray around them.
//
// The bin is the tooth numbers only, indexed by face: one uint8_t per face of the loaded scan, in FaceId
// order, holding the number of the tooth inside its jaw (1 = 18/38 ... 16 = 28/48) and 0 where there is
// no tooth; the whole array is LZMA-compressed. This is exactly what SmileInspector's
// WebServices::extractBinResult reads back, where the number is turned into an FDI id through its own
// per-jaw table - so the values must stay in 1..16 and must stay one byte wide. It addresses faces by
// index, so it is only valid while the face order of the uploaded scan is preserved.

// saves the colored ply to `file` and uploads it to `target`; does nothing when `target` is empty
TASKS_API MR::Expected<void> writePly(
    const std::string& target, const MR::Mesh& mesh, const SegmentedJaw& jaw,
    const std::filesystem::path& file );

// saves the compressed per-face tooth numbers to `file` and uploads them to `target`; does nothing when
// `target` is empty
TASKS_API MR::Expected<void> writeBin(
    const std::string& target, const MR::Mesh& mesh, const SegmentedJaw& jaw,
    const std::filesystem::path& file );

} // namespace Tasks
