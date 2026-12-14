#include "ToothIdRecognition.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace
{
// A jaw is a fixed set of slots, left to right: 8-7-6 5-4 3 2-1 | 1-2 3 4-5 6-7-8. Each template below is
// written in the classes the network does predict, so the slots it cannot tell apart repeat: 8, 7 and 6
// are all Molar, 5 and 4 are both Premolar. Note that both templates are palindromes: the direction of
// the input (from the patient's left or right) does not change the slot a tooth gets, only its FDI meaning.
constexpr int cSlotCount = 16;

// the lower jaw: the network reports one incisor class for both 2 and 1
constexpr std::array<ToothClass, cSlotCount> cLowerSlotClasses = { ToothClass::Molar,        ToothClass::Molar,
                                                                   ToothClass::Molar,        ToothClass::Premolar,
                                                                   ToothClass::Premolar,     ToothClass::Canine,
                                                                   ToothClass::LowerIncisor, ToothClass::LowerIncisor,
                                                                   ToothClass::LowerIncisor, ToothClass::LowerIncisor,
                                                                   ToothClass::Canine,       ToothClass::Premolar,
                                                                   ToothClass::Premolar,     ToothClass::Molar,
                                                                   ToothClass::Molar,        ToothClass::Molar };

// the upper jaw: here 2 and 1 have their own classes, which pins the front of the arch much harder
constexpr std::array<ToothClass, cSlotCount> cUpperSlotClasses = {
    ToothClass::Molar,               ToothClass::Molar,               ToothClass::Molar,
    ToothClass::Premolar,            ToothClass::Premolar,            ToothClass::Canine,
    ToothClass::UpperLateralIncisor, ToothClass::UpperCentralIncisor, ToothClass::UpperCentralIncisor,
    ToothClass::UpperLateralIncisor, ToothClass::Canine,              ToothClass::Premolar,
    ToothClass::Premolar,            ToothClass::Molar,               ToothClass::Molar,
    ToothClass::Molar };

// Cost of leaving a slot empty, i.e. of declaring that tooth missing. Since every input tooth gets a
// slot, the number of empty slots is always cSlotCount - teeth count: these costs do not decide *how
// many* teeth are missing, they only decide *which* ones. Third molars are absent in most scans, front
// teeth almost never, so a 14-teeth arch is read as "both 8 are missing" and not as "both 7 are missing".
constexpr std::array<float, cSlotCount> cSkipCosts = { 0.05f, 0.5f, 0.6f, 0.7f, 0.7f, 1.0f, 0.9f, 1.0f,
                                                       1.0f,  0.9f, 1.0f, 0.7f, 0.7f, 0.6f, 0.5f, 0.05f };

// Leaving a tooth without a number is worse than any possible misalignment of the whole arch, so it
// happens only when the input does not fit into the arch at all (more than cSlotCount teeth).
constexpr float cRejectCost = 100.f;

// Position of a class along the arch, counted from the midline in teeth: the further apart two classes
// are, the less a tooth of one class belongs to the slot of the other. Returns -1 for a class that says
// nothing. LowerIncisor sits between the two upper incisor classes, because it means either of them.
float classPosition( ToothClass cls )
{
    switch ( cls )
    {
        case ToothClass::UpperCentralIncisor:
            return 0.f;
        case ToothClass::LowerIncisor:
            return 0.5f;
        case ToothClass::UpperLateralIncisor:
            return 1.f;
        case ToothClass::Canine:
            return 2.f;
        case ToothClass::Premolar:
            return 3.f;
        case ToothClass::Molar:
            return 4.f;
        default:
            return -1.f; // Unknown: fits any slot equally
    }
}

// How well the predicted class of the tooth agrees with the class expected in the slot:
// +1 for a match, a negative value for a mismatch growing with the distance between the classes
float slotScore( const SegmentClass& tooth, ToothClass slotClass, bool useConfidence )
{
    const float toothPosition = classPosition( tooth.toothClass );
    if ( toothPosition < 0.f )
        return 0.f; // an unrecognized class neither confirms nor contradicts the slot

    const float distance = std::abs( toothPosition - classPosition( slotClass ) );
    const float score = distance == 0.f ? 1.f : -distance;
    return useConfidence ? std::clamp( tooth.confidence, 0.f, 1.f ) * score : score;
}

// what was done to get into a state of the alignment table, needed to restore the answer
enum class Step : char
{
    None,
    SkipSlot,    // the slot was left empty
    PlaceTooth,  // the tooth took the slot
    RejectTooth, // the tooth was left without a slot
};

std::vector<int> recognize(
    const std::vector<SegmentClass>& orderedTeeth, const std::array<ToothClass, cSlotCount>& slotClasses,
    const ToothIdRecognition::Params& params )
{
    const int teethCount = int( orderedTeeth.size() );
    if ( teethCount == 0 )
        return {};

    // The teeth are already ordered along the arch, so a tooth may only take a slot after the slot of
    // its predecessor: the best assignment is the best monotone alignment of the input onto the template.
    // best[i][t] is the score of the best alignment of the first i teeth onto the first t slots.
    constexpr float cImpossible = -std::numeric_limits<float>::max();
    std::vector<std::vector<float>> best( teethCount + 1, std::vector<float>( cSlotCount + 1, cImpossible ) );
    std::vector<std::vector<Step>> step( teethCount + 1, std::vector<Step>( cSlotCount + 1, Step::None ) );
    best[0][0] = 0.f;

    for ( int i = 0; i <= teethCount; ++i )
    {
        for ( int t = 0; t <= cSlotCount; ++t )
        {
            const float score = best[i][t];
            if ( score == cImpossible )
                continue;

            // every transition leads to a state visited later in this loop, so one pass is enough
            auto relax = [&best, &step]( int nextI, int nextT, float nextScore, Step made )
            {
                if ( nextScore <= best[nextI][nextT] )
                    return;
                best[nextI][nextT] = nextScore;
                step[nextI][nextT] = made;
            };

            if ( t < cSlotCount )
                relax( i, t + 1, score - cSkipCosts[t], Step::SkipSlot );
            if ( i < teethCount && t < cSlotCount )
                relax(
                    i + 1, t + 1, score + slotScore( orderedTeeth[i], slotClasses[t], params.useConfidence ),
                    Step::PlaceTooth );
            if ( i < teethCount )
                relax( i + 1, t, score - cRejectCost, Step::RejectTooth );
        }
    }

    // walk the chosen transitions back from "all teeth distributed over all slots"
    std::vector<int> result( teethCount, -1 );
    for ( int i = teethCount, t = cSlotCount; i > 0 || t > 0; )
    {
        const Step made = step[i][t];
        if ( made == Step::SkipSlot )
        {
            --t;
        }
        else if ( made == Step::PlaceTooth )
        {
            --i;
            --t;
            result[i] = t;
        }
        else if ( made == Step::RejectTooth )
        {
            --i; // result[i] stays -1
        }
        else
        {
            break; // only the start state has no transition, and the loop stops there by itself
        }
    }
    return result;
}
} // namespace

std::vector<int> ToothIdRecognition::recognizeLower( const std::vector<SegmentClass>& orderedTeeth,
                                                    const Params& params )
{
    return recognize( orderedTeeth, cLowerSlotClasses, params );
}

std::vector<int> ToothIdRecognition::recognizeUpper( const std::vector<SegmentClass>& orderedTeeth,
                                                    const Params& params )
{
    return recognize( orderedTeeth, cUpperSlotClasses, params );
}
