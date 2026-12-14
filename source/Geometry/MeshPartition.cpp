#include "Geometry/MeshPartition.h"

#include "MRMesh/MREdgeMetric.h"
#include "MRMesh/MRMesh.h"
#include "MRMesh/MRSegmentMesh.h"
#include "MRMesh/MRUnionFind.h"

#include <algorithm>

namespace Geometry
{

std::vector<MR::FaceBitSet> partitionMesh(
    const MR::Mesh& mesh, int numSegments, PartitionBoundary boundary,
    const std::function<bool( float )>& progress )
{
    // the factors mirror MeshInspector's Partitioner plugin: the sign controls which dihedral angles are
    // seen as "cheap" boundaries by the merge order (lower metric on the boundary = merged later)
    MR::DihedralAngleProcessParams dp;
    switch ( boundary )
    {
    case PartitionBoundary::AnyCurved:
        dp.convexFactor = 1;
        dp.concaveFactor = -1;
        break;
    case PartitionBoundary::Concave:
        dp.convexFactor = -1;
        dp.concaveFactor = -1;
        break;
    case PartitionBoundary::Convex:
        dp.convexFactor = 1;
        dp.concaveFactor = 1;
        break;
    }

    auto maybeGroupOrder = MR::segmentMesh( mesh, MR::edgeDihedralAngleMetric( mesh, dp ), progress );
    if ( !maybeGroupOrder )
        return {}; // failed or cancelled

    const MR::GroupOrder& groupOrder = *maybeGroupOrder;
    const MR::MeshTopology& topology = mesh.topology;

    // replay the first merges of the group order until the desired number of segments remains
    // (same as MR::findSegmentBoundaries, but collecting the segments themselves)
    int numMerges = topology.numValidFaces() - numSegments;
    numMerges = std::clamp( numMerges, 0, int( groupOrder.size() ) );

    MR::UnionFind<MR::FaceId> unionFind( topology.faceSize() );
    for ( int i = 0; i < numMerges; ++i )
        unionFind.unite( groupOrder[i].aFace, groupOrder[i].bFace );
    const auto& roots = unionFind.roots();

    std::vector<MR::FaceBitSet> segments;
    MR::Vector<int, MR::FaceId> rootToIndex( topology.faceSize(), -1 );
    for ( const MR::FaceId f : topology.getValidFaces() )
    {
        const MR::FaceId r = roots[f];
        int& index = rootToIndex[r];
        if ( index < 0 )
        {
            index = int( segments.size() );
            segments.push_back( MR::FaceBitSet( topology.faceSize() ) );
        }
        segments[index].set( f );
    }
    return segments;
}

} // namespace Geometry
