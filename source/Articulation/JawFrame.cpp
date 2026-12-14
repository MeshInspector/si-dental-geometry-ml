#include <Articulation/JawFrame.h>

#include <Geometry/MLSegmentation/CylinderImageBuilder.h>
#include <Geometry/MLSegmentation/MLSegmentationMeshMath.h>
#include <Geometry/OcclusalDirection.h>

#include <MRMesh/MRBestFit.h>
#include <MRMesh/MRMatrix3.h>
#include <MRMesh/MRMesh.h>
#include <MRMesh/MRMeshPart.h>
#include <MRMesh/MRPlane3.h>

#include <cmath>

namespace Articulation
{
namespace
{

// the topmost point of every segment along `direction` - one per tooth, the cusp
std::vector<MR::Vector3f> topPoints(
    const MR::Mesh& scan, const JawSegments& segments, const MR::Vector3f& direction )
{
    std::vector<MR::Vector3f> points;
    points.reserve( segments.size() );
    for ( const auto& segment : segments )
        if ( segment.faces.any() )
            points.push_back( Geometry::MLSegmentation::getTopPoint( direction, { scan, &segment.faces } ) );
    return points;
}

// The plane through the cusps, turned to agree with the first guess. Fewer than three points, or points
// that happen to line up, leave the guess standing as the normal and the plane going through them - a
// plane fitted to a line is any plane at all, and its normal would be noise.
MR::Plane3f fitOcclusalPlane( const std::vector<MR::Vector3f>& points, const MR::Vector3f& occlusal0 )
{
    MR::Vector3f mean;
    for ( const auto& p : points )
        mean += p;
    if ( !points.empty() )
        mean /= float( points.size() );

    if ( points.size() >= 3 )
    {
        MR::PointAccumulator accumulator;
        for ( const auto& p : points )
            accumulator.addPoint( p );

        const MR::Plane3f fitted = accumulator.getBestPlanef().normalized();
        const bool sound = std::isfinite( fitted.n.x ) && std::isfinite( fitted.n.y ) &&
            std::isfinite( fitted.n.z ) && std::isfinite( fitted.d ) && fitted.n.lengthSq() > 0.25f;
        if ( sound )
            return MR::dot( fitted.n, occlusal0 ) < 0.f ? -fitted : fitted;
    }
    return MR::Plane3f::fromDirAndPt( occlusal0, mean );
}

} // namespace

MR::Expected<MR::Vector3f> estimateOcclusal0( const MR::Mesh& scan )
{
    const auto estimated = Geometry::estimateOcclusalDirection( scan );
    if ( !estimated )
        return MR::unexpected( "the occlusal direction of the scan could not be estimated" );
    return estimated->direction.normalized();
}

MR::Expected<JawFrame> estimateJawFrame(
    const MR::Mesh& scan, const JawSegments& segments, const std::optional<MR::Vector3f>& occlusal0 )
{
    JawFrame frame;
    if ( occlusal0 )
    {
        frame.occlusal0 = occlusal0->normalized();
    }
    else
    {
        const auto guess = estimateOcclusal0( scan );
        if ( !guess )
            return MR::unexpected( guess.error() );
        frame.occlusal0 = *guess;
    }
    frame.plane = fitOcclusalPlane( topPoints( scan, segments, frame.occlusal0 ), frame.occlusal0 );
    frame.occlusal = frame.plane.n;

    const std::vector<MR::Vector3f> centers = segmentCenters( scan, segments );
    if ( centers.empty() )
        return MR::unexpected( "the jaw has no segments to be placed by" );
    frame.facial = centers.size() >= 2
        ? CylinderImageBuilder::archFacial( centers, frame.occlusal )
        : frame.occlusal.perpendicular().first;

    return frame;
}

MR::AffineXf3f alignUpperToLower(
    const MR::MeshPart& lowerTeeth, const JawFrame& lower, const MR::MeshPart& upperTeeth,
    const JawFrame& upper )
{
    // columns are the axes of the jaw: facial, its perpendicular in the occlusal plane, occlusal
    const auto axes = []( const MR::Vector3f& occlusal, const MR::Vector3f& facial )
    {
        const MR::Vector3f z = occlusal.normalized();
        const MR::Vector3f x = Geometry::MLSegmentation::normalComponentOfTo( facial, z ).normalized();
        return MR::Matrix3f::fromColumns( x, MR::cross( z, x ), z );
    };

    // the upper jaw's occlusal direction has to end up facing the lower's, its facial parallel to it
    const MR::Matrix3f rotation =
        axes( -lower.occlusal, lower.facial ) * axes( upper.occlusal, upper.facial ).transposed();
    const MR::AffineXf3f turn( rotation, MR::Vector3f() );

    // the boxes are only compared once the upper jaw has been turned: both jaws stand the same way up
    // then, and a box along the world axes means the same thing for the two of them
    const MR::Box3f lowerBox = lowerTeeth.mesh.computeBoundingBox( lowerTeeth.region );
    const MR::Box3f upperBox = upperTeeth.mesh.computeBoundingBox( upperTeeth.region, &turn );
    const MR::Vector3f across = Geometry::MLSegmentation::normalComponentOfTo(
        lowerBox.center() - upperBox.center(), lower.occlusal );

    // and along the occlusal direction the planes decide: the upper one is laid onto the lower one
    const MR::Vector3f seated = turn( upper.plane.project( MR::Vector3f() ) );
    const MR::Vector3f along = -lower.plane.distance( seated ) * lower.occlusal;

    return { rotation, across + along };
}

} // namespace Articulation
