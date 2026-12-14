#include "ReferenceTeeth.h"

#include <Geometry/MLSegmentation/MLAutoSegmentation.h>
#include <Utils/Logs.h>

#include <algorithm>

namespace
{
// how a tooth of the answer is named in the report: its place in the answer, its number (0 = none yet)
// and the class the network guessed
std::string toothName( size_t index, const ToothSegment& tooth )
{
    return fmt::format( "segment {} (fdi {}, {})", index + 1, tooth.cls.fdi, toString( tooth.cls.toothClass ) );
}

void logAll( const std::vector<std::string>& actions )
{
    for ( const std::string& action : actions )
        Logs::info( "Reference teeth: {}", action );
}
} // namespace

std::vector<std::string> addMissingTeeth( const SegmentedJaw& reference, SegmentedJaw& jaw, float maxCoveredShare )
{
    std::vector<std::string> actions;

    MR::FaceBitSet owned;
    for ( const ToothSegment& tooth : jaw.teeth )
        owned |= tooth.faces;

    for ( const ToothSegment& ref : reference.teeth )
    {
        const size_t total = ref.faces.count();
        if ( total == 0 )
            continue;
        // a reference tooth the answer has even a part of is the answer's business: whatever shape the
        // pipeline gave it stays. Only a tooth the answer has (nearly) nothing of is added
        const size_t covered = ( ref.faces & owned ).count();
        if ( float( covered ) > maxCoveredShare * float( total ) )
            continue;

        ToothSegment added = ref;
        added.faces -= owned; // never a face another tooth of the answer already holds
        added.origin = SegmentOrigin::Reference;
        if ( !added.faces.any() )
            continue;
        actions.push_back( fmt::format(
            "tooth {} added from the reference: {} faces, the answer covered {:.0f}% of it", ref.cls.fdi,
            added.faces.count(), 100.f * float( covered ) / float( total ) ) );
        owned |= added.faces;
        jaw.teeth.push_back( std::move( added ) );
    }

    logAll( actions );
    return actions;
}

std::vector<std::string> takeToothNumbers(
    const MR::Mesh& scan, const SegmentedJaw& reference, SegmentedJaw& jaw, float minOverlap )
{
    std::vector<std::string> actions;

    // every tooth of the answer against the reference tooth it overlaps most; the regions are exact,
    // so nothing is eroded before the match
    const std::vector<int> matches = Geometry::MLSegmentation::matchReferences(
        scan, toothRegions( reference ), toothRegions( jaw ), /*shrinkHops=*/0, minOverlap );

    for ( size_t i = 0; i < jaw.teeth.size(); ++i )
    {
        if ( matches[i] < 0 )
            continue;
        const int fdi = reference.teeth[size_t( matches[i] )].cls.fdi;
        const int old = jaw.teeth[i].cls.fdi;
        if ( fdi == 0 || fdi == old )
            continue;

        // the number may sit on another tooth of the answer already: the two swap, so that no number is
        // held twice and no tooth is left without one
        const auto holder = std::find_if(
            jaw.teeth.begin(), jaw.teeth.end(), [fdi]( const ToothSegment& t ) { return t.cls.fdi == fdi; } );
        if ( holder != jaw.teeth.end() )
        {
            holder->cls.fdi = old;
            actions.push_back( fmt::format(
                "{} renumbered {} from the reference; {} took {} in exchange", toothName( i, jaw.teeth[i] ), fdi,
                toothName( size_t( holder - jaw.teeth.begin() ), *holder ), old ) );
        }
        else
            actions.push_back(
                fmt::format( "{} renumbered {} from the reference", toothName( i, jaw.teeth[i] ), fdi ) );
        jaw.teeth[i].cls.fdi = fdi;
    }

    logAll( actions );
    return actions;
}
