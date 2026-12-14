#include "SegmentedJaw.h"

#include <MRMesh/MRMesh.h>

std::string_view toString( SegmentOrigin origin )
{
    switch ( origin )
    {
    case SegmentOrigin::Occlusal:
        return "occlusal_only";
    case SegmentOrigin::Cylindrical:
        return "cylindrical_only";
    case SegmentOrigin::Reference:
        return "reference";
    default:
        return "both";
    }
}

MR::FaceColors toothColors( const MR::Mesh& mesh, const SegmentedJaw& jaw, const MR::Color& background )
{
    MR::FaceColors colors;
    colors.resize( mesh.topology.faceSize(), background );
    for ( const ToothSegment& tooth : jaw.teeth )
        for ( const MR::FaceId f : tooth.faces )
            colors[f] = tooth.color;
    return colors;
}

std::vector<MR::FaceBitSet> toothRegions( const SegmentedJaw& jaw )
{
    std::vector<MR::FaceBitSet> regions;
    regions.reserve( jaw.teeth.size() );
    for ( const ToothSegment& tooth : jaw.teeth )
        regions.push_back( tooth.faces );
    return regions;
}
