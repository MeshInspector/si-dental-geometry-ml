#pragma once
#include <Io/exports.h>
#include <MRMesh/MRExpected.h>
#include <MRPch/MRJson.h>

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace Io
{

// resolves a task.json reference: urls and absolute paths as-is, relative paths against baseDir
[[nodiscard]] IO_API std::string resolveRef( const std::filesystem::path& baseDir, const std::string& value );

// The `metadata` of a task.json - the case parameters the caller states, which override the ones the
// task itself carries, field by field. An object inline; nothing when the task has none. Any other
// shape fails the task: a metadata that cannot be read must not become a silently applied default
[[nodiscard]] IO_API MR::Expected<std::optional<Json::Value>> loadTaskMetadata( const Json::Value& task );

// The fields a task was given and does not read, per source. Not an error - a caller that is ahead of
// this binary must still get an answer - but they go into the report and the log, so that a misspelled
// field is never mistaken for one that was applied
struct UnknownFields
{
    std::vector<std::string> task;
    std::vector<std::string> metadata;

    [[nodiscard]] bool empty() const { return task.empty() && metadata.empty(); }
};

// the members of `object` that are not among `known`, in the order they appear
[[nodiscard]] IO_API std::vector<std::string> unknownMembers(
    const Json::Value& object, const std::vector<std::string>& known );

// { "task": [...], "metadata": [...] }, each list only when it has something in it
[[nodiscard]] IO_API Json::Value toJson( const UnknownFields& unknown );

// one line for the console: empty when there is nothing to say
[[nodiscard]] IO_API std::string describe( const UnknownFields& unknown );

} // namespace Io
