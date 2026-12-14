#include "CylindricalStage.h"

#include <Geometry/Dental/ToothNumbering.h>
#include <Io/AiSegmentation.h>
#include <MRMesh/MRMesh.h>
#include <Utils/Logs.h>

namespace
{
// the predicted class of a decoded segment, matched to the network's instances[] by the mask color
SegmentClass classOf( const MR::Color& color, const std::vector<Io::AiInstance>& instances )
{
    for ( const Io::AiInstance& inst : instances )
    {
        if ( !( inst.color == color ) )
            continue;
        ToothClass cls = toToothClass( inst.className );
        if ( cls == ToothClass::Unknown )
            cls = toToothClass( inst.classId ); // fall back to the numeric id
        return { cls, inst.confidence };
    }
    return {};
}
} // namespace

CylindricalStageResult runCylindricalStage(
    const MR::Mesh& scan, const MR::Vector3f& occlusal, const OcclusalStageResult& occlusalStage,
    const CylindricalStageParams& params )
{
    CylindricalStageResult result;

    const CylindricalUnwrap unwrap = buildCylindricalUnwrap(
        scan, occlusal, toothRegions( occlusalStage.jaw ), params.cylinder, params.invertGrayInput,
        params.collectDevelopment, result.timings );
    result.dev = unwrap.dev;
    if ( unwrap.empty() )
        return result;

    std::optional<Io::InstanceSegmentationResult> answer;
    {
        StageTimer timer( result.timings, "Cylindrical network request" );
        answer = Io::runCylindricalImage( unwrap.gray, params.aiUrl );
    }
    if ( !answer )
    {
        Logs::info( "Cylindrical stage: the network request failed" );
        return result;
    }
    if ( params.collectDevelopment )
        result.dev.output = answer->mask;

    // the raw occlusal segments (the spots with their surroundings, not the grown teeth) act on the
    // answer where the two overlap, the way params.occlusalReference says; with None the answer is
    // decoded on its own
    const std::vector<Geometry::MLSegmentation::ColorSegment> segments = decodeCylindricalAnswer(
        scan, unwrap, answer->mask, &occlusalStage.answer, params.occlusalReference, params.combineShrinkHops,
        params.combineMinOverlap, params.refine, result.timings,
        params.collectDevelopment ? &result.dev.rawAnswer : nullptr );
    if ( segments.empty() )
    {
        Logs::info( "Cylindrical stage: the network found no teeth" );
        return result;
    }

    SegmentedJaw cylindrical;
    cylindrical.jawType = occlusalStage.jaw.jawType;
    cylindrical.teeth.reserve( segments.size() );
    for ( const auto& segment : segments )
        cylindrical.teeth.push_back(
            { segment.color, segment.faces, classOf( segment.color, answer->instances ),
              SegmentOrigin::Cylindrical } );

    {
        StageTimer timer( result.timings, "Merge with the occlusal answer" );
        result.jaw = mergeAnswers( scan, std::move( cylindrical ), occlusalStage.jaw, params.merge );
    }

    // the borders of the finished teeth settle into the concave lines around them
    if ( params.refineByCurvature && !result.jaw.teeth.empty() )
    {
        StageTimer timer( result.timings, "Refine borders by curvature" );
        const std::vector<MR::FaceBitSet> grown = toothRegions( result.jaw );
        if ( params.collectDevelopment )
            result.dev.beforeCurvature = grown;
        const std::vector<MR::FaceBitSet> refined =
            Geometry::MLSegmentation::refineBordersByCurvature( scan, grown, params.curvature );
        for ( size_t i = 0; i < refined.size() && i < result.jaw.teeth.size(); ++i )
            result.jaw.teeth[i].faces = refined[i];
    }
    const auto record = [&result]( std::vector<std::string> actions )
    {
        result.actions.insert( result.actions.end(), actions.begin(), actions.end() );
    };
    // what no tooth can be goes before the numbering, so that the arch is built from teeth alone
    if ( params.empiricalFilter && !result.jaw.teeth.empty() )
    {
        StageTimer timer( result.timings, "Empirical filter" );
        record( applyEmpiricalFilter( scan, occlusal, result.jaw, params.empiricalFilterParams ) );
    }
    // and what the other answers have and this one lacks goes in before it too, so the arch is complete
    if ( !params.completeFrom.empty() && !result.jaw.teeth.empty() )
    {
        StageTimer timer( result.timings, "Add missing reference teeth" );
        for ( const SegmentedJaw* reference : params.completeFrom )
            if ( reference )
                record( addMissingTeeth( *reference, result.jaw ) );
    }
    {
        StageTimer timer( result.timings, "Cylindrical tooth ID recognition" );
        recognizeToothIDs( scan, occlusal, result.jaw );
    }
    // the reference's numbers are the more trusted ones: they replace what the recognition guessed
    if ( params.numbersFrom && !result.jaw.teeth.empty() )
    {
        StageTimer timer( result.timings, "Take reference tooth numbers" );
        record( takeToothNumbers( scan, *params.numbersFrom, result.jaw ) );
    }
    return result;
}
