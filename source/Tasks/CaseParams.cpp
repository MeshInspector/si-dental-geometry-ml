#include "CaseParams.h"

#include <MRPch/MRJson.h>

#include <cctype>
#include <iostream>

namespace Tasks
{

namespace
{
MR::Expected<MR::Vector3f> readVector3( const Json::Value& value )
{
    if ( !value.isArray() || value.size() != 3u )
        return MR::unexpected( "expected an array of 3 numbers" );
    return MR::Vector3f( value[0].asFloat(), value[1].asFloat(), value[2].asFloat() );
}

MR::Expected<JawType> readJawType( const Json::Value& value )
{
    if ( !value.isString() )
        return MR::unexpected( "expected \"Upper\" or \"Lower\"" );
    std::string name = value.asString();
    for ( char& c : name )
        c = char( std::tolower( static_cast<unsigned char>( c ) ) );
    if ( name == "upper" )
        return JawType::Upper;
    if ( name == "lower" )
        return JawType::Lower;
    return MR::unexpected( "expected \"Upper\" or \"Lower\", got '" + value.asString() + "'" );
}

// a non-empty string field, or nothing
std::optional<std::string> readString( const Json::Value& root, const char* name )
{
    if ( root[name].isString() && !root[name].asString().empty() )
        return root[name].asString();
    return {};
}
} // namespace

MR::Expected<CaseParams> parseCaseParams( const Json::Value& root, const std::string& where )
{
    CaseParams params;
    if ( root.isMember( "occlusal" ) )
    {
        auto occlusal = readVector3( root["occlusal"] );
        if ( !occlusal )
            return MR::unexpected( where + " \"occlusal\": " + occlusal.error() );
        params.occlusal = *occlusal;
    }

    if ( root.isMember( "facial" ) )
    {
        auto facial = readVector3( root["facial"] );
        if ( !facial )
            return MR::unexpected( where + " \"facial\": " + facial.error() );
        params.facial = *facial;
    }

    if ( root.isMember( "jawType" ) )
    {
        auto jawType = readJawType( root["jawType"] );
        if ( !jawType )
            return MR::unexpected( where + " \"jawType\": " + jawType.error() );
        params.jawType = *jawType;
    }

    params.caseName = readString( root, "caseName" );
    params.method = readString( root, "method" );
    return params;
}

void overrideWith( CaseParams& params, const CaseParams& overrides )
{
    if ( overrides.occlusal )
        params.occlusal = overrides.occlusal;
    if ( overrides.facial )
        params.facial = overrides.facial;
    if ( overrides.caseName )
        params.caseName = overrides.caseName;
    if ( overrides.jawType )
        params.jawType = overrides.jawType;
    if ( overrides.method )
        params.method = overrides.method;
}

const std::vector<std::string>& caseParamFields()
{
    static const std::vector<std::string> fields = { "occlusal", "facial", "caseName", "jawType", "method" };
    return fields;
}

void printCaseParams( const CaseParams& params )
{
    const auto printDirection = []( const std::optional<MR::Vector3f>& v, const char* fallback )
    {
        if ( v )
            std::cout << "[" << v->x << ", " << v->y << ", " << v->z << "]";
        else
            std::cout << fallback;
    };

    std::cout << "Case parameters:\n"
              << "  caseName  = " << params.caseName.value_or( "<none>" ) << "\n"
              << "  method    = " << params.method.value_or( "<none> (the default of the task)" ) << "\n"
              << "  jawType   = "
              << ( params.jawType ? ( *params.jawType == JawType::Lower ? "Lower" : "Upper" )
                                  : "<none> (recognized from the predicted classes)" )
              << "\n  occlusal  = ";
    printDirection( params.occlusal, "<none> (estimated from the scan)" );
    std::cout << "\n  facial    = ";
    printDirection( params.facial, "<none> (random perpendicular)" );
    std::cout << std::endl;
}

} // namespace Tasks
