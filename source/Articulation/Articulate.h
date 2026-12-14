#pragma once
#include <Articulation/JawFrame.h>
#include <Articulation/PairCanvas.h>
#include <Articulation/Segments.h>
#include <Geometry/Physics/CollisionSimulator.h>
#include <Io/AiArticulation.h>
#include <MRMesh/MRAffineXf3.h>
#include <MRMesh/MRExpected.h>
#include <MRMesh/MRMeshFwd.h>
#include <Utils/Timings.h>

#include <optional>
#include <string>

namespace Articulation
{

// One jaw as the job takes it: a mesh, the teeth found on it, and the direction it was first guessed to
// face. Where the teeth came from is the caller's business - a case has crowns, a pair of scans has the
// segmentation network - and the job is the same either way. References, like MR::MeshPart: this lives
// for the duration of one call.
struct JawInput
{
    const MR::Mesh& scan;
    const JawSegments& segments;
    MR::Vector3f occlusal0; // the whole-scan guess, before the teeth refine it
};

// How the settling runs. What it runs on is decided here too: not the whole teeth, but the surfaces the
// picture is drawn from - the faces of the lower teeth the rays meet head on and of the upper teeth they
// meet from behind, the two chewing surfaces and nothing else - grown by a small margin over the surface
// and cut out into meshes of their own. So only what the network looked at can touch, the trees are
// small, and the base of the lower jaw and the vault of the upper never enter the contact
struct SettleParams
{
    Geometry::CollisionSimulatorParams simulator; // `down` is worked out from the jaws and need not be set
    float marginMm = 1.f; // how far past the facing faces the contact surfaces reach, over the teeth only
};

// What the settling did: the correction it put on top of the network's answer, and how the run went.
// Never a failure - a pair that did not come to rest is reported as such and applied anyway, the way the
// mechanical articulator of SmileInspector runs its hundred steps without asking. Only a pair with
// nothing to touch with is skipped, `xf` the identity and `skipped` saying why
struct SettleResult
{
    MR::AffineXf3f xf;  // on top of what the pair stood at before, in the lower jaw's coordinates
    MR::Vector3f down;  // the gravity axis it ran with, in the lower jaw's coordinates
    int lowerFaces = 0; // the faces of the two contact surfaces
    int upperFaces = 0;
    int steps = 0;
    bool atRest = false;
    int contacts = 0;   // of the last step
    float seconds = 0.f;
    std::string skipped; // empty when the settling ran

    [[nodiscard]] bool applied() const { return skipped.empty(); }
};

// The upper teeth settled onto the lower ones from where `before` puts them - the upper mesh's own
// coordinates into the lower's. The occlusal directions are each in its own mesh's coordinates: the
// lower's says which way the picture's rays go, and so which faces are the chewing surfaces; the upper's,
// turned by `before`, is the way gravity pulls - out of the upper jaw and towards the lower one, which is
// what presses the pair together
[[nodiscard]] ARTICULATION_API SettleResult settlePair(
    const MR::MeshPart& lowerTeeth, const MR::MeshPart& upperTeeth, const MR::AffineXf3f& before,
    const MR::Vector3f& lowerOcclusal, const MR::Vector3f& upperOcclusal, const SettleParams& params );

struct ArticulateParams
{
    CanvasParams canvas;

    // the articulation network endpoint. Empty is the default local one (port 9200); the literal "none"
    // asks no network at all, and the answer is then the coarse alignment by itself
    std::string aiUrl;

    [[nodiscard]] bool asksNoNetwork() const { return aiUrl == "none"; }

    // The fine settling after the network: the upper teeth as a rigid body, dropped onto the lower ones
    // and left to find the fossae with their cusps (`settlePair`). On by default, since it is a step of the
    // production answer; off leaves the answer at the network's
    bool settle = true;
    SettleParams settleParams;
};

struct ArticulateResult
{
    JawFrame lower;
    JawFrame upper;

    // the teeth as the picture was drawn from them, kept because a caller that wants to show what the
    // job saw should not have to rebuild them
    MR::FaceBitSet lowerFaces;
    MR::FaceBitSet upperFaces;

    // What sets the upper jaw down on the lower one, before any network sees anything. Kept apart from
    // the correction because the two are the things that can be wrong separately
    MR::AffineXf3f alignment;

    PairImage picture;
    MR::Vector3f rotationCenter; // the world point in the middle of the picture: the origin of the frame the network speaks

    // Exactly what the network answered, and it speaks the lower jaw's frame - the canvas axes, the
    // origin in the middle of the picture (`picture.localFromWorld`). Empty when no network was asked,
    // and when the one asked gave no answer
    std::optional<Io::ArticulationPrediction> prediction;

    // What was sent and what came back, filled whenever a network was asked - answer or no answer. It
    // is what there is to look at when the answer is wrong, and the whole account when there is none
    Io::ArticulationExchange exchange;

    // Set when a network was asked and gave no usable answer: why, in the network's own words where it
    // has any. `answer` is then the alignment alone, and a caller must not pass that off as the
    // network's answer - the service task fails on it, the plugin shows it in red. It is not a failure
    // of this call because the picture and the alignment are exactly what a failed exchange has to be
    // looked into with, and both are complete by the time the network is asked
    std::string networkError;

    // The settling on top of the network's answer, when it was asked for and there was an answer to
    // settle from: the third half of the answer, kept apart like the other two
    std::optional<SettleResult> settle;

    // The answer: the upper scan's own points, mapped into the lower scan's coordinates, in occlusion.
    // `settle * inWorld( toXf( prediction ), picture.localFromWorld ) * alignment`, with the identity for
    // a correction that did not come and for a settling that was not asked
    MR::AffineXf3f answer;

    Timings timings;
};

// Closes the bite of one pair of jaws, and this is the whole of it - the same call the service task
// makes and the same one the plugin makes, so what is tuned in the one is what runs in the other.
//
//  - where each jaw stands, from the mesh alone (`estimateJawFrame`);
//  - the upper jaw turned to face the lower one and set down on it (`alignUpperToLower`). This is what
//    brings a pair that arrived anywhere at all inside the limits the network was trained on, so it is
//    load bearing rather than a convenience;
//  - both chewing surfaces into one metric picture (`renderPair`). The alignment rides in the canvas's
//    own transform and is never baked into the points: the answer has to come back out in the
//    coordinates the meshes arrived in;
//  - the picture to the network, and its correction composed onto the alignment;
//  - the settling: the upper teeth dropped onto the lower ones from there, so the cusps find the fossae
//    the network only got them near (`settlePair`), unless the caller asked for none.
//
// Nothing here moves either mesh, and nothing here touches a file: the picture goes to the network as
// bytes. Fails when a jaw has no teeth, when the pair draws nothing, or when the picture cannot be
// encoded. A network that was asked and gave no answer is not a failure of this call: it comes back as
// `networkError` with everything else intact, and the caller decides what that means - the service task
// makes it an error, deliberately not a silent identity, since "no correction" and "the pair was already
// in occlusion" must not be confusable.
[[nodiscard]] ARTICULATION_API MR::Expected<ArticulateResult> articulate(
    const JawInput& lower, const JawInput& upper, const ArticulateParams& params = {} );

} // namespace Articulation
