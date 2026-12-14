#include "TaskMetadata.h"

#include <Io/FileTransfer.h>
#include <MRMesh/MRStringConvert.h>

#include <algorithm>

namespace Io
{

namespace
{
namespace fs = std::filesystem;

std::string join( const std::vector<std::string>& names )
{
    std::string out;
    for ( const std::string& name : names )
        out += ( out.empty() ? "" : ", " ) + name;
    return out;
}
} // namespace

std::string resolveRef( const fs::path& baseDir, const std::string& value )
{
    if ( value.empty() || isHttpUrl( value ) || value.starts_with( "file://" ) )
        return value;
    const fs::path p = MR::pathFromUtf8( value );
    return p.is_absolute() ? value : MR::utf8string( baseDir / p );
}

MR::Expected<std::optional<Json::Value>> loadTaskMetadata( const Json::Value& task )
{
    const Json::Value& md = task["metadata"];
    if ( md.isNull() )
        return std::optional<Json::Value>{};
    if ( !md.isObject() )
        return MR::unexpected( "\"metadata\": expected an object" );
    return std::optional<Json::Value>( md );
}

std::vector<std::string> unknownMembers( const Json::Value& object, const std::vector<std::string>& known )
{
    std::vector<std::string> unknown;
    if ( !object.isObject() )
        return unknown;
    for ( const std::string& name : object.getMemberNames() )
    {
        if ( std::find( known.begin(), known.end(), name ) == known.end() )
            unknown.push_back( name );
    }
    return unknown;
}

Json::Value toJson( const UnknownFields& unknown )
{
    const auto list = []( const std::vector<std::string>& names )
    {
        Json::Value out( Json::arrayValue );
        for ( const std::string& name : names )
            out.append( name );
        return out;
    };

    Json::Value out( Json::objectValue );
    if ( !unknown.task.empty() )
        out["task"] = list( unknown.task );
    if ( !unknown.metadata.empty() )
        out["metadata"] = list( unknown.metadata );
    return out;
}

std::string describe( const UnknownFields& unknown )
{
    std::string out;
    if ( !unknown.task.empty() )
        out += "task: " + join( unknown.task );
    if ( !unknown.metadata.empty() )
        out += ( out.empty() ? "" : "; " ) + std::string( "metadata: " ) + join( unknown.metadata );
    return out;
}

} // namespace Io
