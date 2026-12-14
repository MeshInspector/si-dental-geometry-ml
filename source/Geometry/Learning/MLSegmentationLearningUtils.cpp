#include <Geometry/Learning/MLSegmentationLearningUtils.h>

#include "Geometry/MLSegmentation/MLAutoSegmentation.h"
#include "Geometry/MLSegmentation/MLSegmentationMeshMath.h"
#include "Geometry/MLSegmentation/MLSegmentationPalette.h"

#include <algorithm>
#include <cmath>

namespace Geometry::MLSegmentation::Learning
{
namespace
{

struct ViewFrame
{
    MR::Vector3f occlusal;
    MR::Vector3f facial;
};

// occlusal axis tilted by polar angle phi at azimuth theta (both radians); facial re-perpendicularized
ViewFrame tiltedViewFrame( const MR::Vector3f& occlusalIn, const MR::Vector3f& facialIn, float phi, float theta )
{
    const MR::Vector3f occlusal = occlusalIn.normalized();
    const MR::Vector3f facial = normalComponentOfTo( facialIn, occlusal ).normalized();
    const MR::Vector3f lateral = MR::cross( occlusal, facial );

    const MR::Vector3f inPlane = std::cos( theta ) * facial + std::sin( theta ) * lateral;
    const MR::Vector3f tiltedOcclusal = ( std::cos( phi ) * occlusal + std::sin( phi ) * inPlane ).normalized();
    const MR::Vector3f tiltedFacial = normalComponentOfTo( facial, tiltedOcclusal ).normalized();
    return { tiltedOcclusal, tiltedFacial };
}

// the image up direction the frame is built around: the facial one when the caller has it, else a
// perpendicular of the occlusal direction
MR::Vector3f upOf( const MR::Vector3f& occlusal, const std::optional<MR::Vector3f>& facial )
{
    if ( facial && facial->lengthSq() > 0 )
        return *facial;
    return occlusal.perpendicular().first;
}

OcclusalView jawView( const ViewFrame& frame, bool upperJaw, bool lowerJawFacialDown )
{
    const MR::Vector3f viewDir = upperJaw ? frame.occlusal : -frame.occlusal;
    const MR::Vector3f up = ( !upperJaw && lowerJawFacialDown ) ? -frame.facial : frame.facial;
    return { viewDir, up };
}

struct TiltAngle
{
    int phiDeg = 0;
    int thetaDeg = 0;
};
std::vector<TiltAngle> buildTiltAngles( const AugmentationParams& aug )
{
    std::vector<TiltAngle> angles;
    angles.push_back( {} );
    const int thetaSteps = std::max( 1, aug.thetaSteps );
    for ( int k = 1; k <= aug.phiCount; ++k )
    {
        const int phiDeg = k * aug.phiStepDeg;
        for ( int t = 0; t < thetaSteps; ++t )
            angles.push_back( { phiDeg, int( std::lround( 360.0 * t / thetaSteps ) ) } );
    }
    return angles;
}

} // namespace

// crown meshes + palette colors (color = classColor(universalToClass(universal))) for regions/label
void splitCrowns( const std::vector<CrownPart>& crowns, std::vector<MR::Mesh>& meshes, std::vector<MR::Color>& colors )
{
    meshes.reserve( crowns.size() );
    colors.reserve( crowns.size() );
    for ( const auto& crown : crowns )
    {
        meshes.push_back( crown.mesh );
        colors.push_back( classColor( universalToClass( crown.universal ) ) );
    }
}

LabelRegions labelRegionsOfCrowns( const MR::Mesh& scan, const std::vector<CrownPart>& crowns, int closeHops )
{
    std::vector<MR::Mesh> crownMeshes;
    LabelRegions labels;
    splitCrowns( crowns, crownMeshes, labels.colors );
    labels.regions = computePartRegions( scan, crownMeshes, closeHops );
    return labels;
}

LabelRegions labelRegionsOfTeeth( const std::vector<ScanTooth>& teeth )
{
    LabelRegions labels;
    labels.regions.reserve( teeth.size() );
    labels.colors.reserve( teeth.size() );
    for ( const ScanTooth& tooth : teeth )
    {
        labels.regions.push_back( tooth.faces );
        labels.colors.push_back( classColor( universalToClass( tooth.universal ) ) );
    }
    return labels;
}

MR::Image renderLabelImage(
    const MR::Vector<MR::FaceId, MR::PixelId>& pixelFaces, const std::vector<MR::FaceBitSet>& regions,
    const std::vector<MR::Color>& regionColors, const MR::Vector2i& resolution, MR::Color background )
{
    std::vector<MR::Color> pixels( size_t( resolution.x ) * resolution.y, background );

    if ( !regions.empty() )
    {
        MR::Vector<MR::Color, MR::FaceId> faceColors;
        faceColors.resize( regions.front().size(), background );
        for ( size_t k = 0; k < regions.size(); ++k )
        {
            const MR::Color color = k < regionColors.size() ? regionColors[k] : background;
            for ( const MR::FaceId f : regions[k] )
                faceColors[f] = color;
        }

        const size_t pixelCount = std::min( pixels.size(), pixelFaces.size() );
        for ( size_t i = 0; i < pixelCount; ++i )
        {
            const MR::FaceId f = pixelFaces[MR::PixelId( int( i ) )];
            if ( f && f < faceColors.endId() )
                pixels[i] = faceColors[f];
        }
    }

    return MR::Image{ std::move( pixels ), resolution };
}

OcclusalView occlusalView(
    const MR::Vector3f& occlusal, const std::optional<MR::Vector3f>& facial, bool upperJaw, bool lowerJawFacialDown )
{
    return jawView( tiltedViewFrame( occlusal, upOf( occlusal, facial ), 0.f, 0.f ), upperJaw, lowerJawFacialDown );
}

std::vector<OcclusalSample> buildOcclusalDataset(
    const MR::Mesh& scan, const LabelRegions& labels, const MR::Vector3f& occlusal,
    const std::optional<MR::Vector3f>& facial, bool upperJaw, int resolution, const AugmentationParams& augmentation,
    bool lowerJawFacialDown )
{
    const MR::Vector3f up = upOf( occlusal, facial );
    const MR::Vector2i resolutionVec( resolution, resolution );

    std::vector<OcclusalSample> samples;
    for ( const TiltAngle& angle : buildTiltAngles( augmentation ) )
    {
        const ViewFrame frame =
            tiltedViewFrame( occlusal, up, degToRad( float( angle.phiDeg ) ), degToRad( float( angle.thetaDeg ) ) );
        const OcclusalView view = jawView( frame, upperJaw, lowerJawFacialDown );
        const MR::MeshToDistanceMapParams params = makeOcclusalProjection( scan, view.viewDir, view.up, resolutionVec );
        const ProjectedScan projected = projectScanOcclusal( scan, params );

        OcclusalSample sample;
        sample.heightMap = projected.heightMap;
        sample.label = renderLabelImage( projected.pixelFaces, labels.regions, labels.colors, resolutionVec );
        sample.phiDeg = angle.phiDeg;
        sample.thetaDeg = angle.thetaDeg;
        samples.push_back( std::move( sample ) );
    }
    return samples;
}

CylinderSample buildCylinderDataset(
    const MR::Mesh& scan, const LabelRegions& labels, const MR::Vector3f& occlusal,
    const std::optional<MR::Vector3f>& facial, bool upperJaw, int resolution,
    const CylinderImageBuilder::CylinderBuilderInput::Params& cylinderParams, bool lowerJawFacialDown )
{
    // stand in for network 1: render the occlusal GT color image, then decode it back to color segments
    const MR::Vector2i resolutionVec( resolution, resolution );
    const OcclusalView view = occlusalView( occlusal, facial, upperJaw, lowerJawFacialDown );
    const MR::MeshToDistanceMapParams params = makeOcclusalProjection( scan, view.viewDir, view.up, resolutionVec );
    const ProjectedScan projected = projectScanOcclusal( scan, params );
    const MR::Image colorImage = renderLabelImage( projected.pixelFaces, labels.regions, labels.colors, resolutionVec );

    std::vector<MR::FaceBitSet> regions;
    for ( auto& segment : decodeOcclusalColorSegments( scan, projected.pixelFaces, colorImage ) )
        regions.push_back( std::move( segment.faces ) );

    CylinderImageBuilder::CylinderBuilderInput input;
    input.scan = scan;
    input.occlusal = upperJaw ? -occlusal : occlusal;
    input.regions = std::move( regions );
    input.params = cylinderParams;
    const CylinderImageBuilder::CylinderBuilderOutput out = CylinderImageBuilder::build( input );
    auto label = renderLabelImage( out.pixelFaces, labels.regions, labels.colors, out.image.resolution );

    return { projected.heightMap, colorImage, out.image, label };
}

} // namespace Geometry::MLSegmentation::Learning
