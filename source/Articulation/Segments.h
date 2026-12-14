#pragma once
#include <Articulation/exports.h>
#include <Geometry/Dental/SegmentedJaw.h>
#include <Geometry/Learning/MLSegmentationLearningUtils.h>
#include <MRMesh/MRBitSet.h>
#include <MRMesh/MRBox.h>
#include <MRMesh/MRMeshFwd.h>
#include <MRMesh/MRMeshPart.h>
#include <MRMesh/MRVector.h>
#include <MRMesh/MRVector3.h>

#include <vector>

namespace Articulation
{

// One tooth as this pipeline carries it: the faces it owns on the scan, and its FDI number. No geometry
// here reads the number - it rides along to be written into the red channel of the picture.
struct ToothSegment
{
    MR::FaceBitSet faces;
    int fdi = 0; // 11..48, or 0 when unknown
};

using JawSegments = std::vector<ToothSegment>;

// The teeth of a case: whole crown regions, the way the segmentation training data builds them. No
// erosion to imitate a network's ragged answer - the network path grows its segments out to the same
// thing, so both sides of the pipeline feed on regions of the same kind.
[[nodiscard]] ARTICULATION_API JawSegments segmentsFromCrowns(
    const MR::Mesh& scan, const std::vector<Geometry::MLSegmentation::Learning::CrownPart>& crowns,
    int closeHops = 3 );

// The teeth of a segmented jaw - the same regions, carrying only what this pipeline reads of them. This
// is the path a real pair of scans takes: the segmentation network grows its answer out to whole teeth,
// and those come in here. Teeth the numbering left at 0 are kept: they still have to be drawn, they just
// have nothing to write into the red channel.
[[nodiscard]] ARTICULATION_API JawSegments segmentsFromJaw( const SegmentedJaw& jaw );

// grows every segment over the surface by that many millimetres; 0 leaves them alone
ARTICULATION_API void dilateSegments( const MR::Mesh& scan, JawSegments& segments, float millimetres );

// keeps only the faces the rays meet head on, `axis` being the ray direction; the rest of a segment
// cannot show up in the picture anyway
ARTICULATION_API void keepFacing( const MR::Mesh& scan, JawSegments& segments, const MR::Vector3f& axis );

// The faces of `teeth` the rays meet head on, or the ones they meet from behind. `axis` is the ray
// direction in the coordinates of the mesh itself. The lower jaw is drawn front facing and the upper one
// back facing, which leaves exactly the two chewing surfaces that have to meet - the base of the lower
// jaw and the vault of the upper one never enter the picture.
[[nodiscard]] ARTICULATION_API MR::FaceBitSet facingFaces(
    const MR::MeshPart& teeth, const MR::Vector3f& axis, bool towardsRays );

// every segment's faces in one set - what the picture is drawn from
[[nodiscard]] ARTICULATION_API MR::FaceBitSet unite( const JawSegments& segments );

// the box of all of them together; its center is where the jaw is held
[[nodiscard]] ARTICULATION_API MR::Box3f segmentsBox( const MR::Mesh& scan, const JawSegments& segments );

// face -> FDI over the whole scan, 0 where no tooth claims the face; what the red channel is drawn from
[[nodiscard]] ARTICULATION_API MR::Vector<int, MR::FaceId> toothIds(
    const MR::Mesh& scan, const JawSegments& segments );

// one center a tooth, each the center of the box of its largest piece (Geometry's toothCenterBBox)
[[nodiscard]] ARTICULATION_API std::vector<MR::Vector3f> segmentCenters(
    const MR::Mesh& scan, const JawSegments& segments );

} // namespace Articulation
