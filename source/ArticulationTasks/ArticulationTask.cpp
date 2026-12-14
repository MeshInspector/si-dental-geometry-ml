#include "ArticulationTask.h"

#include <ArticulationTasks/ArticulationReport.h>
#include <ArticulationTasks/ArticulationTaskConfig.h>

#include <Articulation/Articulate.h>
#include <Articulation/Pose.h>
#include <Articulation/Raster.h>
#include <Articulation/Segments.h>
#include <Geometry/Dental/ToothClass.h>
#include <Geometry/OcclusalDirection.h>
#include <Io/AiArticulation.h>
#include <Io/FileTransfer.h>
#include <Io/ReportDelivery.h>
#include <Jobs/Case/LoadScan.h>
#include <Jobs/Segmentation/OcclusalStage.h>
#include <MRMesh/MRMesh.h>
#include <MRMesh/MRUniqueTemporaryFolder.h>
#include <Tasks/TaskOutputs.h>
#include <Utils/Timings.h>

#include <filesystem>
#include <future>
#include <iostream>
#include <string>

// The flow of one articulation task. Everything it is made of lives next to it:
//   ArticulationTaskConfig - the task.json and its settings
//   ArticulationReport     - the status json, the log inside it, and the completion hook
// The geometry belongs to Articulation, the segmentation to Jobs, the transfers to Io; this file only
// puts them in order.

namespace
{
namespace fs = std::filesystem;
using namespace Tasks;

// One jaw, from a file to what the job takes: the mesh, the teeth on it and the direction it was first
// guessed to face. Nothing here knows about the other jaw
struct Jaw
{
    LoadedScan scan;
    Articulation::JawSegments segments;
    MR::Vector3f occlusal0;
};

// The occlusal direction of a scan: the one the task was given, or one estimated from the scan itself.
// The estimate is what the whole scheme was measured on, so the given one is the exception
MR::Expected<MR::Vector3f> resolveOcclusal(
    const std::optional<MR::Vector3f>& given, const MR::Mesh& mesh, const char* which, TaskLog& log )
{
    if ( given )
        return *given;

    log.say( std::string( "Estimating the occlusal direction of the " ) + which + " jaw from the scan..." );
    const auto estimated = Geometry::estimateOcclusalDirection( mesh );
    if ( !estimated )
        return MR::unexpected(
            std::string( which ) + " jaw: failed to estimate the occlusal direction of the scan" );
    return estimated->direction;
}

// Whether the teeth agree with the file the scan came in. The task is told which scan is which by the
// name of the field it arrived in, and that is what the numbering follows - but the network predicts
// tooth classes, and three of them belong to one jaw each, so a swapped pair can be caught and said out
// loud. It is only ever a warning: the caller named the fields, and the caller is the one who knows
std::string jawTypeMismatch( const SegmentedJaw& jaw, JawType expected )
{
    int agree = 0;
    int disagree = 0;
    for ( const ::ToothSegment& tooth : jaw.teeth )
    {
        const JawType says = toJawType( tooth.cls.toothClass );
        if ( says == JawType::Unknown )
            continue;
        if ( says == expected )
            ++agree;
        else
            ++disagree;
    }
    if ( disagree <= agree )
        return {};

    const char* expectedName = expected == JawType::Upper ? "upper" : "lower";
    return "the predicted tooth classes say this is not the " + std::string( expectedName )
        + " jaw (" + std::to_string( disagree ) + " teeth against " + std::to_string( agree )
        + "); the scans may have arrived in the wrong fields";
}

// A jaw from its file: load it, find its teeth with the segmentation network and hand them over as
// `outputPly` / `outputBin` when the task asked for them. Where the jaw stands is the job's business,
// not this one's. `expected` is which jaw the task said this is; it is what the teeth are numbered as
MR::Expected<Jaw> prepareJaw( const fs::path& file, const std::optional<MR::Vector3f>& givenOcclusal,
    JawType expected, const std::string& outputPly, const std::string& outputBin,
    const ArticulationTaskConfig& cfg, const fs::path& tempFolder, JawReport& out, TaskLog& log,
    Timings& timings )
{
    const char* which = expected == JawType::Upper ? "upper" : "lower";

    Jaw jaw;
    {
        StageTimer timer( timings, std::string( which ) + " load" );
        auto loaded = loadScan( file );
        if ( !loaded )
            return MR::unexpected( std::string( which ) + " jaw: " + loaded.error() );
        jaw.scan = std::move( *loaded );
    }
    // only the bin addresses faces by index across the process boundary; without it a skipped face costs
    // nothing but the geometry it took with it - worth saying, not worth failing over
    if ( jaw.scan.skippedFaceCount > 0 )
    {
        const std::string skipped = std::to_string( jaw.scan.skippedFaceCount ) + " faces of the " + which
            + " scan were skipped on load";
        if ( !outputBin.empty() )
            return MR::unexpected( skipped
                + ", so the face order no longer matches the input file and the bin result cannot be built" );
        log.say( "WARNING: " + skipped );
    }

    auto occlusal0 = resolveOcclusal( givenOcclusal, jaw.scan.mesh, which, log );
    if ( !occlusal0 )
        return MR::unexpected( occlusal0.error() );
    jaw.occlusal0 = *occlusal0;
    out.occlusalGiven = givenOcclusal.has_value();

    SegmentedJaw segmented;
    {
        StageTimer timer( timings, std::string( which ) + " segmentation" );
        OcclusalStageParams params;
        params.aiUrl = cfg.occlusalAiUrl;
        params.jawType = expected; // the task knows it: the numbering does not have to guess
        auto stage = runOcclusalStage( jaw.scan.mesh, *occlusal0, params );
        segmented = std::move( stage.jaw );
    }
    if ( segmented.teeth.empty() )
        return MR::unexpected( std::string( which )
            + " jaw: the segmentation network found no teeth, so there is nothing to articulate" );

    // named apart from the downloaded scan, which may be a ply itself
    const std::string segmentationFile = std::string( "segmentation-" ) + which;
    if ( auto res = writePly( outputPly, jaw.scan.mesh, segmented, tempFolder / ( segmentationFile + ".ply" ) ); !res )
        return MR::unexpected( std::string( which ) + " jaw: " + res.error() );
    if ( auto res = writeBin( outputBin, jaw.scan.mesh, segmented, tempFolder / ( segmentationFile + ".bin" ) ); !res )
        return MR::unexpected( std::string( which ) + " jaw: " + res.error() );

    out.jawTypeMismatch = jawTypeMismatch( segmented, expected );
    if ( !out.jawTypeMismatch.empty() )
        log.say( std::string( "WARNING: " ) + which + " jaw: " + out.jawTypeMismatch );

    out.fdi.reserve( segmented.teeth.size() );
    for ( const ::ToothSegment& tooth : segmented.teeth )
        out.fdi.push_back( tooth.cls.fdi );

    jaw.segments = Articulation::segmentsFromJaw( segmented );
    log.say( std::string( which ) + " jaw: " + std::to_string( segmented.teeth.size() ) + " teeth" );
    return jaw;
}

// The task itself, without the report - that tells its outcome, so the caller delivers it either way.
// Fills `report` as far as the task gets before failing, and `timings` with the stages worth naming.
MR::Expected<void> runTaskImpl(
    const ArticulationTaskConfig& cfg, const fs::path& tempFolder, ArticulationReport& report,
    Timings& timings )
{
    // 1. both jaws, each on its own: the mesh and the teeth the segmentation network found on it, and
    //    their segmentation files when the task asked for them
    //    downloads stay serial: MR::WebRequest reads its request map without a lock
    const fs::path lowerFile = tempFolder / ( "lower" + Io::extensionFromUrl( cfg.scanLower ) );
    if ( auto res = Io::download( cfg.scanLower, lowerFile ); !res )
        return MR::unexpected( "lower jaw: " + res.error() );
    const fs::path upperFile = tempFolder / ( "upper" + Io::extensionFromUrl( cfg.scanUpper ) );
    if ( auto res = Io::download( cfg.scanUpper, upperFile ); !res )
        return MR::unexpected( "upper jaw: " + res.error() );

    // the network call dominates, so the jaws run in parallel
    TaskLog upperLog;
    Timings upperTimings;
    auto upperFuture = std::async( std::launch::async, [&]
    {
        return prepareJaw( upperFile, cfg.occlusalUpper, JawType::Upper, cfg.outputPlyUpper,
            cfg.outputBinUpper, cfg, tempFolder, report.upper, upperLog, upperTimings );
    } );
    auto lower = prepareJaw( lowerFile, cfg.occlusalLower, JawType::Lower, cfg.outputPlyLower,
        cfg.outputBinLower, cfg, tempFolder, report.lower, report.log, timings );
    auto upper = upperFuture.get();
    report.log.append( upperLog );
    timings.insert( timings.end(), upperTimings.begin(), upperTimings.end() );
    if ( !lower )
        return MR::unexpected( lower.error() );
    if ( !upper )
        return MR::unexpected( upper.error() );

    // 2. everything else is the job, and it is the same call the plugin makes: where the jaws stand,
    //    the alignment, the picture, the network, the answer
    auto articulated = Articulation::articulate( { lower->scan.mesh, lower->segments, lower->occlusal0 },
        { upper->scan.mesh, upper->segments, upper->occlusal0 },
        { .canvas = cfg.canvas, .aiUrl = cfg.articulationAiUrl, .settle = cfg.postprocess } );
    if ( !articulated )
        return MR::unexpected( articulated.error() );
    for ( const TimingEntry& entry : articulated->timings )
        timings.push_back( entry );

    report.fill( *articulated );
    if ( cfg.asksNoNetwork() )
    {
        report.fallback = "no articulation network was asked (\"articulationAiUrl\": \"none\"), so the "
                          "answer is the coarse alignment alone and the correction is the identity";
        report.log.say( "The articulation network was not asked: " + report.fallback );
    }

    const Articulation::PairImage& picture = articulated->picture;
    report.log.say( "Picture: lower " + std::to_string( picture.lowerPixels ) + " px, upper "
        + std::to_string( picture.upperPixels ) + " px, depth " + std::to_string( picture.minDepthMm )
        + " .. " + std::to_string( picture.maxDepthMm ) + " mm, " + std::to_string( picture.clippedPixels )
        + " px past the window" );
    if ( articulated->prediction )
    {
        const Io::ArticulationExchange& exchange = articulated->exchange;
        report.log.say( "The articulation network (" + articulated->prediction->modelId + ") answered in "
            + std::to_string( exchange.seconds ) + " s"
            + ( articulated->prediction->degenerateRotation
                    ? ", and flags its rotation as degenerate - the identity stands in for it"
                    : "" ) );
    }

    if ( articulated->settle && !articulated->settle->applied() )
        report.log.say( "WARNING: no settling after the network: " + articulated->settle->skipped );
    else if ( articulated->settle )
    {
        const Articulation::SettleResult& settle = *articulated->settle;
        const Articulation::Pose moved = Articulation::fromXf( settle.xf, MR::Vector3f() );
        report.log.say( "Settled the teeth (" + std::to_string( settle.lowerFaces ) + " + "
            + std::to_string( settle.upperFaces ) + " faces of chewing surface) in " + std::to_string( settle.steps ) + " steps ("
            + std::to_string( settle.seconds ) + " s): " + ( settle.atRest ? "at rest" : "still moving when the steps ran out" )
            + ", " + std::to_string( settle.contacts ) + " contacts, moved the upper jaw by "
            + std::to_string( moved.translation.length() ) + " mm" );
    }
    else if ( !cfg.postprocess )
        report.log.say( "No settling after the network: the task asked for none (\"postprocess\": false)" );

    // 3. the picture itself, when the task asked to keep it. Not part of the answer, but the caller
    //    asked for it, so failing to hand it over fails the task. Before the network's verdict on
    //    purpose: a picture the network refused is the one most worth keeping
    if ( !cfg.outputImage.empty() )
    {
        const fs::path file = tempFolder / "pair.png";
        if ( auto res = Articulation::saveRgbPng( picture.raster, file ); !res )
            return res;
        if ( auto res = Io::upload( file, cfg.outputImage ); !res )
            return res;
    }

    // 4. a network that was asked and did not answer fails the task - not a fallback, since an answer of
    //    "no correction" and a network that saw a pair already in occlusion would be indistinguishable.
    //    The report keeps the alignment, the picture and the exchange, which is what there is to look into
    if ( !articulated->networkError.empty() )
        return MR::unexpected( "the articulation network gave no answer: " + articulated->networkError );
    return {};
}

// runs the task and then reports its outcome, success or failure alike
MR::Expected<void> runTask( const ArticulationTaskConfig& cfg )
{
    printArticulationTaskConfig( cfg );

    MR::UniqueTemporaryFolder tempFolder;
    if ( !tempFolder )
        return MR::unexpected( "Failed to create a temporary folder" );

    ArticulationReport report;
    Timings timings; // the stages worth reporting separately, and the wall clock around them
    const TotalTimer total;
    MR::Expected<void> res = runTaskImpl( cfg, tempFolder, report, timings );
    // into the log as well as the console: the report is the only thing this task leaves behind
    report.log.say( formatTimings( cfg.caseName, timings, total.seconds() ) );

    // reporting may itself fail: that fails an otherwise successful task, but never masks the error
    // that made us report a failure in the first place
    const std::string body = buildArticulationReport( cfg, report, res ? std::string{} : res.error() );
    const Io::ReportTargets targets{ cfg.outputStatus, cfg.hookUrl, cfg.hookToken };
    if ( auto reported = Io::deliverReport( targets, body, tempFolder ); !reported )
    {
        if ( res )
            res = MR::unexpected( reported.error() );
        else
            std::cerr << "WARNING: " << reported.error() << std::endl;
    }
    return res;
}
} // namespace

namespace Tasks
{

MR::Expected<void> runArticulationTask( const std::string& taskPath )
{
    auto cfg = loadArticulationTaskConfig( taskPath );
    if ( !cfg )
        return MR::unexpected( cfg.error() );
    return runTask( *cfg );
}

} // namespace Tasks
