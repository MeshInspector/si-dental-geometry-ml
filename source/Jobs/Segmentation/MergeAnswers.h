#pragma once
#include <Jobs/exports.h>
#include <Geometry/Dental/SegmentedJaw.h>
#include <MRMesh/MRMeshFwd.h>

// how the two answers about the same jaw are reconciled
struct MergeAnswersParams
{
    // add the teeth the cylindrical network missed entirely: an occlusal tooth overlapped by less than
    // missedOverlapThreshold of its faces joins the answer as a tooth of its own, minus the faces the
    // cylindrical answer already owns. The threshold also decides the reverse - a tooth only the
    // cylindrical network found - which is reported in ToothSegment::origin regardless of this switch
    bool addMissedOcclusalTeeth = true;
    float missedOverlapThreshold = 0.3f;

    // whose tooth class wins where both networks saw the tooth: the occlusal network (it sees the whole
    // jaw at once) or the cylindrical one (it sees every tooth from its own side). Either way an Unknown
    // class falls back to the other network's answer
    bool preferOcclusalClasses = false;
};

// Reconciles the two answers about one jaw into the final one: every tooth gets its origin, the classes
// of the teeth both networks saw are decided by the params, and the teeth only the occlusal network saw
// are added (without the faces the cylindrical answer already owns). Both answers must already be grown
// over the scan - this is the last step before the numbering.
JOBS_API SegmentedJaw mergeAnswers(
    const MR::Mesh& scan, SegmentedJaw cylindrical, const SegmentedJaw& occlusal,
    const MergeAnswersParams& params = {} );
