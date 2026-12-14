#include "SegmentationMethods.h"

#include <Jobs/Segmentation/OcclusalStage.h>
#include <Jobs/Segmentation/TwoStageSegmentation.h>

#include <iostream>

namespace Tasks
{

namespace
{
// "occlusal": the first stage alone - height map, the occlusal network, the teeth grown over the scan
MR::Expected<SegmentationOutcome> segmentOcclusal(
    const TaskConfig& cfg, const MR::Mesh& mesh, const CaseParams& caseParams, Timings& details )
{
    OcclusalStageParams params;
    params.aiUrl = cfg.occlusalAiUrl;
    params.facial = caseParams.facial;
    params.jawType = caseParams.jawType;

    OcclusalStageResult stage = runOcclusalStage( mesh, *caseParams.occlusal, params );
    details = std::move( stage.timings );
    if ( stage.jaw.teeth.empty() )
        return MR::unexpected( "The occlusal network returned no teeth" );
    return SegmentationOutcome{ std::move( stage.jaw ), {} };
}

// "cylindrical": the occlusal stage and the cylindrical one on top of it
MR::Expected<SegmentationOutcome> segmentCylindrical(
    const TaskConfig& cfg, const MR::Mesh& mesh, const CaseParams& caseParams, Timings& details )
{
    TwoStageParams params;
    params.occlusal.aiUrl = cfg.occlusalAiUrl;
    params.occlusal.facial = caseParams.facial;
    params.occlusal.jawType = caseParams.jawType;
    params.cylindrical.aiUrl = cfg.cylindricalAiUrl;
    // a service must return something: a failed second stage falls back to the first one
    params.fallbackToOcclusal = true;

    TwoStageResult result = runTwoStageSegmentation( mesh, *caseParams.occlusal, params );
    details = std::move( result.timings );
    if ( result.jaw.teeth.empty() )
        return MR::unexpected( "Segmentation returned no teeth: " + result.notice );

    SegmentationOutcome outcome{ std::move( result.jaw ), {}, std::move( result.actions ) };
    if ( !result.cylindricalUsed )
    {
        outcome.fallback = result.notice + "; the occlusal answer was used instead";
        std::cout << "WARNING: " << outcome.fallback << std::endl;
    }
    return outcome;
}
} // namespace

MR::Expected<SegmentationOutcome> segment(
    const TaskConfig& cfg, const MR::Mesh& mesh, const CaseParams& caseParams, Timings& details )
{
    if ( cfg.method == "occlusal" )
        return segmentOcclusal( cfg, mesh, caseParams, details );
    if ( cfg.method == "cylindrical" )
        return segmentCylindrical( cfg, mesh, caseParams, details );
    return MR::unexpected( "Unknown segmentation method: '" + cfg.method + "'" );
}

} // namespace Tasks
