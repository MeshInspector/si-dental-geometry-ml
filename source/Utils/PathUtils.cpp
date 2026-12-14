#include "PathUtils.h"

#include "MRMesh/MRStringConvert.h"

namespace PathUtils
{

std::string pathToString( const std::filesystem::path& path, const bool forwardSlashes )
{
    if ( forwardSlashes )
        return MR::asString( path.generic_u8string() );
    return MR::utf8string( path );
}

std::filesystem::path stringToPath( const std::string& pathStr )
{
    auto path = MR::pathFromUtf8( pathStr );
    path.make_preferred();
    return path;
}

} // namespace PathUtils
