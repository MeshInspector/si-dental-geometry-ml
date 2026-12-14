#pragma once

#include "exports.h"

#include "MRMesh/MRColor.h"
#include "MRMesh/MRVector3.h"

#include <memory>

namespace MR
{
class Object;
class ObjectMesh;
class ObjectLines;
struct Mesh;
} // namespace MR

namespace DebugUtils
{
UTILS_API std::shared_ptr<MR::Object> makeDebugSphere(
    const MR::Vector3f& pos, const bool depthTest = false, const float size = 0.5f,
    const MR::Color& color = MR::Color::green() );
UTILS_API std::shared_ptr<MR::Object> makeDebugLine(
    const MR::Vector3f& a, const MR::Vector3f& b, const bool depthTest = false,
    const MR::Color& color = MR::Color::green() );
UTILS_API void addToScene( const std::shared_ptr<MR::Object>& obj );
UTILS_API std::shared_ptr<MR::ObjectMesh> addToScene( const MR::Mesh& mesh, const MR::Vector3f& pos = {} );
} // namespace DebugUtils
