#pragma once

// Small self-contained mesh/vector helpers used by this module, copied in so Geometry/MLSegmentation does
// not depend on the rest of the Geometry project (only on MeshLib). Header-only.

#include "MRMesh/MRBitSet.h"
#include "MRMesh/MRConstants.h"
#include "MRMesh/MRDirMax.h"
#include "MRMesh/MRMesh.h"
#include "MRMesh/MRMeshPart.h"
#include "MRMesh/MRVector3.h"

#include <cfloat>
#include <limits>
#include <vector>

namespace Geometry::MLSegmentation
{

inline float degToRad( float deg )
{
    return deg * MR::PI_F / 180.0f;
}

// component of 'of' along 'to' (zero if 'to' is degenerate)
inline MR::Vector3f alongComponentOfTo( const MR::Vector3f& of, const MR::Vector3f& to )
{
    const float lengthSqTo = to.lengthSq();
    if ( lengthSqTo <= 100.f * std::numeric_limits<float>::min() )
        return {};
    return ( MR::dot( of, to ) / lengthSqTo ) * to;
}

// component of 'of' perpendicular to 'to'
inline MR::Vector3f normalComponentOfTo( const MR::Vector3f& of, const MR::Vector3f& to )
{
    return of - alongComponentOfTo( of, to );
}

// point of the mesh part farthest along 'dir'
inline MR::Vector3f getTopPoint(
    const MR::Vector3f& dir, const MR::MeshPart& mp,
    const MR::UseAABBTree doUseAABBTree = MR::UseAABBTree::YesIfAlreadyConstructed )
{
    const MR::VertId v = MR::findDirMax( dir, mp, doUseAABBTree );
    return mp.mesh.points[v];
}

// index of the point in 'line' farthest along 'dir' (optionally restricted to 'region')
inline size_t getTopIndex(
    const MR::Vector3f& dir, const std::vector<MR::Vector3f>& line, const MR::BitSet* region = nullptr )
{
    MR::BitSet all;
    if ( !region )
    {
        all.resize( line.size(), true );
        region = &all;
    }
    size_t maxId = 0;
    float maxLevel = -FLT_MAX;
    for ( const auto& i : *region )
    {
        const float level = MR::dot( dir, line[i] );
        if ( level > maxLevel )
        {
            maxLevel = level;
            maxId = i;
        }
    }
    return maxId;
}

inline MR::Vector3f averageByNeighbors( const MR::Contour3f& cnt, int idxAve, int neighbors, bool closed )
{
    if ( !closed )
    {
        if ( idxAve - neighbors < 0 )
            neighbors = idxAve;
        if ( idxAve + neighbors >= int( cnt.size() ) )
            neighbors = int( cnt.size() ) - idxAve - 1;
    }
    MR::Vector3f result;
    for ( int delta = -neighbors; delta <= neighbors; ++delta )
    {
        const size_t idx = ( idxAve + cnt.size() + delta ) % cnt.size();
        result += cnt[idx];
    }
    return result / float( neighbors * 2 + 1 );
}

// smooth a polyline in place by averaging each point with its 'neighbors' on both sides, 'steps' times
inline void smoothContour( MR::Contour3f& field, int neighbors, int steps, bool closed = true )
{
    for ( int iter = 0; iter < steps; ++iter )
    {
        MR::Contour3f tmp( field.size() );
        for ( int idx = 0; idx < int( field.size() ); ++idx )
            tmp[idx] = averageByNeighbors( field, idx, neighbors, closed );
        field = tmp;
    }
    if ( closed && !field.empty() )
        field.front() = field.back();
}

inline MR::Vector3f getMassCenter( const MR::Mesh& mesh, const MR::VertBitSet vbs )
{
    int count = 0;
    MR::Vector3f summ;
    for ( auto i : vbs )
    {
        auto p = mesh.points[i];
        summ += p;
        count++;
    }
    if ( !count )
    {
        return {};
    }
    return summ / float( count );
}

} // namespace Geometry::MLSegmentation
