#pragma once

#include "Geometry/exports.h"

#include "MRMesh/MRColor.h"
#include "MRMesh/MRDistanceMapParams.h"
#include "MRMesh/MRImage.h"
#include "MRMesh/MRMesh.h"
#include "MRMesh/MRVector.h"
#include "MRMesh/MRVector3.h"

#include <functional>
#include <vector>

namespace Geometry::MLSegmentation
{

// resolution (px) of the occlusal height map sent to the first network; the training dataset is built at
// this size, so inference must use the same value
constexpr int kOcclusalResolution = 1024;

// one region per input part mesh (index-aligned). Each part's vertices are projected onto the scan, the
// hit faces are marked, then small holes are closed by expand/shrink of closeHops. Regions are
// non-overlapping (first part wins). Parts must already be in the scan's coordinate space.
GEOMETRY_API std::vector<MR::FaceBitSet> computePartRegions(
    const MR::Mesh& scan, const std::vector<MR::Mesh>& parts, int closeHops = 3 );

// SP:: invertX: set false for old AI answer support, default true for prepare new learning data
GEOMETRY_API MR::MeshToDistanceMapParams makeOcclusalProjection(
    const MR::Mesh& mesh, const MR::Vector3f& viewDir, const MR::Vector3f& up, const MR::Vector2i& resolution,
    bool invertX = true );

struct ProjectedScan
{
    MR::Image heightMap;
    MR::Vector<MR::FaceId, MR::PixelId> pixelFaces;
};

GEOMETRY_API ProjectedScan projectScanOcclusal( const MR::Mesh& mesh, const MR::MeshToDistanceMapParams& params );

// For every target region, the index of the reference region it is the same tooth as, or -1. Every
// reference is shrunk by shrinkHops first, the target's match is the reference it then shares the most
// faces with, and it counts only when the two share at least minOverlap of the shrunk reference's faces:
// a reference the target barely touches is a different tooth, not this one seen twice. 0 accepts any
// overlap, which is how a target next to a tooth the other answer alone found gets matched with it.
GEOMETRY_API std::vector<int> matchReferences(
    const MR::Mesh& mesh, const std::vector<MR::FaceBitSet>& referenceRegions,
    const std::vector<MR::FaceBitSet>& targetRegions, int shrinkHops, float minOverlap = 0.3f );

// Merges each reference region (shrunk by shrinkHops) into the target region it overlaps most, in place -
// the match of matchReferences, with the same guards. Used to reinforce cylindrical-map regions with
// the occlusal-map regions.
GEOMETRY_API void combineRegions(
    const MR::Mesh& mesh, const std::vector<MR::FaceBitSet>& referenceRegions,
    std::vector<MR::FaceBitSet>& targetRegions, int shrinkHops, float minOverlap = 0.3f );

// one segment of a decoded answer: the faces a network color claimed on the scan
struct ColorSegment
{
    MR::Color color;
    MR::FaceBitSet faces;       // faces decoded from the full color spot
    MR::FaceBitSet shrunkFaces; // faces decoded from the spot after eroding it inward (see shrinkLabels);
                                // a more confident "core" that excludes the ambiguous boundary pixels
    MR::FaceBitSet surroundingFaces; // all visible faces (hit by any pixel) that are not part of the full
                                     // segment, i.e. everything around it
};

// returns a copy of the label image in which every color spot is eroded inward by shrinkPixels: each
// boundary pixel (a non-background pixel touching the background or a differently colored spot, in the
// 8-neighborhood) is repainted with the background color. Works purely on the image.
GEOMETRY_API MR::Image shrinkLabels( const MR::Image& labels, MR::Color background, int shrinkPixels = 1 );

// returns a copy of the label image in which every color spot is grown outward by expandPixels: each
// background pixel touching a spot (8-neighborhood) adopts that spot's color (ties resolved by scan
// order). The inverse of shrinkLabels. Works purely on the image.
GEOMETRY_API MR::Image expandLabels( const MR::Image& labels, MR::Color background, int expandPixels = 1 );

// how an answer of the occlusal network is decoded onto the scan
struct OcclusalDecodeParams
{
    MR::Color background = MR::Color::black(); // the color of "no tooth here" in the answer
    int cleanupHops = 2;   // closing the small holes of every segment by expand/shrink; 0 disables it
    int shrinkPixels = 1;  // erosion of the spots that gives ColorSegment::shrunkFaces; 0 leaves it empty
    int expandPixels = 2;  // growing of the spots that gives ColorSegment::surroundingFaces
};

// Groups faces by the exact color of the first pixel that hits them (background skipped); one segment
// per distinct color, in first-seen order. Non-overlapping (first pixel wins per face). Besides the
// full-spot faces, every segment gets its eroded core and its surroundings - see ColorSegment and the
// parameters. pixelFaces must come from the same projection that produced the image.
GEOMETRY_API std::vector<ColorSegment> decodeOcclusalColorSegments(
    const MR::Mesh& mesh, const MR::Vector<MR::FaceId, MR::PixelId>& pixelFaces, const MR::Image& labels,
    const OcclusalDecodeParams& params = {} );

// what the segments of another answer (normally the raw occlusal one) do for the segments of the
// cylindrical answer. Either way the two answers are matched tooth by tooth first (matchReferences)
enum class ReferenceUse
{
    None,       // the cylindrical answer is decoded on its own
    MergeSpots, // the matched reference spot is merged into the segment (combineRegions): the segment
                // gets the faces the cylindrical network missed
    // the matched reference's surroundingFaces become the segment's own surroundings - the faces the
    // reference network saw and said are not this tooth. refineSegmentBorders then keeps them out of the
    // segment's source and puts them into its sink, so the border refinement cuts away what the
    // cylindrical network spilt over onto the surface the occlusal view shows. The spot itself is left
    // as drawn: nothing is merged in, and the faces the occlusal view cannot see (the undercuts) are not
    // touched, because they are in no surroundings
    SinkSurroundings,
};

// how an answer of the cylindrical network (or a rendered label of the same unwrap) is decoded
struct CylindricalDecodeParams
{
    MR::Color background = MR::Color::black(); // the color of "no tooth here" in the answer
    int cleanupHops = 2; // closing the small holes of every segment by expand/shrink; 0 disables it

    // the segments of another answer (normally the raw occlusal one) and what they do for the decoded
    // segments; nullptr or ReferenceUse::None decodes the answer on its own
    const std::vector<ColorSegment>* reference = nullptr;
    ReferenceUse referenceUse = ReferenceUse::MergeSpots;
    int combineShrinkHops = 3; // see matchReferences
    float combineMinOverlap = 0.3f;

    // when given, receives the segments as the colors alone define them - before the reference regions
    // are merged in and before the hole closing. That is what the network actually drew, so it is the
    // honest thing to show next to the processed answer
    std::vector<ColorSegment>* rawSegments = nullptr;
};

// Groups faces by the exact color of the first pixel that hits them, then lets the matched reference
// segment act on every segment the way referenceUse says (when a reference is given) and closes the
// small holes left in it. pixelFaces must come from the same unwrap that produced the image.
GEOMETRY_API std::vector<ColorSegment> decodeCylindricalColorSegments(
    const MR::Mesh& mesh, const MR::Vector<MR::FaceId, MR::PixelId>& pixelFaces, const MR::Image& labels,
    const CylindricalDecodeParams& params = {} );

struct SegmentGrowParams
{
    float expandDist = 15.f;
    float angleSinFactor = 9.f;

    int shrinkInit = 4;
};

// which face set of each ColorSegment growSegments should grow as a reference region
enum class SegmentFaceSet
{
    Full,   // ColorSegment::faces — the full AI spot
    Shrunk, // ColorSegment::shrunkFaces — the eroded, more confident core
};

// grows the chosen face set of every segment over the mesh via graph cut, one output region per input
// segment (order and count preserved). faceSet picks which ColorSegment face set to start from.
GEOMETRY_API std::vector<MR::FaceBitSet> growSegments(
    const MR::Mesh& mesh, const std::vector<ColorSegment>& segments,
    SegmentFaceSet faceSet = SegmentFaceSet::Full, SegmentGrowParams params = SegmentGrowParams{} );

// Refines the segments decoded from the cylindrical answer. The answer is already close to the truth,
// so only the borders are re-decided: each segment's eroded core is grown by graph cut inside a small
// geodesic neighborhood (params.expandDist) of the segment; everything outside the neighborhood, the
// other segments' cores and the mesh border form the sink. A segment's surroundingFaces, when it has
// any, join the sink and leave the core: they are what another view said is not this tooth (see
// ReferenceUse::SinkSurroundings). One output region per input segment (order and count preserved; a
// degenerate segment keeps its input faces).
GEOMETRY_API std::vector<MR::FaceBitSet> refineSegmentBorders(
    const MR::Mesh& mesh, const std::vector<ColorSegment>& segments,
    SegmentGrowParams params = { .expandDist = 5.f, .angleSinFactor = 9.f, .shrinkInit = 2 } );

struct BorderCurvatureParams
{
    // how far the border of a region may travel over the surface, in mm, in either direction;
    // 0 disables the whole step
    float searchDistance = 1.5f;
    // weight of the dihedral angle in the cut metric: the larger it is, the more the border prefers a
    // concave line over a short one
    float angleSinFactor = 9.f;
};

// Snaps the border of every region to the most concave line near it: inside a band of searchDistance
// around the current border, a graph cut with a concavity-seeking metric decides where the border
// really goes, so it settles into the fissure (a tooth against the gum, above all) instead of wherever
// the network answer happened to end. The border moves both ways - a region may give faces back as
// well as take them.
// Regions are refined one by one, so a region never takes a face another one already owns: only the
// faces around them (the gum) are up for grabs. Order and count are preserved; a region too small to
// have a band keeps its border.
// Meant for the final, already grown regions - never for the raw network answer.
GEOMETRY_API std::vector<MR::FaceBitSet> refineBordersByCurvature(
    const MR::Mesh& mesh, const std::vector<MR::FaceBitSet>& regions,
    const BorderCurvatureParams& params = {} );
} // namespace Geometry::MLSegmentation
