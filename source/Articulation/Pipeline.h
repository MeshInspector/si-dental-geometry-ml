#pragma once
#include <Articulation/Disturbance.h>
#include <Articulation/JawFrame.h>
#include <Articulation/PairCanvas.h>
#include <Articulation/Pose.h>
#include <Jobs/Case/CaseData.h>
#include <MRMesh/MRExpected.h>
#include <Utils/Timings.h>

#include <memory>
#include <random>
#include <vector>

namespace Articulation
{

struct PipelineParams
{
    ScatterParams scatter;           // A: where the upper scan is thrown
    bool pushOut = false;            // lift the upper jaw out of the lower one after setting it down
    AugmentationParams augmentation; // C: how the pair is stirred once it is down
    bool plainSample = true;         // the sample with C the identity - the service's own configuration
    // How many samples with a random C. This is the data set's real augmentation: the same pair, the
    // same picture of the lower jaw, the upper one stirred again and the label exact every time. One
    // gives 11 000 pictures from 5 600 cases, and a network that starts to memorize them by the twentieth
    // epoch; five to ten is what it takes to learn rather than remember
    int stirredSamples = 1;
    CanvasParams canvas;

    // Two knobs that are off because the two sides of the pipeline are meant to feed on regions of the
    // same kind: whole teeth from a case, whole grown segments from the network. Thinning a case's
    // crowns down to what is visible would imitate a ragged answer the network is not going to give,
    // and growing them back out afterwards would only undo it again.
    bool visibleFacesOnly = false; // keep only the faces facing the first occlusal guess
    float dilateMm = 0.f;          // grow every segment over the surface before drawing
};

// one drawn sample of a pair: the stirring it got, the picture, and the way back
struct PipelineSample
{
    bool stirred = false; // false for the plain one, whose c is the identity
    MR::AffineXf3f c;
    PairImage layout;
    Pose gt; // ( C * B * A ) inverted, in the lower jaw's frame: about the middle of the picture (PairImage::localFromWorld)
};

struct PipelineResult
{
    MR::AffineXf3f a; // where the upper scan was thrown
    MR::AffineXf3f b; // what set it back down on the lower jaw, the lift included
    JawFrame lower;
    JawFrame upper;      // as the upper jaw was found after A, before B
    // Signed: positive is how far the upper jaw had to rise to stop running through the lower one,
    // negative the clearance it was left hanging by. Only a positive one is ever applied
    float pushedOutMm = 0.f;
    MR::Vector3f center; // the world point in the middle of every picture: the labels' origin, the stirring's center
    std::vector<PipelineSample> samples;
    Timings timings;
};

// The whole thing on one case, standing in for what a pair of separately taken scans will go through.
//
// The upper scan is thrown somewhere arbitrary (A) and then found again with nothing but the two
// meshes: `estimateOcclusalDirection` per jaw, refined by the teeth, the facial direction off the arch,
// the box centers brought together (B). Optionally the pair is lifted apart until it stops
// interpenetrating, and then stirred inside the limits the network has to hold up on (C).
//
// The point of running the real estimators rather than modelling their error: whatever they get wrong
// stays in the residual, and the label `( C * B * A )` inverted carries it exactly. The network is
// trained on the errors it will actually meet, not on a guess at them.
//
// A and B are baked into the points of a copy of the upper scan; C rides along as a transform. The
// case's own meshes are not touched, so a caller can keep showing them.
[[nodiscard]] ARTICULATION_API MR::Expected<PipelineResult> runPipeline(
    const CaseData& caseData, const PipelineParams& params, std::mt19937& rng );

} // namespace Articulation
