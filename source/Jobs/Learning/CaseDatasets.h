#pragma once
#include <Jobs/exports.h>
#include <MRMesh/MRExpected.h>
#include <Jobs/Case/CaseData.h>

// The training sets of one case. Every function here takes a CaseData whatever it was loaded from - a
// SmileInspector zip or the colored plys of a segmented case - and reads the per-jaw ground truth through
// jawLabels, so the two never differ past the load

JOBS_API MR::Expected<void> processCaseTwoStages( const CaseData& caseData, const std::filesystem::path& outputFolder );

// Cylindrical (stage II) training set for one case, bypassing the occlusal stage: both the arch of the
// unwrap and the GT label come straight from the case's teeth on the scan. Per jaw saves the
// legacy grayscale image (the distance channel replicated to r=g=b), the color image (distance /
// curvature / cosine channels as built) and the GT label, all listed in cylindrical_<caseName>.json.
JOBS_API MR::Expected<void> processCaseCylindrical( const CaseData& caseData, const std::filesystem::path& outputFolder );

// Stage I (occlusal) training set for one case: for each jaw the base straight-down view plus every
// tilt-augmentation angle, saved as height map + GT label pairs listed in occlusal_<caseName>.json.
// test=true writes directly into outputFolder, otherwise into a <caseName>_<caseId> subfolder.
JOBS_API MR::Expected<void> processCaseOcclusalAugmentation(
    const CaseData& caseData, const std::filesystem::path& outputFolder,
    const Geometry::MLSegmentation::Learning::AugmentationParams& augmentation, bool test );