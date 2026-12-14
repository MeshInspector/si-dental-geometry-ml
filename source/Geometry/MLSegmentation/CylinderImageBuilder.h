#pragma once
#include "Geometry/exports.h"

#include "MRMesh/MRImage.h"
#include "MRMesh/MRMesh.h"
#include "MRMesh/MRVector.h"

namespace CylinderImageBuilder
{

struct CylinderBuilderInput
{
    struct Params
    {
        int xRes = 1280; // points along the arch (image width)
        int phiRes = 320; // points around each cross-section (image height)
        // degrees of the cross-section circle skipped at the start and at the end (theta = 0 is the roots
        // side): the image rows cover [phiSkipDeg .. 360 - phiSkipDeg] with the same phiRes points
        float phiSkipDeg = 70.f;
        float guideRadius = 15.f; // cross-section radius: half the distance between the guidelines
        float occlusalShift = -1.f; // shift the arch along the occlusal direction before offsetting
        float antifacialOffset = 10.f; // how far (along antifacial) the two extra arch end points reach
        int normalsSmoothNeighbors = 2; // arch-normals smoothing: neighborhood radius (0 disables)
        int normalsSmoothSteps = 7; // arch-normals smoothing: iterations (0 disables)
        // each ray starts this far from the arch (along the outward ring direction) and shoots back at it
        float rayStartDistance = 20.f;
        // ignore ray hits farther than this from the ray start; with the defaults the rays reach
        float maxRayDistance = 25.f;
        // keep every cross-section plane perpendicular to the occlusal plane (normal perpendicular to the
        // occlusal direction), instead of tilting it to follow the arch tangent as it rises/falls
        bool sectionPerpToOcclusal = true;
        // keep only hits on the outer side of the scan (a surface whose normal faces the ray start);
        // the back-side faces are transparent for the ray, which stops on the closest outer one
        bool useOuterScanPartOnly = true;
        // mean-curvature magnitude (1/length) mapped to the ends of the (inverted) green-channel scale:
        // flat surface = 128, +curvatureRange (convex) = 0, -curvatureRange (concave) = 255
        float curvatureRange = 2.f;
        // compute the curvature (green) / cosine (blue) channels; a disabled channel stays zero.
        // the switches exist to profile how much each channel adds to the image build time
        bool computeCurvature = true;
        bool computeCosine = true;
        // tooth center: true = lowest point along the crown boundary; false = crown bounding-box center
        bool useLowestBoundaryCenter = true;
        float archMinLength = 75.f;
        // build the tube mesh into the output: it is a debug decoration of the unwrap, so the
        // production pipeline leaves it off
        bool buildTube = false;
    };

    MR::Mesh scan;
    MR::Vector3f occlusal; // occlusal direction in the scan's coordinate space
    std::vector<MR::FaceBitSet> regions; // per-tooth regions from the first network (define the arch)
    Params params;
};

struct CylinderBuilderOutput
{
    std::vector<MR::Vector3f> arch;
    std::vector<MR::Vector3f> guideInternal; // lingual guideline (resampled)
    std::vector<MR::Vector3f> guideExternal; // buccal guideline (resampled)
    MR::Mesh tube; // empty unless Params::buildTube was set
    MR::Image image;

    // per-pixel scan face hit by the radial ray (invalid where the ray missed the scan)
    MR::Vector<MR::FaceId, MR::PixelId> pixelFaces;

    // the candidate front-facing triangles the image rays were limited to (see selectTrianglesForImage)
    MR::FaceBitSet frontFaces;

    // profiling: seconds spent in the per-vertex precomputes of the image channels
    float curvatureSeconds = 0.f;
    float normalsSeconds = 0.f;
};

GEOMETRY_API CylinderBuilderOutput build( const CylinderBuilderInput& input );

// Center of the bounding box of a region's largest component - the speckle a decoded answer leaves
// around a tooth does not drag it. One per tooth, and that is all the arch geometry below needs.
GEOMETRY_API MR::Vector3f toothCenterBBox( const MR::Mesh& scan, const MR::FaceBitSet& region );

// Unit direction from the arch centroid towards the front teeth, in the occlusal plane. Every tooth
// votes with a unit vector, not with its offset: a plain sum of the offsets would cancel out on a
// symmetric arch and would otherwise be decided by the molars, which stand farthest from the centroid.
GEOMETRY_API MR::Vector3f archFacial( const std::vector<MR::Vector3f>& centers, const MR::Vector3f& occlusal );

// indices of `regions` ordered along the dental arch, from the patient's one back tooth to the other.
// Uses the same walk as build(): all decisions are made in the occlusal plane, so the heights of the
// teeth do not affect the order
GEOMETRY_API std::vector<size_t> orderClockwise(
    const MR::Mesh& scan, const MR::Vector3f& occlusal, const std::vector<MR::FaceBitSet>& regions );

} // namespace CylinderImageBuilder