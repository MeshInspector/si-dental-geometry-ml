#include "ArticulationTaskConfig.h"

#include <Io/FileTransfer.h>
#include <Io/TaskMetadata.h>
#include <MRMesh/MRSerializer.h>
#include <MRPch/MRJson.h>

#include <filesystem>
#include <iostream>

namespace Tasks
{

namespace
{
namespace fs = std::filesystem;

const std::vector<std::string> cTaskFields = { "scan_upper", "scan_lower", "output_status", "output_image",
                                               "output_ply_upper", "output_bin_upper", "output_ply_lower",
                                               "output_bin_lower", "occlusalAiUrl", "articulationAiUrl", "hook",
                                               "hookToken", "metadata" };

// what a task or its metadata may state about the case; the metadata's win
const std::vector<std::string> cCaseParamFields = { "caseName", "postprocess", "occlusal_upper", "occlusal_lower" };

MR::Expected<MR::Vector3f> readDirection( const Json::Value& value )
{
    if ( !value.isArray() || value.size() != 3u )
        return MR::unexpected( "expected an array of 3 numbers" );
    const MR::Vector3f v( value[0].asFloat(), value[1].asFloat(), value[2].asFloat() );
    if ( v.lengthSq() <= 0.f )
        return MR::unexpected( "expected a direction, got the zero vector" );
    return v.normalized(); // a direction, always: the rest of the code takes it as a unit one
}
} // namespace

MR::Expected<ArticulationTaskConfig> loadArticulationTaskConfig( const std::string& taskPath )
{
    const fs::path taskFile = Io::localPath( taskPath );
    auto root = MR::deserializeJsonValue( taskFile );
    if ( !root )
        return MR::unexpected( "Failed to parse articulation task json '" + taskPath + "': " + root.error() );
    const Json::Value& j = *root;
    const fs::path baseDir = taskFile.has_parent_path() ? taskFile.parent_path() : fs::path( "." );

    ArticulationTaskConfig cfg;
    const auto ref = [&]( const char* name )
    { return j[name].isString() ? Io::resolveRef( baseDir, j[name].asString() ) : std::string{}; };
    const auto text = [&]( const char* name )
    { return j[name].isString() ? j[name].asString() : std::string{}; };

    cfg.scanUpper = ref( "scan_upper" );
    cfg.scanLower = ref( "scan_lower" );
    cfg.outputStatus = ref( "output_status" );
    cfg.outputImage = ref( "output_image" );
    cfg.outputPlyUpper = ref( "output_ply_upper" );
    cfg.outputBinUpper = ref( "output_bin_upper" );
    cfg.outputPlyLower = ref( "output_ply_lower" );
    cfg.outputBinLower = ref( "output_bin_lower" );
    cfg.occlusalAiUrl = text( "occlusalAiUrl" );
    cfg.articulationAiUrl = text( "articulationAiUrl" );
    cfg.hookUrl = text( "hook" );
    cfg.hookToken = text( "hookToken" );

    // the case parameters, read the same way from the task and from its metadata; `where` names the
    // source in the error messages
    const auto readCaseParams = [&]( const Json::Value& src, const std::string& where ) -> MR::Expected<void>
    {
        if ( src["caseName"].isString() && !src["caseName"].asString().empty() )
            cfg.caseName = src["caseName"].asString();
        if ( src["postprocess"].isBool() )
            cfg.postprocess = src["postprocess"].asBool();

        // the two occlusal directions, each optional and each read the same way
        const auto readInto = [&]( const char* name, std::optional<MR::Vector3f>& target ) -> MR::Expected<void>
        {
            if ( !src.isMember( name ) )
                return {};
            auto direction = readDirection( src[name] );
            if ( !direction )
                return MR::unexpected( where + " \"" + name + "\": " + direction.error() );
            target = *direction;
            return {};
        };
        if ( auto res = readInto( "occlusal_upper", cfg.occlusalUpper ); !res )
            return res;
        return readInto( "occlusal_lower", cfg.occlusalLower );
    };
    if ( auto res = readCaseParams( j, "articulation task json" ); !res )
        return MR::unexpected( res.error() );

    auto metadata = Io::loadTaskMetadata( j );
    if ( !metadata )
        return MR::unexpected( "articulation task json: " + metadata.error() );
    if ( *metadata )
    {
        cfg.hasMetadata = true;
        if ( auto res = readCaseParams( **metadata, "metadata" ); !res )
            return MR::unexpected( res.error() );
        cfg.unknownFields.metadata = Io::unknownMembers( **metadata, cCaseParamFields );
    }

    std::vector<std::string> known = cTaskFields;
    known.insert( known.end(), cCaseParamFields.begin(), cCaseParamFields.end() );
    cfg.unknownFields.task = Io::unknownMembers( j, known );

    if ( cfg.scanUpper.empty() || cfg.scanLower.empty() )
        return MR::unexpected(
            "articulation task json: both \"scan_upper\" and \"scan_lower\" are required" );
    if ( cfg.outputStatus.empty() )
        return MR::unexpected( "articulation task json: \"output_status\" is required - the report is "
                               "the whole answer of this task, and there is no output file to put it next to" );
    return cfg;
}

void printArticulationTaskConfig( const ArticulationTaskConfig& cfg )
{
    const auto orElse = []( const std::string& value, const char* fallback )
    { return value.empty() ? std::string( fallback ) : value; };
    const auto orEstimated = []( const std::optional<MR::Vector3f>& v )
    {
        if ( !v )
            return std::string( "<estimated from the scan>" );
        return "[" + std::to_string( v->x ) + ", " + std::to_string( v->y ) + ", " + std::to_string( v->z ) + "]";
    };

    const Articulation::CanvasParams& canvas = cfg.canvas;
    std::cout << "Articulation task:\n"
              << "  case name        = " << cfg.caseName << "\n"
              << "  scan upper       = " << cfg.scanUpper << "\n"
              << "  scan lower       = " << cfg.scanLower << "\n"
              << "  occlusal upper   = " << orEstimated( cfg.occlusalUpper ) << "\n"
              << "  occlusal lower   = " << orEstimated( cfg.occlusalLower ) << "\n"
              << "  status json      = " << cfg.outputStatus << "\n"
              << "  output image     = " << orElse( cfg.outputImage, "<none>" ) << "\n"
              << "  output ply upper = " << orElse( cfg.outputPlyUpper, "<none>" ) << "\n"
              << "  output bin upper = " << orElse( cfg.outputBinUpper, "<none>" ) << "\n"
              << "  output ply lower = " << orElse( cfg.outputPlyLower, "<none>" ) << "\n"
              << "  output bin lower = " << orElse( cfg.outputBinLower, "<none>" ) << "\n"
              << "  occlusal ai      = " << orElse( cfg.occlusalAiUrl, "<default>" ) << "\n"
              << "  articulation ai  = "
              << ( cfg.asksNoNetwork() ? "<not asked>" : orElse( cfg.articulationAiUrl, "<default>" ) ) << "\n"
              << "  picture          = " << canvas.resolution.x << " x " << canvas.resolution.y << " px at "
              << canvas.mmPerPixel << " mm/px, " << canvas.bitsPerChannel << " bits a channel, window "
              << canvas.depthRangeMm << " mm from " << canvas.planeHeadroomMm << " mm above the plane\n"
              << "  postprocess      = " << ( cfg.postprocess ? "settle the teeth after the network" : "off" ) << "\n"
              << "  metadata         = " << ( cfg.hasMetadata ? "<given>" : "<none>" ) << "\n"
              << "  ignored          = " << orElse( Io::describe( cfg.unknownFields ), "<none>" ) << "\n"
              << "  hook             = " << orElse( cfg.hookUrl, "<none>" ) << "\n"
              << "  hook token       = " << ( cfg.hookToken.empty() ? "<none>" : "<set>" ) << std::endl;
}

} // namespace Tasks
