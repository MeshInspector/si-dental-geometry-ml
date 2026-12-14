#include "ToothNumbering.h"

#include <Geometry/Dental/ToothIdRecognition.h>
#include <Geometry/Dental/ToothNotation.h>
#include <Geometry/MLSegmentation/CylinderImageBuilder.h>
#include <MRMesh/MRMesh.h>
#include <Utils/Logs.h>

bool recognizeToothIDs( const MR::Mesh& scan, const MR::Vector3f& occlusal, SegmentedJaw& jaw )
{
    if ( jaw.teeth.empty() )
        return false; // nothing to number, and the arch of an empty set of teeth is undefined

    const auto orderedIndexes = CylinderImageBuilder::orderClockwise( scan, occlusal, toothRegions( jaw ) );

    std::vector<SegmentClass> orderedClasses;
    orderedClasses.reserve( orderedIndexes.size() );
    for ( const auto i : orderedIndexes )
        orderedClasses.push_back( jaw.teeth[i].cls );

    // recognize an Unknown jaw type as upper, because there the incisor classes differ
    const bool lower = jaw.jawType == JawType::Lower;
    const std::vector<int> indexes = lower ? ToothIdRecognition::recognizeLower( orderedClasses )
                                           : ToothIdRecognition::recognizeUpper( orderedClasses );

    // The slots run along the arch exactly the way the universal numbering walks the jaw, so a slot is
    // that numbering minus its first tooth: 1 for the upper jaw (18 17 16 ... 11 | 21 ... 28) and 17 for
    // the lower one (38 37 36 ... 31 | 41 ... 48).
    const int firstUniversal = lower ? 17 : 1;
    std::string arch; // the recognized numbers in arch order, to verify the direction in the log
    for ( size_t i = 0; i < indexes.size(); ++i )
    {
        const int slot = indexes[i];
        if ( slot < 0 )
        {
            arch += " ?"; // more teeth than slots in the arch: this one stays unnumbered, fdi is 0
            continue;
        }

        const int fdi = universalToFdi( firstUniversal + slot );
        jaw.teeth[orderedIndexes[i]].cls.fdi = fdi;
        arch += fmt::format( " {}", fdi );
    }
    Logs::info( "Recognized {} jaw teeth in arch order:{}", lower ? "lower" : "upper", arch );

    return true;
}
