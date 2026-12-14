#pragma once

#include "Geometry/exports.h"

#include "MRMesh/MRColor.h"

namespace Geometry::MLSegmentation
{

constexpr int kClassCount = 16;              // green shades = tooth arch positions per jaw
constexpr int kGumClass = 0;                 // gum / background (black)
constexpr int kWhiteClass = kClassCount + 1; // label outside the palette (white)

// color of a palette class: kGumClass -> black, 1..kClassCount -> distinct green shades, kWhiteClass -> white
GEOMETRY_API MR::Color classColor( int cls );

// nearest palette class of a color (inverse of classColor): 0/kGumClass, 1..kClassCount, or kWhiteClass
GEOMETRY_API int classByColor( MR::Color color );

// universal tooth number (1..32) -> palette class 1..kClassCount by arch position; out-of-range ->
// kWhiteClass. Lets callers color a crown by identity without any tooth-numbering type.
GEOMETRY_API int universalToClass( int universal );

} // namespace Geometry::MLSegmentation
