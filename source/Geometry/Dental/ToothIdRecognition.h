#pragma once
#include <Geometry/Dental/ToothClass.h>
#include <vector>

namespace ToothIdRecognition
{

struct Params
{
    // weight the agreement between a predicted class and its slot by the segment's confidence, so that
    // teeth the network is unsure about bend to the arch template instead of bending it.
    // when false every tooth is trusted equally
    bool useConfidence = true;
};

// input ordered teeth for lower jaw, from patients left to right
// returns the vector of tooth indexes in the jaw [0...15], result is index aligned to orderedTeeth
GEOMETRY_API std::vector<int> recognizeLower( const std::vector<SegmentClass>& orderedTeeth, const Params& params = {} );

// same for the upper jaw: the arch template differs, because there the network tells the central
// incisor from the lateral one
GEOMETRY_API std::vector<int> recognizeUpper( const std::vector<SegmentClass>& orderedTeeth, const Params& params = {} );

} // namespace ToothIdRecognition
