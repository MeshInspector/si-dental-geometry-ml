#include "TaskConfig.h"

#include <Io/FileTransfer.h>
#include <MRMesh/MRSerializer.h>
#include <MRMesh/MRStringConvert.h>
#include <MRPch/MRJson.h>

#include <filesystem>
#include <iostream>

namespace Tasks
{

namespace
{
namespace fs = std::filesystem;

const std::vector<std::string> cTaskFields = { "scan", "output_ply", "output_bin", "output_status", "occlusalAiUrl",
                                               "cylindricalAiUrl", "hook", "hookToken", "metadata" };
} // namespace

MR::Expected<TaskConfig> loadTaskConfig( const std::string& taskPath )
{
    const fs::path taskFile = Io::localPath( taskPath );
    auto root = MR::deserializeJsonValue( taskFile );
    if ( !root )
        return MR::unexpected( "Failed to parse task json '" + taskPath + "': " + root.error() );
    const Json::Value& j = *root;
    const fs::path baseDir = taskFile.has_parent_path() ? taskFile.parent_path() : fs::path( "." );

    TaskConfig cfg;
    const auto ref = [&]( const char* name ) { return j[name].isString() ? Io::resolveRef( baseDir, j[name].asString() ) : std::string{}; };
    const auto text = [&]( const char* name ) { return j[name].isString() ? j[name].asString() : std::string{}; };

    cfg.scan = ref( "scan" );
    cfg.outputPly = ref( "output_ply" );
    cfg.outputBin = ref( "output_bin" );
    cfg.outputStatus = ref( "output_status" );
    cfg.occlusalAiUrl = text( "occlusalAiUrl" );
    cfg.cylindricalAiUrl = text( "cylindricalAiUrl" );
    cfg.hookUrl = text( "hook" );
    cfg.hookToken = text( "hookToken" );

    auto caseParams = parseCaseParams( j, "task json" );
    if ( !caseParams )
        return MR::unexpected( caseParams.error() );
    cfg.caseParams = std::move( *caseParams );

    auto metadata = Io::loadTaskMetadata( j );
    if ( !metadata )
        return MR::unexpected( "task json: " + metadata.error() );
    if ( *metadata )
    {
        cfg.hasMetadata = true;
        auto meta = parseCaseParams( **metadata, "metadata" );
        if ( !meta )
            return MR::unexpected( meta.error() );
        if ( meta->method && cfg.caseParams.method && *meta->method != *cfg.caseParams.method )
            std::cout << "The metadata overrides the method: " << *cfg.caseParams.method << " -> " << *meta->method
                      << std::endl;
        overrideWith( cfg.caseParams, *meta );
        cfg.unknownFields.metadata = Io::unknownMembers( **metadata, caseParamFields() );
    }
    if ( cfg.caseParams.method )
        cfg.method = *cfg.caseParams.method;

    std::vector<std::string> known = cTaskFields;
    known.insert( known.end(), caseParamFields().begin(), caseParamFields().end() );
    cfg.unknownFields.task = Io::unknownMembers( j, known );

    if ( cfg.scan.empty() )
        return MR::unexpected( "task json: \"scan\" is required" );
    if ( cfg.outputPly.empty() && cfg.outputBin.empty() )
        return MR::unexpected( "task json: at least one of \"output_ply\" / \"output_bin\" is required" );
    return cfg;
}

std::string statusTarget( const TaskConfig& cfg )
{
    if ( !cfg.outputStatus.empty() )
        return cfg.outputStatus;
    for ( const std::string* output : { &cfg.outputPly, &cfg.outputBin } )
    {
        if ( output->empty() || Io::isHttpUrl( *output ) )
            continue;
        const fs::path p = Io::localPath( *output );
        return MR::utf8string( p.has_parent_path() ? p.parent_path() / "status.json" : fs::path( "status.json" ) );
    }
    return {};
}

void printTaskConfig( const TaskConfig& cfg )
{
    const auto orElse = []( const std::string& value, const char* fallback )
    { return value.empty() ? std::string( fallback ) : value; };

    std::cout << "Task:\n"
              << "  method       = " << cfg.method << "\n"
              << "  scan         = " << cfg.scan << "\n"
              << "  output ply   = " << orElse( cfg.outputPly, "<none>" ) << "\n"
              << "  output bin   = " << orElse( cfg.outputBin, "<none>" ) << "\n"
              << "  status json  = " << orElse( statusTarget( cfg ), "<none>" ) << "\n"
              << "  metadata     = " << ( cfg.hasMetadata ? "<given>" : "<none>" ) << "\n"
              << "  ignored      = " << orElse( Io::describe( cfg.unknownFields ), "<none>" ) << "\n"
              << "  occlusal ai  = " << orElse( cfg.occlusalAiUrl, "<default>" ) << "\n"
              << "  cylinder ai  = " << orElse( cfg.cylindricalAiUrl, "<default>" ) << "\n"
              << "  hook         = " << orElse( cfg.hookUrl, "<none>" ) << "\n"
              << "  hook token   = " << ( cfg.hookToken.empty() ? "<none>" : "<set>" ) << std::endl;
}

} // namespace Tasks
