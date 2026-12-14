#include "SegmentationTask.h"

#include <Tasks/CaseParams.h>
#include <Tasks/SegmentationMethods.h>
#include <Tasks/TaskConfig.h>
#include <Tasks/TaskOutputs.h>
#include <Tasks/TaskReport.h>

#include <Geometry/OcclusalDirection.h>
#include <Io/FileTransfer.h>
#include <Jobs/Case/LoadScan.h>
#include <MRMesh/MRMesh.h>
#include <MRMesh/MRSerializer.h>
#include <MRMesh/MRUniqueTemporaryFolder.h>
#include <MRPch/MRJson.h>
#include <Utils/Timings.h>

#include <filesystem>
#include <iostream>

// The flow of one segmentation task. Everything it is made of lives next to it:
//   TaskConfig          - the task.json and its settings
//   CaseParams          - the optional facts about the scan, and the metadata that may override them
//   SegmentationMethods - the methods a task may ask for ("occlusal", "cylindrical")
//   TaskOutputs         - the ply and the bin the task produces
//   TaskReport          - the status json and the completion hook
// Transfers belong to Io, the segmentation itself to the jobs; this file only puts them in order.

namespace
{
namespace fs = std::filesystem;
using namespace Tasks;

// The scan of the task, with the guarantee the bin result needs: it addresses faces by index, so a
// skipped face would shift every number after it on the consumer's side.
MR::Expected<LoadedScan> loadTaskScan( const TaskConfig& cfg, const fs::path& scanFile )
{
    auto loaded = loadScan( scanFile );
    if ( !loaded )
        return MR::unexpected( loaded.error() );
    if ( loaded->skippedFaceCount == 0 )
        return loaded;

    const std::string skipped =
        std::to_string( loaded->skippedFaceCount ) + " faces of the scan were skipped on load";
    if ( !cfg.outputBin.empty() )
        return MR::unexpected(
            skipped + ", so the face order no longer matches the input file and the bin result cannot be built" );
    std::cout << "WARNING: " << skipped << std::endl; // the ply carries its own faces, so it survives
    return loaded;
}

// the occlusal direction of the scan: the one the task was given, or one estimated from the scan itself
MR::Expected<MR::Vector3f> resolveOcclusal(
    const CaseParams& params, const MR::Mesh& mesh, Timings& timings )
{
    if ( params.occlusal )
        return *params.occlusal;

    std::cout << "No occlusal direction in the case parameters, estimating it from the scan..." << std::endl;
    StageTimer timer( timings, "occlusal direction" );
    const auto estimated = Geometry::estimateOcclusalDirection( mesh );
    timer.stop();
    if ( !estimated )
        return MR::unexpected( "Failed to estimate the occlusal direction of the scan" );
    std::cout << "  occlusal  = [" << estimated->direction.x << ", " << estimated->direction.y << ", "
              << estimated->direction.z << "]" << std::endl;
    return estimated->direction;
}

// The task itself, without the report - that tells its outcome, so the caller delivers it either way.
// Fills `report` as far as the task gets before failing, and `timings` with the stages worth naming.
MR::Expected<void> runTaskImpl(
    TaskConfig& cfg, const fs::path& tempFolder, TaskReport& report, Timings& timings )
{
    // 1. fetch the scan and the case parameters
    const fs::path scanFile = tempFolder / ( "scan" + Io::extensionFromUrl( cfg.scan ) );
    if ( auto res = Io::download( cfg.scan, scanFile ); !res )
        return res;

    CaseParams caseParams = cfg.caseParams;
    printCaseParams( caseParams );
    report.caseName = caseParams.caseName.value_or( "Unknown" );

    // 2. load the scan and settle the occlusal direction it is segmented along
    auto loaded = loadTaskScan( cfg, scanFile );
    if ( !loaded )
        return MR::unexpected( loaded.error() );
    const MR::Mesh& mesh = loaded->mesh;

    auto occlusal = resolveOcclusal( caseParams, mesh, timings );
    if ( !occlusal )
        return MR::unexpected( occlusal.error() );
    caseParams.occlusal = *occlusal;

    // 3. segment with the requested method -> the teeth of the jaw
    MR::Expected<SegmentationOutcome> outcome;
    {
        Timings details; // the stages inside the method, reported under "segmentation"
        StageTimer timer( timings, "segmentation" );
        outcome = segment( cfg, mesh, caseParams, details );
        timer.stop(); // so that the details land after the stage they detail
        for ( const TimingEntry& entry : details )
            timings.push_back( { entry.name, entry.seconds, /*child=*/true } );
    }
    if ( !outcome )
        return MR::unexpected( outcome.error() );

    const SegmentedJaw& jaw = outcome->jaw;
    report.fallback = outcome->fallback;
    report.actions = outcome->actions;
    printTeeth( jaw );
    addTeeth( report, jaw );

    // 4. the output files
    if ( auto res = writePly( cfg.outputPly, mesh, jaw, tempFolder / "output.ply" ); !res )
        return res;
    return writeBin( cfg.outputBin, mesh, jaw, tempFolder / "output.bin" );
}

// runs the task and then reports its outcome, success or failure alike
MR::Expected<void> runTask( TaskConfig cfg )
{
    printTaskConfig( cfg );

    MR::UniqueTemporaryFolder tempFolder;
    if ( !tempFolder )
        return MR::unexpected( "Failed to create a temporary folder" );

    TaskReport report;
    Timings timings; // the stages worth reporting separately, and the wall clock around them
    const TotalTimer total;
    MR::Expected<void> res = runTaskImpl( cfg, tempFolder, report, timings );
    std::cout << formatTimings( report.caseName, timings, total.seconds() ) << std::endl;

    // reporting may itself fail: that fails an otherwise successful task, but never masks the error
    // that made us report a failure in the first place
    const std::string body = buildReport( cfg, report, res ? std::string{} : res.error() );
    if ( auto reported = deliverReport( cfg, body, tempFolder ); !reported )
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

MR::Expected<void> runSegmentationTask( const std::string& taskPath )
{
    auto cfg = loadTaskConfig( taskPath );
    if ( !cfg )
        return MR::unexpected( cfg.error() );
    return runTask( std::move( *cfg ) );
}

} // namespace Tasks
