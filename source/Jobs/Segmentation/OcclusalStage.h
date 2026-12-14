#pragma once
#include <Jobs/exports.h>
#include <Geometry/Dental/SegmentedJaw.h>
#include <Geometry/MLSegmentation/MLAutoSegmentation.h>
#include <MRMesh/MRImage.h>
#include <MRMesh/MRMeshFwd.h>
#include <MRMesh/MRVector3.h>
#include <Utils/Timings.h>
#include <optional>
#include <string>
#include <vector>

// everything the first (occlusal) stage can be tuned by; the defaults are the production settings
struct OcclusalStageParams
{
    std::string aiUrl;          // endpoint of the occlusal network; empty = the default local one
    int imageResolution = 1024; // the occlusal height map is square, this is its side in pixels

    // the image up direction; a perpendicular of the occlusal direction is picked when it is not given
    std::optional<MR::Vector3f> facial;

    // which jaw the scan is. When it is not given, it is recognized from the predicted tooth classes
    // (the two incisor classes are specific to one jaw), and an unrecognized jaw is numbered as upper
    std::optional<JawType> jawType;

    // how the spots of the network answer are grown into whole teeth over the scan
    Geometry::MLSegmentation::SegmentGrowParams grow;
    Geometry::MLSegmentation::SegmentFaceSet growFrom = Geometry::MLSegmentation::SegmentFaceSet::Shrunk;

    // snap the border of every grown tooth to the concave line near it (the gum margin, above all)
    bool refineByCurvature = true;
    Geometry::MLSegmentation::BorderCurvatureParams curvature;

    // keep the images of the stage for the debugging UI; the production service does not need them
    bool collectDevelopment = false;
};

// what only the debugging UI needs from the stage
struct OcclusalDevelopment
{
    std::optional<MR::Image> input;  // the height map sent to the network
    std::optional<MR::Image> output; // the instance mask the network answered with

    // the teeth as the graph cut grew them, before the curvature refinement moved their borders;
    // index-aligned with the teeth of the answer, empty when the refinement did not run
    std::vector<MR::FaceBitSet> beforeCurvature;
};

struct OcclusalStageResult
{
    // the recognized teeth, grown over the scan, with their classes and fdi numbers.
    // empty when the network failed or found nothing
    SegmentedJaw jaw;

    // the raw answer decoded onto the scan: the network spots themselves, not the grown teeth.
    // the cylindrical stage reinforces its own answer with these, so they are kept index-aligned with
    // jaw.teeth
    std::vector<Geometry::MLSegmentation::ColorSegment> answer;

    OcclusalDevelopment dev;
    Timings timings;
};

// Grows the raw answer of the stage into teeth again, with other parameters, and renumbers them: the
// stage does this itself, and the debugging UI redoes it whenever its grow parameters change - without
// asking the network a second time. Keeps the colors and the classes of the answer.
JOBS_API void regrowOcclusalAnswer(
    const MR::Mesh& scan, const MR::Vector3f& occlusal, OcclusalStageResult& stage,
    Geometry::MLSegmentation::SegmentFaceSet growFrom, const Geometry::MLSegmentation::SegmentGrowParams& grow,
    bool refineByCurvature = true, const Geometry::MLSegmentation::BorderCurvatureParams& curvature = {},
    bool collectDevelopment = false );

// The first stage of the segmentation on one jaw: occlusal height map -> occlusal network -> decode ->
// grow the spots into teeth -> tooth numbering.
// "occlusal" points out of the jaw (towards the opposing jaw), in the scan's coordinate space.
// A failed request returns an empty answer.
JOBS_API OcclusalStageResult runOcclusalStage(
    const MR::Mesh& scan, const MR::Vector3f& occlusal, const OcclusalStageParams& params = {} );
