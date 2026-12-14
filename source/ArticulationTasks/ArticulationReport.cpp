#include "ArticulationReport.h"

#include <MRMesh/MRConstants.h>
#include <MRMesh/MRSerializer.h>
#include <MRPch/MRJson.h>

#include <algorithm>
#include <cmath>
#include <iostream>

namespace Tasks
{

namespace
{

// named rather than positional: an order nobody has to remember cannot be got wrong. The same shape the
// training set writes, so a label and an answer are read by one piece of code on the network's side
Json::Value toJson( const MR::Vector3f& v )
{
    Json::Value out( Json::objectValue );
    out["x"] = v.x;
    out["y"] = v.y;
    out["z"] = v.z;
    return out;
}

Json::Value toJson( const MR::Quaternionf& q )
{
    Json::Value out( Json::objectValue );
    out["w"] = q.a; // MR::Quaternionf keeps the real part first, as a, b, c, d
    out["x"] = q.b;
    out["y"] = q.c;
    out["z"] = q.d;
    return out;
}

// A transform as the seven numbers, about the origin: p' = q * p + t, and nothing else to agree on. The
// network's own answer is about the center of the picture instead, and is reported that way where it
// belongs - but the answer of the task is what a caller applies to a mesh, so it carries no center
Json::Value toPoseJson( const MR::AffineXf3f& xf )
{
    const Articulation::Pose pose = Articulation::fromXf( xf, MR::Vector3f() );
    Json::Value out( Json::objectValue );
    out["quaternion"] = toJson( pose.rotation );
    out["translation"] = toJson( pose.translation );
    return out;
}

// the same transform as three rows of four, for a caller that would rather not build it from a
// quaternion. Row major, the translation in the last column
Json::Value toMatrixJson( const MR::AffineXf3f& xf )
{
    Json::Value rows( Json::arrayValue );
    for ( int r = 0; r < 3; ++r )
    {
        Json::Value row( Json::arrayValue );
        for ( int c = 0; c < 3; ++c )
            row.append( xf.A[r][c] );
        row.append( xf.b[r] );
        rows.append( std::move( row ) );
    }
    return rows;
}

Json::Value toJson( const JawReport& jaw )
{
    Json::Value out( Json::objectValue );
    out["occlusal"] = toJson( jaw.occlusal );
    out["occlusal_source"] = jaw.occlusalGiven ? "the task" : "estimated from the scan";
    Json::Value fdi( Json::arrayValue );
    for ( const int number : jaw.fdi )
        fdi.append( number );
    out["teeth"] = std::move( fdi );
    if ( !jaw.jawTypeMismatch.empty() )
        out["warning"] = jaw.jawTypeMismatch;
    return out;
}

Json::Value toJson( const Articulation::PairImage& picture, const Articulation::CanvasParams& canvas )
{
    Json::Value depth( Json::objectValue );
    depth["from"] = picture.minDepthMm;
    depth["to"] = picture.maxDepthMm;

    Json::Value out( Json::objectValue );
    out["width"] = canvas.resolution.x;
    out["height"] = canvas.resolution.y;
    out["mm_per_pixel"] = canvas.mmPerPixel;
    out["bits_per_channel"] = canvas.bitsPerChannel;
    out["mm_per_level"] = canvas.mmPerLevel();
    out["max_level"] = canvas.maxLevel();
    out["level_stride"] = canvas.levelStride();
    out["depth_range_mm"] = canvas.depthRangeMm;
    out["plane_headroom_mm"] = canvas.planeHeadroomMm;
    out["depth_used_mm"] = std::move( depth );
    out["lower_pixels"] = Json::UInt64( picture.lowerPixels );
    out["upper_pixels"] = Json::UInt64( picture.upperPixels );
    out["clipped_pixels"] = Json::UInt64( picture.clippedPixels );
    return out;
}

// The network's side of the report: whether one was asked, what it was sent, what came back. A network
// that was asked and did not answer leaves its error here, next to the exchange it failed in
Json::Value networkJson( const ArticulationTaskConfig& cfg, const Articulation::ArticulateResult* job )
{
    Json::Value network( Json::objectValue );
    const bool asked = !cfg.asksNoNetwork();
    network["asked"] = asked;
    network["url"] = asked
        ? ( cfg.articulationAiUrl.empty() ? Io::defaultArticulationUrl() : cfg.articulationAiUrl )
        : std::string( "none" );
    if ( !job || !asked )
        return network;

    const Io::ArticulationExchange& exchange = job->exchange;
    network["png_bytes"] = Json::UInt64( exchange.pngBytes );
    network["http_code"] = exchange.httpCode;
    network["seconds"] = exchange.seconds;
    network["answered"] = job->prediction.has_value();
    if ( !job->networkError.empty() )
    {
        network["error"] = job->networkError;
        if ( !exchange.response.empty() )
            network["response"] = exchange.response; // the body as it came, for when the error is not enough
    }
    if ( !job->prediction )
        return network;

    const Io::ArticulationPrediction& prediction = *job->prediction;
    network["model_id"] = prediction.modelId;
    network["quaternion"] = toJson( prediction.rotation );
    network["translation"] = toJson( prediction.translation );
    network["degenerate_rotation"] = prediction.degenerateRotation;
    if ( prediction.confidence )
        network["confidence"] = *prediction.confidence;
    // the network speaks the picture's own frame; `transform` is what that comes to in the world, and
    // the only thing a caller applies
    network["frame"] = "the lower jaw's frame the picture is drawn in: x across it, y up it, z down the "
                       "rays, the origin in the middle of the picture";
    network["origin_canvas_mm"] = toJson( Articulation::canvasOriginMm( cfg.canvas ) );
    network["origin_world"] = toJson( job->rotationCenter );
    return network;
}

// The settling's side of the report: whether it ran, what it did to the network's answer, how the run
// went. Its transform is in the lower scan's coordinates, on top of `network * alignment`
Json::Value settleJson( const ArticulationTaskConfig& cfg, const Articulation::ArticulateResult* job )
{
    Json::Value settle( Json::objectValue );
    settle["asked"] = cfg.postprocess;
    if ( !cfg.postprocess )
    {
        settle["applied"] = false;
        settle["reason"] = "the task asked for none (\"postprocess\": false)";
        return settle;
    }
    if ( !job || !job->settle )
    {
        settle["applied"] = false;
        if ( job )
            settle["reason"] = "the network gave no answer to settle from";
        return settle;
    }

    const Articulation::SettleResult& result = *job->settle;
    if ( !result.applied() )
    {
        settle["applied"] = false;
        settle["reason"] = result.skipped;
        return settle;
    }
    const Json::Value pose = toPoseJson( result.xf );
    settle["applied"] = true;
    settle["lower_faces"] = result.lowerFaces; // of the two chewing surfaces the settling ran on
    settle["upper_faces"] = result.upperFaces;
    settle["quaternion"] = pose["quaternion"];
    settle["translation"] = pose["translation"];
    settle["matrix"] = toMatrixJson( result.xf );
    settle["applies_to"] = "the points of scan_upper after alignment and the network's correction, in the "
                           "coordinates of scan_lower";
    settle["down"] = toJson( result.down );
    settle["steps"] = result.steps;
    settle["at_rest"] = result.atRest;
    settle["contacts"] = result.contacts;
    settle["seconds"] = result.seconds;
    // how far it took the jaw from the network's answer: the turn of the correction, and its shift about
    // the origin of scan_lower's coordinates
    const Articulation::Pose moved = Articulation::fromXf( result.xf, MR::Vector3f() );
    const float w = std::clamp( std::abs( moved.rotation.a ), 0.f, 1.f );
    settle["moved_deg"] = 2.f * std::acos( w ) * 180.f / MR::PI_F;
    settle["moved_mm"] = moved.translation.length();
    return settle;
}

} // namespace

void ArticulationReport::fill( const Articulation::ArticulateResult& result )
{
    lower.occlusal = result.lower.occlusal;
    upper.occlusal = result.upper.occlusal;
    articulated = result;
}

void TaskLog::say( const std::string& line )
{
    std::cout << line << std::endl;
    lines_.push_back( line );
}

std::string buildArticulationReport(
    const ArticulationTaskConfig& cfg, const ArticulationReport& report, const std::string& error )
{
    Json::Value root( Json::objectValue );
    root["status"] = error.empty() ? "ok" : "error";
    if ( !error.empty() )
        root["error"] = error;
    root["task"] = "articulation";
    root["caseName"] = cfg.caseName;
    if ( !cfg.unknownFields.empty() )
        root["unknown_fields"] = Io::toJson( cfg.unknownFields );
    if ( !report.fallback.empty() )
        root["fallback"] = report.fallback;

    const Articulation::ArticulateResult* job = report.articulated ? &*report.articulated : nullptr;

    // The answer: what to apply to the upper scan, in the coordinates the two files arrived in. Both
    // forms of the one transform, so neither side has to convert. Only when there is one: a network that
    // was asked and gave nothing leaves the alignment alone behind, and that must not be read as the answer
    if ( job && job->networkError.empty() )
    {
        Json::Value answer = toPoseJson( job->answer );
        answer["matrix"] = toMatrixJson( job->answer );
        answer["applies_to"] = "the points of scan_upper, in its own coordinates";
        answer["yields"] = "those points in the coordinates of scan_lower, in occlusion";
        answer["convention"] = "p' = quaternion * p + translation";
        root["transform"] = std::move( answer );
    }
    // How the answer was made: the coarse alignment, and the network's correction on top of it. The two
    // multiply back into `transform`, and they are what can be wrong separately
    if ( job )
        root["alignment"] = toPoseJson( job->alignment );
    root["network"] = networkJson( cfg, job );
    root["settle"] = settleJson( cfg, job );

    Json::Value jaws( Json::objectValue );
    jaws["upper"] = toJson( report.upper );
    jaws["lower"] = toJson( report.lower );
    root["jaws"] = std::move( jaws );

    if ( job )
        root["picture"] = toJson( job->picture, cfg.canvas );
    if ( !cfg.outputImage.empty() )
        root["output_image"] = cfg.outputImage;

    // the console log, verbatim: this task writes no files, so without it a failed run leaves the caller
    // with a message and no account of how far it got
    Json::Value log( Json::arrayValue );
    for ( const std::string& line : report.log.lines() )
        log.append( line );
    root["log"] = std::move( log );

    auto text = MR::serializeJsonValue( root );
    return text ? *text : std::string( "{\"status\":\"error\",\"error\":\"failed to serialize the report\"}" );
}

} // namespace Tasks
