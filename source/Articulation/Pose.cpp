#include <Articulation/Pose.h>

#include <MRMesh/MRMatrix3.h>

namespace Articulation
{

MR::AffineXf3f toXf( const Pose& pose, const MR::Vector3f& center )
{
    const MR::Matrix3f rotation = pose.rotation.normalized();
    return { rotation, center + pose.translation - rotation * center };
}

Pose fromXf( const MR::AffineXf3f& xf, const MR::Vector3f& center )
{
    return { MR::Quaternionf( xf.A ), xf( center ) - center };
}

MR::AffineXf3f inFrame( const MR::AffineXf3f& worldXf, const MR::AffineXf3f& frameFromWorld )
{
    return frameFromWorld * worldXf * frameFromWorld.inverse();
}

MR::AffineXf3f inWorld( const MR::AffineXf3f& frameXf, const MR::AffineXf3f& frameFromWorld )
{
    return frameFromWorld.inverse() * frameXf * frameFromWorld;
}

} // namespace Articulation
