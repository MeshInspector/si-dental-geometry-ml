#include "AiArticulation.h"

#include <MRMesh/MRBase64.h>
#include <MRPch/MRJson.h>
#include <MRPch/MRSpdlog.h>
#include <MRViewer/MRWebRequest.h>

#include <chrono>
#include <string>

namespace Io
{

namespace
{
constexpr const char* cLogName = "AiArticulation";
// the first (cold-start) request loads the model on CPU, so give it a generous timeout
constexpr int cRequestTimeoutMs = 5 * 60 * 1000; // 5 min
// a normal answer is a few hundred bytes; what this cuts is an error page, and its head says enough
constexpr size_t cMaxKeptResponse = 4000;

// reads a vector written as an object; missing components read as zero, which a caller notices as a
// quaternion that is not a unit one
MR::Vector3f readVector( const Json::Value& v )
{
    return { v["x"].asFloat(), v["y"].asFloat(), v["z"].asFloat() };
}

std::uint32_t bigEndian32( const std::uint8_t* p )
{
    return ( std::uint32_t( p[0] ) << 24 ) | ( std::uint32_t( p[1] ) << 16 ) | ( std::uint32_t( p[2] ) << 8 )
        | std::uint32_t( p[3] );
}

// What the model reads before it decodes anything: the IHDR chunk every png opens with. Its fields sit
// at fixed offsets - width and height at 16 and 20, bit depth at 24, color type at 25
void readPngHeader( const std::vector<std::uint8_t>& png, ArticulationExchange& exchange )
{
    exchange.pngBytes = png.size();
    if ( png.size() < 29 )
        return;
    exchange.pngSize = { int( bigEndian32( png.data() + 16 ) ), int( bigEndian32( png.data() + 20 ) ) };
    exchange.pngBitDepth = png[24];
    exchange.pngColorType = png[25];
}

std::string head( const std::string& text )
{
    return text.size() <= cMaxKeptResponse ? text : text.substr( 0, cMaxKeptResponse ) + "...";
}

// the transport's own account of a failed request, from what MR::WebRequest puts in `code` and `error`
std::string transportFailure( const Json::Value& response, const std::string& url )
{
    const int code = response["code"].asInt();
    const std::string error = response["error"].isString() ? response["error"].asString() : std::string{};
    if ( code == 0 )
        return "nobody answers at " + url + ( error.empty() ? "" : " (" + error + ")" )
            + " - is the model container running, and mapped to that port?";
    return "HTTP " + std::to_string( code ) + " from " + url + ( error.empty() ? "" : ": " + error );
}
} // namespace

const std::string& defaultArticulationUrl()
{
    // the articulation model, next to stage1_occlusal_model_v3 (9002) and stage2_cylindrical (9102)
    static const std::string url = "http://localhost:9200/2015-03-31/functions/function/invocations";
    return url;
}

std::string articulationRequestBody( const std::vector<std::uint8_t>& pngBytes )
{
    Json::Value requestJson;
    requestJson["image_png_b64"] = MR::encode64( pngBytes.data(), pngBytes.size() );
    return Json::FastWriter{}.write( requestJson );
}

MR::Expected<ArticulationPrediction> runArticulationImage(
    const std::vector<std::uint8_t>& pngBytes, const std::string& aiUrl, ArticulationExchange* exchange )
{
    ArticulationExchange own;
    ArticulationExchange& ex = exchange ? *exchange : own;
    ex = {};
    ex.url = aiUrl.empty() ? defaultArticulationUrl() : aiUrl;
    readPngHeader( pngBytes, ex );

    const auto fail = [&]( const std::string& why ) -> MR::Expected<ArticulationPrediction>
    {
        spdlog::error( "{}: {}", cLogName, why );
        return MR::unexpected( why );
    };

    if ( pngBytes.empty() )
        return fail( "the picture is empty" );

    // 1. the payload: the same envelope both segmentation networks take, so the model side of it is
    //    already familiar - only the picture inside it is a 16 bit RGB one
    const std::string requestBody = articulationRequestBody( pngBytes );

    // 2. POST it synchronously; the callback runs inline before send() returns
    Json::Value response;
    MR::WebRequest req( ex.url );
    req.setMethod( MR::WebRequest::Method::Post );
    req.setHeaders( { { "Content-Type", "application/json" } } );
    req.setBody( requestBody );
    req.setTimeout( cRequestTimeoutMs );
    req.setAsync( false );
    req.setLogName( cLogName );
    const auto started = std::chrono::steady_clock::now();
    req.send( [&response]( const Json::Value& r ) { response = r; } );
    ex.seconds = std::chrono::duration<float>( std::chrono::steady_clock::now() - started ).count();
    ex.httpCode = response["code"].asInt();
    if ( response["text"].isString() )
        ex.response = head( response["text"].asString() );

    auto parsed = MR::parseResponse( response );
    if ( !parsed )
        return fail( transportFailure( response, ex.url ) );

    // 3. the model's own refusal: an HTTP 200 whose body carries an error object in place of a
    //    prediction. Its message is the most exact diagnosis there is, so it is passed on verbatim
    const Json::Value& error = ( *parsed )["error"];
    if ( error.isObject() )
        return fail( "the model refused the request - " + error["type"].asString() + ": "
            + error["message"].asString() );

    // 4. the answer: the seven numbers, named the way the training labels name them
    const Json::Value& prediction = ( *parsed )["prediction"];
    const Json::Value& quaternion = prediction["quaternion"];
    const Json::Value& translation = prediction["translation"];
    if ( !quaternion.isObject() || !translation.isObject() )
        return fail( "the answer has no 'prediction.quaternion' / 'prediction.translation' object; it reads: "
            + ex.response );

    ArticulationPrediction out;
    out.rotation = { quaternion["w"].asFloat(), quaternion["x"].asFloat(), quaternion["y"].asFloat(),
                     quaternion["z"].asFloat() };
    out.translation = readVector( translation );
    if ( prediction["confidence"].isNumeric() )
        out.confidence = prediction["confidence"].asFloat();
    out.degenerateRotation = prediction["diagnostics"]["degenerate_rotation"].asBool();
    out.modelId = ( *parsed )["model"]["id"].asString();

    // A quaternion off the unit sphere is not a rotation, and normalizing it silently would hide a
    // network that is drifting. Refuse it instead, and say by how much it missed
    const float norm = out.rotation.norm();
    if ( !( norm > 0.9f && norm < 1.1f ) )
        return fail( "the answered quaternion has norm " + std::to_string( norm ) + ", which is not a rotation" );
    out.rotation = out.rotation.normalized();

    if ( out.degenerateRotation )
        spdlog::warn( "{}: the model flags its rotation as degenerate - it answered the identity in its place "
                      "and kept the translation", cLogName );
    return out;
}

} // namespace Io
