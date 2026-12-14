#include "CylindricalUnwrap.h"

#include <Utils/Logs.h>

#include <cstdint>

CylindricalUnwrap buildCylindricalUnwrap(
    const MR::Mesh& scan, const MR::Vector3f& occlusal, const std::vector<MR::FaceBitSet>& archRegions,
    const CylinderImageBuilder::CylinderBuilderInput::Params& params, bool invertGray,
    bool collectDevelopment, Timings& timings )
{
    CylindricalUnwrap result;

    CylinderImageBuilder::CylinderBuilderInput input;
    input.scan = scan;
    input.occlusal = occlusal;
    input.regions = archRegions;
    input.params = params;
    input.params.buildTube = collectDevelopment; // the tube is a debug decoration, not a step of the work
    CylinderImageBuilder::CylinderBuilderOutput out;
    {
        StageTimer timer( timings, "Cylindrical image build" );
        out = CylinderImageBuilder::build( input );
    }
    // the channel precomputes are parts of the build time above, not additions to it
    if ( out.curvatureSeconds > 0.f )
        timings.push_back( { "curvature precompute", out.curvatureSeconds, /*child=*/true } );
    if ( out.normalsSeconds > 0.f )
        timings.push_back( { "normals precompute (cosine)", out.normalsSeconds, /*child=*/true } );

    if ( out.image.pixels.empty() )
    {
        Logs::info( "Cylindrical unwrap: the image is empty (no arch regions?)" );
        return result;
    }

    result.pixelFaces = std::move( out.pixelFaces );
    result.image = out.image;
    // what the network is fed: the distance channel replicated to all three
    result.gray = std::move( out.image );
    for ( auto& c : result.gray.pixels )
    {
        const std::uint8_t distance = invertGray ? std::uint8_t( 255 - c.r ) : c.r;
        c.r = distance;
        c.g = distance;
        c.b = distance;
    }

    if ( collectDevelopment )
    {
        result.dev.input = result.image;
        result.dev.inputGray = result.gray;
        result.dev.arch = std::move( out.arch );
        result.dev.guideInternal = std::move( out.guideInternal );
        result.dev.guideExternal = std::move( out.guideExternal );
        result.dev.tube = std::move( out.tube );
        result.dev.frontFaces = std::move( out.frontFaces );
    }
    return result;
}

std::vector<Geometry::MLSegmentation::ColorSegment> decodeCylindricalAnswer(
    const MR::Mesh& scan, const CylindricalUnwrap& unwrap, const MR::Image& answer,
    const std::vector<Geometry::MLSegmentation::ColorSegment>* reference,
    Geometry::MLSegmentation::ReferenceUse referenceUse, int combineShrinkHops, float combineMinOverlap,
    const Geometry::MLSegmentation::SegmentGrowParams& refine, Timings& timings,
    std::vector<Geometry::MLSegmentation::ColorSegment>* rawAnswer )
{
    std::vector<Geometry::MLSegmentation::ColorSegment> segments;
    {
        StageTimer timer( timings, "Cylindrical answer decode" );
        Geometry::MLSegmentation::CylindricalDecodeParams decodeParams;
        decodeParams.reference = reference;
        decodeParams.referenceUse = referenceUse;
        decodeParams.combineShrinkHops = combineShrinkHops;
        decodeParams.combineMinOverlap = combineMinOverlap;
        // filled inside: the colors of the answer alone, before the reference acts on them - what the
        // network drew, as opposed to what we made of it
        decodeParams.rawSegments = rawAnswer;
        segments = Geometry::MLSegmentation::decodeCylindricalColorSegments(
            scan, unwrap.pixelFaces, answer, decodeParams );
    }
    if ( segments.empty() )
        return segments;

    StageTimer timer( timings, "Refine segment borders" );
    std::vector<MR::FaceBitSet> refined = Geometry::MLSegmentation::refineSegmentBorders( scan, segments, refine );
    for ( size_t i = 0; i < refined.size() && i < segments.size(); ++i )
        segments[i].faces = std::move( refined[i] );
    return segments;
}
