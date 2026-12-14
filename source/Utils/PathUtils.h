#pragma once
#include "exports.h"

#include <filesystem>
#include <string>

namespace PathUtils
{

UTILS_API std::string pathToString( const std::filesystem::path& path, const bool forwarSlashes = true );
UTILS_API std::filesystem::path stringToPath( const std::string& pathStr );

} // namespace PathUtils