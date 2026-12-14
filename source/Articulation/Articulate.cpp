#include <Articulation/Articulate.h>

#include <Articulation/Pose.h>
#include <Articulation/Raster.h>
#include <MRMesh/MREdgePaths.h>
#include <MRMesh/MRMesh.h>
#include <MRMesh/MRPartMapping.h>
#include <MRMesh/MRMeshPart.h>
#include <MRMesh/MRVector.h>

namespace Articulation
{

namespace
{

// The surface one jaw touches with: the faces of its teeth the picture draws - those the rays meet head
// on or from behind, `axis` being the rays in the mesh's own coordinates - grown by the margin, kept on
// the teeth, and cut out into a mesh of its own. Empty when the teeth show no such face at all
MR::Mesh contactSurface( const MR::MeshPart& teeth, const MR::Vector3f& axis, bool towardsRays, float marginMm )
{
    MR::FaceBitSet faces = facingFaces( teeth, axis, towardsRays );
    if ( marginMm > 0.f && faces.any() )
    {
        MR::dilateRegion( teeth.mesh, faces, marginMm );
        if ( teeth.region )
            faces &= *teeth.region; // the margin runs over the teeth, never onto the gum
    }
    MR::Mesh surface;
    if ( faces.any() )
        surface.addMeshPart( { teeth.mesh, &faces }, MR::PartMapping{} );
    return surface;
}

} // namespace

SettleResult settlePair(
    const MR::MeshPart& lowerTeeth, const MR::MeshPart& upperTeeth, const MR::AffineXf3f& before,
    const MR::Vector3f& lowerOcclusal, const MR::Vector3f& upperOcclusal, const SettleParams& params )
{
    SettleResult result;
    result.down = ( before.A * upperOcclusal ).normalized();

    // the rays of the picture run against the lower jaw's occlusal direction; in the upper mesh's own
    // coordinates that direction is turned back by where the upper stands
    const MR::Vector3f rays = -lowerOcclusal.normalized();
    const MR::Mesh lower = contactSurface( lowerTeeth, rays, true, params.marginMm );
    const MR::Mesh upper = contactSurface( upperTeeth, before.A.inverse() * rays, false, params.marginMm );
    result.lowerFaces = lower.topology.numValidFaces();
    result.upperFaces = upper.topology.numValidFaces();
    if ( result.lowerFaces == 0 || result.upperFaces == 0 )
    {
        result.skipped = std::string( result.lowerFaces == 0 ? "the lower" : "the upper" )
            + " teeth show no chewing surface to the picture's rays, so there is nothing to settle with";
        return result;
    }

    Geometry::CollisionSimulatorParams simulator = params.simulator;
    simulator.down = result.down;
    const Geometry::CollisionSimulatorResult settled = Geometry::simulateCollision( lower, upper, &before, simulator );
    result.xf = settled.xf * before.inverse();
    result.steps = settled.steps;
    result.atRest = settled.atRest;
    result.contacts = settled.contact.contacts;
    result.seconds = settled.seconds;
    return result;
}

MR::Expected<ArticulateResult> articulate(
    const JawInput& lower, const JawInput& upper, const ArticulateParams& params )
{
    if ( lower.segments.empty() )
        return MR::unexpected( "lower jaw: no teeth were found on it, so there is nothing to articulate" );
    if ( upper.segments.empty() )
        return MR::unexpected( "upper jaw: no teeth were found on it, so there is nothing to articulate" );

    ArticulateResult result;
    Timings& timings = result.timings;

    {
        StageTimer timer( timings, "jaw frames" );
        auto lowerFrame = estimateJawFrame( lower.scan, lower.segments, lower.occlusal0 );
        if ( !lowerFrame )
            return MR::unexpected( "lower jaw: " + lowerFrame.error() );
        auto upperFrame = estimateJawFrame( upper.scan, upper.segments, upper.occlusal0 );
        if ( !upperFrame )
            return MR::unexpected( "upper jaw: " + upperFrame.error() );
        result.lower = *lowerFrame;
        result.upper = *upperFrame;
    }

    result.lowerFaces = unite( lower.segments );
    result.upperFaces = unite( upper.segments );
    const MR::MeshPart lowerTeeth{ lower.scan, &result.lowerFaces };
    const MR::MeshPart upperTeeth{ upper.scan, &result.upperFaces };

    {
        StageTimer timer( timings, "align" );
        result.alignment = alignUpperToLower( lowerTeeth, result.lower, upperTeeth, result.upper );
    }

    // the tooth numbers of the red channel. Local to this call: only the picture reads them
    const MR::Vector<int, MR::FaceId> lowerIds = toothIds( lower.scan, lower.segments );
    const MR::Vector<int, MR::FaceId> upperIds = toothIds( upper.scan, upper.segments );

    // the alignment rides in upperXf rather than being baked into the points - the answer has to come
    // back out in the coordinates the meshes arrived in, so nothing here may move them
    const PairInput pair{ .lowerTeeth = lowerTeeth,
                          .upperTeeth = upperTeeth,
                          .upperXf = result.alignment,
                          .occlusal = result.lower.occlusal,
                          .facial = result.lower.facial,
                          .seat = result.lower.plane.project( MR::Vector3f() ),
                          .lowerToothIds = &lowerIds,
                          .upperToothIds = &upperIds };
    result.rotationCenter = canvasCenter( pair, params.canvas );
    {
        StageTimer timer( timings, "draw" );
        result.picture = renderPair( pair, params.canvas );
    }
    if ( result.picture.lowerPixels == 0 || result.picture.upperPixels == 0 )
        return MR::unexpected( "one of the two jaws drew nothing: the pair did not come together at all, "
                               "so there is nothing for the network to look at" );

    if ( !params.asksNoNetwork() )
    {
        StageTimer timer( timings, "articulation network" );
        auto png = encodeRgbPng( result.picture.raster );
        if ( !png )
            return MR::unexpected( png.error() );
        // no answer is the network's failure, not this call's: the picture and the alignment are complete
        // and are exactly what the caller needs to look into it with
        auto prediction = Io::runArticulationImage( *png, params.aiUrl, &result.exchange );
        if ( prediction )
            result.prediction = *prediction;
        else
            result.networkError = prediction.error();
    }

    // The network corrects the pair as the picture shows it, and speaks the frame the picture is drawn
    // in - the lower jaw's own, its origin in the middle of the picture. Its answer is a motion of that
    // frame, and has to be taken back out into the world before it can move a mesh. The alignment is
    // what put the pair where the picture shows it
    const MR::AffineXf3f correction = result.prediction
        ? inWorld( toXf( { result.prediction->rotation, result.prediction->translation } ),
              result.picture.localFromWorld )
        : MR::AffineXf3f();
    result.answer = correction * result.alignment;

    // the settling, on top of everything the network did. Not when the network was asked and failed: the
    // task is failing on that, and a settled alignment must not be mistaken for an answer
    if ( params.settle && result.networkError.empty() )
    {
        StageTimer timer( timings, "settle" );
        result.settle = settlePair( lowerTeeth, upperTeeth, result.answer, result.lower.occlusal,
            result.upper.occlusal, params.settleParams );
        result.answer = result.settle->xf * result.answer;
    }
    return result;
}

} // namespace Articulation
