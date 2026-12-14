#include "LoadScan.h"

#include <MRMesh/MRMeshLoad.h>
#include <MRMesh/MRStringConvert.h>

MR::Expected<LoadedScan> loadScan( const std::filesystem::path& file )
{
    LoadedScan result;
    MR::MeshLoadSettings settings;
    settings.skippedFaceCount = &result.skippedFaceCount;

    auto mesh = MR::MeshLoad::fromAnySupportedFormat( file, settings );
    if ( !mesh )
        return MR::unexpected( "Failed to load scan mesh " + MR::utf8string( file ) + ": " + mesh.error() );

    result.mesh = std::move( *mesh );
    return result;
}
