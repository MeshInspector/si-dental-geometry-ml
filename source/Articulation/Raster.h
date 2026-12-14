#pragma once
#include <Articulation/exports.h>
#include <MRMesh/MRExpected.h>
#include <MRMesh/MRVector2.h>

#include <cstdint>
#include <filesystem>
#include <vector>

namespace Articulation
{

// An RGB raster of the height map, three samples a pixel, row major, the first row at the bottom - the
// orientation MeshLib's own png writer uses, so these images stand the same way up as the segmentation
// ones. Samples are kept 16 bit wide whatever the depth asked for; the writer narrows them on the way
// out. PNG holds one bit depth for all three channels alike, so the depth belongs to the whole image
// and not to a channel - 8 or 16, both plain PNG that any viewer opens.
struct Raster
{
    MR::Vector2i resolution;
    int bitsPerChannel = 16;
    std::vector<uint16_t> samples; // 3 per pixel: r, g, b

    Raster() = default;
    ARTICULATION_API Raster( const MR::Vector2i& resolution, int bitsPerChannel );

    // the largest value a channel can hold, and 0 always means "nothing here"
    [[nodiscard]] uint16_t maxLevel() const { return bitsPerChannel == 8 ? 255 : 65535; }

    enum Channel
    {
        Red = 0,
        Green = 1,
        Blue = 2,
    };
    [[nodiscard]] uint16_t& at( size_t pixel, Channel channel ) { return samples[3 * pixel + channel]; }
};

ARTICULATION_API MR::Expected<void> saveRgbPng( const Raster& raster, const std::filesystem::path& path );

// The same png, into memory rather than onto a disk. This is the form the network takes it in: a
// picture on its way into a request body has no business touching a file system, and the caller then
// needs no temporary folder to own.
[[nodiscard]] ARTICULATION_API MR::Expected<std::vector<uint8_t>> encodeRgbPng( const Raster& raster );

} // namespace Articulation
