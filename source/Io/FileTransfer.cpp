#include "FileTransfer.h"

#include <MRMesh/MRStringConvert.h>
#include <MRPch/MRJson.h>
#include <MRViewer/MRWebRequest.h>

#include <unordered_map>

namespace Io
{

namespace
{
namespace fs = std::filesystem;

// generous timeout: the scan may be large and the first AI request loads the model
const int cHttpTimeoutMs = 5 * 60 * 1000;

MR::Expected<void> checkHttpResponse( const Json::Value& response, const std::string& action )
{
    const int code = response["code"].asInt();
    if ( code == 0 )
        return MR::unexpected( "Connection error while " + action );
    if ( code < 200 || code >= 300 )
        return MR::unexpected( "HTTP " + std::to_string( code ) + " while " + action );
    return {};
}
} // namespace

bool isHttpUrl( const std::string& url )
{
    return url.starts_with( "http://" ) || url.starts_with( "https://" );
}

fs::path localPath( const std::string& url )
{
    std::string path = url;
    if ( path.starts_with( "file://" ) )
        path = path.substr( 7 );
    return MR::pathFromUtf8( path );
}

std::string extensionFromUrl( const std::string& url )
{
    const std::string path = url.substr( 0, url.find_first_of( "?#" ) );
    const auto slash = path.find_last_of( "/\\" );
    const std::string name = slash == std::string::npos ? path : path.substr( slash + 1 );
    const auto dot = name.find_last_of( '.' );
    return dot == std::string::npos ? std::string{} : name.substr( dot );
}

MR::Expected<void> download( const std::string& url, const fs::path& dest )
{
    if ( !isHttpUrl( url ) )
    {
        std::error_code ec;
        fs::copy_file( localPath( url ), dest, fs::copy_options::overwrite_existing, ec );
        if ( ec )
            return MR::unexpected( "Failed to copy " + url + ": " + ec.message() );
        return {};
    }

    MR::WebRequest req( url );
    req.setMethod( MR::WebRequest::Method::Get );
    req.setOutputPath( dest );
    req.setTimeout( cHttpTimeoutMs );
    req.setAsync( false );
    Json::Value response;
    req.send( [&response]( const Json::Value& r ) { response = r; } );
    return checkHttpResponse( response, "downloading " + url );
}

MR::Expected<void> upload( const fs::path& file, const std::string& url )
{
    if ( !isHttpUrl( url ) )
    {
        const fs::path dest = localPath( url );
        std::error_code ec;
        if ( dest.has_parent_path() )
            fs::create_directories( dest.parent_path(), ec );
        fs::copy_file( file, dest, fs::copy_options::overwrite_existing, ec );
        if ( ec )
            return MR::unexpected( "Failed to copy to " + url + ": " + ec.message() );
        return {};
    }

    MR::WebRequest req( url );
    req.setMethod( MR::WebRequest::Method::Put );
    req.setInputPath( file );
    req.setTimeout( cHttpTimeoutMs );
    req.setAsync( false );
    Json::Value response;
    req.send( [&response]( const Json::Value& r ) { response = r; } );
    return checkHttpResponse( response, "uploading to " + url );
}

MR::Expected<void> postJson( const std::string& url, const std::string& body, const std::string& token )
{
    std::unordered_map<std::string, std::string> headers;
    headers["Content-Type"] = "application/json";
    if ( !token.empty() )
        headers["X-Authorization"] = token;

    MR::WebRequest req( url );
    req.setMethod( MR::WebRequest::Method::Post );
    req.setHeaders( std::move( headers ) );
    req.setBody( body );
    req.setTimeout( cHttpTimeoutMs );
    req.setAsync( false );
    Json::Value response;
    req.send( [&response]( const Json::Value& r ) { response = r; } );
    return checkHttpResponse( response, "posting to " + url );
}

} // namespace Io
