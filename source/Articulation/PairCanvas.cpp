#include <Articulation/PairCanvas.h>

#include <Articulation/Segments.h>

#include <MRMesh/MRBox.h>
#include <MRMesh/MRDistanceMap.h>
#include <MRMesh/MRDistanceMapParams.h>
#include <MRMesh/MRMatrix3.h>
#include <MRMesh/MRMesh.h>
#include <MRMesh/MRMeshTriPoint.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace Articulation
{
namespace
{

int levelCountOf( const CanvasParams& params )
{
    const float step = std::max( params.depthStepMm, 1e-6f );
    const int wanted = int( params.depthRangeMm / step ) + 1;
    if ( wanted >= params.maxLevel() )
        return params.maxLevel(); // the channel is coarser than the step asked for; it wins
    int count = 2;
    while ( 2 * count <= wanted )
        count *= 2;
    return count;
}

// The rays start at the plane and travel away from the camera, so the canvas z is the occlusal
// direction reversed. The rows of the rotation are the canvas axes in world coordinates, which is what
// MeshToDistanceMapParams reads out of the transform it is handed.
MR::Matrix3f canvasRotation( const MR::Vector3f& occlusal, const MR::Vector3f& facial )
{
    const MR::Vector3f z = -occlusal.normalized();
    const MR::Vector3f y = ( facial - MR::dot( facial, z ) * z ).normalized();
    return { MR::cross( y, z ), y, z };
}


// The lower jaw alone fixes the frame: it never moves, and at inference it is the only jaw whose place
// is known. Its teeth are centred in the picture, and the rays start from a plane parallel to its own
// occlusal plane, `planeHeadroomMm` above it. Above the plane, not above the topmost point: the plane is
// a fit through all the cusps and holds still, while one stray spike would drag the whole scale with it.
MR::AffineXf3f frameOf( const PairInput& pair, const CanvasParams& params )
{
    const MR::Matrix3f rotation = canvasRotation( pair.occlusal, pair.facial );
    const MR::AffineXf3f rotationOnly( rotation, MR::Vector3f() );
    const MR::Box3f box = pair.lowerTeeth.mesh.computeBoundingBox( pair.lowerTeeth.region, &rotationOnly );

    const float width = float( params.resolution.x ) * params.mmPerPixel;
    const float height = float( params.resolution.y ) * params.mmPerPixel;
    return { rotation, { 0.5f * width - box.center().x, 0.5f * height - box.center().y,
                         params.planeHeadroomMm - rotationOnly( pair.seat ).z } };
}

// the projection of one jaw, its mesh left where it is: the canvas frame is expressed in the mesh's own
// coordinates instead, which is rigid and so keeps the distances in canvas millimetres
MR::DistanceMap jawDistanceMap(
    const MR::MeshPart& teeth, const MR::AffineXf3f& canvasFromMesh, const CanvasParams& params,
    std::vector<MR::MeshTriPoint>* samples = nullptr )
{
    const MR::AffineXf3f canvasInMesh( canvasFromMesh.A, canvasFromMesh.inverse().b );
    const MR::MeshToDistanceMapParams dmParams(
        canvasInMesh, MR::Vector2f( params.mmPerPixel, params.mmPerPixel ), params.resolution );
    return MR::computeDistanceMap( teeth, dmParams, {}, samples );
}

// the two face sets the picture is made of, and the only ones it is ever made of: the lower jaw's
// chewing surface, which the rays meet head on, and the upper jaw's, which they meet from behind
MR::FaceBitSet lowerFacing( const PairInput& pair, const MR::AffineXf3f& canvasFromWorld )
{
    return facingFaces( pair.lowerTeeth, canvasFromWorld.A.z, true );
}

MR::FaceBitSet upperFacing( const PairInput& pair, const MR::AffineXf3f& canvasFromUpperMesh )
{
    return facingFaces( pair.upperTeeth, canvasFromUpperMesh.A.z, false );
}

// 0 is kept for "no surface here", so the depth window spans the levels left. Brighter is nearer. The
// depth is rounded to levelCount() steps and each step is worth levelStride() in value, so the picture
// runs the whole way from 1 to maxLevel while the bits under a step stay zero. The window is cut here
// rather than by MeshToDistanceMapParams::setDistanceLimits: that one keeps the pixels *outside* its
// range and drops the ones inside it, the opposite of what its comment promises.
void writeChannel(
    const MR::DistanceMap& map, Raster::Channel channel, const CanvasParams& params, PairImage& out,
    size_t& drawn )
{
    const int maxLevel = params.maxLevel();
    const int steps = params.levelCount() - 1;
    const int stride = params.levelStride();
    for ( size_t i = 0; i < out.raster.samples.size() / 3; ++i )
    {
        const auto distance = map.get( i );
        if ( !distance )
            continue;
        // a surface in front of the plane means the headroom is too small; it is dropped rather than
        // folded back in, so that the report says so
        if ( *distance < 0.f || *distance > params.depthRangeMm )
        {
            ++out.clippedPixels;
            continue;
        }
        out.minDepthMm = std::min( out.minDepthMm, *distance );
        out.maxDepthMm = std::max( out.maxDepthMm, *distance );
        const int step = int( std::lround( *distance / params.depthRangeMm * steps ) );
        out.raster.at( i, channel ) = uint16_t( maxLevel - step * stride );
        ++drawn;
    }
}

// The red channel says which two teeth a pixel came from: the upper one's FDI times a thousand plus the
// lower one's times ten, so 26 against 36 reads 26360 and either alone reads 26000 or 360. It rides on
// the depth channel already written - a pixel that got no depth gets no number - and it needs 16 bits:
// the largest code is 28480 - the upper quadrants are 1 and 2, so the thousands never pass 28 - which
// does not fit in a byte, so at 8 bits the channel is left empty.
//
// The scales are what they are so that the codes reach across the channel rather than huddling at its
// bottom. A viewer showing a 16 bit channel as 8 takes the high byte, and 4848 of 65535 collapsed all
// 289 pairs into seven shades; 28480 leaves 45 of them.
void writeToothIds(
    const std::vector<MR::MeshTriPoint>& samples, const MR::MeshTopology& topology,
    const MR::Vector<int, MR::FaceId>* ids, Raster::Channel depthChannel, int scale, Raster& raster )
{
    if ( !ids || raster.bitsPerChannel != 16 )
        return;
    const size_t pixels = raster.samples.size() / 3;
    for ( size_t i = 0; i < pixels && i < samples.size(); ++i )
    {
        if ( raster.at( i, depthChannel ) == 0 )
            continue;
        const MR::FaceId face = topology.left( samples[i].e );
        if ( !face || face >= ids->endId() )
            continue;
        raster.at( i, Raster::Red ) = uint16_t( raster.at( i, Raster::Red ) + scale * ( *ids )[face] );
    }
}

} // namespace

int CanvasParams::levelCount() const
{
    return levelCountOf( *this );
}

float pushOutDistance( const PairInput& pair, const CanvasParams& params )
{
    const MR::AffineXf3f canvasFromWorld = frameOf( pair, params );
    const MR::AffineXf3f canvasFromUpperMesh = canvasFromWorld * pair.upperXf;

    const MR::FaceBitSet lower = lowerFacing( pair, canvasFromWorld );
    const MR::FaceBitSet upper = upperFacing( pair, canvasFromUpperMesh );
    const MR::DistanceMap below = jawDistanceMap( { pair.lowerTeeth.mesh, &lower }, canvasFromWorld, params );
    const MR::DistanceMap above = jawDistanceMap( { pair.upperTeeth.mesh, &upper }, canvasFromUpperMesh, params );

    // Depth grows away from the camera, so the upper jaw is through the lower one wherever it measures
    // deeper. The worst pixel decides, and one lift settles it - a pair that then touches in one place
    // only stays that way, which is all this primitive version promises.
    // The answer is signed on purpose: a negative one is not "nothing to do" but the clearance the pair
    // was left hanging by, which is worth knowing and costs nothing to report.
    float overlap = -std::numeric_limits<float>::max();
    const size_t count = std::min( below.numPoints(), above.numPoints() );
    for ( size_t i = 0; i < count; ++i )
    {
        const auto lowerDepth = below.get( i );
        const auto upperDepth = above.get( i );
        if ( lowerDepth && upperDepth )
            overlap = std::max( overlap, *upperDepth - *lowerDepth );
    }
    return overlap == -std::numeric_limits<float>::max() ? 0.f : overlap;
}

MR::Vector3f canvasOriginMm( const CanvasParams& params )
{
    // frameOf puts the fitted occlusal plane exactly planeHeadroomMm below the ray plane, so that is the
    // depth of the point in the middle of the picture that lies on it
    return { 0.5f * float( params.resolution.x ) * params.mmPerPixel,
             0.5f * float( params.resolution.y ) * params.mmPerPixel, params.planeHeadroomMm };
}

MR::Vector3f canvasCenter( const PairInput& pair, const CanvasParams& params )
{
    return frameOf( pair, params ).inverse()( canvasOriginMm( params ) );
}

// world -> the lower jaw's frame: the canvas, with its origin moved to the middle of the picture
static MR::AffineXf3f localFrameOf( const MR::AffineXf3f& canvasFromWorld, const CanvasParams& params )
{
    return { canvasFromWorld.A, canvasFromWorld.b - canvasOriginMm( params ) };
}

PairImage renderPair( const PairInput& pair, const CanvasParams& params )
{
    PairImage result;
    result.raster = Raster( params.resolution, params.bitsPerChannel );

    result.canvasFromWorld = frameOf( pair, params );
    result.localFromWorld = localFrameOf( result.canvasFromWorld, params );

    const MR::AffineXf3f canvasFromUpperMesh = result.canvasFromWorld * pair.upperXf;
    const MR::FaceBitSet lower = lowerFacing( pair, result.canvasFromWorld );
    const MR::FaceBitSet upper = upperFacing( pair, canvasFromUpperMesh );

    std::vector<MR::MeshTriPoint> lowerSamples;
    std::vector<MR::MeshTriPoint> upperSamples;
    const MR::DistanceMap lowerMap = jawDistanceMap(
        { pair.lowerTeeth.mesh, &lower }, result.canvasFromWorld, params, &lowerSamples );
    const MR::DistanceMap upperMap =
        jawDistanceMap( { pair.upperTeeth.mesh, &upper }, canvasFromUpperMesh, params, &upperSamples );

    result.minDepthMm = params.depthRangeMm;
    writeChannel( lowerMap, Raster::Green, params, result, result.lowerPixels );
    writeChannel( upperMap, Raster::Blue, params, result, result.upperPixels );
    if ( result.lowerPixels == 0 && result.upperPixels == 0 )
        result.minDepthMm = 0.f;

    writeToothIds( lowerSamples, pair.lowerTeeth.mesh.topology, pair.lowerToothIds, Raster::Green, 10,
        result.raster );
    writeToothIds( upperSamples, pair.upperTeeth.mesh.topology, pair.upperToothIds, Raster::Blue, 1000,
        result.raster );

    return result;
}

} // namespace Articulation
