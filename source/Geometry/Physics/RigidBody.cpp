#include "Geometry/Physics/RigidBody.h"

#include <MRMesh/MRMesh.h>

namespace Geometry
{

MassProperties surfaceMassProperties( const MR::MeshPart& surface, float arealDensity )
{
    // sums in double: a scan has a hundred thousand faces, and the second moments are products of
    // coordinates in the tens of millimetres, which a float running total would round away
    double mass = 0;
    MR::Vector3d first;                        // the integral of x dm
    MR::Matrix3d second = MR::Matrix3d::zero(); // the integral of x x^T dm

    const MR::Mesh& mesh = surface.mesh;
    for ( MR::FaceId f : mesh.topology.getFaceIds( surface.region ) )
    {
        MR::Vector3f a, b, c;
        mesh.getTriPoints( f, a, b, c );
        const MR::Vector3d ad( a ), bd( b ), cd( c );
        const MR::Vector3d s = ad + bd + cd;
        const double m = double( arealDensity ) * double( mesh.area( f ) );
        mass += m;
        first += ( m / 3 ) * s;
        // the second moment of a uniform triangular lamina about the origin
        second += ( m / 12 ) * ( outer( ad, ad ) + outer( bd, bd ) + outer( cd, cd ) + outer( s, s ) );
    }

    MassProperties result;
    if ( mass <= 0 )
        return result;

    const MR::Vector3d center = first / mass;
    // the second moment about the center, and the inertia tensor out of it: I = tr(S) 1 - S
    const MR::Matrix3d aboutCenter = second - mass * outer( center, center );
    const MR::Matrix3d inertia = aboutCenter.trace() * MR::Matrix3d::identity() - aboutCenter;

    result.mass = float( mass );
    result.center = MR::Vector3f( center );
    result.inertia = MR::Matrix3f( inertia );
    result.inertiaInverse = MR::Matrix3f( inertia.inverse() );
    return result;
}

MassProperties withUnitMass( MassProperties mass )
{
    if ( mass.mass <= 0.f )
        return mass;
    mass.inertia *= 1.f / mass.mass;
    mass.inertiaInverse *= mass.mass;
    mass.mass = 1.f;
    return mass;
}

MR::AffineXf3f bodyToWorld( const RigidBodyState& state, const MR::Vector3f& center )
{
    const MR::Matrix3f rotation( state.orientation );
    return MR::AffineXf3f( rotation, state.position - rotation * center );
}

RigidBodyState restingAt( const MR::AffineXf3f& xf, const MR::Vector3f& center )
{
    RigidBodyState state;
    state.orientation = MR::Quaternionf( xf.A ).normalized();
    state.position = xf( center );
    return state;
}

StepForces step(
    RigidBodyState& state, const MassProperties& mass, const std::vector<Force>& forces,
    const DynamicsParams& params )
{
    StepForces sum;
    for ( const Force& force : forces )
    {
        sum.force += force.vector;
        sum.torque += cross( force.point - state.position, force.vector );
    }
    sum.force += mass.mass * params.gravity;

    // the inertia tensor as the body stands now, in world axes
    const MR::Matrix3f rotation( state.orientation );
    const MR::Matrix3f inertia = rotation * mass.inertia * rotation.transposed();
    const MR::Matrix3f inertiaInverse = rotation * mass.inertiaInverse * rotation.transposed();

    // Newton for the center, Euler for the turn: the gyroscopic term is what makes a spinning body
    // wobble rather than turn about a fixed axis
    const MR::Vector3f linearAcceleration = sum.force / mass.mass;
    const MR::Vector3f angularAcceleration =
        inertiaInverse * ( sum.torque - cross( state.angularVelocity, inertia * state.angularVelocity ) );

    state.linearVelocity += params.dt * linearAcceleration;
    state.linearVelocity /= 1.f + params.linearDamping * params.dt;
    state.angularVelocity += params.dt * angularAcceleration;
    state.angularVelocity /= 1.f + params.angularDamping * params.dt;

    state.position += params.dt * state.linearVelocity;
    const float turn = state.angularVelocity.length() * params.dt;
    if ( turn > 0.f )
        state.orientation =
            ( MR::Quaternionf( state.angularVelocity, turn ) * state.orientation ).normalized();

    state.time += params.dt;
    return sum;
}

} // namespace Geometry
