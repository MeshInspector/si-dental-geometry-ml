#include "ToothClass.h"
#include <array>

namespace {
// indexed by the ToothClass value; the strings must stay equal to "class_name" of the network answer
const std::array<std::string_view, 6> cToothClassNames = {
    "molar", "premolar", "canine", "upper_central_incisor", "upper_lateral_incisor", "lower_incisor" };
} // namespace

std::string_view toString( ToothClass cls )
{
    const int id = int( cls );
    if ( id < 0 || id >= int( cToothClassNames.size() ) )
        return "unknown";
    return cToothClassNames[id];
}

ToothClass toToothClass( std::string_view className )
{
    for ( int id = 0; id < int( cToothClassNames.size() ); ++id )
        if ( cToothClassNames[id] == className )
            return ToothClass( id );
    return ToothClass::Unknown;
}

ToothClass toToothClass( int classId )
{
    if ( classId < 0 || classId >= int( cToothClassNames.size() ) )
        return ToothClass::Unknown;
    return ToothClass( classId );
}
