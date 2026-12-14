#include "TwoStageSegmentation.h"

#include <Utils/Logs.h>

namespace
{
void appendTimings( Timings& to, const Timings& from )
{
    to.insert( to.end(), from.begin(), from.end() );
}
} // namespace

TwoStageResult runTwoStageSegmentation(
    const MR::Mesh& scan, const MR::Vector3f& occlusal, const TwoStageParams& params )
{
    TwoStageResult result;

    // the teeth of the first stage are an intermediate result here - they define the arch of the unwrap
    // and are merged into the answer afterwards - so their borders are not worth refining: the
    // cylindrical stage does that once, on the finished teeth
    OcclusalStageParams occlusalParams = params.occlusal;
    occlusalParams.refineByCurvature = false;
    OcclusalStageResult stage1 = runOcclusalStage( scan, occlusal, occlusalParams );
    appendTimings( result.timings, stage1.timings );
    result.occlusalDev = std::move( stage1.dev );
    if ( stage1.jaw.teeth.empty() )
    {
        result.notice = "the occlusal network found no teeth";
        return result;
    }

    CylindricalStageResult stage2 = runCylindricalStage( scan, occlusal, stage1, params.cylindrical );
    appendTimings( result.timings, stage2.timings );
    result.cylindricalDev = std::move( stage2.dev );
    if ( !stage2.jaw.teeth.empty() )
    {
        result.jaw = std::move( stage2.jaw );
        result.actions = std::move( stage2.actions );
        result.cylindricalUsed = true;
        return result;
    }

    result.notice = "the cylindrical network gave no teeth (the request failed or it found none)";
    if ( params.fallbackToOcclusal )
    {
        Logs::info( "Two-stage segmentation: {}; the occlusal answer is used instead", result.notice );
        result.jaw = std::move( stage1.jaw );
    }
    else
    {
        Logs::info( "Two-stage segmentation: {}; there is no result", result.notice );
    }
    return result;
}
