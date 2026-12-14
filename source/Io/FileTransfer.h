#pragma once
#include <Io/exports.h>
#include <MRMesh/MRExpected.h>
#include <filesystem>
#include <string>

namespace Io
{

// Every "url" here may be an http(s) link or a local file path (optionally with the file:// scheme):
// a link is transferred over HTTP, a path is copied. This is the only place that knows the difference

[[nodiscard]] IO_API bool isHttpUrl( const std::string& url );

// strips the file:// scheme (if any) and converts a utf8 url/path into a filesystem path
[[nodiscard]] IO_API std::filesystem::path localPath( const std::string& url );

// extension (with the dot) taken from a url or local path, ignoring any query/fragment
[[nodiscard]] IO_API std::string extensionFromUrl( const std::string& url );

// downloads url to dest via HTTP GET, or copies it if url is a local path
IO_API MR::Expected<void> download( const std::string& url, const std::filesystem::path& dest );

// uploads file to url via HTTP PUT, or copies it if url is a local path; a local target's parent
// directories are created on the way
IO_API MR::Expected<void> upload( const std::filesystem::path& file, const std::string& url );

// POSTs a json body to url. `token`, when set, goes into the X-Authorization header as the bare token -
// this is not a bearer scheme, so there is no "Bearer " prefix
IO_API MR::Expected<void> postJson(
    const std::string& url, const std::string& body, const std::string& token = {} );

} // namespace Io
