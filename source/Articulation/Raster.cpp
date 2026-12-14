#include <Articulation/Raster.h>

#include <MRMesh/MRStringConvert.h>

#ifdef __EMSCRIPTEN__
#include <png.h>
#else
#include <libpng16/png.h>
#endif

#include <cstdio>
#include <cstring>

namespace Articulation
{
namespace
{

// Where the encoded bytes go: a file, or a buffer the caller owns. Exactly one of the two is set. Both
// members are raw pointers on purpose - see the note on the setjmp frame below
struct PngSink
{
    std::FILE* file = nullptr;
    std::vector<uint8_t>* bytes = nullptr;
};

// libpng's write callback for the buffer sink. noexcept deliberately: this runs inside libpng's own C
// frames, and an exception thrown through them would be undefined behaviour - so a failed allocation
// terminates here rather than unwinding into a place that cannot cope with it
void appendBytes( png_structp png, png_bytep data, png_size_t length ) noexcept
{
    auto* out = static_cast<std::vector<uint8_t>*>( png_get_io_ptr( png ) );
    out->insert( out->end(), data, data + length );
}

// Everything libpng touches lives here, and nothing in this function has a destructor: libpng reports
// its errors by longjmp-ing back to the setjmp below, and a longjmp past a destructor would be both
// non portable and a leak. So the row buffer and the file are owned by the caller and only a raw
// pointer comes in, which is what keeps this frame free of anything that needs unwinding.
//
// C4611 is MSVC saying that setjmp and C++ destruction mix badly. They do, which is exactly why this
// function is shaped the way it is; the compiler warns on any setjmp in C++ without looking at whether
// there is anything to destroy, so it is turned off here alone and nowhere else.
#ifdef _MSC_VER
#pragma warning( push )
#pragma warning( disable : 4611 )
#endif
bool writePng( PngSink sink, const MR::Vector2i& resolution, int bitsPerChannel,
    const uint16_t* samples, uint8_t* row, size_t rowBytes )
{
    png_structp png = png_create_write_struct( PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr );
    if ( !png )
        return false;
    png_infop info = png_create_info_struct( png );
    if ( !info )
    {
        png_destroy_write_struct( &png, nullptr );
        return false;
    }
    if ( setjmp( png_jmpbuf( png ) ) )
    {
        png_destroy_write_struct( &png, &info );
        return false;
    }

    if ( sink.file )
        png_init_io( png, sink.file );
    else
        png_set_write_fn( png, sink.bytes, &appendBytes, nullptr );
    png_set_IHDR( png, info, resolution.x, resolution.y, bitsPerChannel, PNG_COLOR_TYPE_RGB,
        PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT );
    png_write_info( png, info );

    // png keeps 16 bit samples big endian; our buffer is in host order
    if ( bitsPerChannel == 16 )
        png_set_swap( png );

    // the first row of the raster is the bottom one of the picture
    const size_t rowSamples = size_t( resolution.x ) * 3;
    for ( int y = resolution.y - 1; y >= 0; --y )
    {
        const uint16_t* line = samples + size_t( y ) * rowSamples;
        if ( bitsPerChannel == 16 )
            std::memcpy( row, line, rowBytes );
        else
            for ( size_t i = 0; i < rowSamples; ++i )
                row[i] = uint8_t( line[i] );
        png_write_row( png, row );
    }
    png_write_end( png, nullptr );
    png_destroy_write_struct( &png, &info );
    return true;
}
#ifdef _MSC_VER
#pragma warning( pop )
#endif

bool fits( const Raster& raster )
{
    const int width = raster.resolution.x;
    const int height = raster.resolution.y;
    return width > 0 && height > 0 && raster.samples.size() == size_t( width ) * height * 3;
}

// the row buffer the setjmp frame is not allowed to own, and the call that uses it
bool encode( const Raster& raster, PngSink sink )
{
    const size_t rowBytes = size_t( raster.resolution.x ) * 3 * ( raster.bitsPerChannel == 16 ? 2 : 1 );
    std::vector<uint8_t> row( rowBytes );
    return writePng(
        sink, raster.resolution, raster.bitsPerChannel, raster.samples.data(), row.data(), rowBytes );
}

std::FILE* openBinary( const std::filesystem::path& path )
{
#ifdef _WIN32
    std::FILE* file = nullptr;
    _wfopen_s( &file, path.wstring().c_str(), L"wb" );
    return file;
#else
    return std::fopen( MR::utf8string( path ).c_str(), "wb" );
#endif
}

} // namespace

Raster::Raster( const MR::Vector2i& resolution, int bitsPerChannel )
    : resolution( resolution )
    , bitsPerChannel( bitsPerChannel == 8 ? 8 : 16 )
    , samples( size_t( resolution.x ) * resolution.y * 3, 0 )
{}

MR::Expected<void> saveRgbPng( const Raster& raster, const std::filesystem::path& path )
{
    if ( !fits( raster ) )
        return MR::unexpected( "the raster does not match its resolution" );

    std::FILE* file = openBinary( path );
    if ( !file )
        return MR::unexpected( "cannot open for writing " + MR::utf8string( path ) );
    const bool ok = encode( raster, { .file = file } );
    std::fclose( file );

    if ( !ok )
        return MR::unexpected( "cannot write " + MR::utf8string( path ) );
    return {};
}

MR::Expected<std::vector<uint8_t>> encodeRgbPng( const Raster& raster )
{
    if ( !fits( raster ) )
        return MR::unexpected( "the raster does not match its resolution" );

    std::vector<uint8_t> bytes;
    // a 640 x 640 16 bit picture of teeth comes out around 200 kB; one growth is cheaper than twenty
    bytes.reserve( 256u * 1024u );
    if ( !encode( raster, { .bytes = &bytes } ) )
        return MR::unexpected( "cannot encode the picture as a png" );
    return bytes;
}

} // namespace Articulation
