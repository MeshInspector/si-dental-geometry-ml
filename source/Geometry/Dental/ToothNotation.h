#pragma once
#include <Geometry/exports.h>

// Universal Numbering System: teeth are numbered 1..32 in one run, 1..16 over the upper jaw from the
// patient's right third molar to the left one, then 17..32 over the lower jaw from the patient's left
// third molar to the right one. So the number of a tooth is its index in the jaw plus 1 for the upper
// jaw and plus 17 for the lower one, both counted in the same direction the jaw is written above.
//
// returns the same tooth in the FDI two-digit notation (quadrant * 10 + tooth), or 0 if the given
// number is not a tooth of the permanent dentition, i.e. is outside 1..32
[[nodiscard]] GEOMETRY_API int universalToFdi( int universal );

// the inverse: returns the universal number 1..32 of the given FDI tooth, or 0 if it is not a tooth of
// the permanent dentition. ( result - 1 ) % 16 + 1 is then the number of the tooth inside its own jaw
[[nodiscard]] GEOMETRY_API int fdiToUniversal( int fdi );
