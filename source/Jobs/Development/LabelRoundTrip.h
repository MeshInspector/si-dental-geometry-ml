#pragma once
#include <Jobs/exports.h>
#include <Jobs/Segmentation/CylindricalUnwrap.h>
#include <Geometry/Dental/SegmentedJaw.h>
#include <Utils/Timings.h>
#include <vector>

struct LabelRoundTripParams
{
    // the unwrap itself, the same settings the real stage uses
    CylinderImageBuilder::CylinderBuilderInput::Params cylinder;

    // border refinement of the decoded label, the same step the real stage does
    Geometry::MLSegmentation::SegmentGrowParams refine{
        .expandDist = 5.f, .angleSinFactor = 9.f, .shrinkInit = 2 };

    // snap the border of every decoded tooth to the concave line near it, exactly as the real stage does
    bool refineByCurvature = true;
    Geometry::MLSegmentation::BorderCurvatureParams curvature;

    bool invertGrayInput = false;     // only affects the grayscale preview; nothing is sent anywhere
    bool collectDevelopment = true;   // this job exists for the debugging UI, so it collects by default
};

struct LabelRoundTripResult
{
    SegmentedJaw jaw;           // the teeth decoded back from the label; no classes, nothing predicted
    CylindricalDevelopment dev; // dev.output is the rendered label that stood in for the answer
    Timings timings;
};

// Debug-only variant of the cylindrical stage that asks no network: the label of the unwrap, rendered
// from an independent ground truth, stands in for the network answer and is decoded back into teeth on
// the scan. It exists to see how much the label -> teeth round trip alone loses, so that the algorithms
// of the real stage can be judged against it.
// The arch and the unwrap image are built from archRegions (the occlusal answer grown over the scan)
// exactly the way the real stage builds them. The label comes from gtRegions/gtColors (index-aligned),
// normally the case crowns projected onto the scan - the truth the cylindrical network is trained on.
// "occlusal" points out of the jaw, in the scan's coordinate space.
JOBS_API LabelRoundTripResult runCylindricalLabelRoundTrip(
    const MR::Mesh& scan, const MR::Vector3f& occlusal, const std::vector<MR::FaceBitSet>& archRegions,
    const std::vector<MR::FaceBitSet>& gtRegions, const std::vector<MR::Color>& gtColors,
    const LabelRoundTripParams& params = {} );
