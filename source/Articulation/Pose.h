#pragma once
#include <Articulation/exports.h>
#include <MRMesh/MRAffineXf3.h>
#include <MRMesh/MRQuaternion.h>
#include <MRMesh/MRVector3.h>

namespace Articulation
{

// The seven numbers the articulation network speaks: a unit quaternion (real part first, as
// MR::Quaternionf orders it) and a translation in millimetres. The rotation happens about a center
// stated separately - the origin of whatever frame the pose is written in, unless said otherwise - so
// the translation is the displacement of that center and stays small.
struct Pose
{
    MR::Quaternionf rotation;
    MR::Vector3f translation;
};

// the rigid transform the pose stands for: rotate about center, then translate
[[nodiscard]] ARTICULATION_API MR::AffineXf3f toXf( const Pose& pose, const MR::Vector3f& center = {} );

// the pose of a rigid transform; xf.A must be a rotation, as every transform of this pipeline is
[[nodiscard]] ARTICULATION_API Pose fromXf( const MR::AffineXf3f& xf, const MR::Vector3f& center = {} );

// The same rigid motion, seen from another frame. `frameFromWorld` maps world points into that frame;
// what a motion X of the world looks like to somebody living there is F * X * F^-1 - its rotation
// conjugated, its translation turned. This is what puts a label into the frame the network sees and
// takes the network's answer back out of it, and nothing about the motion itself changes on the way:
// the same points end up in the same places, only described in other coordinates.
//
// Why it matters: the picture is drawn in the lower jaw's own frame, and so is everything the network
// can ever know. A transform written in the coordinates of the scan file describes the same motion with
// different numbers in every case - the axis of a spin about the occlusal direction is that direction in
// file coordinates, which the picture does not show. Written in the picture's frame, the same spin is a
// turn about z in every case, and the label becomes a function of the picture alone.
[[nodiscard]] ARTICULATION_API MR::AffineXf3f inFrame(
    const MR::AffineXf3f& worldXf, const MR::AffineXf3f& frameFromWorld );

// the inverse of inFrame: a motion described in the frame, as a motion of the world
[[nodiscard]] ARTICULATION_API MR::AffineXf3f inWorld(
    const MR::AffineXf3f& frameXf, const MR::AffineXf3f& frameFromWorld );

} // namespace Articulation
