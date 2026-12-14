#pragma once
#include <Jobs/exports.h>
#include <Geometry/Dental/SegmentedJaw.h>
#include <MRMesh/MRMeshFwd.h>
#include <string>
#include <vector>

// Other answers about the same scan - in the debugging UI another cascade's answer, and the crowns of
// the case projected onto the scan and numbered by the case - put next to the answer of the pipeline.
// Two things are taken from them, both around the arch numbering of the cylindrical stage (the UI takes
// the teeth from the cascade and the numbers from the case; the case's teeth only on request):
//   * before the numbering, addMissingTeeth: a reference tooth the answer has nothing of joins the
//     answer as a tooth of its own, so the arch is complete. A tooth the answer does have, in whatever
//     shape, is left exactly as the pipeline made it - nothing is merged, nothing is replaced. This is
//     how a tooth the empirical filter cut comes back, from an answer that still has it;
//   * after the numbering, takeToothNumbers: every tooth matched with a tooth of the trusted answer (the
//     case) takes that tooth's number, which is the more trusted one.
// Both report what they did, one line per action, for the dialog and the log.

// Adds every tooth of `reference` that `jaw` covers by at most maxCoveredShare of its faces, minus the
// faces `jaw` already owns; the added tooth keeps the reference's number, class and color, and is marked
// SegmentOrigin::Reference. Returns one line per added tooth; empty when nothing was added.
JOBS_API std::vector<std::string> addMissingTeeth(
    const SegmentedJaw& reference, SegmentedJaw& jaw, float maxCoveredShare = 0.3f );

// Gives every tooth of `jaw` matched with a tooth of `reference` (matchReferences: the reference it
// overlaps most, covering at least minOverlap of it) that tooth's fdi. A number another tooth of `jaw`
// already holds is swapped, not duplicated: that tooth gets the number this one had. Returns one line per
// change; empty when every matched tooth already had its reference's number.
JOBS_API std::vector<std::string> takeToothNumbers(
    const MR::Mesh& scan, const SegmentedJaw& reference, SegmentedJaw& jaw, float minOverlap = 0.3f );
