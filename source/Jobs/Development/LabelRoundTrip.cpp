#include "LabelRoundTrip.h"

#include <Geometry/Learning/MLSegmentationLearningUtils.h>
#include <MRMesh/MRMesh.h>
#include <Utils/Logs.h>

LabelRoundTripResult runCylindricalLabelRoundTrip(
    const MR::Mesh& scan, const MR::Vector3f& occlusal, const std::vector<MR::FaceBitSet>& archRegions,
    const std::vector<MR::FaceBitSet>& gtRegions, const std::vector<MR::Color>& gtColors,
    const LabelRoundTripParams& params )
{
    LabelRoundTripResult result;

    const CylindricalUnwrap unwrap = buildCylindricalUnwrap(
        scan, occlusal, archRegions, params.cylinder, params.invertGrayInput, params.collectDevelopment,
        result.timings );
    result.dev = unwrap.dev;
    if ( unwrap.empty() )
        return result;

    // the ground truth stands in for the network answer: the label of the same unwrap, rendered from
    // the independent GT regions (normally the case crowns projected onto the scan)
    MR::Image label;
    {
        StageTimer timer( result.timings, "Cylindrical GT render" );
        label = Geometry::MLSegmentation::Learning::renderLabelImage(
            unwrap.pixelFaces, gtRegions, gtColors, unwrap.image.resolution );
    }

    // decoded exactly the way a network answer would be, but with no reference: this job measures the
    // round trip alone, so nothing else may improve the result
    const std::vector<Geometry::MLSegmentation::ColorSegment> segments = decodeCylindricalAnswer(
        scan, unwrap, label, /*reference=*/nullptr, Geometry::MLSegmentation::ReferenceUse::None,
        /*combineShrinkHops=*/3, /*combineMinOverlap=*/0.3f, params.refine, result.timings,
        params.collectDevelopment ? &result.dev.rawAnswer : nullptr );
    if ( segments.empty() )
        Logs::info( "Cylindrical label round trip: the label decoded into no teeth" );

    result.jaw.teeth.reserve( segments.size() );
    for ( const auto& segment : segments )
        result.jaw.teeth.push_back(
            { segment.color, segment.faces, SegmentClass{}, SegmentOrigin::Cylindrical } );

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

    if ( params.collectDevelopment )
        result.dev.output = std::move( label );
    return result;
}
