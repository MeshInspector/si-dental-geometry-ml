#pragma once

#include "exports.h"

#include <MRPch/MRFmt.h>
#include <concepts>
#include <string>
#include <exception>
#include <string_view>
#include <functional>

namespace MLHelpers
{
[[noreturn]] UTILS_API void fatalError( const std::string& message );
} // namespace MLHelpers
