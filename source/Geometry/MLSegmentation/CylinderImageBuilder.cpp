#include "CylinderImageBuilder.h"

#include <Geometry/MLSegmentation/MLSegmentationMeshMath.h>

#include <MRMesh/MRBitSetParallelFor.h>
#include <MRMesh/MRBox.h>
#include <MRMesh/MRConstants.h>
#include <MRMesh/MRMeshComponents.h>
#include <MRMesh/MRMeshIntersect.h>
#include <MRMesh/MRMeshNormals.h>
#include <MRMesh/MRRingIterator.h>
#include "MRMesh/MRExpandShrink.h"

#include <algorithm>
#include <cfloat>
#include <chrono>
#include <cmath>

#include <Utils/Logs.h>
#include <MRMesh/MRRegionBoundary.h>

// #pragma optimize( "", off )

namespace CylinderImageBuilder
{
namespace
{

bool resampleLine( std::vector<MR::Vector3f>& points, size_t targetPointsNum )
{
    if ( targetPointsNum <= 1 )
    {
        return false;
    }
    float length = 0.f;
    size_t initNum = points.size();
    if ( initNum <= 1 )
    {
        return true;
    }
    size_t last_num = initNum - 1;
    bool closed = points[0] == points[last_num];
    for ( size_t i = 1; i < initNum; i++ )
    {
        length += ( points[i - 1] - points[i] ).length();
    }
    float targetSegWidth = length / float( targetPointsNum - 1 );

    float cummulativeSegmentWidth = 0.f;
    std::vector<MR::Vector3f> result;
    result.push_back( points[0] );
    for ( size_t i = 1; i < initNum; i++ )
    {
        auto prevPoint = points[i - 1];
        auto currentPoint = points[i];
        float currentWidth = ( prevPoint - currentPoint ).length();
        while ( cummulativeSegmentWidth + currentWidth > targetSegWidth )
        {
            float hvost = targetSegWidth - cummulativeSegmentWidth;
            result.push_back( prevPoint + ( hvost / currentWidth ) * ( currentPoint - prevPoint ) );
            cummulativeSegmentWidth = 0.f;
            currentWidth -= hvost;
            prevPoint = result.back();
        }
        cummulativeSegmentWidth += currentWidth;
    }
    if ( closed )
    {
        if ( result.size() == targetPointsNum )
            result.back() = points[0];
        else
            result.push_back( points[0] );
    }
    else
    {
        result[0] = points[0];
        result.resize( targetPointsNum );
        result[targetPointsNum - 1] = points[last_num];
    }
    points = result;
    if ( points.size() != targetPointsNum )
    {
        return false;
    }
    return true;
}

using Geometry::MLSegmentation::alongComponentOfTo;
using Geometry::MLSegmentation::degToRad;
using Geometry::MLSegmentation::getTopIndex;
using Geometry::MLSegmentation::getTopPoint;
using Geometry::MLSegmentation::normalComponentOfTo;
using Geometry::MLSegmentation::smoothContour;

// ======== tooth centers ========

MR::Vector3f toothCenterBBoxImpl( const MR::Mesh& scan, const MR::FaceBitSet& region )
{
    const auto crown = MR::MeshComponents::getLargestComponent( { scan, &region } );
    return scan.computeBoundingBox( &crown ).center();
}

// Bounding-box center pushed toward the crown's lowest point (along -occlusal) — closer to the gum line.
MR::Vector3f toothCenterLowestBoundary0(
    const MR::Mesh& scan, const MR::Vector3f& occlusal, const MR::FaceBitSet& region )
{
    const auto crown = MR::MeshComponents::getLargestComponent( { scan, &region } );
    // const auto crownBoundary = scan.topology.findBdFaces( &crown );
    const auto crownBoundaryVerts = scan.topology.findBdVerts( &crown );
    const auto center = Geometry::MLSegmentation::getMassCenter( scan, crownBoundaryVerts );
    const auto lowPoint = getTopPoint( -occlusal, { scan, &crown } );
    return center + alongComponentOfTo( lowPoint - center, occlusal );
}

MR::Vector3f toothCenterLowestBoundary(
    const MR::Mesh& scan, const MR::Vector3f& occlusal, const MR::FaceBitSet& region )
{
    const auto crown = MR::MeshComponents::getLargestComponent( { scan, &region } );
    std::vector<MR::EdgeLoop> cycles = MR::findLeftBoundary( scan.topology, crown );
    if ( cycles.empty() )
    {
        return toothCenterBBoxImpl( scan, region );
    }
    std::sort( cycles.begin(), cycles.end(), []( const auto& a, const auto& b ) { return a.size() > b.size(); } );
    MR::EdgeLoop boundaryEdges = cycles[0];
    std::vector<MR::Vector3f> boundaryOrderedPoints;
    for ( const auto& e : boundaryEdges )
        boundaryOrderedPoints.push_back( scan.points[scan.topology.org( e )] );

    auto numPoints = boundaryOrderedPoints.size();
    auto lowIdx = getTopIndex( -occlusal, boundaryOrderedPoints );
    auto antiLowestIndex = ( lowIdx + numPoints / 2 ) % numPoints;
    const MR::Vector3f lowPoint = boundaryOrderedPoints[lowIdx];
    MR::Vector3f center = 0.5f * ( lowPoint + boundaryOrderedPoints[antiLowestIndex] );

    return center + alongComponentOfTo( lowPoint - center, occlusal );
}

// one center per region, by the chosen mode
std::vector<MR::Vector3f> toothCenters(
    const MR::Mesh& scan, const MR::Vector3f& occlusal, const std::vector<MR::FaceBitSet>& regions,
    bool useLowestBoundaryCenter )
{
    std::vector<MR::Vector3f> centers;
    centers.reserve( regions.size() );
    for ( const auto& region : regions )
        centers.push_back(
            useLowestBoundaryCenter ? toothCenterLowestBoundary( scan, occlusal, region )
                                    : toothCenterBBoxImpl( scan, region ) );
    return centers;
}

// ======== ordering along the arch ========
// Everything here is decided in the occlusal plane: the heights of the centers (which differ between the
// two center modes and between the teeth) must not affect the walking order.

// unit direction from the arch centroid toward the front teeth, in the occlusal plane
MR::Vector3f archFacialImpl( const std::vector<MR::Vector3f>& centers, const MR::Vector3f& occlusal )
{
    MR::Vector3f origin;
    for ( const auto& p : centers )
        origin += p;
    origin /= float( centers.size() );

    MR::Vector3f facial;
    for ( const auto& p : centers )
        facial += normalComponentOfTo( p - origin, occlusal ).normalized();
    return facial.normalized();
}

// centers ordered along the arch: the walk starts at the extreme back tooth on the patient's right and
// greedily continues to the nearest remaining center
std::vector<size_t> orderAlongArch(
    const std::vector<MR::Vector3f>& centers, const MR::Vector3f& occlusal, const MR::Vector3f& facial )
{
    std::vector<size_t> order;
    if ( centers.empty() )
        return order;
    order.reserve( centers.size() );

    const MR::Vector3f left = MR::cross( -facial, occlusal );
    size_t current = getTopIndex( left - facial, centers );

    MR::BitSet remaining( centers.size() );
    remaining.set( 0, centers.size(), true );
    for ( ;; )
    {
        order.push_back( current );
        remaining.set( current, false );
        if ( !remaining.count() )
            break;

        size_t nearest = 0;
        float minDistSq = FLT_MAX;
        for ( const auto& i : remaining )
        {
            const float distSq = normalComponentOfTo( centers[i] - centers[current], occlusal ).lengthSq();
            if ( distSq < minDistSq )
            {
                nearest = i;
                minDistSq = distSq;
            }
        }
        current = nearest;
    }
    return order;
}

// ======== the arch polyline ========

struct Arch
{
    std::vector<MR::Vector3f> points;
    std::vector<MR::Vector3f> normals; // per-point, unit, in the occlusal plane, outward (buccal side)
};

// Per-point outward normal = backward tangent x occlusal; the endpoints use one-sided differences, the
// rest central ones. smoothNeighbors / smoothSteps smooth the resulting normals (0 disables).
std::vector<MR::Vector3f> archNormals(
    const std::vector<MR::Vector3f>& arch, const MR::Vector3f& occlusal, int smoothNeighbors, int smoothSteps )
{
    std::vector<MR::Vector3f> normals;
    const size_t n = arch.size();
    if ( n < 2 )
        return normals;
    normals.reserve( n );

    const auto normalAt = [&occlusal]( const MR::Vector3f& prev, const MR::Vector3f& next )
    {
        return MR::cross( ( prev - next ).normalized(), occlusal ).normalized();
    };
    normals.push_back( normalAt( arch[0], arch[1] ) );
    for ( size_t i = 1; i + 1 < n; ++i )
        normals.push_back( normalAt( arch[i - 1], arch[i + 1] ) );
    normals.push_back( normalAt( arch[n - 2], arch[n - 1] ) );

    if ( smoothNeighbors || smoothSteps )
    {
        smoothContour( normals, smoothNeighbors, smoothSteps, false );
        for ( auto& normal : normals )
            normal = normal.normalized();
    }
    return normals;
}

// Averages the center heights (along occlusal) over the arch neighbors, moving a center only down
// (against occlusal): a tooth sticking above its neighbors is pulled to the averaged height, a low one
// stays put. The centers must already be ordered along the arch; occlusal must be unit.
void lowerCentersToNeighborsHeight( std::vector<MR::Vector3f>& centers, const MR::Vector3f& occlusal )
{
    const size_t n = centers.size();
    if ( n < 2 )
        return;
    std::vector<float> heights( n );
    for ( size_t i = 0; i < n; ++i )
        heights[i] = MR::dot( centers[i], occlusal );
    for ( size_t i = 0; i < n; ++i )
    {
        const float prev = heights[i > 0 ? i - 1 : i];
        const float next = heights[i + 1 < n ? i + 1 : i];
        const float average = ( prev + heights[i] + next ) / 3.f;
        if ( average < heights[i] )
            centers[i] += ( average - heights[i] ) * occlusal;
    }
}

void extendArch( std::vector<MR::Vector3f>& points, const CylinderBuilderInput::Params& params )
{
    float targetMinimumLength = params.archMinLength;

    if ( targetMinimumLength <= 0.f )
    {
        return;
    }
    float length = 0.f;
    size_t initNum = points.size();
    if ( initNum < 2 )
    {
        return;
    }
    size_t last_num = initNum - 1;
    bool closed = points[0] == points[last_num];
    if ( closed )
    {
        // not supported
        return;
    }
    for ( size_t i = 1; i < initNum; i++ )
    {
        length += ( points[i - 1] - points[i] ).length();
    }

    Logs::info( "Length = {}", length );

    // Very stupid way is good for now
    auto dir0 = ( points[0] - points[1] ).normalized();
    auto dir1 = ( points.back() - points[last_num - 1] ).normalized();

    float halfAddon = params.antifacialOffset;
    if ( 2.f * halfAddon < targetMinimumLength - length )
    {
        halfAddon = 0.5f * ( targetMinimumLength - length );
    }
    points.insert( points.begin(), points[0] + halfAddon * dir0 );
    points.push_back( points.back() + halfAddon * dir1 );
}

// the ordered tooth centers extended past both ends, densified and smoothed, with the outward normals
Arch buildArch(
    const MR::Mesh& scan, const MR::Vector3f& occlusal, const std::vector<MR::FaceBitSet>& regions,
    const CylinderBuilderInput::Params& params )
{
    const std::vector<MR::Vector3f> centers = toothCenters( scan, occlusal, regions, params.useLowestBoundaryCenter );
    const MR::Vector3f facial = archFacialImpl( centers, occlusal );
    const std::vector<size_t> order = orderAlongArch( centers, occlusal, facial );

    std::vector<MR::Vector3f> ordered;
    ordered.reserve( order.size() );
    for ( const size_t i : order )
        ordered.push_back( centers[i] );

    lowerCentersToNeighborsHeight( ordered, occlusal );

    Arch arch;
    arch.points = ordered;

    size_t targetPointsNum = 2 * arch.points.size() - 1;
    resampleLine( arch.points, targetPointsNum );

    extendArch( arch.points, params );
    smoothContour( arch.points, 1, 1, false );

    arch.normals = archNormals( arch.points, occlusal, params.normalsSmoothNeighbors, params.normalsSmoothSteps );
    return arch;
}

// ======== guidelines and cross-section frames ========

struct Guides
{
    std::vector<MR::Vector3f> internal; // lingual side
    std::vector<MR::Vector3f> external; // buccal side
};

// two lines running along the arch, offset by guideRadius to either side and densified to xRes points;
// each index-aligned pair (internal[i], external[i]) is a diameter of one cross-section circle
Guides buildGuides( const Arch& arch, const CylinderBuilderInput::Params& params )
{
    Guides guides;
    guides.internal.reserve( arch.points.size() );
    guides.external.reserve( arch.points.size() );
    for ( size_t i = 0; i < arch.points.size(); ++i )
    {
        const auto offset = params.guideRadius * arch.normals[i];
        guides.external.push_back( arch.points[i] + offset );
        guides.internal.push_back( arch.points[i] - offset );
    }

    resampleLine( guides.external, params.xRes );
    resampleLine( guides.internal, params.xRes );
    return guides;
}

// Local orthonormal frame of one cross-section circle (see README for the theta convention):
// external[i] = center + radius*u, internal[i] = center - radius*u; a point at angle theta is
// center + radius*( v*cos(theta) - u*sin(theta) ), so theta=0 is the roots side (+v).
struct Frame
{
    MR::Vector3f center;
    MR::Vector3f u; // unit, external direction
    MR::Vector3f v; // unit, toward roots (theta = 0)
    float radius = 0.f;
};

std::vector<Frame> buildFrames( const Guides& guides, const MR::Vector3f& occlusal, bool sectionPerpToOcclusal )
{
    const size_t n = guides.internal.size();
    std::vector<Frame> frames( n );
    if ( n == 0 || guides.external.size() != n )
        return frames;

    std::vector<MR::Vector3f> centers( n );
    for ( size_t i = 0; i < n; ++i )
        centers[i] = 0.5f * ( guides.internal[i] + guides.external[i] );

    const MR::Vector3f rootDir = -occlusal;
    for ( size_t i = 0; i < n; ++i )
    {
        MR::Vector3f u = guides.external[i] - guides.internal[i];
        const float radius = 0.5f * u.length();
        u = u.normalized();

        MR::Vector3f v;
        if ( sectionPerpToOcclusal )
        {
            v = normalComponentOfTo( occlusal, u ).normalized();
        }
        else
        {
            MR::Vector3f tangent;
            if ( n < 2 )
                tangent = rootDir;
            else if ( i == 0 )
                tangent = centers[1] - centers[0];
            else if ( i + 1 == n )
                tangent = centers[i] - centers[i - 1];
            else
                tangent = centers[i + 1] - centers[i - 1];
            v = MR::cross( tangent.normalized(), u ).normalized();
        }
        if ( MR::dot( v, rootDir ) < 0.f )
            v = -v;

        frames[i] = { centers[i], u, v, radius };
    }
    return frames;
}

MR::Vector3f ringDir( const Frame& f, float theta )
{
    return f.v * std::cos( theta ) - f.u * std::sin( theta );
}

// ======== the tube mesh and the unwrap image ========

MR::Mesh buildTube( const std::vector<Frame>& frames, int phiRes )
{
    const size_t n = frames.size();
    if ( n < 2 || phiRes < 3 )
        return {};

    MR::VertCoords points;
    points.reserve( n * size_t( phiRes ) );
    for ( size_t i = 0; i < n; ++i )
        for ( int j = 0; j < phiRes; ++j )
        {
            const float theta = 2.f * MR::PI_F * float( j ) / float( phiRes );
            points.push_back( frames[i].center + frames[i].radius * ringDir( frames[i], theta ) );
        }

    const auto vid = [phiRes]( size_t i, int j )
    {
        return MR::VertId( int( i ) * phiRes + j );
    };

    MR::Triangulation t;
    t.reserve( 2 * ( n - 1 ) * size_t( phiRes ) );
    for ( size_t i = 0; i + 1 < n; ++i )
        for ( int j = 0; j < phiRes; ++j )
        {
            const int jn = ( j + 1 ) % phiRes; // rings are closed loops
            t.push_back( { vid( i, j ), vid( i + 1, j ), vid( i + 1, jn ) } );
            t.push_back( { vid( i, j ), vid( i + 1, jn ), vid( i, jn ) } );
        }

    return MR::Mesh::fromTriangles( std::move( points ), t );
}

// Per-vertex discrete mean curvature smoothed by averaging with the 1-ring neighbors
// (raw discrete curvature is too noisy on scans)
MR::VertScalars smoothedVertexCurvature( const MR::Mesh& mesh )
{
    const auto& topology = mesh.topology;
    MR::VertScalars raw( mesh.points.size(), 0.f );
    MR::BitSetParallelFor(
        topology.getValidVerts(), [&]( MR::VertId v ) { raw[v] = mesh.discreteMeanCurvature( v ); } );

    MR::VertScalars smoothed( mesh.points.size(), 0.f );
    MR::BitSetParallelFor(
        topology.getValidVerts(),
        [&]( MR::VertId v )
        {
            float sum = raw[v];
            int count = 1;
            for ( auto e : orgRing( topology, v ) )
            {
                if ( const MR::VertId d = topology.dest( e ) )
                {
                    sum += raw[d];
                    ++count;
                }
            }
            smoothed[v] = sum / float( count );
        } );
    return smoothed;
}

MR::FaceBitSet selectTrianglesForImage(
    const MR::Mesh& scan, const std::vector<MR::FaceBitSet>& regions, const std::vector<Frame>& frames,
    const CylinderBuilderInput::Params& params )
{
    const size_t n = frames.size();

    // the phi rows cover [phiSkipDeg .. 360 - phiSkipDeg] inclusive (the roots-side sector around
    // theta = 0 is skipped), keeping all phiRes rows inside the remaining range
    const float phiSkip = degToRad( params.phiSkipDeg );
    const float phiRange = 2.f * MR::PI_F - 2.f * phiSkip;

    const int w = int( n );
    const int h = params.phiRes;

    MR::FaceBitSet hitFaces( scan.topology.getValidFaces().size() );
    for ( int x = 0; x < w; ++x )
    {
        const Frame& f = frames[x];
        for ( int y = 0; y < h; ++y )
        {
            const float theta = phiSkip + phiRange * float( y ) / float( std::max( h - 1, 1 ) );
            const MR::Vector3f outDir = ringDir( f, theta ).normalized();
            const MR::Vector3f rayStart = f.center + params.rayStartDistance * outDir;
            const MR::Line3f ray( rayStart, -outDir );
            // a face is outer if it fronts the ray start
            const auto isOuterFace = [&]( MR::FaceId face )
            {
                return MR::dot( outDir, scan.normal( face ) ) >= 0.f;
            };

            MR::MeshIntersectionResult hit = MR::rayMeshIntersect( scan, ray, 0.f, params.maxRayDistance );
            if ( hit && params.useOuterScanPartOnly && !isOuterFace( hit.proj.face ) )
            {
                // the back-side first hit is transparent, take the closest outer one behind it
                hit = MR::rayMeshIntersect(
                    scan, ray, hit.distanceAlongLine, params.maxRayDistance, nullptr, true, isOuterFace );
            }
            if ( !hit )
                continue;
            hitFaces.set( hit.proj.face, true );
        }
    }

    MR::FaceBitSet teeth;
    for ( const auto& r : regions )
        teeth |= r;
    hitFaces |= teeth;
    if ( !hitFaces.any() )
        return scan.topology.getValidFaces(); // no information — no exclusions
    MR::expand( scan.topology, hitFaces, 3 );
    return MR::MeshComponents::getLargestComponent( { scan, &hitFaces } );
}

void buildImage(
    const MR::MeshPart& scanPart, const std::vector<Frame>& frames, const CylinderBuilderInput::Params& params,
    CylinderBuilderOutput& out )
{
    const MR::Mesh& scan = scanPart.mesh;
    const size_t n = frames.size();
    if ( n < 1 || params.phiRes < 1 )
        return;

    float maxRadius = 0.f;
    for ( const auto& f : frames )
        maxRadius = std::max( maxRadius, f.radius );
    const float whiteDist = std::max( maxRadius, params.rayStartDistance );

    // per-vertex curvature and normals, mixed into the green/blue channels by the barycentric
    // coordinates of every hit; both precomputes are optional and timed for profiling
    const auto secondsSince = []( std::chrono::steady_clock::time_point start )
    {
        return std::chrono::duration<float>( std::chrono::steady_clock::now() - start ).count();
    };
    MR::VertScalars curvature;
    if ( params.computeCurvature )
    {
        const auto start = std::chrono::steady_clock::now();
        curvature = smoothedVertexCurvature( scan );
        out.curvatureSeconds = secondsSince( start );
    }
    MR::VertNormals vertNormals;
    if ( params.computeCosine )
    {
        const auto start = std::chrono::steady_clock::now();
        vertNormals = MR::computePerVertNormals( scan );
        out.normalsSeconds = secondsSince( start );
    }

    // the phi rows cover [phiSkipDeg .. 360 - phiSkipDeg] inclusive (the roots-side sector around
    // theta = 0 is skipped), keeping all phiRes rows inside the remaining range
    const float phiSkip = degToRad( params.phiSkipDeg );
    const float phiRange = 2.f * MR::PI_F - 2.f * phiSkip;

    const int w = int( n );
    const int h = params.phiRes;
    const size_t pixelCount = size_t( w ) * size_t( h );

    out.image.resolution = { w, h };
    out.image.pixels.assign( pixelCount, MR::Color::black() );
    out.pixelFaces.resize( pixelCount ); // invalid FaceId by default

    for ( int x = 0; x < w; ++x )
    {
        const Frame& f = frames[x];
        for ( int y = 0; y < h; ++y )
        {
            const float theta = phiSkip + phiRange * float( y ) / float( std::max( h - 1, 1 ) );
            const MR::Vector3f outDir = ringDir( f, theta ).normalized();
            const MR::Vector3f rayStart = f.center + params.rayStartDistance * outDir;
            const MR::Line3f ray( rayStart, -outDir );
            // a face is outer if it fronts the ray start
            const auto isOuterFace = [&]( MR::FaceId face )
            {
                return MR::dot( outDir, scan.normal( face ) ) >= 0.f;
            };

            MR::MeshIntersectionResult hit = MR::rayMeshIntersect( scanPart, ray, 0.f, params.maxRayDistance );
            if ( hit && params.useOuterScanPartOnly && !isOuterFace( hit.proj.face ) )
            {
                hit = MR::rayMeshIntersect(
                    scanPart, ray, hit.distanceAlongLine, params.maxRayDistance, /*prec=*/nullptr,
                    /*closestIntersect=*/true, isOuterFace );
            }
            if ( !hit )
                continue;

            const MR::PixelId pid( x + y * w );
            float g = 0.f;
            if ( whiteDist > 0.f )
                g = ( params.maxRayDistance - hit.distanceAlongLine ) / whiteDist;
            const int gi = int( std::lround( std::clamp( g, 0.f, 1.f ) * 255.f ) );

            MR::VertId v0, v1, v2;
            if ( !curvature.empty() || !vertNormals.empty() )
                scan.topology.getLeftTriVerts( hit.mtp.e, v0, v1, v2 );

            // green: inverted signed mean curvature at the hit point (flat = mid-gray, convex darker,
            // concave/fissures lighter), interpolated from the vertices of the hit triangle
            int ki = 0;
            if ( !curvature.empty() )
            {
                const float k = hit.mtp.bary.interpolate( curvature[v0], curvature[v1], curvature[v2] );
                const float kNorm = params.curvatureRange > 0.f ? k / params.curvatureRange : 0.f;
                ki = int( std::lround( std::clamp( 0.5f - 0.5f * kNorm, 0.f, 1.f ) * 255.f ) );
            }

            // blue: inverted cosine of the angle between the surface anti-normal and the ray, i.e. how
            // tangentially the ray hits the surface (0 = head-on, 1 = grazing); the interpolated normal
            // fronts the ray start, so the cosine is non-negative up to interpolation noise
            int ci = 0;
            if ( !vertNormals.empty() )
            {
                const MR::Vector3f normal =
                    hit.mtp.bary.interpolate( vertNormals[v0], vertNormals[v1], vertNormals[v2] ).normalized();
                const float cos = std::clamp( MR::dot( outDir, normal ), 0.f, 1.f );
                ci = int( std::lround( ( 1.f - cos ) * 255.f ) );
            }

            out.image.pixels[int( pid )] = MR::Color( gi, ki, ci );
            out.pixelFaces[pid] = hit.proj.face;
        }
    }
}

} // namespace

MR::Vector3f toothCenterBBox( const MR::Mesh& scan, const MR::FaceBitSet& region )
{
    return toothCenterBBoxImpl( scan, region );
}

MR::Vector3f archFacial( const std::vector<MR::Vector3f>& centers, const MR::Vector3f& occlusal )
{
    return archFacialImpl( centers, occlusal );
}

std::vector<size_t> orderClockwise(
    const MR::Mesh& scan, const MR::Vector3f& occlusal, const std::vector<MR::FaceBitSet>& regions )
{
    if ( regions.empty() )
        return {};
    std::vector<MR::Vector3f> centers;
    centers.reserve( regions.size() );
    for ( const auto& region : regions )
        centers.push_back( toothCenterBBox( scan, region ) );
    return orderAlongArch( centers, occlusal, archFacial( centers, occlusal ) );
}

CylinderBuilderOutput build( const CylinderBuilderInput& input )
{
    CylinderBuilderOutput res;
    if ( input.regions.empty() )
        return res;

    Arch arch = buildArch( input.scan, input.occlusal, input.regions, input.params );
    if ( arch.normals.empty() )
        return {};

    // lift the finished arch along the occlusal direction: an equal shift of every point keeps the
    // normals valid
    for ( auto& p : arch.points )
        p += input.params.occlusalShift * input.occlusal;

    Guides guides = buildGuides( arch, input.params );
    const std::vector<Frame> frames = buildFrames( guides, input.occlusal, input.params.sectionPerpToOcclusal );

    if ( input.params.buildTube )
        res.tube = buildTube( frames, input.params.phiRes );
    // Calc front faces to remove islands
    auto frontFaces = selectTrianglesForImage( input.scan, input.regions, frames, input.params );
    buildImage( { input.scan, &frontFaces }, frames, input.params, res );
    res.frontFaces = std::move( frontFaces );

    res.arch = std::move( arch.points );
    res.guideInternal = std::move( guides.internal );
    res.guideExternal = std::move( guides.external );
    return res;
}

} // namespace CylinderImageBuilder
