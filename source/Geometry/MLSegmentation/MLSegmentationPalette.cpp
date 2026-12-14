#include "Geometry/MLSegmentation/MLSegmentationPalette.h"

#include <algorithm>
#include <cmath>

namespace Geometry::MLSegmentation
{
namespace
{
constexpr int kChannelThreshold = 16; // green below this reads as background
constexpr int kMinIntensity = 48;     // darkest shade, kept safely above kChannelThreshold

int intensityForClass( int cls )
{
    return int( std::lround(
        kMinIntensity + ( 255.0 - kMinIntensity ) * ( kClassCount - cls ) / ( kClassCount - 1 ) ) );
}
} // namespace

MR::Color classColor( int cls )
{
    if ( cls == kWhiteClass )
        return MR::Color::white();
    if ( cls <= kGumClass || cls > kClassCount )
        return MR::Color::black();
    return MR::Color( 0, intensityForClass( cls ), 0 );
}

int classByColor( MR::Color color )
{
    if ( color.r > 127 )
        return kWhiteClass;
    if ( color.g < kChannelThreshold )
        return kGumClass;
    const int cls = int( std::lround(
        kClassCount - double( color.g - kMinIntensity ) * ( kClassCount - 1 ) / ( 255.0 - kMinIntensity ) ) );
    return std::clamp( cls, 1, kClassCount );
}

int universalToClass( int universal )
{
    if ( universal < 1 || universal > 32 )
        return kWhiteClass;
    // upper 1..16 and lower 17..32 fold onto the same 16 arch positions (symmetric arch positions stay
    // distinct); jaws are segmented on separate images so reusing the shades across jaws is fine
    return ( universal - 1 ) % kClassCount + 1;
}

} // namespace Geometry::MLSegmentation
