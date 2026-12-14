#pragma once
#include <Articulation/exports.h>
#include <MRMesh/MRAffineXf3.h>
#include <MRMesh/MRVector3.h>

#include <random>

namespace Articulation
{

// Throwing a scan somewhere it has never been. This is not augmentation and not an error model - it is
// the arbitrary pose a separately taken scan arrives in, so the rotation is uniform over all of them
// and only the shift is bounded, for tidiness rather than for realism.
struct ScatterParams
{
    float shiftMm = 20.f; // uniform in a cube of that half size, along the world axes
};

[[nodiscard]] ARTICULATION_API MR::AffineXf3f randomScatter(
    const ScatterParams& params, const MR::Vector3f& center, std::mt19937& rng );

// How far the pair is stirred once it has been set down. These limits are a statement about where the
// network has to work, not a measurement of how well the alignment does: they are chosen from the range
// of cases the algorithm must hold up on, and may be wider or narrower than the residual we happen to
// see on the cases at hand.
struct AugmentationParams
{
    float shiftMm = 10.f; // in the occlusal plane only - the plane the pair was set down on
    float spinDeg = 30.f; // turn about the occlusal direction, plus or minus
    float tiltDeg = 0.f;  // how far the occlusal direction itself may lean, in any direction
};

[[nodiscard]] ARTICULATION_API MR::AffineXf3f randomAugmentation(
    const AugmentationParams& params, const MR::Vector3f& occlusal, const MR::Vector3f& facial,
    const MR::Vector3f& center, std::mt19937& rng );

} // namespace Articulation
