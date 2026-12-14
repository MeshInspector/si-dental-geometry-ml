#pragma once
#include <Io/exports.h>
#include <MRMesh/MRExpected.h>
#include <filesystem>
#include <string>

namespace Io
{

// Where a finished task reports itself to. Both destinations are optional and independent, and neither
// knows anything about the task that filled them - which is the point: every task of the service
// reports through this one code path, so a caller sees the same behaviour whichever it ran.
struct ReportTargets
{
    // a local path, or a url taking an HTTP PUT. Empty: no status file is written
    std::string statusUrl;
    // completion webhook, an HTTP POST with Content-Type: application/json. Empty: not called
    std::string hookUrl;
    // sent to the hook as the bare X-Authorization value - not a bearer scheme, so no "Bearer " prefix
    std::string hookToken;
};

// Delivers the report of a finished task - success or failure alike, so the caller never has to wait out
// a task that died halfway. The status file goes first, so that whoever the hook wakes up already finds
// it in place; the first failure of the two is the one reported. `tempFolder` is only somewhere to build
// the file before it is copied or PUT, so a local and a remote target take the very same path.
IO_API MR::Expected<void> deliverReport(
    const ReportTargets& targets, const std::string& body, const std::filesystem::path& tempFolder );

} // namespace Io
