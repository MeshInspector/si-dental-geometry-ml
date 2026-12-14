#include <ArticulationTasks/ArticulationTask.h>
#include <Tasks/SegmentationTask.h>

#include <iostream>
#include <string>

const std::string applicationName = "DgmlService";

// Command line:
//   DgmlService -segmentation <path to task.json>    segment one jaw scan
//   DgmlService -articulation <path to task.json>    close the bite of a pair of scans
//   DgmlService -task         <path to task.json>    deprecated spelling of -segmentation
//
// Exactly one of them, and that one flag says both which file to read and which of the two task.json
// formats it is in. The format is not a field of the file on purpose: each task then validates its own
// fields on load, instead of sharing a schema in which everything would have to be optional and the
// checks would run halfway through the work. See source/DgmlService/README.md for both formats.

namespace
{
int usage()
{
    std::cerr << "Usage: " << applicationName << " <task> <path to task.json>\n"
              << "  -segmentation   segment one jaw scan\n"
              << "  -articulation   close the bite of a pair of jaw scans\n"
              << "  -task           deprecated: the old spelling of -segmentation\n"
              << "Exactly one task is expected; the flag says which of the two task.json formats the\n"
              << "file is in. Both formats are described in source/DgmlService/README.md" << std::endl;
    return 1;
}
} // namespace

int main( int argc, char** argv )
{
    std::string segmentation;
    std::string articulation;
    for ( int i = 1; i < argc; ++i )
    {
        const std::string arg = argv[i];
        if ( ( arg == "-segmentation" || arg == "-task" ) && i + 1 < argc )
        {
            if ( arg == "-task" )
                std::cout << applicationName
                          << ": WARNING: -task is deprecated, use -segmentation instead" << std::endl;
            segmentation = argv[++i];
        }
        else if ( arg == "-articulation" && i + 1 < argc )
            articulation = argv[++i];
        else
            return usage();
    }

    // exactly one of the two: this catches "neither" and "both at once" in the one comparison
    if ( segmentation.empty() == articulation.empty() )
        return usage();

    const bool isArticulation = segmentation.empty();
    const std::string& taskPath = isArticulation ? articulation : segmentation;
    std::cout << applicationName << ": running the " << ( isArticulation ? "articulation" : "segmentation" )
              << " task from " << taskPath << std::endl;

    const auto res = isArticulation ? Tasks::runArticulationTask( taskPath )
                                    : Tasks::runSegmentationTask( taskPath );
    if ( !res )
    {
        std::cerr << applicationName << ": " << res.error() << std::endl;
        return 1;
    }

    std::cout << applicationName << ": Done" << std::endl;
    return 0;
}
