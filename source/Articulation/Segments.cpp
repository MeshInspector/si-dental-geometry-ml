#include <Articulation/Segments.h>

#include <Geometry/Dental/ToothNotation.h>
#include <Geometry/MLSegmentation/CylinderImageBuilder.h>
#include <Geometry/MLSegmentation/MLAutoSegmentation.h>

#include <MRMesh/MREdgePaths.h>
#include <MRMesh/MRMesh.h>

namespace Articulation
{

JawSegments segmentsFromCrowns(
    const MR::Mesh& scan, const std::vector<Geometry::MLSegmentation::Learning::CrownPart>& crowns,
    int closeHops )
{
    std::vector<MR::Mesh> crownMeshes;
    crownMeshes.reserve( crowns.size() );
    for ( const auto& crown : crowns )
        crownMeshes.push_back( crown.mesh );

    const auto regions = Geometry::MLSegmentation::computePartRegions( scan, crownMeshes, closeHops );

    JawSegments segments;
    segments.reserve( regions.size() );
    // a case numbers its crowns universally, the picture speaks FDI
    for ( size_t i = 0; i < regions.size(); ++i )
        segments.push_back( { regions[i], universalToFdi( crowns[i].universal ) } );
    return segments;
}

JawSegments segmentsFromJaw( const SegmentedJaw& jaw )
{
    JawSegments segments;
    segments.reserve( jaw.teeth.size() );
    // ::ToothSegment, spelled out: the global one of SegmentedJaw.h, not the one this namespace has
    for ( const ::ToothSegment& tooth : jaw.teeth )
        segments.push_back( { tooth.faces, tooth.cls.fdi } );
    return segments;
}

void dilateSegments( const MR::Mesh& scan, JawSegments& segments, float millimetres )
{
    if ( millimetres <= 0.f )
        return;
    for ( auto& segment : segments )
        MR::dilateRegion( scan, segment.faces, millimetres );
}

MR::FaceBitSet facingFaces( const MR::MeshPart& teeth, const MR::Vector3f& axis, bool towardsRays )
{
    const MR::FaceBitSet& all = teeth.mesh.topology.getFaceIds( teeth.region );
    MR::FaceBitSet result( all.size() );
    for ( const MR::FaceId f : all )
    {
        // dirDblArea points the way the normal does; only its sign against the rays is asked here
        const float along = MR::dot( teeth.mesh.dirDblArea( f ), axis );
        if ( towardsRays ? along < 0.f : along > 0.f )
            result.set( f );
    }
    return result;
}

void keepFacing( const MR::Mesh& scan, JawSegments& segments, const MR::Vector3f& axis )
{
    for ( auto& segment : segments )
        segment.faces = facingFaces( { scan, &segment.faces }, axis, true );
}

MR::FaceBitSet unite( const JawSegments& segments )
{
    MR::FaceBitSet all;
    for ( const auto& segment : segments )
    {
        if ( all.size() < segment.faces.size() )
            all.resize( segment.faces.size() );
        all |= segment.faces;
    }
    return all;
}

MR::Vector<int, MR::FaceId> toothIds( const MR::Mesh& scan, const JawSegments& segments )
{
    MR::Vector<int, MR::FaceId> ids;
    ids.resize( scan.topology.faceSize(), 0 );
    for ( const auto& segment : segments )
        for ( const MR::FaceId f : segment.faces )
            ids[f] = segment.fdi;
    return ids;
}

MR::Box3f segmentsBox( const MR::Mesh& scan, const JawSegments& segments )
{
    const MR::FaceBitSet all = unite( segments );
    return scan.computeBoundingBox( &all );
}

std::vector<MR::Vector3f> segmentCenters( const MR::Mesh& scan, const JawSegments& segments )
{
    std::vector<MR::Vector3f> centers;
    centers.reserve( segments.size() );
    for ( const auto& segment : segments )
        if ( segment.faces.any() )
            centers.push_back( CylinderImageBuilder::toothCenterBBox( scan, segment.faces ) );
    return centers;
}

} // namespace Articulation
