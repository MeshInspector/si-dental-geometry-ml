#pragma once
#include <Jobs/exports.h>
#include <Geometry/Learning/MLSegmentationLearningUtils.h>
#include <filesystem>
#include <optional>

// One case as the pipeline sees it, whatever it was read from: the two jaw scans, the directions and the
// per-tooth ground truth of both jaws. Two sources fill it today, and they know different things:
//   * a SmileInspector case zip (SICase::loadFromZip) states both directions and carries the crowns as
//     meshes of their own next to the scan;
//   * the colored plys of a segmented case (SegmentedPly::loadJaw, one ply per jaw) state no direction -
//     the occlusal one is estimated from the scan, the facial one stays unknown - and have no crowns, but
//     the teeth are marked right on the faces of the scan.
// So a jaw's ground truth is in one of two forms, crowns or teeth; jawLabels() hides which
struct CaseData
{
    std::string caseId;
    std::string caseName;
    std::shared_ptr<MR::Mesh> scanUpper;
    std::shared_ptr<MR::Mesh> scanLower;
    // the occlusal direction of the lower jaw; the upper jaw looks against it
    MR::Vector3f globalOcclusal;
    // the facial direction, or zero when the source states none - read it through facialOf
    MR::Vector3f globalFacial;
    // the crowns of a jaw, in the scan's coordinate space (a zip)
    std::vector<Geometry::MLSegmentation::Learning::CrownPart> crownsUpper;
    std::vector<Geometry::MLSegmentation::Learning::CrownPart> crownsLower;
    // the teeth marked on the scan of a jaw (a colored ply)
    std::vector<Geometry::MLSegmentation::Learning::ScanTooth> teethUpper;
    std::vector<Geometry::MLSegmentation::Learning::ScanTooth> teethLower;
};

// the facial direction the way the consumers take it: the case's own when it states one, nothing
// otherwise - the geometry then picks a perpendicular of the occlusal direction itself
[[nodiscard]] JOBS_API std::optional<MR::Vector3f> facialOf( const CaseData& caseData );

// the ground truth of one jaw in the form the dataset builders take: the teeth marked on the scan when
// the source has them, else the crowns projected onto the scan, the holes of the projection closed by
// closeHops. Empty when the jaw has neither
[[nodiscard]] JOBS_API Geometry::MLSegmentation::Learning::LabelRegions jawLabels(
    const CaseData& caseData, bool upper, int closeHops = 3 );

namespace SICase
{
JOBS_API MR::Expected<void> loadFromZip( std::filesystem::path path, CaseData& caseData );
}
