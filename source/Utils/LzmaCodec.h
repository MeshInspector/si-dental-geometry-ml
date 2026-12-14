#pragma once
#include <Utils/exports.h>

#include <cstdint>
#include <iosfwd>
#include <vector>

// LZMA (.xz stream) codec, a copy of SmileInspector's WebServices/LzmaCodec: the two must stay
// compatible, because the results this service produces are read there

// compresses input into os; returns false if the stream ended in an error
UTILS_API bool compressLzma( const std::vector<uint8_t>& input, std::ostream& os );

// decompresses everything readable from is into output; returns false unless the whole stream was read
UTILS_API bool extractLzma( std::istream& is, std::vector<uint8_t>& output );
