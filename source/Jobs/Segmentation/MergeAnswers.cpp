#include "MergeAnswers.h"

#include <MRMesh/MRMesh.h>
#include <Utils/Logs.h>

#include <algorithm>
#include <cstdint>
#include <unordered_set>

namespace
{
unsigned colorKey( const MR::Color& color )
{
    return ( unsigned( color.r ) << 16 ) | ( unsigned( color.g ) << 8 ) | unsigned( color.b );
}

// a color for a tooth taken from the occlusal answer: its own color, nudged until it does not clash
// with a color the cylindrical answer already uses - the colors are what identifies the teeth
MR::Color freeColor( MR::Color color, std::unordered_set<unsigned>& used )
{
    for ( int attempt = 0; attempt < 256; ++attempt )
    {
        if ( used.insert( colorKey( color ) ).second )
            return color;
        color.r = std::uint8_t( color.r + 37 );
        color.g = std::uint8_t( color.g + 17 );
        color.b = std::uint8_t( color.b + 7 );
    }
    return color; // 256 taken colors in a row: give up and let the two teeth share the color
}

// true when less than `threshold` of `region` is covered by `other`, i.e. the two answers disagree
// about this tooth altogether
bool missedBy( const MR::FaceBitSet& region, const MR::FaceBitSet& other, float threshold )
{
    const size_t count = region.count();
    if ( count == 0 )
        return true;
    return float( ( region & other ).count() ) < threshold * float( count );
}

// index of the occlusal tooth the faces overlap most, or -1 when they overlap none of them
int bestMatch( const MR::FaceBitSet& faces, const SegmentedJaw& occlusal )
{
    int best = -1;
    size_t maxIntersection = 0;
    for ( size_t i = 0; i < occlusal.teeth.size(); ++i )
    {
        const size_t intersection = ( faces & occlusal.teeth[i].faces ).count();
        if ( intersection > maxIntersection )
        {
            maxIntersection = intersection;
            best = int( i );
        }
    }
    return best;
}
} // namespace

SegmentedJaw mergeAnswers(
    const MR::Mesh& scan, SegmentedJaw cylindrical, const SegmentedJaw& occlusal,
    const MergeAnswersParams& params )
{
    SegmentedJaw result = std::move( cylindrical );
    if ( result.jawType == JawType::Unknown )
        result.jawType = occlusal.jawType; // the whole-jaw view of the first stage knows this better

    const size_t faceSize = scan.topology.faceSize();
    MR::FaceBitSet occlusalFaces( faceSize );
    for ( const ToothSegment& tooth : occlusal.teeth )
        occlusalFaces |= tooth.faces;

    MR::FaceBitSet taken( faceSize );
    std::unordered_set<unsigned> usedColors;
    for ( ToothSegment& tooth : result.teeth )
    {
        taken |= tooth.faces;
        usedColors.insert( colorKey( tooth.color ) );

        // a tooth the occlusal stage did not see at all
        tooth.origin = missedBy( tooth.faces, occlusalFaces, params.missedOverlapThreshold )
                           ? SegmentOrigin::Cylindrical
                           : SegmentOrigin::Both;

        // whose class wins: the preferred network's, unless it has nothing to say about the tooth
        const int match = bestMatch( tooth.faces, occlusal );
        if ( match < 0 )
            continue;
        const SegmentClass& occlusalClass = occlusal.teeth[match].cls;
        const bool occlusalKnows = occlusalClass.toothClass != ToothClass::Unknown;
        const bool cylindricalKnows = tooth.cls.toothClass != ToothClass::Unknown;
        if ( occlusalKnows && ( params.preferOcclusalClasses || !cylindricalKnows ) )
            tooth.cls = { occlusalClass.toothClass, occlusalClass.confidence };
    }

    int missedCount = 0;
    for ( const ToothSegment& tooth : occlusal.teeth )
    {
        if ( !missedBy( tooth.faces, taken, params.missedOverlapThreshold ) )
            continue;
        ++missedCount;
        if ( !params.addMissedOcclusalTeeth )
            continue;

        MR::FaceBitSet faces = tooth.faces - taken;
        if ( !faces.any() )
            continue;
        taken |= faces;
        result.teeth.push_back( { freeColor( tooth.color, usedColors ), std::move( faces ),
                                  { tooth.cls.toothClass, tooth.cls.confidence }, SegmentOrigin::Occlusal } );
    }

    const auto onlyCylindrical = std::count_if(
        result.teeth.begin(), result.teeth.end(),
        []( const ToothSegment& t ) { return t.origin == SegmentOrigin::Cylindrical; } );
    Logs::info(
        "Merged answers: {} teeth, {} of them seen by the cylindrical network only; the occlusal answer "
        "has {} teeth the cylindrical network missed ({})",
        result.teeth.size(), onlyCylindrical, missedCount,
        params.addMissedOcclusalTeeth ? "added" : "not added" );
    return result;
}
