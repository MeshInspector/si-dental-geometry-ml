#pragma once
#include <Jobs/exports.h>
#include <Jobs/Segmentation/CylindricalUnwrap.h>
#include <Jobs/Segmentation/EmpiricalFilter.h>
#include <Jobs/Segmentation/ReferenceTeeth.h>
#include <Jobs/Segmentation/MergeAnswers.h>
#include <Jobs/Segmentation/OcclusalStage.h>
#include <Geometry/Dental/SegmentedJaw.h>
#include <Utils/Timings.h>
#include <string>

// everything the second (cylindrical) stage can be tuned by; the defaults are the production settings
struct CylindricalStageParams
{
    // the unwrap itself; the defaults match the cylindrical network's training data
    CylinderImageBuilder::CylinderBuilderInput::Params cylinder;

    std::string aiUrl; // endpoint of the cylindrical network; empty = the default local one

    // what the raw occlusal segments do for the decode of the cylindrical answer, once the two are
    // matched tooth by tooth: MergeSpots (the production default) merges the matched occlusal spot into
    // the cylindrical segment, so a part of the tooth the cylindrical network missed comes from the
    // occlusal one; SinkSurroundings merges nothing and instead hands the segment the faces the occlusal
    // network saw and said are not this tooth, for the border refinement to cut the cylindrical spill
    // away with (see Geometry::MLSegmentation::ReferenceUse); None decodes the answer on its own
    Geometry::MLSegmentation::ReferenceUse occlusalReference = Geometry::MLSegmentation::ReferenceUse::MergeSpots;
    int combineShrinkHops = 3; // how far an occlusal segment is eroded before it is matched with an answer
    // an occlusal segment is the same tooth as a cylindrical one only when they share at least this
    // fraction of the (eroded) occlusal segment's faces; without it a segment at the edge of the unwrap
    // gets matched with the whole neighbouring tooth it barely touches
    float combineMinOverlap = 0.3f;

    // how the two answers are reconciled afterwards
    MergeAnswersParams merge;

    // send the grayscale image inverted (255 - distance). Temporary: it exists to find out which of the
    // two polarities the cylindrical network actually likes
    bool invertGrayInput = false;

    // border refinement of the decoded answer
    Geometry::MLSegmentation::SegmentGrowParams refine{
        .expandDist = 5.f, .angleSinFactor = 9.f, .shrinkInit = 2 };

    // snap the border of every tooth of the merged answer to the concave line near it (the gum margin,
    // above all); the last geometric step of the stage
    bool refineByCurvature = true;
    Geometry::MLSegmentation::BorderCurvatureParams curvature;

    // the rules of thumb about what a tooth is (EmpiricalFilter.h), applied to the finished teeth right
    // before the arch numbering. On by default, in the service too; what they cut is in `actions`
    bool empiricalFilter = true;
    EmpiricalFilterParams empiricalFilterParams;

    // other answers about the same scan (in the debugging UI: another cascade's answer, the case's
    // crowns), for the finished teeth to be completed and numbered from - see ReferenceTeeth.h. Both
    // empty in the service.
    // completeFrom: before the numbering, a tooth of theirs the answer has nothing of is added, in this
    // order - so the first one's teeth win where several have the same tooth
    std::vector<const SegmentedJaw*> completeFrom;
    // numbersFrom: after the numbering, every tooth matched with a tooth of this answer takes its number
    const SegmentedJaw* numbersFrom = nullptr;

    // keep the images and the 3D geometry of the unwrap for the debugging UI
    bool collectDevelopment = false;
};

struct CylindricalStageResult
{
    // the final teeth of the jaw: the cylindrical answer merged with the occlusal one and numbered.
    // empty when the network failed or found nothing
    SegmentedJaw jaw;

    // what was done to the finished teeth beyond the pipeline itself - the empirical filter's cuts, the
    // reference teeth added and the numbers taken from the reference - one line each, in order; empty
    // when none of it was asked for or none of it touched anything
    std::vector<std::string> actions;

    CylindricalDevelopment dev;
    Timings timings;
};

// The second (cylindrical) stage of the segmentation on one jaw: unwrap image -> cylindrical network ->
// decode -> border refinement -> merge with the occlusal answer -> tooth numbering.
// "occlusal" points out of the jaw, in the scan's coordinate space - the same direction the first stage
// was run with; `occlusalStage` is that stage's result, whose grown teeth define the arch of the unwrap
// and whose raw answer reinforces the decode.
// A failed request returns an empty answer, and so does an answer with no instances in it.
JOBS_API CylindricalStageResult runCylindricalStage(
    const MR::Mesh& scan, const MR::Vector3f& occlusal, const OcclusalStageResult& occlusalStage,
    const CylindricalStageParams& params = {} );
