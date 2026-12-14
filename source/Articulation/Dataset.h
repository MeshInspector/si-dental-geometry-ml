#pragma once
#include <Articulation/Pipeline.h>
#include <MRMesh/MRExpected.h>
#include <MRPch/MRJson.h> // DatasetWriter keeps a Json::Value by value, so the type must be complete

#include <filesystem>
#include <string>
#include <vector>

namespace Articulation
{

// what one rendered sample took up, for the report of a run
struct SampleStat
{
    std::string caseName;
    int index = 0;
    bool stirred = false;
    float minDepthMm = 0.f;
    float maxDepthMm = 0.f;
    float refinedDeg = 0.f;  // how far the teeth turned the first occlusal guess, on the lower jaw
    float pushedOutMm = 0.f; // 0 when the pair was left interpenetrating
    size_t lowerPixels = 0;
    size_t upperPixels = 0;
    size_t clippedPixels = 0;
    float seconds = 0.f; // the whole pipeline for the case, charged to its first sample
};

// The statistics of a run as one block of text: a header stating the canvas and the limits, a summary,
// then a tab separated row per sample. Made to be copied out of the ui and read elsewhere.
[[nodiscard]] ARTICULATION_API std::string sampleReport(
    const std::vector<SampleStat>& stats, const PipelineParams& params );

// The samples of a batch run: the pictures of one case plus the one json that describes them. A json a
// case, never a merged one - a folder of cases can then be added to without rewriting anything.
class DatasetWriter
{
public:
    ARTICULATION_API DatasetWriter( std::filesystem::path outputFolder, PipelineParams params, unsigned seed );

    ARTICULATION_API MR::Expected<void> add( const CaseData& caseData );

    // what every sample of the run took up; hand it to sampleReport to read
    [[nodiscard]] const std::vector<SampleStat>& stats() const { return stats_; }

private:
    std::filesystem::path outputFolder_;
    PipelineParams params_;
    std::mt19937 rng_;
    std::vector<SampleStat> stats_;
};

} // namespace Articulation
