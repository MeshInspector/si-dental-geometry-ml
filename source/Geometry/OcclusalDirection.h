#pragma once

#include "Geometry/exports.h"
#include "Geometry/MeshPartition.h"

#include "MRMesh/MRMeshFwd.h"
#include "MRMesh/MRBitSet.h"
#include "MRMesh/MRConstants.h"
#include "MRMesh/MRPlane3.h"
#include "MRMesh/MRVector3.h"

#include <functional>
#include <optional>
#include <vector>

namespace Geometry
{

// how the curvature at a top point is estimated for the low-curvature filter
enum class TopCurvatureMethod
{
    Discrete, // per-vertex discrete minimal principal curvature, averaged over the 1-ring
    Quadric,  // minimal principal curvature of a least-squares quadric fitted to the surface
              // within topCurvatureRadius around the point (noise-robust, feature-scale)
};

struct OcclusalDirectionParams
{
    // (0) before the thickness pass: the mesh is split into preFilterPartitions any-curved fragments,
    // they are accumulated smallest-bbox-diagonal-first until preFilterArea is reached, and the
    // thickness is measured only on the accumulated region (FLT_MAX elsewhere)
    bool preFilterByArea = false;
    int preFilterPartitions = 300;
    float preFilterArea = 5000.f; // mm^2
    // (1) only the points with ray thickness in this range seed the selection
    float thicknessFrom = 2.f;
    float thicknessTo = 12.f;
    float dilateDistance = 2.f; // (2) selection dilation after seeding, in mm (MR::dilateRegion)
    // (3) between the dilation and the erosion, the enclosed unselected islands join the selection
    bool fillHoles = true;
    float maxHoleArea = 50.f; // only the holes with area up to this limit are filled, in mm^2
    float erodeDistance = 4.f;  // (5) selection erosion after the cleanup, in mm (MR::erodeRegion)
    // small connected components of the selection are dropped before the optional re-dilation
    bool filterSmallComponents = true;
    float minComponentArea = 30.f; // mm^2
    bool dilateBeforePartition = false; // (7) re-dilate by dilateDistance before partitioning
    // (8) how many pieces the selection is split into: the fixed numPartitions, or, when
    // dynamicPartitionCount is set, the selection area divided by avgPartitionArea
    // (the expected area of one piece - roughly one tooth)
    bool dynamicPartitionCount = true;
    int numPartitions = 12;
    float avgPartitionArea = 100.f; // mm^2
    // (8) which edges the partition boundaries tend to pass along
    PartitionBoundary partitionBoundary = PartitionBoundary::Concave;
    // recompute N1 (the green arrow) as the area-weighted average normal of the triangles taking part
    // in the final partitioning INTERSECTED with the initial thickness-range selection (the seed faces
    // of step 1, before any dilation/erosion) - so only the triangles originally measured within
    // [thicknessFrom, thicknessTo] vote for the initial occlusal approximation. Everything downstream
    // (top points, the normal filter, the plane orientation) then uses the recomputed N1. The plain
    // whole-mesh sum is always returned in globalNormal (the black indicator line) regardless
    bool averageNormalFromPartitions = false;
    // partitions failing these filters do not participate further (no top point, no plane fit)
    bool filterByRoundness = true;
    float roundnessMin = 0.5f; // minimal isoperimetric quotient 4*pi*A/P^2 of a partition
    bool filterByBBoxDiag = true;
    float bboxDiagMax = 25.f;  // maximal bounding box diagonal of a partition, in mm
    // after N is found, repeat steps (9)-(10) once more with N1 := N: the top points are recomputed
    // along the found direction and the plane is refit through them
    bool refineDirection = false;
    // only the partitions whose normal (a plain sum of their triangle normals) deviates from the
    // average mesh normal (the green arrow) by less than topPointsMaxAngle contribute their top
    // point to the plane fit; the other top points are still returned, marked as not passed
    bool filterTopPointsByNormal = false;
    float topPointsMaxAngle = MR::PI_F / 3; // radians (60 degrees)
    // exclude from the plane fit the top points lying in a region of low curvature: the minimal
    // principal curvature (so saddles are excluded too), averaged over the vertex neighbors,
    // must be at least topPointsMinCurvature
    bool filterTopPointsByCurvature = true;
    float topPointsMinCurvature = 0.f; // 1/mm
    TopCurvatureMethod topCurvatureMethod = TopCurvatureMethod::Quadric;
    float topCurvatureRadius = 1.f; // mm, the quadric-fit neighborhood (grown by MR::dilateRegion)
    std::function<bool( float )> progress = {};
};

struct OcclusalDirectionResult
{
    MR::FaceBitSet selection;            // the final face selection (after the optional re-dilation)
    // N1, the green arrow: the whole-mesh average normal, or (with averageNormalFromPartitions) the
    // average normal of the triangles of the final partitioning
    MR::Vector3f avgNormal;
    // the black indicator line: always the normalized plain sum of all triangle normals of the mesh
    MR::Vector3f globalNormal;
    MR::Vector3f direction;              // N: unit normal of the plane best fitting the partition tops
    // the found occlusal plane itself: best fit of the partition tops (unit n == direction);
    // with too few points, the plane through their mean (or the region center) with the N1 normal
    MR::Plane3f plane;
    std::vector<MR::Vector3f> topPoints; // the topmost point of every partition along N1
    // index-aligned with topPoints: false = the point was filtered out of the plane fit
    // by the top-point filters (see filterTopPointsByNormal / filterTopPointsByCurvature)
    std::vector<bool> topPointPassed;
    // the partitions of the selection, index-aligned with topPoints, in the original mesh face ids
    std::vector<MR::FaceBitSet> partitions;
};

// estimates the occlusal-like direction of a scan: selects the region with moderate ray thickness,
// cleans it up, splits it into curvature partitions and fits a plane through their topmost points
// (along the average selection normal). The plane normal, oriented along the average normal, is the
// answer. Returns std::nullopt if cancelled or if the selection comes out empty.
GEOMETRY_API std::optional<OcclusalDirectionResult> estimateOcclusalDirection(
    const MR::Mesh& mesh, const OcclusalDirectionParams& params = {} );

} // namespace Geometry
