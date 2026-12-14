#include <Articulation/Disturbance.h>

#include <MRMesh/MRConstants.h>
#include <MRMesh/MRMatrix3.h>
#include <MRMesh/MRQuaternion.h>

#include <algorithm>
#include <cmath>

namespace Articulation
{
namespace
{

float degToRad( float degrees )
{
    return degrees * MR::PI_F / 180.f;
}

// A turn about the occlusal direction, then a lean of that direction itself. The order is fixed because
// it decides the distribution even though it does not decide the set of transforms.
//
// The lean is uniform over the spherical cap and not over the angle: cos(lean) is drawn uniformly and
// the azimuth over the whole circle, which is what "up to this much in any direction" actually means.
// Drawing the angle uniformly instead piles the directions up around the pole.
MR::Matrix3f randomTurn(
    float spinDeg, float tiltDeg, const MR::Vector3f& occlusal, const MR::Vector3f& facial,
    std::mt19937& rng )
{
    const MR::Vector3f axis = occlusal.normalized();
    const MR::Vector3f front = ( facial - MR::dot( facial, axis ) * axis ).normalized();
    const MR::Vector3f side = MR::cross( axis, front );

    std::uniform_real_distribution<float> unit( 0.f, 1.f );
    std::uniform_real_distribution<float> signedUnit( -1.f, 1.f );

    const MR::Matrix3f spun = MR::Quaternionf( axis, signedUnit( rng ) * degToRad( spinDeg ) );

    const float cosMax = std::cos( degToRad( std::clamp( tiltDeg, 0.f, 180.f ) ) );
    const float cosTilt = cosMax + ( 1.f - cosMax ) * unit( rng );
    const float sinTilt = std::sqrt( std::max( 0.f, 1.f - cosTilt * cosTilt ) );
    const float azimuth = 2.f * MR::PI_F * unit( rng );
    const MR::Vector3f leaned =
        cosTilt * axis + sinTilt * ( std::cos( azimuth ) * front + std::sin( azimuth ) * side );

    return MR::Matrix3f( MR::Quaternionf( axis, leaned ) ) * spun;
}

MR::AffineXf3f aboutCenter( const MR::Matrix3f& rotation, const MR::Vector3f& center, const MR::Vector3f& shift )
{
    return { rotation, center + shift - rotation * center };
}

MR::Vector3f cubeShift( float halfSize, std::mt19937& rng )
{
    std::uniform_real_distribution<float> shift( -halfSize, halfSize );
    const float x = shift( rng );
    const float y = shift( rng );
    const float z = shift( rng );
    return { x, y, z };
}

} // namespace

MR::AffineXf3f randomScatter( const ScatterParams& params, const MR::Vector3f& center, std::mt19937& rng )
{
    // Shoemake: three uniform numbers into a rotation uniform over all of them
    std::uniform_real_distribution<float> unit( 0.f, 1.f );
    const float u1 = unit( rng );
    const float u2 = unit( rng );
    const float u3 = unit( rng );
    const float s1 = std::sqrt( 1.f - u1 );
    const float s2 = std::sqrt( u1 );
    const MR::Quaternionf rotation(
        s2 * std::cos( 2.f * MR::PI_F * u3 ), s1 * std::sin( 2.f * MR::PI_F * u2 ),
        s1 * std::cos( 2.f * MR::PI_F * u2 ), s2 * std::sin( 2.f * MR::PI_F * u3 ) );

    return aboutCenter( MR::Matrix3f( rotation ), center, cubeShift( params.shiftMm, rng ) );
}

MR::AffineXf3f randomAugmentation(
    const AugmentationParams& params, const MR::Vector3f& occlusal, const MR::Vector3f& facial,
    const MR::Vector3f& center, std::mt19937& rng )
{
    const MR::Matrix3f rotation = randomTurn( params.spinDeg, params.tiltDeg, occlusal, facial, rng );

    // the shift stays in the occlusal plane: the pair has just been set down on it, and lifting it off
    // again is what the push out step is for
    const MR::Vector3f axis = occlusal.normalized();
    const MR::Vector3f front = ( facial - MR::dot( facial, axis ) * axis ).normalized();
    const MR::Vector3f side = MR::cross( axis, front );
    std::uniform_real_distribution<float> shift( -params.shiftMm, params.shiftMm );
    const float along = shift( rng );
    const float across = shift( rng );

    return aboutCenter( rotation, center, along * front + across * side );
}

} // namespace Articulation
