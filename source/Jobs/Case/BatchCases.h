#pragma once
#include <Jobs/exports.h>
#include <Jobs/Case/CaseData.h>
#include <MRMesh/MRExpected.h>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

// Walking a folder of cases and doing something with every one of them. A case is a SmileInspector zip
// or the colored plys of a segmented case (see SegmentedPly.h), both loaded into the one CaseData.
// Nothing here knows about a UI: an interactive caller reports progress and cancels through the two
// callbacks, a headless one leaves them empty

// which files of a folder count as cases
enum class CaseKinds
{
    Zips,        // SmileInspector zips only: for the consumers that need the crowns as meshes (articulation)
    ZipsAndPlys, // plus the colored plys of segmented cases: the training sets take both
};

// one case as the folder holds it: a zip alone, or the plys of one case (one or two, a jaw each)
struct CaseSource
{
    std::vector<std::filesystem::path> files;
    // what the logs call the case: the zip's stem, or the plys' case name
    [[nodiscard]] JOBS_API std::string name() const;
};

// the cases directly under `folder` and one level down (each case may sit in its own subfolder), in name
// order. The plys of one case are grouped by their directory and case name; a ply whose name states no jaw
// is a case of its own, so that the load can say what is wrong with it
[[nodiscard]] JOBS_API std::vector<CaseSource> collectCaseSources(
    const std::filesystem::path& folder, CaseKinds kinds = CaseKinds::ZipsAndPlys );

// loads a case of either kind. A case of plys is loaded whole or not at all: one ply that is not usable
// as ground truth (see SegmentedPly::loadJaw) fails the case
JOBS_API MR::Expected<void> loadCase( const CaseSource& source, CaseData& caseData );

struct BatchCasesReport
{
    int processed = 0; // cases the callback was called for, successfully or not
    int failed = 0;    // of those, the ones that failed to load or to process
    bool canceled = false;
};

struct BatchCasesCallbacks
{
    // called after every case with the 1-based index and the total count; a UI shows progress here
    std::function<void( int done, int total )> onCaseDone;
    // asked before every case; returning true stops the batch
    std::function<bool()> canceled;
};

// Loads every case of the folder and hands it to `processCase`. A case that fails to load or to process
// is logged and counted, and the batch goes on - one bad case must not lose the whole run.
JOBS_API BatchCasesReport runOverCases(
    const std::filesystem::path& folder,
    const std::function<MR::Expected<void>( const CaseData& )>& processCase,
    const BatchCasesCallbacks& callbacks = {}, CaseKinds kinds = CaseKinds::ZipsAndPlys );
