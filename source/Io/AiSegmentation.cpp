#include "AiSegmentation.h"

#include <MRViewer/MRWebRequest.h>
#include <MRIOExtras/MRPng.h>
#include <MRMesh/MRImage.h>
#include <MRMesh/MRBase64.h>
#include <MRPch/MRJson.h>
#include <MRPch/MRSpdlog.h>

#include <sstream>

namespace Io
{

namespace
{
// local AWS Lambda Runtime Interface Emulator endpoints of the two networks
// (see the stage1_occlusal_model_v3 / stage2_cylindrical_model_v2 READMEs in ml-ios-segmentation)
const std::string cOcclusalInvocationUrl = "http://localhost:9002/2015-03-31/functions/function/invocations";
const std::string cCylindricalInvocationUrl = "http://localhost:9102/2015-03-31/functions/function/invocations";
// the first (cold-start) request loads the model on CPU, so give it a generous timeout
const int cRequestTimeoutMs = 5 * 60 * 1000; // 5 min

// the shared core of both networks: POST { "image_png_b64": ... } and read back
// prediction.instance_mask_png_b64 + prediction.instances[]. logName only labels the log records.
std::optional<InstanceSegmentationResult> runInstanceSegmentation(
    const MR::Image& image, const std::string& url, const char* logName )
{
    // 1. encode the input image as a PNG in memory (no temporary files)
    std::ostringstream pngStream( std::ios::binary );
    if ( auto res = MR::ImageSave::toPng( image, pngStream ); !res )
    {
        spdlog::error( "{}: failed to encode the image to PNG: {}", logName, res.error() );
        return {};
    }
    const std::string pngBytes = pngStream.str();

    // 2. base64-encode the PNG and wrap it into the JSON payload expected by the Lambda
    Json::Value requestJson;
    requestJson["image_png_b64"] = MR::encode64(
        reinterpret_cast<const std::uint8_t*>( pngBytes.data() ), pngBytes.size() );
    const std::string requestBody = Json::FastWriter{}.write( requestJson );

    // 3. POST the request synchronously and capture the response
    Json::Value response;
    MR::WebRequest req( url );
    req.setMethod( MR::WebRequest::Method::Post );
    req.setHeaders( { { "Content-Type", "application/json" } } );
    req.setBody( requestBody );
    req.setTimeout( cRequestTimeoutMs );
    req.setAsync( false ); // synchronous: the callback runs inline before send() returns
    req.setLogName( logName );
    req.send( [&response] ( const Json::Value& r ) { response = r; } );

    // 4. validate the transport-level response and parse the JSON body
    auto parsed = MR::parseResponse( response );
    if ( !parsed )
    {
        spdlog::error( "{}: request failed: {}", logName, parsed.error() );
        return {};
    }
    const Json::Value& root = *parsed;

    // 5. extract the base64-encoded instance mask
    const Json::Value& maskField = root["prediction"]["instance_mask_png_b64"];
    if ( !maskField.isString() )
    {
        spdlog::error( "{}: response has no 'prediction.instance_mask_png_b64' field", logName );
        return {};
    }

    // 6. base64-decode -> PNG bytes -> Image
    const std::vector<std::uint8_t> maskPng = MR::decode64( maskField.asString() );
    std::istringstream maskStream(
        std::string( reinterpret_cast<const char*>( maskPng.data() ), maskPng.size() ),
        std::ios::binary );
    auto maskImage = MR::ImageLoad::fromPng( maskStream );
    if ( !maskImage )
    {
        spdlog::error( "{}: failed to decode returned mask PNG: {}", logName, maskImage.error() );
        return {};
    }

    // 7. read the per-instance predicted classes (color -> class_id/class_name/confidence)
    InstanceSegmentationResult out;
    out.mask = std::move( *maskImage );
    const Json::Value& instances = root["prediction"]["instances"];
    if ( instances.isArray() )
    {
        out.instances.reserve( instances.size() );
        for ( const Json::Value& inst : instances )
        {
            const Json::Value& c = inst["color"];
            if ( !c.isArray() || c.size() != 3u )
                continue; // a mask color is required to link the instance back to its faces

            AiInstance ai;
            ai.color = MR::Color( c[0].asInt(), c[1].asInt(), c[2].asInt() );
            ai.classId = inst["class_id"].isIntegral() ? inst["class_id"].asInt() : -1;
            ai.className = inst["class_name"].isString() ? inst["class_name"].asString() : std::string{};
            ai.confidence = inst["confidence"].isNumeric() ? inst["confidence"].asFloat() : 0.f;
            out.instances.push_back( std::move( ai ) );
        }
    }

    return out;
}
} // namespace

std::optional<InstanceSegmentationResult> runOcclusalImage( const MR::Image& heightMap, const std::string& aiUrl )
{
    return runInstanceSegmentation(
        heightMap, aiUrl.empty() ? cOcclusalInvocationUrl : aiUrl, "runOcclusalImage" );
}

std::optional<InstanceSegmentationResult> runCylindricalImage( const MR::Image& unwrap, const std::string& aiUrl )
{
    return runInstanceSegmentation(
        unwrap, aiUrl.empty() ? cCylindricalInvocationUrl : aiUrl, "runCylindricalImage" );
}

} // namespace Io
