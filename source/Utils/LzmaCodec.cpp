#include "LzmaCodec.h"

#include <lzma.h>

#include <array>
#include <istream>
#include <ostream>

namespace
{
constexpr size_t cBufSize = 4096;
}

bool compressLzma( const std::vector<uint8_t>& input, std::ostream& os )
{
    std::array<uint8_t, cBufSize> outputBuf;
    lzma_stream lzmaHandle = LZMA_STREAM_INIT;

    lzma_ret lzmaStatus = lzma_easy_encoder( &lzmaHandle, 0, LZMA_CHECK_NONE );
    if ( lzmaStatus != LZMA_OK )
        return false;

    lzma_action action = LZMA_RUN;
    lzmaHandle.next_in = input.data();
    lzmaHandle.avail_in = input.size();
    while ( os.good() && lzmaStatus == LZMA_OK )
    {
        if ( lzmaHandle.avail_in == 0 )
            action = LZMA_FINISH;

        lzmaHandle.next_out = outputBuf.data();
        lzmaHandle.avail_out = cBufSize;
        lzmaStatus = lzma_code( &lzmaHandle, action );

        os.write( reinterpret_cast<char*>( outputBuf.data() ), cBufSize - lzmaHandle.avail_out );
    }

    lzma_end( &lzmaHandle );
    return lzmaStatus == LZMA_STREAM_END;
}

bool extractLzma( std::istream& is, std::vector<uint8_t>& output )
{
    output.clear();
    std::array<uint8_t, cBufSize> inputBuf;
    std::array<uint8_t, cBufSize> outputBuf;
    lzma_stream lzmaHandle = LZMA_STREAM_INIT;

    lzma_ret lzmaStatus = lzma_stream_decoder( &lzmaHandle, UINT64_MAX, 0 );
    if ( lzmaStatus != LZMA_OK )
        return false;

    while ( is.good() && lzmaStatus == LZMA_OK )
    {
        is.read( reinterpret_cast<char*>( inputBuf.data() ), cBufSize );
        lzmaHandle.next_in = inputBuf.data();
        lzmaHandle.avail_in = size_t( is.gcount() );
        while ( lzmaHandle.avail_in > 0 && lzmaStatus == LZMA_OK )
        {
            lzmaHandle.next_out = outputBuf.data();
            lzmaHandle.avail_out = cBufSize;
            lzmaStatus = lzma_code( &lzmaHandle, LZMA_RUN );

            output.insert(
                std::end( output ), std::cbegin( outputBuf ),
                std::cbegin( outputBuf ) + cBufSize - lzmaHandle.avail_out );
        }
    }

    lzma_end( &lzmaHandle );
    return lzmaStatus == LZMA_STREAM_END;
}
