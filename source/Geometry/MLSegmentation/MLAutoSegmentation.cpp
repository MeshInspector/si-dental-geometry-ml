#include "Geometry/MLSegmentation/MLAutoSegmentation.h"

#include "MRMesh/MRDistanceMap.h"
#include "MRMesh/MREdgePaths.h"
#include "MRMesh/MRExpandShrink.h"
#include "MRMesh/MRMatrix3.h"
#include "MRMesh/MRMeshProject.h"
#include "MRMesh/MRMeshTriPoint.h"

#include <algorithm>
#include <MRMesh/MRFillContourByGraphCut.h>
#include <MRMesh/MREdgeMetric.h>
#include <iostream>
#include <utility>

namespace Geometry::MLSegmentation
{

std::vector<MR::FaceBitSet> computePartRegions(
    const MR::Mesh& scan, const std::vector<MR::Mesh>& parts, int closeHops )
{
    const size_t faceSize = scan.topology.faceSize();

    constexpr float maxDistSq = 1.f; // 1 mm, squared

    std::vector<MR::FaceBitSet> cores( parts.size(), MR::FaceBitSet( faceSize ) );
    for ( size_t k = 0; k < parts.size(); ++k )
        for ( const MR::VertId v : parts[k].topology.getValidVerts() )
        {
            const auto proj = MR::findProjection( parts[k].points[v], scan, maxDistSq );
            if ( proj.valid() )
                cores[k].set( proj.proj.face );
        }

    std::vector<MR::FaceBitSet> regions( parts.size(), MR::FaceBitSet( faceSize ) );
    MR::FaceBitSet assigned( faceSize );

    const auto assign = [&]( const MR::FaceBitSet& faces, MR::FaceBitSet& region )
    {
        for ( const MR::FaceId f : faces )
            if ( !assigned.test( f ) )
            {
                region.set( f );
                assigned.set( f );
            }
    };

    for ( size_t k = 0; k < parts.size(); ++k )
        assign( cores[k], regions[k] );
    for ( size_t k = 0; k < parts.size(); ++k )
    {
        MR::FaceBitSet filled = cores[k];
        MR::expand( scan.topology, filled, closeHops );
        MR::shrink( scan.topology, filled, closeHops );
        assign( filled, regions[k] );
    }

    return regions;
}

MR::MeshToDistanceMapParams makeOcclusalProjection(
    const MR::Mesh& mesh, const MR::Vector3f& viewDir, const MR::Vector3f& up, const MR::Vector2i& resolution,
    bool invertX )
{
    const MR::Vector3f z = viewDir.normalized();
    const MR::Vector3f y = ( up - MR::dot( up, z ) * z ).normalized();
    MR::Vector3f x = MR::cross( y, z );
    if ( invertX )
        x = -x;

    const MR::Matrix3f rotation( x, y, z );
    return MR::MeshToDistanceMapParams( rotation, resolution, mesh );
}

ProjectedScan projectScanOcclusal( const MR::Mesh& mesh, const MR::MeshToDistanceMapParams& params )
{
    std::vector<MR::MeshTriPoint> samples;
    const MR::DistanceMap distanceMap = MR::computeDistanceMap( mesh, params, {}, &samples );

    ProjectedScan out;
    out.heightMap = MR::convertDistanceMapToImage( distanceMap );

    const size_t pixelCount = size_t( params.resolution.x ) * params.resolution.y;
    out.pixelFaces.resize( pixelCount );
    for ( size_t i = 0; i < pixelCount; ++i )
    {
        if ( !distanceMap.isValid( i ) )
            continue;
        const MR::FaceId f = mesh.topology.left( samples[i].e );
        if ( f )
            out.pixelFaces[MR::PixelId( int( i ) )] = f;
    }
    return out;
}

std::vector<int> matchReferences(
    const MR::Mesh& mesh, const std::vector<MR::FaceBitSet>& referenceRegions,
    const std::vector<MR::FaceBitSet>& targetRegions, int shrinkHops, float minOverlap )
{
    std::vector<MR::FaceBitSet> shrunkReference = referenceRegions;
    for ( auto& region : shrunkReference )
        MR::shrink( mesh.topology, region, shrinkHops );

    std::vector<int> matches( targetRegions.size(), -1 );
    for ( size_t t = 0; t < targetRegions.size(); ++t )
    {
        int bestMatch = -1;
        size_t maxIntersection = 0;
        for ( size_t r = 0; r < shrunkReference.size(); ++r )
        {
            const size_t intersection = ( targetRegions[t] & shrunkReference[r] ).count();
            if ( intersection > maxIntersection )
            {
                bestMatch = int( r );
                maxIntersection = intersection;
            }
        }
        // a reference the target barely touches is a different tooth, not this one seen twice
        if ( bestMatch >= 0 && float( maxIntersection ) >= minOverlap * float( shrunkReference[size_t( bestMatch )].count() ) )
            matches[t] = bestMatch;
    }
    return matches;
}

void combineRegions(
    const MR::Mesh& mesh, const std::vector<MR::FaceBitSet>& referenceRegions,
    std::vector<MR::FaceBitSet>& targetRegions, int shrinkHops, float minOverlap )
{
    const std::vector<int> matches = matchReferences( mesh, referenceRegions, targetRegions, shrinkHops, minOverlap );
    for ( size_t t = 0; t < targetRegions.size(); ++t )
    {
        if ( matches[t] < 0 )
            continue;
        MR::FaceBitSet shrunk = referenceRegions[size_t( matches[t] )];
        MR::shrink( mesh.topology, shrunk, shrinkHops );
        targetRegions[t] |= shrunk;
    }
}

MR::Image shrinkLabels( const MR::Image& labels, MR::Color background, int shrinkPixels )
{
    MR::Image result = labels;
    const int w = result.resolution.x;
    const int h = result.resolution.y;
    if ( shrinkPixels <= 0 || w <= 0 || h <= 0 )
        return result;

    const auto sameColor = []( MR::Color a, MR::Color b )
    {
        return a.r == b.r && a.g == b.g && a.b == b.b;
    };

    // one erosion pass repaints every current boundary pixel; repeat shrinkPixels times to inset further
    std::vector<size_t> boundary;
    for ( int iter = 0; iter < shrinkPixels; ++iter )
    {
        boundary.clear();
        for ( int y = 0; y < h; ++y )
            for ( int x = 0; x < w; ++x )
            {
                const size_t idx = size_t( x ) + size_t( y ) * w;
                const MR::Color c = result.pixels[idx];
                if ( sameColor( c, background ) )
                    continue;
                // a spot pixel is on the boundary if any 8-neighbor is a different color;
                // pixels outside the image count as background, so the image border erodes too
                bool onBoundary = false;
                for ( int dy = -1; dy <= 1 && !onBoundary; ++dy )
                    for ( int dx = -1; dx <= 1; ++dx )
                    {
                        if ( dx == 0 && dy == 0 )
                            continue;
                        const int nx = x + dx;
                        const int ny = y + dy;
                        if ( nx < 0 || nx >= w || ny < 0 || ny >= h ||
                             !sameColor( result.pixels[size_t( nx ) + size_t( ny ) * w], c ) )
                        {
                            onBoundary = true;
                            break;
                        }
                    }
                if ( onBoundary )
                    boundary.push_back( idx );
            }
        // erase all boundary pixels found in this pass at once, so the erosion does not cascade within it
        for ( const size_t idx : boundary )
            result.pixels[idx] = background;
    }
    return result;
}

MR::Image expandLabels( const MR::Image& labels, MR::Color background, int expandPixels )
{
    MR::Image result = labels;
    const int w = result.resolution.x;
    const int h = result.resolution.y;
    if ( expandPixels <= 0 || w <= 0 || h <= 0 )
        return result;

    const auto sameColor = []( MR::Color a, MR::Color b )
    {
        return a.r == b.r && a.g == b.g && a.b == b.b;
    };

    // one dilation pass paints every background pixel touching a spot with that spot's color; repeat to
    // grow further. Collected first and applied at once so the growth does not cascade within a pass.
    std::vector<std::pair<size_t, MR::Color>> toPaint;
    for ( int iter = 0; iter < expandPixels; ++iter )
    {
        toPaint.clear();
        for ( int y = 0; y < h; ++y )
            for ( int x = 0; x < w; ++x )
            {
                const size_t idx = size_t( x ) + size_t( y ) * w;
                if ( !sameColor( result.pixels[idx], background ) )
                    continue; // only background pixels can be swallowed by a neighboring spot
                // adopt the color of the first non-background 8-neighbor (ties resolved by scan order)
                bool painted = false;
                for ( int dy = -1; dy <= 1 && !painted; ++dy )
                    for ( int dx = -1; dx <= 1; ++dx )
                    {
                        if ( dx == 0 && dy == 0 )
                            continue;
                        const int nx = x + dx;
                        const int ny = y + dy;
                        if ( nx < 0 || nx >= w || ny < 0 || ny >= h )
                            continue;
                        const MR::Color nc = result.pixels[size_t( nx ) + size_t( ny ) * w];
                        if ( !sameColor( nc, background ) )
                        {
                            toPaint.emplace_back( idx, nc );
                            painted = true;
                            break;
                        }
                    }
            }
        for ( const auto& [idx, color] : toPaint )
            result.pixels[idx] = color;
    }
    return result;
}

std::vector<ColorSegment> decodeOcclusalColorSegments(
    const MR::Mesh& mesh, const MR::Vector<MR::FaceId, MR::PixelId>& pixelFaces, const MR::Image& labels,
    const OcclusalDecodeParams& params )
{
    const MR::Color background = params.background;
    const int cleanupHops = params.cleanupHops;
    const int shrinkPixels = params.shrinkPixels;
    const int expandPixels = params.expandPixels;

    const size_t faceSize = mesh.topology.faceSize();

    std::vector<ColorSegment> segments;
    std::unordered_map<unsigned, size_t> indexByColor; // packed RGB -> segment index
    MR::FaceBitSet assigned( faceSize );

    // every face hit by at least one pixel of the projection is "visible"
    MR::FaceBitSet visible( faceSize );
    for ( size_t i = 0; i < pixelFaces.size(); ++i )
        if ( const MR::FaceId f = pixelFaces[MR::PixelId( int( i ) )] )
            visible.set( f );

    const size_t pixelCount = std::min( pixelFaces.size(), labels.pixels.size() );
    for ( size_t i = 0; i < pixelCount; ++i )
    {
        const MR::FaceId f = pixelFaces[MR::PixelId( int( i ) )];
        if ( !f || assigned.test( f ) )
            continue;
        const MR::Color c = labels.pixels[i];
        if ( c.r == background.r && c.g == background.g && c.b == background.b )
            continue;

        const unsigned key = ( unsigned( c.r ) << 16 ) | ( unsigned( c.g ) << 8 ) | unsigned( c.b );
        const auto [it, inserted] = indexByColor.try_emplace( key, segments.size() );
        if ( inserted )
            segments.push_back( { c, MR::FaceBitSet( faceSize ), MR::FaceBitSet( faceSize ) } );
        segments[it->second].faces.set( f );
        assigned.set( f );
    }

    // decode the eroded image into the confident-core face set of each already-found segment (matched by
    // color); faces near a spot boundary drop out because their pixels became background
    if ( shrinkPixels > 0 )
    {
        const MR::Image shrunk = shrinkLabels( labels, background, shrinkPixels );
        MR::FaceBitSet assignedShrunk( faceSize );
        const size_t shrunkPixelCount = std::min( pixelFaces.size(), shrunk.pixels.size() );
        for ( size_t i = 0; i < shrunkPixelCount; ++i )
        {
            const MR::FaceId f = pixelFaces[MR::PixelId( int( i ) )];
            if ( !f || assignedShrunk.test( f ) )
                continue;
            const MR::Color c = shrunk.pixels[i];
            if ( c.r == background.r && c.g == background.g && c.b == background.b )
                continue;

            const unsigned key = ( unsigned( c.r ) << 16 ) | ( unsigned( c.g ) << 8 ) | unsigned( c.b );
            const auto it = indexByColor.find( key );
            if ( it == indexByColor.end() )
                continue; // color survives only in the eroded image; keep segments aligned with the full pass
            segments[it->second].shrunkFaces.set( f );
            assignedShrunk.set( f );
        }
    }

    if ( cleanupHops > 0 )
    {
        for ( auto& region : segments )
        {
            MR::expand( mesh.topology, region.faces, cleanupHops );
            MR::shrink( mesh.topology, region.faces, cleanupHops );
        }
        if ( shrinkPixels > 0 )
        {
            for ( auto& region : segments )
            {
                MR::expand( mesh.topology, region.shrunkFaces, cleanupHops );
                MR::shrink( mesh.topology, region.shrunkFaces, cleanupHops );
            }
        }
    }

    // the surrounding of a segment is everything visible except the segment grown outward by expandPixels
    // on the image. Unlike shrinkLabels, expandLabels must be applied to each spot in isolation: run over
    // the whole multi-color image the spots would compete for the background pixels between them (a shared
    // border pixel would go to just one of them), distorting the grown borders. So for every segment we
    // blank all other spots to the background and grow only that single color.
    {
        const auto sameColor = []( MR::Color a, MR::Color b )
        { return a.r == b.r && a.g == b.g && a.b == b.b; };

        const size_t pixelMapCount = std::min( pixelFaces.size(), labels.pixels.size() );
        for ( ColorSegment& segment : segments )
        {
            const MR::Color c = segment.color;

            // keep only this spot's color, blank every other spot; then no other color competes when growing
            MR::Image single = labels;
            for ( MR::Color& px : single.pixels )
                if ( !sameColor( px, c ) )
                    px = background;
            const MR::Image grown = expandPixels > 0 ? expandLabels( single, background, expandPixels ) : single;

            MR::FaceBitSet grownFaces( faceSize );
            for ( size_t i = 0; i < pixelMapCount; ++i )
            {
                if ( !sameColor( grown.pixels[i], c ) )
                    continue;
                if ( const MR::FaceId f = pixelFaces[MR::PixelId( int( i ) )] )
                    grownFaces.set( f );
            }
            segment.surroundingFaces = visible - grownFaces;
        }
    }

    return segments;
}

std::vector<ColorSegment> decodeCylindricalColorSegments(
    const MR::Mesh& mesh, const MR::Vector<MR::FaceId, MR::PixelId>& pixelFaces, const MR::Image& labels,
    const CylindricalDecodeParams& params )
{
    const MR::Color background = params.background;
    const std::vector<ColorSegment>* reference =
        params.referenceUse == ReferenceUse::None ? nullptr : params.reference;
    std::vector<ColorSegment>* rawSegments = params.rawSegments;

    const size_t faceSize = mesh.topology.faceSize();

    std::vector<ColorSegment> segments;
    std::unordered_map<unsigned, size_t> indexByColor; // packed RGB -> segment index
    MR::FaceBitSet assigned( faceSize );

    const size_t pixelCount = std::min( pixelFaces.size(), labels.pixels.size() );
    for ( size_t i = 0; i < pixelCount; ++i )
    {
        const MR::FaceId f = pixelFaces[MR::PixelId( int( i ) )];
        if ( !f || assigned.test( f ) )
            continue;
        const MR::Color c = labels.pixels[i];
        if ( c.r == background.r && c.g == background.g && c.b == background.b )
            continue;

        const unsigned key = ( unsigned( c.r ) << 16 ) | ( unsigned( c.g ) << 8 ) | unsigned( c.b );
        const auto [it, inserted] = indexByColor.try_emplace( key, segments.size() );
        if ( inserted )
            segments.push_back( { c, MR::FaceBitSet( faceSize ) } );
        segments[it->second].faces.set( f );
        assigned.set( f );
    }

    if ( rawSegments )
        *rawSegments = segments; // the colors alone, before anything is merged into them

    if ( reference )
    {
        std::vector<MR::FaceBitSet> referenceRegions;
        referenceRegions.reserve( reference->size() );
        for ( const auto& segment : *reference )
            referenceRegions.push_back( segment.faces );
        std::vector<MR::FaceBitSet> regions;
        regions.reserve( segments.size() );
        for ( const auto& segment : segments )
            regions.push_back( segment.faces );

        switch ( params.referenceUse )
        {
        case ReferenceUse::MergeSpots:
            combineRegions( mesh, referenceRegions, regions, params.combineShrinkHops, params.combineMinOverlap );
            for ( size_t i = 0; i < segments.size(); i++ )
                segments[i].faces = regions[i];
            break;
        case ReferenceUse::SinkSurroundings:
        {
            // the spot stays as drawn; what the matched reference saw around itself becomes what this
            // segment must not be, for refineSegmentBorders to act on
            const std::vector<int> matches = matchReferences(
                mesh, referenceRegions, regions, params.combineShrinkHops, params.combineMinOverlap );
            for ( size_t i = 0; i < segments.size(); i++ )
                if ( matches[i] >= 0 )
                    segments[i].surroundingFaces = ( *reference )[size_t( matches[i] )].surroundingFaces;
            break;
        }
        case ReferenceUse::None:
            break;
        }
    }
    if ( params.cleanupHops > 0 )
        for ( auto& region : segments )
        {
            MR::expand( mesh.topology, region.faces, params.cleanupHops );
            MR::shrink( mesh.topology, region.faces, params.cleanupHops );
        }
    return segments;
}

std::vector<MR::FaceBitSet> growSegments(
    const MR::Mesh& mesh, const std::vector<ColorSegment>& segments, SegmentFaceSet faceSet, SegmentGrowParams params )
{
    std::vector<MR::FaceBitSet> resultRegions;

    const auto edgeMetricCurv = edgeTableSymMetric( mesh.topology, edgeCurvMetric( mesh, params.angleSinFactor ) );

    MR::FaceBitSet borderFaces = mesh.topology.findBdFaces();
    MR::expand( mesh.topology, borderFaces );

    if ( faceSet == SegmentFaceSet::Full )
    {
        MR::FaceBitSet shrinkRefSumm;
        std::vector<MR::FaceBitSet> shrinkedReference;
        shrinkedReference.reserve( segments.size() );
        for ( const auto& segment : segments )
            shrinkedReference.push_back( faceSet == SegmentFaceSet::Shrunk ? segment.shrunkFaces : segment.faces );

        for ( auto& region : shrinkedReference )
        {
            MR::shrink( mesh.topology, region, params.shrinkInit );
            shrinkRefSumm |= region;
        }

        for ( auto& region : shrinkedReference )
        {
            auto regExpanded = region;
            if ( MR::dilateRegion( mesh, regExpanded, params.expandDist ) )
            {
                MR::FaceBitSet shrinkRefSummExcludeRegion = shrinkRefSumm - region;
                MR::FaceBitSet sink = ( mesh.topology.getValidFaces() - regExpanded ) | shrinkRefSummExcludeRegion;

                auto res = segmentByGraphCut( mesh.topology, region, sink | borderFaces, edgeMetricCurv );
                resultRegions.push_back( res );
            }
            else
                std::cout << "Error dilate\n";
        }
    }
    else if ( faceSet == SegmentFaceSet::Shrunk )
    {
        for ( const auto& segment : segments )
        {
            MR::FaceBitSet region = segment.shrunkFaces;

            MR::shrink( mesh.topology, region, params.shrinkInit );
            region -= borderFaces;

            auto res =
                segmentByGraphCut( mesh.topology, region, segment.surroundingFaces | borderFaces, edgeMetricCurv );
            resultRegions.push_back( res );
        }
    }
    return resultRegions;
}

std::vector<MR::FaceBitSet> refineSegmentBorders(
    const MR::Mesh& mesh, const std::vector<ColorSegment>& segments, SegmentGrowParams params )
{
    std::vector<MR::FaceBitSet> resultRegions;
    resultRegions.reserve( segments.size() );

    const auto edgeMetricCurv = edgeTableSymMetric( mesh.topology, edgeCurvMetric( mesh, params.angleSinFactor ) );

    MR::FaceBitSet borderFaces = mesh.topology.findBdFaces();
    MR::expand( mesh.topology, borderFaces );

    // eroded cores: the sure inner parts of the answer; any other segment's core is a sure sink
    MR::FaceBitSet coreSumm;
    std::vector<MR::FaceBitSet> cores;
    cores.reserve( segments.size() );
    for ( const auto& segment : segments )
    {
        MR::FaceBitSet core = segment.faces;
        MR::shrink( mesh.topology, core, params.shrinkInit );
        if ( !core.any() )
            core = segment.faces; // a segment too small to survive the erosion stands for itself
        coreSumm |= core;
        cores.push_back( std::move( core ) );
    }

    for ( size_t i = 0; i < segments.size(); ++i )
    {
        // what another view said is not this tooth is no part of the sure inner core, however much of the
        // spot it covers: the cut is asked to give those faces up, not to keep them
        const MR::FaceBitSet& surroundings = segments[i].surroundingFaces;
        const MR::FaceBitSet source = cores[i] - borderFaces - surroundings;
        // the border is re-decided only inside the small geodesic neighborhood of the answer segment
        MR::FaceBitSet neighborhood = segments[i].faces;
        if ( !source.any() || !MR::dilateRegion( mesh, neighborhood, params.expandDist ) )
        {
            resultRegions.push_back( segments[i].faces ); // keep the answer as is
            continue;
        }
        const MR::FaceBitSet sink =
            ( mesh.topology.getValidFaces() - neighborhood ) | ( coreSumm - cores[i] ) | borderFaces | surroundings;
        resultRegions.push_back( segmentByGraphCut( mesh.topology, source, sink, edgeMetricCurv ) );
    }
    return resultRegions;
}
std::vector<MR::FaceBitSet> refineBordersByCurvature(
    const MR::Mesh& mesh, const std::vector<MR::FaceBitSet>& regions, const BorderCurvatureParams& params )
{
    std::vector<MR::FaceBitSet> result = regions;
    if ( params.searchDistance <= 0.f || regions.empty() )
        return result;

    // cheap concave-seeking metric: an edge costs its length times exp( factor * dihedral angle sine ),
    // so a concave edge (negative sine) is cheap and the minimal cut slides into the fissure.
    // TODO: as an option, fit quadrics inside the band instead (Geometry::TopCurvatureMethod::Quadric of
    // the occlusal direction search) - a truer curvature than the dihedral angle of one edge
    const auto metric = edgeTableSymMetric( mesh.topology, edgeCurvMetric( mesh, params.angleSinFactor ) );

    MR::FaceBitSet borderFaces = mesh.topology.findBdFaces();
    MR::expand( mesh.topology, borderFaces );
    const MR::FaceBitSet& validFaces = mesh.topology.getValidFaces();

    for ( size_t i = 0; i < result.size(); ++i )
    {
        const MR::FaceBitSet& region = regions[i];
        if ( !region.any() )
            continue;

        // the band the border may travel in: searchDistance to either side of it. What is left of the
        // region inside is the source, what is left outside is the sink, so the border is free to move
        // both ways and nothing beyond the band can change
        MR::FaceBitSet outer = region;
        MR::FaceBitSet inner = region;
        if ( !MR::dilateRegion( mesh, outer, params.searchDistance ) ||
             !MR::erodeRegion( mesh, inner, params.searchDistance ) )
            continue; // the band could not be built; the region keeps its border

        const MR::FaceBitSet source = inner - borderFaces;
        if ( !source.any() )
            continue; // eroded away completely: no sure interior left to grow from

        const MR::FaceBitSet sink = ( validFaces - outer ) | borderFaces;
        if ( !sink.any() )
            continue;

        MR::FaceBitSet cut = segmentByGraphCut( mesh.topology, source, sink, metric );
        if ( cut.any() )
            result[i] = std::move( cut );
    }

    // every border is moved on its own, so two neighbours may claim the same faces. A region keeps
    // whatever it owned before and may only take faces nobody owned (the gum around it) - which is where
    // this step is aimed anyway; the border between two teeth is left to the segmentation itself
    MR::FaceBitSet allOwned( mesh.topology.faceSize() );
    for ( const auto& region : regions )
        allOwned |= region;

    MR::FaceBitSet taken( mesh.topology.faceSize() );
    for ( size_t i = 0; i < result.size(); ++i )
    {
        result[i] -= ( allOwned - regions[i] ); // never take a face from another tooth
        result[i] -= taken;                     // nor one an earlier tooth has just taken from the gum
        taken |= result[i];                     // giving faces back to the gum is allowed, though
    }
    return result;
}

} // namespace Geometry::MLSegmentation
