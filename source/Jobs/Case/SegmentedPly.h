#pragma once
#include <Jobs/exports.h>
#include <Jobs/Case/CaseData.h>
#include <Geometry/Dental/ToothClass.h>
#include <MRMesh/MRExpected.h>
#include <MRMesh/MRVector3.h>
#include <filesystem>
#include <string>

// A segmented case stored as colored plys, one per jaw: what the Run Batch plugin writes and Refine
// Segmentation checks by eye. Every face of a tooth carries the palette shade of the tooth's arch
// position (classColor( universalToClass( ... ) )), the rest of the scan is gray. The teeth are read back
// from the colors alone, so a ply is ground truth only when every one of its colors reads back without a
// doubt. The jaw is in the file name: "<case>_Lower.ply" / "<case>_Upper.ply", case-insensitive
namespace SegmentedPly
{

// the jaw the file name states, Unknown when it states none
[[nodiscard]] JOBS_API JawType jawOf( const std::filesystem::path& file );

// the case name in front of the jaw suffix (the whole stem when there is no suffix): what groups the
// plys of one case together and names the case
[[nodiscard]] JOBS_API std::string caseNameOf( const std::filesystem::path& file );

// Reads one ply into the jaw of caseData its name states: the scan, the teeth as ScanTooth (one per
// palette shade present, numbered by the shade and the jaw) and the case name and id when caseData has
// none yet. Returns the occlusal direction estimated from the scan, oriented the way
// CaseData::globalOcclusal is (out of the lower teeth), for the caller to combine over the jaws.
// Rejects, naming the reason, a ply that must not become ground truth: no jaw in the name, no face
// colors, not a single tooth, a white (unnumbered) tooth, or faces of a color that is neither the
// background nor a palette shade
JOBS_API MR::Expected<MR::Vector3f> loadJaw( const std::filesystem::path& file, CaseData& caseData );

} // namespace SegmentedPly
