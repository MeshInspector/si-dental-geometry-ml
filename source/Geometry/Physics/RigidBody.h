#pragma once
#include "Geometry/exports.h"

#include <MRMesh/MRAffineXf3.h>
#include <MRMesh/MRMatrix3.h>
#include <MRMesh/MRMeshPart.h>
#include <MRMesh/MRQuaternion.h>
#include <MRMesh/MRVector3.h>

#include <vector>

namespace Geometry
{

// A rigid body whose mass sits on its surface: every triangle carries mass in proportion to its area and
// there is nothing inside. That is the body a scan describes - a shell is all that is known of it - and
// for settling one surface onto another it is also all that matters, since where the body comes to rest
// is decided by the forces and not by how its mass is spread. Everything here is in the body's own
// coordinates, the ones its mesh is written in.
struct MassProperties
{
    float mass = 0.f;            // total; with a density of 1 it is the surface area in mm^2
    MR::Vector3f center;         // the center of mass
    MR::Matrix3f inertia;        // about the center of mass, along the body's own axes
    MR::Matrix3f inertiaInverse; // its inverse, kept because every step needs it
};

// Exact for a triangulated surface: the second moments of every triangle are those of a uniform lamina,
// not of its vertices or its center. `arealDensity` is mass per mm^2 of surface; 1 makes the mass the
// area itself
[[nodiscard]] GEOMETRY_API MassProperties surfaceMassProperties(
    const MR::MeshPart& surface, float arealDensity = 1.f );

// The same body with its density chosen so that the mass is exactly 1: the inertia scaled along with it,
// the center untouched. This is how the mechanical articulator of SmileInspector runs, and it is what
// makes one set of force coefficients serve a small jaw and a large one alike - the weight is the same
// for every body, and a contact force per mm^2 means the same against it
[[nodiscard]] GEOMETRY_API MassProperties withUnitMass( MassProperties mass );

// The state of the body at one instant: where its center of mass is, which way it is turned, and how
// fast both are changing. World coordinates throughout; the orientation turns a direction of the body
// into a direction of the world
struct RigidBodyState
{
    MR::Vector3f position;
    MR::Quaternionf orientation;
    MR::Vector3f linearVelocity;  // of the center of mass, mm/s
    MR::Vector3f angularVelocity; // about the center of mass, rad/s, along the world axes
    float time = 0.f;             // seconds since the start, for the record
};

// The body's own coordinates into the world: turn about the center of mass, then put the center where
// the state has it
[[nodiscard]] GEOMETRY_API MR::AffineXf3f bodyToWorld( const RigidBodyState& state, const MR::Vector3f& center );

// The body standing still where `xf` puts its mesh. Only the rotation of xf.A is taken: a body has no
// scale to speak of, and every transform of this pipeline is rigid anyway
[[nodiscard]] GEOMETRY_API RigidBodyState restingAt( const MR::AffineXf3f& xf, const MR::Vector3f& center );

// One force: how hard, which way, and where. World coordinates. Where it acts matters as much as how
// hard - its torque about the center of mass is what turns the body
struct Force
{
    MR::Vector3f vector; // magnitude times direction
    MR::Vector3f point;  // the point of application
};

// The defaults are those the mechanical articulator of SmileInspector settles a bite with, and they go
// with a body of unit mass (`withUnitMass`): a weight of 9.81, a step of a sixtieth of a second, and a
// hundred or so of those steps to come to rest
struct DynamicsParams
{
    MR::Vector3f gravity{ 0.f, 0.f, -9.81f }; // the acceleration of gravity, world coordinates; zero turns it off
    float linearDamping = 2.f;                // 1/s: the share of the linear velocity the drag takes away every second
    float angularDamping = 4.f;               // 1/s: the same for the angular velocity
    float dt = 1.f / 60.f;                    // the step, seconds
};

// what one step summed up before it moved the body, for looking at
struct StepForces
{
    MR::Vector3f force;  // the applied forces and gravity together; the drag acts on the velocity directly
    MR::Vector3f torque; // about the center of mass
};

// One step forward in time. The applied forces are summed with gravity into a force and a torque about
// the center of mass, Newton and Euler turn those into accelerations, and the state moves on by `dt`:
// semi-implicit Euler, the velocities first and the positions with the new velocities, which keeps the
// energy of a spring bounded where the explicit scheme lets it grow. The drag is applied to the
// velocities implicitly - `v /= 1 + c dt` - so no step is ever long enough to make it overshoot. The turn
// over the step is applied exactly, as the rotation about the angular velocity by its length times dt.
//
// Gravity acts at the center of mass and so has no torque
GEOMETRY_API StepForces step(
    RigidBodyState& state, const MassProperties& mass, const std::vector<Force>& forces,
    const DynamicsParams& params );

} // namespace Geometry
