#include <Articulation/Pipeline.h>

#include <MRMesh/MRMesh.h>
#include <MRMesh/MRMeshPart.h>

namespace Articulation
{
namespace
{

// the segments as the picture takes them, after the two optional steps
void prepare( const MR::Mesh& scan, JawSegments& segments, const MR::Vector3f& occlusal0,
    const PipelineParams& params )
{
    if ( params.visibleFacesOnly )
        keepFacing( scan, segments, -occlusal0 ); // the rays come from the occlusal side
    dilateSegments( scan, segments, params.dilateMm );
}

} // namespace

MR::Expected<PipelineResult> runPipeline(
    const CaseData& caseData, const PipelineParams& params, std::mt19937& rng )
{
    if ( !caseData.scanUpper || !caseData.scanLower )
        return MR::unexpected( "the case misses one of its two jaw scans" );

    PipelineResult result;
    Timings& timings = result.timings;

    // The upper scan gets a copy of its own: A and B are baked into its points, and the case's meshes
    // have to survive that for whoever is showing them. The lower one never moves and is read as it is.
    const std::shared_ptr<MR::Mesh> lowerScan = caseData.scanLower;
    std::shared_ptr<MR::Mesh> upperScan;
    JawSegments lowerSegments;
    JawSegments upperSegments;
    {
        StageTimer timer( timings, "segments" );
        upperScan = std::make_shared<MR::Mesh>( *caseData.scanUpper );
        // before anything moves: the crowns of a case only meet their scan where the case left them
        lowerSegments = segmentsFromCrowns( *lowerScan, caseData.crownsLower );
        upperSegments = segmentsFromCrowns( *upperScan, caseData.crownsUpper );
    }
    if ( lowerSegments.empty() || upperSegments.empty() )
        return MR::unexpected( "the case has no crowns on one of its jaws" );

    {
        StageTimer timer( timings, "scatter" );
        result.a = randomScatter( params.scatter, segmentsBox( *upperScan, upperSegments ).center(), rng );
        upperScan->transform( result.a );
    }

    // from here on nothing knows the case any more: both jaws are found from the meshes alone
    MR::Vector3f lowerOcclusal0;
    MR::Vector3f upperOcclusal0;
    {
        StageTimer timer( timings, "occlusal guess" );
        const auto lowerGuess = estimateOcclusal0( *lowerScan );
        if ( !lowerGuess )
            return MR::unexpected( "lower jaw: " + lowerGuess.error() );
        const auto upperGuess = estimateOcclusal0( *upperScan );
        if ( !upperGuess )
            return MR::unexpected( "upper jaw: " + upperGuess.error() );
        lowerOcclusal0 = *lowerGuess;
        upperOcclusal0 = *upperGuess;
    }

    {
        StageTimer timer( timings, "jaw frames" );
        prepare( *lowerScan, lowerSegments, lowerOcclusal0, params );
        prepare( *upperScan, upperSegments, upperOcclusal0, params );

        auto lowerFrame = estimateJawFrame( *lowerScan, lowerSegments, lowerOcclusal0 );
        if ( !lowerFrame )
            return MR::unexpected( "lower jaw: " + lowerFrame.error() );
        auto upperFrame = estimateJawFrame( *upperScan, upperSegments, upperOcclusal0 );
        if ( !upperFrame )
            return MR::unexpected( "upper jaw: " + upperFrame.error() );
        result.lower = *lowerFrame;
        result.upper = *upperFrame;
    }

    const MR::FaceBitSet lowerFaces = unite( lowerSegments );
    const MR::FaceBitSet upperFaces = unite( upperSegments );
    const MR::Vector<int, MR::FaceId> lowerIds = toothIds( *lowerScan, lowerSegments );
    const MR::Vector<int, MR::FaceId> upperIds = toothIds( *upperScan, upperSegments );

    // one description of the pair, built once and only ever moved by its upperXf: everything below sees
    // the same jaws, the same frame and the same seat
    PairInput pair{ .lowerTeeth = { *lowerScan, &lowerFaces },
                    .upperTeeth = { *upperScan, &upperFaces },
                    .upperXf = {},
                    .occlusal = result.lower.occlusal,
                    .facial = result.lower.facial,
                    .seat = result.lower.plane.project( MR::Vector3f() ),
                    .lowerToothIds = &lowerIds,
                    .upperToothIds = &upperIds };

    {
        StageTimer timer( timings, "align" );
        result.b = alignUpperToLower( pair.lowerTeeth, result.lower, pair.upperTeeth, result.upper );
        upperScan->transform( result.b );
    }

    if ( params.pushOut )
    {
        StageTimer timer( timings, "push out" );
        result.pushedOutMm = pushOutDistance( pair, params.canvas );
        if ( result.pushedOutMm > 0.f )
        {
            const MR::AffineXf3f lift( MR::Matrix3f(), result.pushedOutMm * result.lower.occlusal );
            upperScan->transform( lift );
            result.b = lift * result.b;
        }
    }

    {
        StageTimer timer( timings, "draw" );
        // the lower jaw alone decides it, so it is the same point for every sample of the case
        result.center = canvasCenter( pair, params.canvas );
        const MR::AffineXf3f settled = result.b * result.a;

        const auto draw = [&]( bool stirred )
        {
            PipelineSample sample;
            sample.stirred = stirred;
            sample.c = stirred ? randomAugmentation( params.augmentation, result.lower.occlusal,
                                     result.lower.facial, result.center, rng )
                               : MR::AffineXf3f();
            pair.upperXf = sample.c;
            sample.layout = renderPair( pair, params.canvas );
            // the inverse of everything done to the upper jaw - but written in the lower jaw's own frame,
            // the one the picture is drawn in. In file coordinates the same motion reads differently in
            // every case; here a spin about the occlusal direction is a turn about z, always
            sample.gt = fromXf( inFrame( ( sample.c * settled ).inverse(), sample.layout.localFromWorld ) );
            result.samples.push_back( std::move( sample ) );
        };

        if ( params.plainSample )
            draw( false );
        for ( int i = 0; i < params.stirredSamples; ++i )
            draw( true );
    }

    return result;
}

} // namespace Articulation
