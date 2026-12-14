#include "ReportDelivery.h"

#include <Io/FileTransfer.h>

#include <fstream>
#include <iostream>

namespace Io
{
namespace
{
namespace fs = std::filesystem;

// writes the report into the status json: a local file, or an HTTP PUT when the target is a url
MR::Expected<void> writeStatus(
    const std::string& target, const std::string& body, const fs::path& tempFolder )
{
    if ( target.empty() )
        return {};
    std::cout << "Writing the status json to " << target << std::endl;

    // written into the temporary folder first, so that a local and a remote target take the same path
    const fs::path file = tempFolder / "status.json";
    {
        std::ofstream os( file, std::ios::binary );
        os << body;
        if ( !os )
            return MR::unexpected( "Failed to write the status json" );
    }
    return upload( file, target );
}
} // namespace

MR::Expected<void> deliverReport(
    const ReportTargets& targets, const std::string& body, const fs::path& tempFolder )
{
    MR::Expected<void> res = writeStatus( targets.statusUrl, body, tempFolder );
    if ( targets.hookUrl.empty() )
        return res;

    std::cout << "Calling hook " << targets.hookUrl << " with:\n" << body << std::endl;
    const MR::Expected<void> hookRes = postJson( targets.hookUrl, body, targets.hookToken );
    return res ? hookRes : res; // the first failure is the one worth reporting
}

} // namespace Io
