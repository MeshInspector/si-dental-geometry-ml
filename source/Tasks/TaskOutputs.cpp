#include "TaskOutputs.h"

#include <Geometry/Dental/ToothNotation.h>
#include <Io/FileTransfer.h>
#include <MRMesh/MRMesh.h>
#include <MRMesh/MRMeshSave.h>
#include <MRMesh/MRSaveSettings.h>
#include <Utils/LzmaCodec.h>

#include <cstdint>
#include <fstream>
#include <vector>

namespace Tasks
{

namespace
{
namespace fs = std::filesystem;

// one byte per face: the number of the tooth inside its jaw, 0 where there is no tooth (see TaskOutputs.h)
std::vector<uint8_t> faceTeethNumbers( const MR::Mesh& mesh, const SegmentedJaw& jaw )
{
    std::vector<uint8_t> faceTeeth( mesh.topology.faceSize(), 0 );
    for ( const ToothSegment& tooth : jaw.teeth )
    {
        const int universal = fdiToUniversal( tooth.cls.fdi );
        if ( universal == 0 )
            continue; // the tooth got no number: its faces stay "no tooth"

        const uint8_t toothInJaw = uint8_t( ( universal - 1 ) % 16 + 1 );
        for ( const MR::FaceId f : tooth.faces )
            faceTeeth[f] = toothInJaw;
    }
    return faceTeeth;
}
} // namespace

MR::Expected<void> writePly(
    const std::string& target, const MR::Mesh& mesh, const SegmentedJaw& jaw, const fs::path& file )
{
    if ( target.empty() )
        return {};

    const MR::FaceColors faceColors = toothColors( mesh, jaw );
    MR::SaveSettings saveSettings;
    saveSettings.primitiveColors = &faceColors.vec_;

    if ( auto res = MR::MeshSave::toPly( mesh, file, saveSettings ); !res )
        return MR::unexpected( "Failed to save output ply: " + res.error() );
    return Io::upload( file, target );
}

MR::Expected<void> writeBin(
    const std::string& target, const MR::Mesh& mesh, const SegmentedJaw& jaw, const fs::path& file )
{
    if ( target.empty() )
        return {};

    const std::vector<uint8_t> faceTeeth = faceTeethNumbers( mesh, jaw );
    {
        std::ofstream os( file, std::ios::binary );
        if ( !os )
            return MR::unexpected( "Failed to create the output bin file" );
        if ( !compressLzma( faceTeeth, os ) )
            return MR::unexpected( "Failed to compress the output bin file" );
    }
    return Io::upload( file, target );
}

} // namespace Tasks
