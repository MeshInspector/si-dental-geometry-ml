#include "ToothNotation.h"

int universalToFdi( int universal )
{
    if ( universal < 1 || universal > 32 )
        return 0;

    const int indexInJaw = ( universal - 1 ) % 16; // 0..15, in the direction the universal numbering runs
    const bool upper = universal <= 16;

    // the first half of a jaw is one quadrant with the teeth counted 8..1 towards the midline, the second
    // half is the next quadrant with them counted 1..8 back from it
    const int quadrant = indexInJaw < 8 ? ( upper ? 1 : 3 ) : ( upper ? 2 : 4 );
    const int tooth = indexInJaw < 8 ? 8 - indexInJaw : indexInJaw - 7;
    return quadrant * 10 + tooth;
}

int fdiToUniversal( int fdi )
{
    const int quadrant = fdi / 10;
    const int tooth = fdi % 10;
    if ( tooth < 1 || tooth > 8 )
        return 0;

    switch ( quadrant )
    {
        case 1:
            return 9 - tooth; // upper right: 18 -> 1 ... 11 -> 8
        case 2:
            return 8 + tooth; // upper left: 21 -> 9 ... 28 -> 16
        case 3:
            return 25 - tooth; // lower left: 38 -> 17 ... 31 -> 24
        case 4:
            return 24 + tooth; // lower right: 41 -> 25 ... 48 -> 32
        default:
            return 0;
    }
}
