# Physics

The rigid body and the collision simulator: one surface falling onto another until it comes to rest.
Written for the fine settling of a jaw pair after the coarse alignment and the network have put the
upper jaw roughly right - the cusps then find the fossae by themselves - and kept general: two meshes,
a direction that is down, and the transform that settles the one onto the other. A port of
SmileInspector's mechanical articulator (`Geometry/MechanicalArticulator/`, the virtual bite jump),
kept to the same defaults so that what settles a bite there settles one here. Nothing here knows about
teeth: the regions that take part come in as `MeshPart`s, and the pipeline will hand in the teeth.

## The body (`RigidBody.h`)

The mass sits on the surface - every triangle carries mass in proportion to its area, exact for a
lamina, summed in double - so `surfaceMassProperties` gives the center of mass and the inertia tensor of
a shell, which is all a scan describes. `withUnitMass` scales the density so the mass is 1, which is how
the articulator runs: the weight is then the same for every body and one set of force coefficients
serves a small jaw and a large one alike.

A `RigidBodyState` is the position of the center, the orientation as a unit quaternion, and the two
velocities, in world coordinates; `bodyToWorld` is where that puts the mesh. `step` sums the applied
forces (`Force`: a vector and the point it acts at, so its torque about the center is what turns the
body) with gravity, a vector of `DynamicsParams`; Newton and Euler turn the sums into accelerations,
with the gyroscopic term; the drag is applied to the velocities implicitly, `v /= 1 + c dt`, so no step
is long enough to make it overshoot; the state moves on by semi-implicit Euler - velocities first,
positions with the new velocities - and the turn over the step is applied exactly as a rotation about
the angular velocity. The defaults are the articulator's: a step of 1/60 s, damping 2 and 4 per second.

## The simulator (`CollisionSimulator.h`)

`simulateCollision( lower, upper, rigidB2A, params )` is the whole thing in one call, the way the
service will make it: the lower surface stands still in its own coordinates and is the frame of
everything; the upper is the body, `rigidB2A` is where it starts - its own coordinates into the
lower's, the identity when null, the way boolean takes it - and the answer is the whole transform that
puts the upper's points, as they arrived, into the lower's coordinates, settled. `CollisionSimulator`
is the same thing kept from step to step, for the dialog that watches it: `reset`, `step`, `run`, the
state and the mass, the knobs changeable between steps.

`CollisionSimulatorParams` has one required field, **`down`**: the world has no up of its own, and a
jaw pair has one - the occlusal direction of the upper jaw, out of it and towards the lower one, is what
presses the pair together. Everything else has a default:

| | |
|---|---|
| `gravity`, `linearDamping`, `angularDamping`, `dt` | the body's motion, above |
| `unitMass` | the body's mass scaled to 1 |
| `startInTouch` | the articulator's first move, and one more: a pair standing apart is closed - the upper shifted along `down` until its closest point stands level with the lower's - and a pair running through each other is opened - the upper lifted against `down` by the deepest penetration along it, measured by rays from the vertices of both surfaces (`dropToTouch`). Either way the run starts from a touch, not from a fall through empty air or a jolt out of a collision |
| `contact` | the model and its coefficients, below |
| `springStiffness` | the spring against sliding, below; 0 is none |
| `maxSteps`, `restLinearSpeed`, `restAngularSpeed`, `restSteps` | when the run is over: both speeds under the thresholds for that many steps in a row, or the steps run out |
| `progress` | asked after every step of `run`; false stops it where it stands |

**The contact**, in two models. The **collider** is the articulator's and the default:
`findCollidingTriangleBitsets` finds the pairs of triangles of the two surfaces that cut through each
other - one walk down the two AABB trees together, no distances anywhere - and the body is pushed at
the center of every cut lower triangle, along that triangle's own normal, by `forceCoeff` times its
area. No depth enters: the deeper the body sinks the more triangles it cuts, and that growing area is
the whole of the spring. That is what keeps it from blowing up - the force is bounded by the area in
contact, so a long step is safe - and what keeps it cheap, one tree walk a step however large the
meshes. Ten per mm^2 against a weight of 9.81 settles a jaw in about a hundred steps. The **penalty** is
the textbook alternative, kept for comparison: every vertex inside the other surface pushed out along
the shortest way, by `stiffness` times the true 3D depth (`findSignedDistance`) times the area the
vertex stands for, plus `damping` times the speed of approach on the way in only; `bothWays` tests the
lower's vertices against the upper too. Exact about where and how deep, and paid for with a signed
distance query per vertex per step. The articulator's other variant, a height map of the upper jaw
with the lower's vertices tested against it, is not ported.

**The spring.** Gravity on a sloping surface slides the body to where its center of mass is lowest,
which is not always where the bite is right. `springStiffness` ties the center of mass to the vertical
line through where it started - a string it slides along without friction: the component of the pull
along `down` is dropped, so the spring never fights the settling itself, only the sliding off. Zero at
the start, Hooke's law away from it. Off by default; to be tuned in the dialog.

How the pieces keep the jaw where it belongs: it does not fall through because the contact area grows
with the depth until it carries the weight - a few mm^2 of cut triangles against 9.81; it does not
slide off because the normals of the cut lower triangles lean against the slopes of the cusps, so the
side of a cusp the jaw is sliding into pushes back harder than the side it is leaving, the drag takes
the rest, and the spring is there for when that is not enough; it comes to rest because the drag is
implicit and the run is short. None of that is friction - there is none.

## Units

The meshes are in millimetres. With unit mass the weight is 9.81 in whatever unit of force that makes,
and every coefficient is measured against it: the collider's `forceCoeff` is force per mm^2 of cut
triangle, the spring's stiffness force per mm of lateral displacement. Time is in seconds only so that
the damping rates and the step read naturally; nothing physical is being predicted, only the place the
body comes to rest, and that depends on the ratios alone.

## Where it is looked at

The **Rigid Body** dialog in the Articulation tab of `Dgml.exe` (`ArticulationPlugins/RigidBodyPlugin`)
runs the simulator on two objects of the scene with every knob in front of you - see
[Articulation/README.md](../../Articulation/README.md). The one thing it works out itself is `down`,
from the line between the two objects' box centers.
