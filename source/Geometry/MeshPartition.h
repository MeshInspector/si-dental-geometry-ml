#pragma once

#include "Geometry/exports.h"

#include "MRMesh/MRMeshFwd.h"
#include "MRMesh/MRBitSet.h"

#include <functional>
#include <vector>

namespace Geometry
{

// which edges the partition boundaries tend to pass along, see MR::edgeDihedralAngleMetric
enum class PartitionBoundary
{
    AnyCurved, // both concave and convex edges (but not edges inside planar regions)
    Concave,   // concave edges only
    Convex,    // convex edges only
};

// splits the mesh into numSegments connected pieces by progressively merging faces (MR::segmentMesh),
// so that the piece boundaries tend to pass along the chosen type of curved edges.
// Returns one face set per piece; more than numSegments pieces can be returned if the mesh has more
// connected components. Returns an empty vector if the computation failed or was cancelled.
GEOMETRY_API std::vector<MR::FaceBitSet> partitionMesh(
    const MR::Mesh& mesh, int numSegments, PartitionBoundary boundary = PartitionBoundary::Concave,
    const std::function<bool( float )>& progress = {} );

} // namespace Geometry
