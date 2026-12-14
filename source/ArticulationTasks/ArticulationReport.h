#pragma once
#include <ArticulationTasks/ArticulationTaskConfig.h>
#include <Articulation/Articulate.h>
#include <MRMesh/MRAffineXf3.h>

#include <optional>
#include <string>
#include <vector>

namespace Tasks
{

// The console log of one task, kept as well as printed. This task has no output files, so the report is
// everything the caller ever sees of it - and a bare quaternion says nothing about how it was arrived
// at. Every line the task prints through `say` lands in the report too.
class TaskLog
{
public:
    // prints the line and keeps it
    void say( const std::string& line );
    // keeps another log's lines without printing them
    void append( const TaskLog& other ) { lines_.insert( lines_.end(), other.lines_.begin(), other.lines_.end() ); }
    [[nodiscard]] const std::vector<std::string>& lines() const { return lines_; }

private:
    std::vector<std::string> lines_;
};

// What one jaw turned out to be, as the report tells it. The parts the task itself learns are filled
// where they are learned; the occlusal direction comes back from the job, which is what refines it
struct JawReport
{
    MR::Vector3f occlusal;       // the direction the jaw was found to face, after the teeth refined it
    bool occlusalGiven = false;  // whether the task stated it or it was estimated from the scan
    std::vector<int> fdi;        // the teeth the segmentation network found, in the order it found them
    std::string jawTypeMismatch; // set when the predicted classes disagree with the field the scan came in
};

// Everything the task reports about itself, collected as it runs, so a task that fails halfway still
// reports whatever it managed to learn.
struct ArticulationReport
{
    // set when the task could not be carried out as asked but an answer was reported anyway: says what
    // happened. Empty for a task that ran the way it was asked to
    std::string fallback;

    JawReport upper;
    JawReport lower;

    // Everything the job worked out: the two frames, the coarse alignment, the picture, the network's
    // own answer and the composed one. Absent when the task failed before getting that far
    std::optional<Articulation::ArticulateResult> articulated;

    TaskLog log;

    // takes what the report tells of a finished job; the per-jaw parts are filled as they are learned
    void fill( const Articulation::ArticulateResult& result );
};

// The report json, sent to the hook and written to the status file verbatim; `error` is empty for a task
// that succeeded and holds the failure message otherwise.
[[nodiscard]] std::string buildArticulationReport(
    const ArticulationTaskConfig& cfg, const ArticulationReport& report, const std::string& error );

} // namespace Tasks
