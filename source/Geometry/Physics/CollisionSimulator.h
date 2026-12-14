#pragma once
#include "Geometry/Physics/RigidBody.h"
#include "Geometry/exports.h"

#include <MRMesh/MRAffineXf3.h>
#include <MRMesh/MRBitSet.h>
#include <MRMesh/MRMeshPart.h>
#include <MRMesh/MRVector.h>
#include <MRMesh/MRVector3.h>

#include <functional>
#include <memory>
#include <vector>

namespace Geometry
{

struct ContactSurface; // what the contact needs of one surface, worked out once; lives in the .cpp

// One surface falling onto another until it comes to rest: the settling of an upper jaw onto a lower
// one, done as a rigid body under gravity with a contact that pushes it back out wherever it cuts
// through. The lower surface stands still in its own coordinates and everything is measured there; the
// upper one moves, and what comes out is where it ends up. A port of SmileInspector's mechanical
// articulator, kept to the same defaults so that what settles a bite there settles one here.

// Two ways of turning an overlap into forces.
//
// The collider is the one the mechanical articulator of SmileInspector settles a bite with. It finds the
// pairs of triangles of the two surfaces that cut through each other - one walk down the two AABB trees
// together, no distances anywhere - and pushes the body at the center of every obstacle triangle that is
// cut, along that triangle's own normal, by `forceCoeff` times its area. No depth enters: the deeper the
// body sinks, the more triangles it cuts, and that growing area is the whole of the spring. It cannot
// blow up the way a stiff spring does, because the force is bounded by the area in contact, and it
// costs one tree walk a step however large the meshes.
//
// The penalty is the textbook alternative: every vertex inside the other surface pushed out along the
// shortest way, by the depth times the area it stands for. Exact about where and how deep, and paid for
// with a signed distance query per vertex per step
enum class ContactModel
{
    Collider,
    Penalty,
};

struct ContactParams
{
    ContactModel model = ContactModel::Collider;

    // collider: force per mm^2 of obstacle triangle the body cuts through, along that triangle's normal.
    // 10 against a weight of 9.81 is what settles a jaw of unit mass in about a hundred steps
    float forceCoeff = 10.f;

    // penalty: force per mm of penetration per mm^2 of penetrating surface, and per mm/s of approach per
    // mm^2 on the way in only, so that the body never sticks to a surface it is leaving; vertices farther
    // than `maxDistanceMm` from the other surface are not looked at; `bothWays` tests the obstacle's
    // vertices against the body too, since one side alone misses a cusp poking into a smooth patch
    float stiffness = 2000.f;
    float damping = 20.f;
    float maxDistanceMm = 2.f;
    bool bothWays = true;
};

struct ContactStats
{
    int contacts = 0;             // triangles cut (collider) or vertices inside (penalty)
    float totalForce = 0.f;       // the lengths of all the contact forces added up
    float maxPenetrationMm = 0.f; // penalty only
    MR::FaceBitSet bodyFaces;     // collider: the body's triangles that cut the obstacle
    MR::FaceBitSet obstacleFaces; // collider: the obstacle's triangles the body cuts

    [[nodiscard]] float averageForce() const { return contacts > 0 ? totalForce / float( contacts ) : 0.f; }
};

// Everything the settling can be told. The one thing it has to be told is which way is down: the world
// has no up of its own, and a jaw pair has one - the occlusal direction of the upper jaw, out of it and
// towards the lower one, is what presses the pair together. The rest has the defaults of SmileInspector's
// articulator and a body of unit mass
struct CollisionSimulatorParams
{
    // required: the direction gravity pulls in, in the coordinates of the lower (first, still) surface.
    // Normalized on use; zero is refused by the simulator's constructor
    MR::Vector3f down;

    float gravity = 9.81f;      // its strength, per unit mass; 0 turns it off
    float linearDamping = 2.f;  // 1/s: the share of the linear velocity the drag takes away every second
    float angularDamping = 4.f; // 1/s: the same for the angular velocity
    float dt = 1.f / 60.f;      // the step, seconds

    // the density scaled so that the mass is 1, the inertia along with it: then the same force
    // coefficients serve a small jaw and a large one. Off, the mass is the area in mm^2
    bool unitMass = true;

    // the first move: the upper surface shifted along `down` until its closest point stands level with
    // the lower's, so the run does not start with a fall through empty air or from deep inside
    bool startInTouch = true;

    ContactParams contact;

    // A spring at the center of mass, to keep the body from sliding off sideways: the center is tied to
    // the vertical line through where it started, and slides along that line without friction - the
    // component of the pull along `down` is dropped, so the spring never fights the settling itself. Zero
    // at the start, Hooke's law away from it, force per mm of lateral displacement. 0 is no spring
    float springStiffness = .3f;

    // when the run is over: both speeds under these for `restSteps` steps in a row, or `maxSteps` taken
    int maxSteps = 1000;
    float restLinearSpeed = 0.2f;   // mm/s
    float restAngularSpeed = 0.02f; // rad/s
    int restSteps = 10;

    // asked after every step of `run` with the share of maxSteps taken; false stops the run where it stands
    std::function<bool( float )> progress = {};
};

// what one step did, for looking at
struct CollisionStepStats
{
    StepForces forces;      // everything on the body together: the contact, the spring and gravity
    ContactStats contact;
    float contactSeconds = 0.f; // spent finding the contacts
    float stepSeconds = 0.f;    // spent moving the body
};

struct CollisionSimulatorResult
{
    // the whole transform: the points of the upper mesh, as they arrived, into the coordinates of the
    // lower one, settled - the input `rigidB2A`, the drop to touch and the run, all composed
    MR::AffineXf3f xf;
    int steps = 0;
    bool atRest = false;  // false when the steps ran out or progress stopped the run
    bool stopped = false; // progress said so
    ContactStats contact; // of the last step
    float seconds = 0.f;
};

// The two surfaces and the body between them, kept from step to step. `lower` stands still in its own
// coordinates and is the frame of everything; `upper` is the body, and `rigidB2A` is where it starts -
// its own coordinates into the lower's, the identity when null (the way boolean takes it). Both parts
// have to outlive the simulator: it refers to them, and to their regions, by address
class CollisionSimulator
{
public:
    GEOMETRY_API CollisionSimulator(
        const MR::MeshPart& lower, const MR::MeshPart& upper, const MR::AffineXf3f* rigidB2A,
        const CollisionSimulatorParams& params );

    // back to the start: rigidB2A, dropped to touch when asked, still
    GEOMETRY_API void reset();

    // one step; the forces are recomputed from where the body stands now
    GEOMETRY_API CollisionStepStats step();

    // steps until the body is at rest, the steps run out or progress says stop
    GEOMETRY_API CollisionSimulatorResult run();

    // the knobs may be turned between steps; a change of `unitMass` or `startInTouch` takes effect on reset
    GEOMETRY_API void setParams( const CollisionSimulatorParams& params );
    [[nodiscard]] const CollisionSimulatorParams& params() const { return params_; }

    // the whole upper-into-lower transform as the body stands now
    [[nodiscard]] GEOMETRY_API MR::AffineXf3f currentXf() const;
    [[nodiscard]] const MR::AffineXf3f& startXf() const { return start_; } // rigidB2A with the drop to touch
    [[nodiscard]] const RigidBodyState& state() const { return state_; }
    [[nodiscard]] const MassProperties& mass() const { return mass_; } // in the upper mesh's own coordinates
    [[nodiscard]] int steps() const { return steps_; }
    [[nodiscard]] bool atRest() const { return quietSteps_ >= params_.restSteps; }
    [[nodiscard]] const MR::Vector3f& down() const { return down_; } // unit

private:
    [[nodiscard]] DynamicsParams dynamics_() const;
    void gatherForces_( std::vector<Force>& out, ContactStats& contact ) const;

    std::shared_ptr<ContactSurface> lower_;
    std::shared_ptr<ContactSurface> upper_;
    CollisionSimulatorParams params_;
    MR::Vector3f down_;
    MR::AffineXf3f rigidB2A_;
    MR::AffineXf3f start_;
    MassProperties mass_;
    RigidBodyState state_;
    MR::Vector3f anchor_; // where the center of mass started, in the lower's coordinates: the spring's line runs through it
    int steps_ = 0;
    int quietSteps_ = 0;
};

// The whole thing in one call: the upper surface settled onto the lower one, and the transform that puts
// it there. What the service will call as one more step after the network
[[nodiscard]] GEOMETRY_API CollisionSimulatorResult simulateCollision(
    const MR::MeshPart& lower, const MR::MeshPart& upper, const MR::AffineXf3f* rigidB2A,
    const CollisionSimulatorParams& params );

// The shift along `down` that brings the two surfaces into touch. A pair standing apart is closed: the
// body lowered (or raised) until its closest point stands level with the obstacle's along `down`. A pair
// running through each other is opened: the body lifted against `down` by the deepest penetration along
// it, measured by rays from the vertices of both surfaces, so that the run starts from a touch and not
// from a jolt. `bodyToObstacle` is where the body stands, in the obstacle's coordinates; the answer is in
// those coordinates too
[[nodiscard]] GEOMETRY_API MR::Vector3f dropToTouch(
    const MR::MeshPart& body, const MR::AffineXf3f& bodyToObstacle, const MR::MeshPart& obstacle,
    const MR::Vector3f& down );

} // namespace Geometry
