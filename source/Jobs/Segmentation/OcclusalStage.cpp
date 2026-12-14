#include "OcclusalStage.h"

#include <Geometry/Dental/ToothNumbering.h>
#include <Io/AiSegmentation.h>
#include <MRMesh/MRMesh.h>
#include <Utils/Logs.h>

#include <algorithm>

namespace
{
// grows the spots of the answer into whole teeth and numbers them: the tail of the stage, shared with
// regrowOcclusalAnswer
void growAndNumber(
    const MR::Mesh& scan, const MR::Vector3f& occlusal, OcclusalStageResult& result,
    const std::vector<SegmentClass>& classes, Geometry::MLSegmentation::SegmentFaceSet growFrom,
    const Geometry::MLSegmentation::SegmentGrowParams& grow, bool refineByCurvature,
    const Geometry::MLSegmentation::BorderCurvatureParams& curvature, bool collectDevelopment )
{
    std::vector<MR::FaceBitSet> grown;
    {
        StageTimer timer( result.timings, "Grow segments" );
        grown = Geometry::MLSegmentation::growSegments( scan, result.answer, growFrom, grow );
    }
    if ( grown.size() != result.answer.size() )
        Logs::info(
            "Occlusal stage: growSegments returned {} regions for {} segments; the classes may be "
            "misaligned", grown.size(), result.answer.size() );

    // the borders of the grown teeth settle into the concave lines around them
    if ( refineByCurvature && !grown.empty() )
    {
        StageTimer timer( result.timings, "Refine borders by curvature" );
        if ( collectDevelopment )
            result.dev.beforeCurvature = grown;
        grown = Geometry::MLSegmentation::refineBordersByCurvature( scan, grown, curvature );
    }

    const size_t n = std::min( grown.size(), result.answer.size() );
    result.jaw.teeth.clear();
    result.jaw.teeth.reserve( n );
    for ( size_t i = 0; i < n; ++i )
        result.jaw.teeth.push_back(
            { result.answer[i].color, std::move( grown[i] ), classes[i], SegmentOrigin::Occlusal } );

    StageTimer timer( result.timings, "Tooth ID recognition" );
    recognizeToothIDs( scan, occlusal, result.jaw );
}
} // namespace

void regrowOcclusalAnswer(
    const MR::Mesh& scan, const MR::Vector3f& occlusal, OcclusalStageResult& stage,
    Geometry::MLSegmentation::SegmentFaceSet growFrom, const Geometry::MLSegmentation::SegmentGrowParams& grow,
    bool refineByCurvature, const Geometry::MLSegmentation::BorderCurvatureParams& curvature,
    bool collectDevelopment )
{
    if ( stage.answer.empty() )
        return;
    // the classes the network predicted survive the regrow; only the faces are decided anew
    std::vector<SegmentClass> classes;
    classes.reserve( stage.answer.size() );
    for ( size_t i = 0; i < stage.answer.size(); ++i )
        classes.push_back( i < stage.jaw.teeth.size() ? stage.jaw.teeth[i].cls : SegmentClass{} );
    for ( SegmentClass& cls : classes )
        cls.fdi = 0; // renumbered below, from the new face sets

    stage.timings.clear();
    stage.dev.beforeCurvature.clear();
    growAndNumber(
        scan, occlusal, stage, classes, growFrom, grow, refineByCurvature, curvature, collectDevelopment );
}

OcclusalStageResult runOcclusalStage(
    const MR::Mesh& scan, const MR::Vector3f& occlusal, const OcclusalStageParams& params )
{
    OcclusalStageResult result;

    Geometry::MLSegmentation::ProjectedScan projected;
    {
        StageTimer timer( result.timings, "Occlusal image" );
        const MR::Vector3f upDir = params.facial ? *params.facial : occlusal.perpendicular().first;
        const MR::MeshToDistanceMapParams projection = Geometry::MLSegmentation::makeOcclusalProjection(
            scan, -occlusal, upDir, { params.imageResolution, params.imageResolution } );
        projected = Geometry::MLSegmentation::projectScanOcclusal( scan, projection );
    }
    if ( params.collectDevelopment )
        result.dev.input = projected.heightMap; // kept even when the request below fails

    std::optional<Io::InstanceSegmentationResult> answer;
    {
        StageTimer timer( result.timings, "Occlusal network request" );
        answer = Io::runOcclusalImage( projected.heightMap, params.aiUrl );
    }
    if ( !answer )
    {
        Logs::info( "Occlusal stage: the network request failed" );
        return result;
    }
    if ( params.collectDevelopment )
        result.dev.output = answer->mask;

    // a jaw type we were told is taken as it is; otherwise the classes below recognize it
    result.jaw.jawType = params.jawType.value_or( JawType::Unknown );

    std::vector<SegmentClass> classes;
    {
        StageTimer timer( result.timings, "Occlusal answer decode" );
        // group scan faces by the network's instance colors
        result.answer =
            Geometry::MLSegmentation::decodeOcclusalColorSegments( scan, projected.pixelFaces, answer->mask );

        // attach the predicted class to each color-segment by matching the instance color
        classes.resize( result.answer.size() );
        for ( size_t i = 0; i < result.answer.size(); ++i )
        {
            for ( const Io::AiInstance& inst : answer->instances )
            {
                if ( !( inst.color == result.answer[i].color ) )
                    continue;
                ToothClass cls = toToothClass( inst.className );
                if ( cls == ToothClass::Unknown )
                    cls = toToothClass( inst.classId ); // fall back to the numeric id

                if ( result.jaw.jawType == JawType::Unknown )
                    result.jaw.jawType = toJawType( cls );

                classes[i] = { cls, inst.confidence };
                break;
            }
        }
        if ( result.jaw.jawType == JawType::Unknown )
            result.jaw.jawType = JawType::Upper; // numbered as the upper jaw, where the incisors differ
    }
    if ( result.answer.empty() )
    {
        Logs::info( "Occlusal stage: the network found no teeth" );
        return result;
    }

    // the spots of the answer grown into whole teeth: this is the answer of the stage
    growAndNumber(
        scan, occlusal, result, classes, params.growFrom, params.grow, params.refineByCurvature,
        params.curvature, params.collectDevelopment );
    return result;
}
