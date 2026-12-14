#pragma once
#include <Jobs/exports.h>
#include <Geometry/MLSegmentation/CylinderImageBuilder.h>
#include <Geometry/MLSegmentation/MLAutoSegmentation.h>
#include <MRMesh/MRImage.h>
#include <MRMesh/MRMesh.h>
#include <Utils/Timings.h>
#include <optional>
#include <vector>

// what only the debugging UI needs from the cylindrical stage: the images and the 3D geometry of the
// unwrap. Nothing here is required to segment a scan, so the production service leaves it empty
struct CylindricalDevelopment
{
    std::optional<MR::Image> input;     // the unwrap image, all three channels
    std::optional<MR::Image> inputGray; // the grayscale copy that is sent to the network
    std::optional<MR::Image> output;    // the answer of the network (or the GT label of a round trip)

    std::vector<MR::Vector3f> arch;
    std::vector<MR::Vector3f> guideInternal; // lingual guideline
    std::vector<MR::Vector3f> guideExternal; // buccal guideline
    MR::Mesh tube;                           // the tube the rays are cast from; built only on demand
    MR::FaceBitSet frontFaces;               // the candidate triangles the rays were limited to

    // the answer as it was decoded onto the scan, before the border refinement and the merge with the
    // occlusal answer: what the network said, as opposed to what the algorithms made of it
    std::vector<Geometry::MLSegmentation::ColorSegment> rawAnswer;

    // the teeth of the merged answer as the graph cut left them, before the curvature refinement moved
    // their borders; index-aligned with the teeth of the answer, empty when the refinement did not run
    std::vector<MR::FaceBitSet> beforeCurvature;
};

// the unwrap of one jaw: what the network is fed and what is needed to map any answer of it back
struct CylindricalUnwrap
{
    MR::Image image;   // the color unwrap (distance / curvature / cosine)
    MR::Image gray;    // the grayscale image the network is fed
    MR::Vector<MR::FaceId, MR::PixelId> pixelFaces; // per-pixel scan face, to decode an answer back
    CylindricalDevelopment dev;                      // filled only when collectDevelopment is set

    [[nodiscard]] bool empty() const { return image.pixels.empty(); }
};

// Wraps the tube around the arch defined by archRegions and renders the unwrap image of the scan.
// The grayscale copy is the distance channel replicated to all three, inverted when invertGray is set -
// exactly the image the cylindrical network was trained on.
JOBS_API CylindricalUnwrap buildCylindricalUnwrap(
    const MR::Mesh& scan, const MR::Vector3f& occlusal, const std::vector<MR::FaceBitSet>& archRegions,
    const CylinderImageBuilder::CylinderBuilderInput::Params& params, bool invertGray,
    bool collectDevelopment, Timings& timings );

// Maps an answer image of the unwrap (a network mask or a rendered label) back onto the scan: colors ->
// segments -> border refinement by refineSegmentBorders. `reference` (normally the raw occlusal answer),
// when given and `referenceUse` is not None, acts on every segment it is matched with the way
// Geometry::MLSegmentation::ReferenceUse says.
// `rawAnswer`, when given, receives the segments as they were decoded, before the refinement.
JOBS_API std::vector<Geometry::MLSegmentation::ColorSegment> decodeCylindricalAnswer(
    const MR::Mesh& scan, const CylindricalUnwrap& unwrap, const MR::Image& answer,
    const std::vector<Geometry::MLSegmentation::ColorSegment>* reference,
    Geometry::MLSegmentation::ReferenceUse referenceUse, int combineShrinkHops, float combineMinOverlap,
    const Geometry::MLSegmentation::SegmentGrowParams& refine, Timings& timings,
    std::vector<Geometry::MLSegmentation::ColorSegment>* rawAnswer = nullptr );
