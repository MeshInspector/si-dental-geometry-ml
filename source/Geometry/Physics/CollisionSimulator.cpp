#include "Geometry/Physics/CollisionSimulator.h"

#include <MRMesh/MRMesh.h>
#include <MRMesh/MRLine.h>
#include <MRMesh/MRMeshCollide.h>
#include <MRMesh/MRMeshIntersect.h>
#include <MRMesh/MRMeshMeshDistance.h>
#include <MRMesh/MRMeshProject.h>
#include <MRMesh/MRParallelFor.h>
#include <MRMesh/MRRegionBoundary.h>

#include <algorithm>
#include <cassert>
#include <chrono>

namespace Geometry
{

// What the contact needs of one surface, worked out once: the vertices it is tested at, and the share of
// the area each of them stands for, so that the force over a patch is a matter of the patch and not of
// how finely it happens to be meshed
struct ContactSurface
{
    MR::MeshPart part;
    std::vector<MR::VertId> verts;
    MR::Vector<float, MR::VertId> area; // a third of every face around the vertex, mm^2

    explicit ContactSurface( const MR::MeshPart& p ) : part( p )
    {
        const MR::Mesh& mesh = part.mesh;
        area.resize( mesh.topology.vertSize(), 0.f );
        for ( MR::FaceId f : mesh.topology.getFaceIds( part.region ) )
        {
            const float share = mesh.area( f ) / 3.f;
            MR::VertId vs[3];
            mesh.topology.getTriVerts( f, vs );
            for ( MR::VertId v : vs )
                area[v] += share;
        }

        MR::VertBitSet store;
        const MR::VertBitSet& vertSet = getIncidentVerts( mesh.topology, part.region, store );
        verts.reserve( vertSet.count() );
        for ( MR::VertId v : vertSet )
            verts.push_back( v );
        mesh.getAABBTree(); // built once here rather than under a lock inside the first parallel step
    }
};

namespace
{

using Clock = std::chrono::steady_clock;

float secondsSince( Clock::time_point start )
{
    return std::chrono::duration<float>( Clock::now() - start ).count();
}

// one vertex found inside the other surface, and what it takes to push the body out at it
struct Hit
{
    bool found = false;
    MR::Vector3f point; // where the force acts
    MR::Vector3f push;  // unit: the way the body has to move to free this point
    float depth = 0.f;  // mm
    float area = 0.f;   // mm^2 the vertex stands for
};

// Where a point ends up relative to a surface: inside, and then the way out. `toSurface` maps the point
// into the surface's own coordinates, `fromSurface` takes directions back; `limitSq` bounds the search.
// The way out is towards the closest point of the surface - the pseudonormal there only when the point
// sits exactly on it
bool findPenetration(
    const MR::Vector3f& point, const MR::AffineXf3f& toSurface, const MR::Matrix3f& fromSurface,
    const MR::MeshPart& surface, float limitSq, float& depth, MR::Vector3f& wayOut )
{
    const MR::Vector3f local = toSurface( point );
    const auto signedDist = findSignedDistance( local, surface, limitSq );
    if ( !signedDist || signedDist->dist >= 0.f )
        return false;
    depth = -signedDist->dist;
    MR::Vector3f dir = signedDist->proj.point - local;
    if ( dir.lengthSq() < 1e-12f )
        dir = surface.mesh.pseudonormal( signedDist->mtp, surface.region );
    wayOut = ( fromSurface * dir ).normalized();
    return true;
}

// The collider: the pairs of triangles that cut each other, the body pushed at every cut obstacle
// triangle along its normal. Everything in the obstacle's coordinates, `bodyXf` being where the body is
ContactStats colliderForces(
    const MR::MeshPart& body, const MR::AffineXf3f& bodyXf, const MR::MeshPart& obstacle,
    const ContactParams& params, std::vector<Force>& out )
{
    auto [obstacleFaces, bodyFaces] = findCollidingTriangleBitsets( obstacle, body, &bodyXf );

    ContactStats stats;
    const MR::Mesh& mesh = obstacle.mesh;
    for ( MR::FaceId f : obstacleFaces )
    {
        // half the directed double area is the area times the normal - out of the obstacle, which is the
        // way the body has to go
        const MR::Vector3f force = params.forceCoeff * 0.5f * mesh.dirDblArea( f );
        out.push_back( { force, mesh.triCenter( f ) } );
        ++stats.contacts;
        stats.totalForce += force.length();
    }
    stats.obstacleFaces = std::move( obstacleFaces );
    stats.bodyFaces = std::move( bodyFaces );
    return stats;
}

// The penalty: every vertex inside the other surface pushed out along the shortest way, by its depth
ContactStats penaltyForces(
    const ContactSurface& body, const RigidBodyState& state, const MR::AffineXf3f& bodyXf,
    const ContactSurface& obstacle, const ContactParams& params, std::vector<Force>& out )
{
    const MR::AffineXf3f toBody = bodyXf.inverse();
    const MR::AffineXf3f identity;
    const float limitSq = params.maxDistanceMm * params.maxDistanceMm;

    // the body's vertices against the obstacle: the way out is out of the obstacle
    std::vector<Hit> bodyHits( body.verts.size() );
    MR::ParallelFor( size_t( 0 ), body.verts.size(), [&]( size_t i )
    {
        const MR::VertId v = body.verts[i];
        const MR::Vector3f point = bodyXf( body.part.mesh.points[v] );
        Hit& hit = bodyHits[i];
        if ( !findPenetration( point, identity, identity.A, obstacle.part, limitSq, hit.depth, hit.push ) )
            return;
        hit.found = true;
        hit.point = point;
        hit.area = body.area[v];
    } );

    // the obstacle's vertices against the body: the way out of the body is the way the point would have
    // to go, so the body itself has to go the opposite way
    std::vector<Hit> obstacleHits;
    if ( params.bothWays )
    {
        obstacleHits.resize( obstacle.verts.size() );
        MR::ParallelFor( size_t( 0 ), obstacle.verts.size(), [&]( size_t i )
        {
            const MR::VertId v = obstacle.verts[i];
            const MR::Vector3f point = obstacle.part.mesh.points[v];
            Hit& hit = obstacleHits[i];
            MR::Vector3f outOfBody;
            if ( !findPenetration( point, toBody, bodyXf.A, body.part, limitSq, hit.depth, outOfBody ) )
                return;
            hit.found = true;
            hit.point = point;
            hit.push = -outOfBody;
            hit.area = obstacle.area[v];
        } );
    }

    ContactStats stats;
    const auto addForce = [&]( const Hit& hit )
    {
        if ( !hit.found )
            return;
        // how fast the body's material at this point is moving into the contact; the obstacle stands still
        const MR::Vector3f velocity =
            state.linearVelocity + cross( state.angularVelocity, hit.point - state.position );
        const float approach = std::max( 0.f, -dot( velocity, hit.push ) );
        const float magnitude = hit.area * ( params.stiffness * hit.depth + params.damping * approach );
        out.push_back( { magnitude * hit.push, hit.point } );

        ++stats.contacts;
        stats.totalForce += magnitude;
        stats.maxPenetrationMm = std::max( stats.maxPenetrationMm, hit.depth );
    };
    for ( const Hit& hit : bodyHits )
        addForce( hit );
    for ( const Hit& hit : obstacleHits )
        addForce( hit );
    return stats;
}

// The farthest any vertex of one surface sits past the other along `axis`, found by rays: from every
// vertex of `from` along `dir` to the surface of `to`, the hit distance being how far past it the vertex
// is. Zero when no ray hits. `fromXf` puts the vertices of `from` into the coordinates of `to`
float farthestPast( const MR::MeshPart& from, const MR::AffineXf3f& fromXf, const MR::MeshPart& to, const MR::Vector3f& dir )
{
    MR::VertBitSet store;
    const MR::VertBitSet& vertSet = getIncidentVerts( from.mesh.topology, from.region, store );
    std::vector<MR::VertId> verts( begin( vertSet ), end( vertSet ) );
    std::vector<float> depth( verts.size(), 0.f );
    to.mesh.getAABBTree();
    MR::ParallelFor( size_t( 0 ), verts.size(), [&]( size_t i )
    {
        const MR::Vector3f p = fromXf( from.mesh.points[verts[i]] );
        if ( const auto hit = rayMeshIntersect( to, MR::Line3f( p, dir ) ) )
            depth[i] = hit.distanceAlongLine;
    } );
    return depth.empty() ? 0.f : *std::max_element( depth.begin(), depth.end() );
}

} // namespace

MR::Vector3f dropToTouch(
    const MR::MeshPart& body, const MR::AffineXf3f& bodyToObstacle, const MR::MeshPart& obstacle,
    const MR::Vector3f& down )
{
    const auto closest = findSignedDistance( obstacle, body, &bodyToObstacle );
    if ( !closest.a.valid() || !closest.b.valid() )
        return {};
    const MR::Vector3f axis = down.normalized();

    if ( closest.signedDist > 0.f )
    {
        // apart: the body is lowered (or raised) until its closest point stands level with the obstacle's.
        // Each point comes back in its own mesh's coordinates
        const MR::Vector3f onObstacle = closest.a.point;
        const MR::Vector3f onBody = bodyToObstacle( closest.b.point );
        return dot( onObstacle - onBody, axis ) * axis;
    }

    // Through each other: the closest points sit on the line of intersection and say nothing about how
    // deep, so the depth is measured by rays along the axis instead - the body's vertices up against
    // `down` to the obstacle, the obstacle's down along it to the body - and the body rises by the worst
    // of them. On two chewing surfaces that is exactly the lift that frees the pair: a body vertex under
    // the lower surface meets it on the way up, one above it meets nothing. A pair that was interdigitating
    // a little is lifted to a touch too, and the run then sinks it back as far as the contact lets it
    const MR::AffineXf3f obstacleToBody = bodyToObstacle.inverse();
    const float lift = std::max(
        farthestPast( body, bodyToObstacle, obstacle, -axis ),
        farthestPast( obstacle, obstacleToBody, body, obstacleToBody.A * axis ) );
    return -lift * axis;
}

CollisionSimulator::CollisionSimulator(
    const MR::MeshPart& lower, const MR::MeshPart& upper, const MR::AffineXf3f* rigidB2A,
    const CollisionSimulatorParams& params )
    : lower_( std::make_shared<ContactSurface>( lower ) )
    , upper_( std::make_shared<ContactSurface>( upper ) )
    , params_( params )
    , rigidB2A_( rigidB2A ? *rigidB2A : MR::AffineXf3f() )
{
    assert( params.down.lengthSq() > 0.f && "the simulator has to be told which way is down" );
    down_ = params.down.lengthSq() > 0.f ? params.down.normalized() : MR::Vector3f( 0.f, 0.f, -1.f );
    reset();
}

void CollisionSimulator::setParams( const CollisionSimulatorParams& params )
{
    params_ = params;
    if ( params.down.lengthSq() > 0.f )
        down_ = params.down.normalized();
}

void CollisionSimulator::reset()
{
    mass_ = surfaceMassProperties( upper_->part );
    if ( params_.unitMass )
        mass_ = withUnitMass( mass_ );

    start_ = rigidB2A_;
    if ( params_.startInTouch )
        start_ = MR::AffineXf3f::translation( dropToTouch( upper_->part, start_, lower_->part, down_ ) ) * start_;

    state_ = restingAt( start_, mass_.center );
    anchor_ = state_.position;
    steps_ = 0;
    quietSteps_ = 0;
}

DynamicsParams CollisionSimulator::dynamics_() const
{
    DynamicsParams dynamics;
    dynamics.gravity = params_.gravity * down_;
    dynamics.linearDamping = params_.linearDamping;
    dynamics.angularDamping = params_.angularDamping;
    dynamics.dt = params_.dt;
    return dynamics;
}

void CollisionSimulator::gatherForces_( std::vector<Force>& out, ContactStats& contact ) const
{
    const MR::AffineXf3f bodyXf = bodyToWorld( state_, mass_.center );
    if ( params_.contact.model == ContactModel::Collider )
        contact = colliderForces( upper_->part, bodyXf, lower_->part, params_.contact, out );
    else
        contact = penaltyForces( *upper_, state_, bodyXf, *lower_, params_.contact, out );

    if ( params_.springStiffness > 0.f )
    {
        // the center tied to the vertical line through where it started: only the displacement across
        // `down` counts, so the spring holds the body from sliding off and never from settling
        const MR::Vector3f away = state_.position - anchor_;
        const MR::Vector3f lateral = away - dot( away, down_ ) * down_;
        out.push_back( { -params_.springStiffness * lateral, state_.position } );
    }
}

CollisionStepStats CollisionSimulator::step()
{
    CollisionStepStats stats;
    std::vector<Force> forces;

    const auto contactStart = Clock::now();
    gatherForces_( forces, stats.contact );
    stats.contactSeconds = secondsSince( contactStart );

    const auto stepStart = Clock::now();
    stats.forces = Geometry::step( state_, mass_, forces, dynamics_() );
    stats.stepSeconds = secondsSince( stepStart );
    ++steps_;

    const bool quiet = state_.linearVelocity.length() < params_.restLinearSpeed &&
                       state_.angularVelocity.length() < params_.restAngularSpeed;
    quietSteps_ = quiet ? quietSteps_ + 1 : 0;
    return stats;
}

CollisionSimulatorResult CollisionSimulator::run()
{
    const auto start = Clock::now();
    CollisionSimulatorResult result;
    for ( ; result.steps < params_.maxSteps && !atRest(); ++result.steps )
    {
        result.contact = step().contact;
        if ( params_.progress && !params_.progress( float( result.steps + 1 ) / float( params_.maxSteps ) ) )
        {
            result.stopped = true;
            ++result.steps;
            break;
        }
    }
    result.atRest = atRest();
    result.xf = currentXf();
    result.seconds = secondsSince( start );
    return result;
}

MR::AffineXf3f CollisionSimulator::currentXf() const
{
    return bodyToWorld( state_, mass_.center );
}

CollisionSimulatorResult simulateCollision(
    const MR::MeshPart& lower, const MR::MeshPart& upper, const MR::AffineXf3f* rigidB2A,
    const CollisionSimulatorParams& params )
{
    CollisionSimulator simulator( lower, upper, rigidB2A, params );
    return simulator.run();
}

} // namespace Geometry
