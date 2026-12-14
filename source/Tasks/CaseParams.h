#pragma once
#include <Geometry/Dental/ToothClass.h>
#include <MRMesh/MRExpected.h>
#include <MRMesh/MRVector3.h>
#include <optional>
#include <string>
#include <vector>

namespace Json { class Value; }

namespace Tasks
{

// The optional facts about the scan a task may be told:
//   {
//     "occlusal": [x, y, z],   // occlusal direction in the scan's local coordinates
//     "facial":   [x, y, z],   // image up direction
//     "caseName": "string",    // human-readable case name, for the log and the report
//     "jawType":  "Upper",     // or "Lower"
//     "method":   "occlusal"   // or "cylindrical"
//   }
// Every one of them has a fallback, so a task told none of them still runs. They may be stated in the
// task.json directly, and the task's metadata - the very same fields, as the caller stated them -
// overrides whatever it mentions (see overrideWith).
struct CaseParams
{
    // occlusal direction in the scan's local coordinates; estimated from the scan itself when missing
    std::optional<MR::Vector3f> occlusal;
    // up direction of the projected image; a random perpendicular to occlusal when missing
    std::optional<MR::Vector3f> facial;
    // human-readable case name, for the log and the report
    std::optional<std::string> caseName;
    // which jaw the scan is; recognized from the predicted tooth classes when missing
    std::optional<JawType> jawType;
    // the segmentation method to run; the default of the task otherwise
    std::optional<std::string> method;
};

// Reads the case parameters out of a json object - a task.json or a metadata json alike; `where` only
// names the file in the error messages. A field that is not there is left unset, not defaulted, so that
// the two sources can be merged afterwards.
[[nodiscard]] MR::Expected<CaseParams> parseCaseParams( const Json::Value& root, const std::string& where );

// whatever `overrides` states wins; the rest of `params` stays as it was
void overrideWith( CaseParams& params, const CaseParams& overrides );

// the json fields the parameters above are read from - what a task or a metadata may state
[[nodiscard]] const std::vector<std::string>& caseParamFields();

// echoes the parameters the task ended up with, and what every missing one falls back to
void printCaseParams( const CaseParams& params );

} // namespace Tasks
