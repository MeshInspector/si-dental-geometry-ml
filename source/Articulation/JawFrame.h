#pragma once
#include <Articulation/Segments.h>
#include <MRMesh/MRAffineXf3.h>
#include <MRMesh/MRExpected.h>
#include <MRMesh/MRMeshFwd.h>
#include <MRMesh/MRMeshPart.h>
#include <MRMesh/MRPlane3.h>
#include <MRMesh/MRVector3.h>

#include <optional>

namespace Articulation
{

// Where a jaw stands, worked out from the jaw alone - no case, no metadata, nothing the inference side
// would not have. This is the piece the whole scheme rests on: whatever it gets wrong stays in the
// residual and the label carries it, so the network is trained on the errors it will actually meet.
struct JawFrame
{
    // The plane through the cusps: where the jaw ends, not just which way it points. Its offset is what
    // seats the pair at the right height - two jaws whose planes coincide are in contact, while boxes
    // brought together drive one jaw a centimetre into the other
    MR::Plane3f plane;

    MR::Vector3f occlusal;  // unit, the plane's normal, out of the jaw towards the opposing one
    MR::Vector3f facial;    // unit, in the plane perpendicular to occlusal, towards the front teeth
    MR::Vector3f occlusal0; // what estimateOcclusalDirection alone said, before the segments spoke
};

// Occlusal direction first, then facial.
//
// The occlusal direction starts from `estimateOcclusalDirection` over the whole scan and is then refit
// through the teeth: the topmost point of every segment along that first guess, and a plane through
// those points. Its normal is the answer, turned to agree with the first guess. Two points are averaged
// and one is taken as it is - with too few of them the first guess is simply kept, which is the honest
// thing rather than a threshold that drops the case.
//
// The facial direction is Geometry's `archFacial` over the box centers of the segments: every tooth
// votes with a unit vector towards the outside of the arch, and on a horseshoe those add up to the
// front.
// `occlusal0` skips the expensive first guess when the caller has already made it - which it has to,
// when it wants to thin the segments down to what is visible from that direction before they refine it.
[[nodiscard]] ARTICULATION_API MR::Expected<JawFrame> estimateJawFrame(
    const MR::Mesh& scan, const JawSegments& segments, const std::optional<MR::Vector3f>& occlusal0 = {} );

// The first guess on its own: whole-scan `estimateOcclusalDirection`, and the expensive half of the two.
[[nodiscard]] ARTICULATION_API MR::Expected<MR::Vector3f> estimateOcclusal0( const MR::Mesh& scan );

// The rigid transform that sets the upper jaw down onto the lower one. Only the upper jaw ever moves -
// the lower one is the table everything else is measured against. In three parts:
//
//  - the turn, from the two pairs of directions: the upper jaw's occlusal direction to face the lower's,
//    its facial brought parallel;
//  - across the occlusal direction, from the boxes of the teeth. They are taken **after** the turn,
//    when both jaws stand the same way up and a box along the world axes means the same for the two of
//    them. Taken before, the upper jaw's box would still carry the arbitrary pose its scan arrived in,
//    and the pair would land a few millimetres differently every time;
//  - along the occlusal direction, from the planes. Their offsets are what says where a jaw ends, so
//    laying one plane on the other seats the pair in contact. The boxes have no say here: two jaws in
//    occlusion are stacked, not concentric, and matching their centers would sink one into the other by
//    about a centimetre.
//
// Cusps interdigitate, so the two jaws should come out overlapping a little - and only a little. Much
// more than that means the planes were not found properly.
[[nodiscard]] ARTICULATION_API MR::AffineXf3f alignUpperToLower(
    const MR::MeshPart& lowerTeeth, const JawFrame& lower, const MR::MeshPart& upperTeeth,
    const JawFrame& upper );

} // namespace Articulation
