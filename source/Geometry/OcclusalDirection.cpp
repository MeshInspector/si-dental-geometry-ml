#include "Geometry/OcclusalDirection.h"
#include "Geometry/MeshPartition.h"

#include "MRMesh/MRBestFit.h"
#include "MRMesh/MRBestFitQuadric.h"
#include "MRMesh/MRBitSetParallelFor.h"
#include "MRMesh/MRConstants.h"
#include "MRMesh/MREdgePaths.h"
#include "MRMesh/MRMesh.h"
#include "MRMesh/MRMapOrHashMap.h"
#include "MRMesh/MRMeshComponents.h"
#include "MRMesh/MRMeshThickness.h"
#include "MRMesh/MRPartMapping.h"
#include "MRMesh/MRPlane3.h"
#include "MRMesh/MRProgressCallback.h"
#include "MRMesh/MRRegionBoundary.h"
#include "MRMesh/MRRingIterator.h"
#include "MRMesh/MRBox.h"
#include "MRMesh/MRMeshIntersect.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

namespace Geometry
{

std::optional<OcclusalDirectionResult> estimateOcclusalDirection(
    const MR::Mesh& mesh, const OcclusalDirectionParams& params )
{
    const MR::MeshTopology& topology = mesh.topology;

    // N1, the "green arrow": a plain sum of the unit normals of ALL mesh triangles, normalized.
    // Computed the very first, before any filtering
    MR::Vector3f n1;
    for ( const MR::FaceId f : topology.getValidFaces() )
        n1 += mesh.normal( f );
    n1 = n1.normalized();
    const MR::Vector3f globalNormal = n1; // the black indicator line always keeps this value

    // 0) optional pre-filter: split the whole mesh into any-curved fragments and accumulate them
    // smallest-bbox-diagonal-first until the area limit; the thickness is measured only there,
    // the rest of the mesh keeps FLT_MAX and can never seed the selection
    MR::VertBitSet measureVerts = topology.getValidVerts();
    if ( params.preFilterByArea )
    {
        const std::vector<MR::FaceBitSet> fragments = partitionMesh(
            mesh, params.preFilterPartitions, PartitionBoundary::AnyCurved,
            MR::subprogress( params.progress, 0.0f, 0.25f ) );
        if ( fragments.empty() )
            return {}; // cancelled

        struct Fragment
        {
            const MR::FaceBitSet* faces = nullptr;
            float area = 0.f;
            float bboxDiag = 0.f;
        };
        std::vector<Fragment> ordered;
        ordered.reserve( fragments.size() );
        for ( const MR::FaceBitSet& fragment : fragments )
            ordered.push_back(
                { &fragment, float( mesh.area( fragment ) ),
                  mesh.computeBoundingBox( &fragment ).diagonal() } );
        std::sort( ordered.begin(), ordered.end(), [] ( const Fragment& a, const Fragment& b )
        { return a.bboxDiag < b.bboxDiag; } );

        MR::FaceBitSet allowedFaces( topology.faceSize() );
        double sum = 0;
        for ( const Fragment& fragment : ordered )
        {
            if ( sum + fragment.area > params.preFilterArea )
                break;
            sum += fragment.area;
            allowedFaces |= *fragment.faces;
        }
        if ( allowedFaces.none() )
            return {};
        measureVerts = MR::getIncidentVerts( topology, allowedFaces );
    }

    // 1) ray thickness at the measured vertices (FLT_MAX elsewhere); the points within
    // [thicknessFrom, thicknessTo] seed the selection
    MR::VertScalars thickness( mesh.points.size(), FLT_MAX );
    if ( !MR::BitSetParallelFor( measureVerts, [&] ( MR::VertId v )
    {
        if ( auto isec = MR::rayInsideIntersect( mesh, v ) )
            thickness[v] = isec.distanceAlongLine;
    }, MR::subprogress( params.progress, params.preFilterByArea ? 0.25f : 0.0f, 0.5f ) ) )
        return {}; // cancelled
    MR::VertBitSet seedVerts( topology.vertSize() );
    for ( const MR::VertId v : measureVerts )
    {
        const float t = thickness[v];
        if ( t >= params.thicknessFrom && t <= params.thicknessTo )
            seedVerts.set( v );
    }
    // only the faces with all three points in range are seeded
    MR::FaceBitSet selection = MR::getInnerFaces( topology, seedVerts );
    // the original thickness-range faces, before any dilation/erosion: they alone vote for the
    // green arrow when averageNormalFromPartitions is on
    const MR::FaceBitSet seedFaces = selection;

    // 2) dilate the selection by dilateDistance (mm over the surface)
    if ( !MR::dilateRegion( mesh, selection, params.dilateDistance,
                            MR::subprogress( params.progress, 0.5f, 0.55f ) ) )
        return {};

    // 3) optionally fill holes in the selection: the largest connected piece of the complement is the
    // outside, every other piece small enough (by area) is a hole and joins the selection
    if ( params.fillHoles )
    {
        const MR::FaceBitSet complement = topology.getValidFaces() - selection;
        std::vector<MR::FaceBitSet> holes =
            MR::MeshComponents::getAllComponents( MR::MeshPart( mesh, &complement ) );
        size_t largest = holes.size();
        size_t largestCount = 0;
        for ( size_t i = 0; i < holes.size(); ++i )
        {
            const size_t count = holes[i].count();
            if ( count > largestCount )
            {
                largestCount = count;
                largest = i;
            }
        }
        for ( size_t i = 0; i < holes.size(); ++i )
            if ( i != largest && mesh.area( holes[i] ) <= params.maxHoleArea )
                selection |= holes[i];
    }

    // 4) deselect the mesh boundary faces (those touching an open edge)
    selection -= topology.findBdFaces();

    // 5) erode the selection by erodeDistance (mm over the surface)
    if ( !MR::erodeRegion( mesh, selection, params.erodeDistance,
                           MR::subprogress( params.progress, 0.55f, 0.6f ) ) )
        return {};
    if ( selection.none() )
        return {};

    // 6) N1 used to be computed here from the selection; now it is the whole-mesh sum of the
    // triangle normals, found at the very beginning

    // small connected components of the selection are noise: drop them before the optional
    // re-dilation and the partitioning (they leave the final selection as well)
    if ( params.filterSmallComponents )
    {
        for ( const MR::FaceBitSet& component :
              MR::MeshComponents::getAllComponents( MR::MeshPart( mesh, &selection ) ) )
            if ( mesh.area( component ) < params.minComponentArea )
                selection -= component;
        if ( selection.none() )
            return {};
    }

    // 7) optional re-dilation before partitioning; this is also the final selection shown to the user
    if ( params.dilateBeforePartition &&
         !MR::dilateRegion( mesh, selection, params.dilateDistance,
                            MR::subprogress( params.progress, 0.6f, 0.65f ) ) )
        return {};

    // 8) partition the selected region by any-curved boundaries
    MR::FaceMapOrHashMap sub2meshFaces = MR::FaceMapOrHashMap::createMap();
    MR::PartMapping mapping;
    mapping.tgt2srcFaces = &sub2meshFaces;
    const MR::Mesh subMesh = mesh.cloneRegion( selection, false, mapping );
    // the piece count: fixed, or the selection area divided by the expected piece (tooth) area
    int numPartitions = params.numPartitions;
    if ( params.dynamicPartitionCount && params.avgPartitionArea > 0 )
        numPartitions = std::max( 2, int( std::lround( subMesh.area() / params.avgPartitionArea ) ) );
    std::vector<MR::FaceBitSet> subPartitions = partitionMesh(
        subMesh, numPartitions, params.partitionBoundary,
        MR::subprogress( params.progress, 0.65f, 1.0f ) );
    if ( subPartitions.empty() )
        return {}; // cancelled

    // drop the partitions that are too elongated (small isoperimetric quotient) or too large
    // (long bounding box diagonal): they do not participate in the plane fit
    if ( params.filterByRoundness || params.filterByBBoxDiag )
    {
        // the perimeters of all partitions in one pass over the edges
        std::vector<double> perimeter( subPartitions.size(), 0.0 );
        MR::Vector<int, MR::FaceId> pieceOf( subMesh.topology.faceSize(), -1 );
        for ( size_t i = 0; i < subPartitions.size(); ++i )
            for ( const MR::FaceId f : subPartitions[i] )
                pieceOf[f] = int( i );
        for ( MR::UndirectedEdgeId ue{ 0 }; ue < MR::UndirectedEdgeId( int( subMesh.topology.undirectedEdgeSize() ) ); ++ue )
        {
            if ( subMesh.topology.isLoneEdge( ue ) )
                continue;
            const MR::FaceId l = subMesh.topology.left( MR::EdgeId( ue ) );
            const MR::FaceId r = subMesh.topology.right( MR::EdgeId( ue ) );
            const int pl = l ? pieceOf[l] : -1;
            const int pr = r ? pieceOf[r] : -1;
            if ( pl == pr )
                continue;
            const float len = subMesh.edgeLength( MR::EdgeId( ue ) );
            if ( pl >= 0 )
                perimeter[pl] += len;
            if ( pr >= 0 )
                perimeter[pr] += len;
        }

        std::vector<MR::FaceBitSet> kept;
        kept.reserve( subPartitions.size() );
        for ( size_t i = 0; i < subPartitions.size(); ++i )
        {
            if ( params.filterByBBoxDiag &&
                 subMesh.computeBoundingBox( &subPartitions[i] ).diagonal() > params.bboxDiagMax )
                continue;
            if ( params.filterByRoundness )
            {
                const double area = subMesh.area( subPartitions[i] );
                // a partition with no perimeter is a whole closed component: as round as it gets
                const double roundness = perimeter[i] > 0 ? 4 * MR::PI * area / MR::sqr( perimeter[i] ) : DBL_MAX;
                if ( roundness < params.roundnessMin )
                    continue;
            }
            kept.push_back( std::move( subPartitions[i] ) );
        }
        subPartitions = std::move( kept );
    }

    // optionally retarget N1 (the green arrow) to the average (area-weighted) normal of the triangles
    // that survived into the final partitioning AND were in the thickness range originally (the seed
    // faces of step 1): the dilation/erosion additions do not vote for the initial occlusal
    // approximation. Everything below uses the retargeted value
    if ( params.averageNormalFromPartitions && !subPartitions.empty() )
    {
        MR::Vector3f sum;
        for ( const MR::FaceBitSet& part : subPartitions )
            for ( const MR::FaceId f : part )
                if ( const MR::FaceId meshFace = getAt( sub2meshFaces, f ); meshFace && seedFaces.test( meshFace ) )
                    sum += mesh.dirDblArea( meshFace );
        if ( sum.lengthSq() > 0 )
            n1 = sum.normalized();
    }

    // the partitions expressed in the original mesh face ids, for the caller (e.g. to color them)
    std::vector<MR::FaceBitSet> partitions( subPartitions.size(), MR::FaceBitSet( topology.faceSize() ) );
    for ( size_t i = 0; i < subPartitions.size(); ++i )
        for ( const MR::FaceId subFace : subPartitions[i] )
            if ( const MR::FaceId f = getAt( sub2meshFaces, subFace ) )
                partitions[i].set( f );

    // 9) the topmost vertex of every partition along the given direction (index-aligned with partitions)
    const auto findTopVerts = [&]( const MR::Vector3f& dir )
    {
        std::vector<MR::VertId> topVerts;
        topVerts.reserve( subPartitions.size() );
        for ( const MR::FaceBitSet& part : subPartitions )
        {
            MR::VertId top;
            float maxProj = -FLT_MAX;
            for ( const MR::VertId v : MR::getIncidentVerts( subMesh.topology, part ) )
            {
                const float proj = MR::dot( subMesh.points[v], dir );
                if ( proj > maxProj )
                {
                    maxProj = proj;
                    top = v;
                }
            }
            topVerts.push_back( top );
        }
        return topVerts;
    };
    const auto toPoints = [&]( const std::vector<MR::VertId>& topVerts )
    {
        std::vector<MR::Vector3f> pts;
        pts.reserve( topVerts.size() );
        for ( const MR::VertId v : topVerts )
            pts.push_back( v ? subMesh.points[v] : MR::Vector3f() );
        return pts;
    };
    // 10) N: the normal of the best fit plane of the top points, always oriented along N1 (the green
    // arrow) - the best fit normal comes with an arbitrary sign, so a flip is applied when it looks
    // the opposite way. With too few points for a stable plane, the plane goes through their mean
    // (or the region center) with the dir normal
    const auto fitPlane = [&]( const std::vector<MR::Vector3f>& topPoints, const MR::Vector3f& dir )
    {
        MR::Plane3f plane;
        if ( topPoints.size() >= 3 )
        {
            MR::PointAccumulator accumulator;
            for ( const MR::Vector3f& p : topPoints )
                accumulator.addPoint( MR::Vector3d( p ) );
            plane = accumulator.getBestPlanef();
            const float len = plane.n.length();
            if ( len > 0 )
            {
                plane.n /= len;
                plane.d /= len;
            }
            if ( MR::dot( plane.n, n1 ) < 0 )
                plane = -plane;
        }
        else
        {
            MR::Vector3f pt = mesh.computeBoundingBox( &selection ).center();
            if ( !topPoints.empty() )
            {
                pt = {};
                for ( const MR::Vector3f& p : topPoints )
                    pt += p;
                pt /= float( topPoints.size() );
            }
            plane = MR::Plane3f::fromDirAndPt( dir, pt );
        }
        return plane;
    };

    // which partitions may contribute their top point to the plane fit: only those whose normal
    // (a plain sum of their triangle normals) deviates from N1 (the green arrow) by less than
    // topPointsMaxAngle; the rest keep their points for display but not for the fit
    std::vector<bool> segmentNormalOk( subPartitions.size(), true );
    if ( params.filterTopPointsByNormal )
    {
        const float maxAngleCos = std::cos( params.topPointsMaxAngle );
        for ( size_t i = 0; i < subPartitions.size(); ++i )
        {
            MR::Vector3f segmentNormal;
            for ( const MR::FaceId f : subPartitions[i] )
                segmentNormal += subMesh.normal( f );
            segmentNormalOk[i] = MR::dot( segmentNormal.normalized(), n1 ) > maxAngleCos;
        }
    }

    // the minimal principal curvature (kMin = H - sqrt(H^2 - K), so saddles come out negative)
    // at a vertex, averaged with its 1-ring neighbors; boundary vertices have no reliable value
    const auto minCurvature = [&]( MR::VertId v ) -> float
    {
        bool boundary = false;
        const float angleDefect =
            2 * MR::PI_F - MR::sumAngles( subMesh.topology, subMesh.points, v, &boundary );
        const float area = MR::dblArea( subMesh.topology, subMesh.points, v ) / 6.0f;
        if ( boundary || area <= 0 )
            return -FLT_MAX;
        const float h = subMesh.discreteMeanCurvature( v );
        const float k = angleDefect / area;
        return h - std::sqrt( std::max( 0.f, h * h - k ) );
    };
    const auto smoothedMinCurvature = [&]( MR::VertId v ) -> float
    {
        const float own = minCurvature( v );
        if ( own == -FLT_MAX )
            return own;
        float sum = own;
        int count = 1;
        for ( MR::EdgeId e : MR::orgRing( subMesh.topology, v ) )
        {
            const MR::VertId d = subMesh.topology.dest( e );
            if ( !d )
                continue;
            const float c = minCurvature( d );
            if ( c == -FLT_MAX )
                continue;
            sum += c;
            ++count;
        }
        return sum / float( count );
    };
    // the minimal principal curvature of a least-squares quadric z = ax^2+bxy+cy^2+dx+ey+f fitted
    // to the surface within topCurvatureRadius (over the surface, MR::dilateRegion) around the vertex.
    // The fit averages the surface itself before any curvature is taken, so the scanner noise of a
    // single edge does not decide the sign, and the scale is set by the radius, not by the mesh density
    const auto quadricMinCurvature = [&]( MR::VertId v ) -> float
    {
        MR::VertBitSet region( subMesh.topology.vertSize() );
        region.set( v );
        MR::dilateRegion( subMesh, region, params.topCurvatureRadius );
        if ( region.count() < 6 )
            return -FLT_MAX; // not enough samples for the 6-coefficient fit

        // the local frame: z along the average normal of the neighborhood
        MR::Vector3f zAxis;
        for ( const MR::VertId u : region )
            zAxis += subMesh.normal( u );
        zAxis = zAxis.normalized();
        const auto [xAxis, yAxis] = zAxis.perpendicular();
        const MR::Vector3f origin = subMesh.points[v];

        MR::QuadricApprox approx;
        for ( const MR::VertId u : region )
        {
            const MR::Vector3f d = subMesh.points[u] - origin;
            approx.addPoint( MR::Vector3d( MR::dot( d, xAxis ), MR::dot( d, yAxis ), MR::dot( d, zAxis ) ) );
        }
        const auto coefs = approx.calcBestCoefficients();

        // principal curvatures of the Monge patch z(x,y) at (0,0): the first fundamental form from
        // the slope (d,e), the second one from the quadratic terms; roots of det(II - k*I) = 0
        const double hx = coefs[3], hy = coefs[4];
        const double w = std::sqrt( 1 + hx * hx + hy * hy );
        const double fE = 1 + hx * hx, fF = hx * hy, fG = 1 + hy * hy;
        const double fL = 2 * coefs[0] / w, fM = coefs[1] / w, fN = 2 * coefs[2] / w;
        const double a = fE * fG - fF * fF; // >= 1
        const double b = fE * fN + fG * fL - 2 * fF * fM;
        const double c = fL * fN - fM * fM;
        const double disc = std::sqrt( std::max( 0.0, b * b - 4 * a * c ) );
        // in the Monge form with z along the outward normal a convex surface gets negative
        // curvatures, while everywhere else we treat convex as positive - negate both roots
        const double k1 = -( b + disc ) / ( 2 * a );
        const double k2 = -( b - disc ) / ( 2 * a );
        return float( std::min( k1, k2 ) );
    };

    // the final verdict for the given top vertices: the pass-independent segment-normal filter
    // plus the per-vertex low-curvature filter (flat and saddle areas are excluded)
    const auto passedMask = [&]( const std::vector<MR::VertId>& topVerts )
    {
        std::vector<bool> passed = segmentNormalOk;
        if ( params.filterTopPointsByCurvature )
        {
            const bool quadric = params.topCurvatureMethod == TopCurvatureMethod::Quadric;
            for ( size_t i = 0; i < topVerts.size(); ++i )
            {
                if ( !passed[i] )
                    continue;
                const float curvature = !topVerts[i] ? -FLT_MAX
                    : quadric ? quadricMinCurvature( topVerts[i] )
                              : smoothedMinCurvature( topVerts[i] );
                if ( curvature < params.topPointsMinCurvature )
                    passed[i] = false;
            }
        }
        return passed;
    };
    const auto passedOnly = [&]( const std::vector<MR::Vector3f>& pts, const std::vector<bool>& passed )
    {
        std::vector<MR::Vector3f> res;
        res.reserve( pts.size() );
        for ( size_t i = 0; i < pts.size(); ++i )
            if ( passed[i] )
                res.push_back( pts[i] );
        return res;
    };

    std::vector<MR::VertId> topVerts = findTopVerts( n1 );
    std::vector<MR::Vector3f> topPoints = toPoints( topVerts );
    std::vector<bool> topPointPassed = passedMask( topVerts );
    MR::Plane3f plane = fitPlane( passedOnly( topPoints, topPointPassed ), n1 );

    // the optional correction: N1 := N and steps (9)-(10) once more, so the top points are searched
    // along the found direction instead of the average normal
    if ( params.refineDirection )
    {
        topVerts = findTopVerts( plane.n );
        topPoints = toPoints( topVerts );
        topPointPassed = passedMask( topVerts );
        plane = fitPlane( passedOnly( topPoints, topPointPassed ), plane.n );
    }

    return OcclusalDirectionResult{
        .selection = std::move( selection ),
        .avgNormal = n1,
        .globalNormal = globalNormal,
        .direction = plane.n,
        .plane = plane,
        .topPoints = std::move( topPoints ),
        .topPointPassed = std::move( topPointPassed ),
        .partitions = std::move( partitions ),
    };
}

} // namespace Geometry
