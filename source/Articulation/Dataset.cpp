#include <Articulation/Dataset.h>

#include <MRMesh/MRConstants.h>
#include <MRMesh/MRSerializer.h>
#include <MRMesh/MRStringConvert.h>

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <limits>
#include <sstream>

namespace Articulation
{
namespace
{

// named rather than positional: an order nobody has to remember cannot be got wrong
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

std::string caseStem( const CaseData& caseData )
{
    return "articulation_" + caseData.caseName + "_" + caseData.caseId;
}

// running min and max of one measured quantity, so a summary states a range without a second pass
struct Extremes
{
    float min = std::numeric_limits<float>::max();
    float max = std::numeric_limits<float>::lowest();
    void add( float value )
    {
        min = std::min( min, value );
        max = std::max( max, value );
    }
};

MR::Expected<void> writeJson( const Json::Value& root, const std::filesystem::path& path )
{
    if ( const auto res = MR::serializeJsonValue( root, path ); !res )
        return MR::unexpected( "failed to write " + MR::utf8string( path ) + ": " + res.error() );
    return {};
}

float angleBetween( const MR::Vector3f& a, const MR::Vector3f& b )
{
    return std::acos( std::clamp( MR::dot( a, b ), -1.f, 1.f ) ) * 180.f / MR::PI_F;
}

float totalSeconds( const Timings& timings )
{
    float seconds = 0.f;
    for ( const TimingEntry& entry : timings )
        if ( !entry.child )
            seconds += entry.seconds;
    return seconds;
}

} // namespace

std::string sampleReport( const std::vector<SampleStat>& stats, const PipelineParams& params )
{
    const CanvasParams& canvas = params.canvas;
    const float width = float( canvas.resolution.x ) * canvas.mmPerPixel;
    const float height = float( canvas.resolution.y ) * canvas.mmPerPixel;

    Extremes depthMin, depthMax, refined, pushed;
    size_t clipped = 0;
    int clippedSamples = 0;
    int emptySamples = 0;
    float seconds = 0.f;
    for ( const auto& s : stats )
    {
        depthMin.add( s.minDepthMm );
        depthMax.add( s.maxDepthMm );
        refined.add( s.refinedDeg );
        pushed.add( s.pushedOutMm );
        clipped += s.clippedPixels;
        seconds += s.seconds;
        if ( s.clippedPixels > 0 )
            ++clippedSamples;
        if ( s.lowerPixels == 0 || s.upperPixels == 0 )
            ++emptySamples;
    }

    std::ostringstream out;
    out << std::fixed << std::setprecision( 2 );
    out << "articulation samples\n"
        << "canvas " << canvas.resolution.x << " x " << canvas.resolution.y << " px at "
        << std::setprecision( 3 ) << canvas.mmPerPixel << std::setprecision( 2 ) << " mm/px = " << width << " x "
        << height << " mm\n"
        << "depth window " << canvas.depthRangeMm << " mm below a plane " << canvas.planeHeadroomMm
        << " mm over the lower jaw's occlusal plane, " << canvas.bitsPerChannel << " bits a channel, " << canvas.levelCount()
        << " levels of " << std::setprecision( 6 ) << canvas.mmPerLevel() << " mm, stride "
        << canvas.levelStride() << "\n"
        << std::setprecision( 2 ) << "scatter: shift " << params.scatter.shiftMm
        << " mm, arbitrary turn; push out " << ( params.pushOut ? "on" : "off" ) << "\n"
        << "stirring: shift " << params.augmentation.shiftMm << " mm in plane, spin "
        << params.augmentation.spinDeg << " deg, tilt " << params.augmentation.tiltDeg << " deg\n"
        << "samples " << stats.size() << ", " << seconds << " s in all\n\n";

    if ( !stats.empty() )
    {
        out << "depth used, mm       " << depthMin.min << " .. " << depthMax.max << "\n"
            << "teeth turned, deg    " << refined.min << " .. " << refined.max << "\n";
        if ( params.pushOut )
            out << "pushed apart, mm     " << pushed.min << " .. " << pushed.max << "\n";
    }
    out << "samples losing pixels to the depth window: " << clippedSamples << " of " << stats.size() << ", "
        << clipped << " px in all\n"
        << "samples with an empty channel: " << emptySamples << " of " << stats.size() << "\n\n";

    out << "case\tindex\tstirred\tdepth_min\tdepth_max\trefined_deg\tpushed_mm\tlower_px\tupper_px"
           "\tclipped_px\tseconds\n";
    for ( const auto& s : stats )
        out << s.caseName << '\t' << s.index << '\t' << ( s.stirred ? 1 : 0 ) << '\t' << s.minDepthMm << '\t'
            << s.maxDepthMm << '\t' << s.refinedDeg << '\t' << s.pushedOutMm << '\t' << s.lowerPixels << '\t'
            << s.upperPixels << '\t' << s.clippedPixels << '\t' << s.seconds << '\n';
    return out.str();
}

DatasetWriter::DatasetWriter( std::filesystem::path outputFolder, PipelineParams params, unsigned seed )
    : outputFolder_( std::move( outputFolder ) )
    , params_( std::move( params ) )
    , rng_( seed )
{
    std::error_code ec;
    std::filesystem::create_directories( outputFolder_, ec );
}

MR::Expected<void> DatasetWriter::add( const CaseData& caseData )
{
    auto result = runPipeline( caseData, params_, rng_ );
    if ( !result )
        return MR::unexpected( result.error() );

    const CanvasParams& canvas = params_.canvas;
    const float refinedDeg = angleBetween( result->lower.occlusal, result->lower.occlusal0 );
    const float seconds = totalSeconds( result->timings );

    Json::Value root( Json::objectValue );
    root["case_name"] = caseData.caseName;
    root["case_id"] = caseData.caseId;
    root["width"] = canvas.resolution.x;
    root["height"] = canvas.resolution.y;
    root["mm_per_pixel"] = canvas.mmPerPixel;
    root["bits_per_channel"] = canvas.bitsPerChannel;
    root["mm_per_level"] = canvas.mmPerLevel();
    // depth = ( max_level - value ) / level_stride * mm_per_level; the stride is a power of two, so the
    // bits under one step are always zero and cost nothing to compress
    root["max_level"] = canvas.maxLevel();
    root["level_stride"] = canvas.levelStride();
    root["depth_range_mm"] = canvas.depthRangeMm;
    root["plane_headroom_mm"] = canvas.planeHeadroomMm;
    root["pushed_out_mm"] = result->pushedOutMm;

    // The frame every label is written in. It is the picture's own, so a network that sees the picture
    // knows it: the axes are the canvas axes and the origin is the same canvas point in every sample.
    // Everything a reader needs to lift a pixel into it is stated here rather than assumed
    Json::Value frame( Json::objectValue );
    frame["what"] = "the lower jaw's own frame: x across the picture, y up it (the facial direction), "
                    "z down the rays (against the occlusal direction); quaternion and translation of every "
                    "sample are written in it, the rotation about its origin";
    frame["origin_canvas_mm"] = toJson( canvasOriginMm( canvas ) );
    Json::Value originPx( Json::objectValue );
    originPx["x"] = 0.5f * float( canvas.resolution.x );
    originPx["y"] = 0.5f * float( canvas.resolution.y );
    frame["origin_px"] = std::move( originPx );
    frame["pixel_to_canvas_mm"] = "rays start at pixel centers: column i is x = (i + 0.5) * mm_per_pixel, "
                                  "row j counted from the BOTTOM of the picture is y = (j + 0.5) * mm_per_pixel, "
                                  "the stored value is z (see depth); local = canvas - origin_canvas_mm";
    frame["depth"] = "depth_mm = (max_level - value) / level_stride * mm_per_level; 0 is no surface";
    root["label_frame"] = std::move( frame );

    Json::Value channels( Json::objectValue );
    // the largest code is 28480, and 17 values a jaw - sixteen teeth and none - make 289 pairs even at
    // their tightest, so the numbers simply have nowhere to live in a byte
    channels["red"] = canvas.bitsPerChannel == 16
        ? "upper tooth fdi * 1000 + lower tooth fdi * 10, 0 where no tooth"
        : "unused: the tooth numbers do not fit in 8 bits";
    channels["green"] = "lower jaw, the faces the rays meet head on";
    channels["blue"] = "upper jaw, the faces the rays meet from behind";
    channels["zero"] = "no surface";
    root["channels"] = std::move( channels );

    Json::Value limits( Json::objectValue );
    limits["shift_mm"] = params_.augmentation.shiftMm;
    limits["spin_deg"] = params_.augmentation.spinDeg;
    limits["tilt_deg"] = params_.augmentation.tiltDeg;
    root["stirring_limits"] = std::move( limits );

    Json::Value list( Json::arrayValue );
    for ( int i = 0; i < int( result->samples.size() ); ++i )
    {
        const PipelineSample& sample = result->samples[i];
        const std::string stem = caseStem( caseData ) + "_" + std::to_string( i );
        if ( const auto res = saveRgbPng( sample.layout.raster, outputFolder_ / ( stem + ".png" ) ); !res )
            return MR::unexpected( res.error() );

        Json::Value depth( Json::objectValue );
        depth["from"] = sample.layout.minDepthMm;
        depth["to"] = sample.layout.maxDepthMm;

        Json::Value entry( Json::objectValue );
        entry["file_name"] = stem + ".png";
        entry["stirred"] = sample.stirred;
        entry["depth_used_mm"] = std::move( depth );
        entry["clipped_pixels"] = Json::UInt64( sample.layout.clippedPixels );
        entry["quaternion"] = toJson( sample.gt.rotation );
        entry["translation"] = toJson( sample.gt.translation );
        list.append( std::move( entry ) );

        stats_.push_back( { caseData.caseName, i, sample.stirred, sample.layout.minDepthMm, sample.layout.maxDepthMm,
                            refinedDeg, result->pushedOutMm, sample.layout.lowerPixels,
                            sample.layout.upperPixels, sample.layout.clippedPixels, i == 0 ? seconds : 0.f } );
    }
    root["samples"] = std::move( list );

    return writeJson( root, outputFolder_ / ( caseStem( caseData ) + ".json" ) );
}

} // namespace Articulation
