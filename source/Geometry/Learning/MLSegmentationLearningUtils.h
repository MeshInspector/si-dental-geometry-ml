#pragma once

#include "Geometry/exports.h"
#include "Geometry/MLSegmentation/CylinderImageBuilder.h"

#include "MRMesh/MRBitSet.h"
#include "MRMesh/MRColor.h"
#include "MRMesh/MRImage.h"
#include "MRMesh/MRMesh.h"
#include "MRMesh/MRVector.h"
#include "MRMesh/MRVector2.h"
#include "MRMesh/MRVector3.h"

#include <optional>
#include <vector>

// Training-data generation. Everything here takes meshes, face regions and dental directions only (no
// DataModel, no tooth numbering type): the app extracts those from its model and calls these to produce
// the network datasets. The per-tooth ground truth comes in two forms - crown meshes next to the scan, or
// teeth marked right on the scan's faces - and both are reduced to LabelRegions before anything is rendered.
namespace Geometry::MLSegmentation::Learning
{

// Ground-truth image: each pixel gets the color of the region its face belongs to, else background.
// regionColors[i] colors regions[i]. pixelFaces must come from the projection that produced the image.
GEOMETRY_API MR::Image renderLabelImage(
    const MR::Vector<MR::FaceId, MR::PixelId>& pixelFaces, const std::vector<MR::FaceBitSet>& regions,
    const std::vector<MR::Color>& regionColors, const MR::Vector2i& resolution,
    MR::Color background = MR::Color::black() );

// A crown mesh plus its universal tooth number (1..32): the only per-tooth info GT needs
// (color via universalToClass).
struct CrownPart
{
    MR::Mesh mesh; // in the scan's coordinate space
    int universal = 0;
};

// A tooth already marked out on the scan itself - the faces it occupies - plus its universal number
// (1..32): the other form the per-tooth GT comes in, from a scan that arrives segmented (a colored ply)
// instead of with crown meshes.
struct ScanTooth
{
    MR::FaceBitSet faces; // faces of the scan
    int universal = 0;
};

// The per-tooth GT reduced to what the renderers take: one face region of the scan per tooth and the
// palette color of the tooth (classColor of its arch position). Both forms of GT end up here, so that
// the dataset builders never know which one they were given.
struct LabelRegions
{
    std::vector<MR::FaceBitSet> regions;
    std::vector<MR::Color> colors; // index-aligned with regions
};

// crowns: every crown projected onto the scan (computePartRegions), the small holes of the projection
// closed by closeHops expand/shrink steps; the regions do not overlap, the first crown wins
GEOMETRY_API LabelRegions labelRegionsOfCrowns(
    const MR::Mesh& scan, const std::vector<CrownPart>& crowns, int closeHops = 3 );

// teeth marked on the scan: taken exactly as they are
GEOMETRY_API LabelRegions labelRegionsOfTeeth( const std::vector<ScanTooth>& teeth );

// Occlusal-tilt augmentation. The base straight-down view is always emitted; then, for each magnitude
// phi = k*phiStepDeg (k = 1..phiCount), thetaSteps azimuths spread over 360 deg.
struct AugmentationParams
{
    int phiCount = 3;
    int phiStepDeg = 5;
    int thetaSteps = 6;
};

// viewDir / up for makeOcclusalProjection, following the training-set orientation convention:
// viewDir = +occlusal for the upper jaw, -occlusal for the lower; up = facial, flipped for the lower jaw
// when lowerJawFacialDown so the facial direction points down on the saved image. The facial direction is
// optional: without one the up is a perpendicular of the occlusal direction the geometry picks itself, and
// the image comes out turned some way about the view axis. That is fine for the training data of today:
// the network side rotates the images in an augmentation of its own, so the data does not fix the up.
struct OcclusalView
{
    MR::Vector3f viewDir;
    MR::Vector3f up;
};
GEOMETRY_API OcclusalView occlusalView(
    const MR::Vector3f& occlusal, const std::optional<MR::Vector3f>& facial, bool upperJaw,
    bool lowerJawFacialDown = true );

// One Stage I sample: occlusal height map (network-1 input) + GT label, tagged with its tilt.
struct OcclusalSample
{
    MR::Image heightMap;
    MR::Image label;
    int phiDeg = 0;
    int thetaDeg = 0;
};

// Stage I dataset for one jaw: base view + every augmentation angle; the label is the labels' colors
// painted over their regions
GEOMETRY_API std::vector<OcclusalSample> buildOcclusalDataset(
    const MR::Mesh& scan, const LabelRegions& labels, const MR::Vector3f& occlusal,
    const std::optional<MR::Vector3f>& facial, bool upperJaw, int resolution, const AugmentationParams& augmentation,
    bool lowerJawFacialDown = true );

// Stage II sample: cylindrical height map (network-2 input) + GT label.
struct CylinderSample
{
    MR::Image occlusalHeightMap;
    MR::Image occlusalLabel;

    MR::Image heightMap;
    MR::Image label;
};

// Stage II dataset for one jaw: build the occlusal GT color image (standing in for network 1), decode it
// back to regions, then wrap the cylinder around them and render the cylindrical height map + GT label.
GEOMETRY_API CylinderSample buildCylinderDataset(
    const MR::Mesh& scan, const LabelRegions& labels, const MR::Vector3f& occlusal,
    const std::optional<MR::Vector3f>& facial, bool upperJaw, int resolution,
    const CylinderImageBuilder::CylinderBuilderInput::Params& cylinderParams, bool lowerJawFacialDown = true );

GEOMETRY_API void splitCrowns( const std::vector<CrownPart>& crowns, std::vector<MR::Mesh>& meshes, std::vector<MR::Color>& colors );

} // namespace Geometry::MLSegmentation::Learning
