#include "TaskReport.h"

#include <Io/ReportDelivery.h>
#include <Io/TaskMetadata.h>
#include <MRMesh/MRSerializer.h>
#include <MRPch/MRJson.h>

#include <iostream>

namespace Tasks
{

namespace
{
namespace fs = std::filesystem;
} // namespace

void addTeeth( TaskReport& report, const SegmentedJaw& jaw )
{
    report.teeth.reserve( jaw.teeth.size() );
    for ( const ToothSegment& t : jaw.teeth )
        report.teeth.push_back( { t.cls.fdi, t.cls.toothClass, t.cls.confidence, t.faces.count(),
                                  std::string( toString( t.origin ) ) } );
}

void printTeeth( const SegmentedJaw& jaw )
{
    std::cout << "Teeth and predicted classes (" << jaw.teeth.size() << "):\n";
    for ( size_t i = 0; i < jaw.teeth.size(); ++i )
    {
        const ToothSegment& t = jaw.teeth[i];
        std::cout << "  [" << i << "][FDI " << t.cls.fdi << "] class_id=" << int( t.cls.toothClass ) << " '"
                  << toString( t.cls.toothClass ) << "'"
                  << " confidence=" << t.cls.confidence << " color=[" << int( t.color.r ) << ","
                  << int( t.color.g ) << "," << int( t.color.b ) << "]"
                  << " faces=" << t.faces.count() << " origin=" << toString( t.origin ) << "\n";
    }
    std::cout << std::flush;
}

std::string buildReport( const TaskConfig& cfg, const TaskReport& report, const std::string& error )
{
    Json::Value root;
    root["status"] = error.empty() ? "ok" : "error";
    if ( !error.empty() )
        root["error"] = error;
    root["method"] = cfg.method;
    if ( !report.fallback.empty() )
        root["fallback"] = report.fallback;
    if ( !report.actions.empty() )
    {
        Json::Value actions( Json::arrayValue );
        for ( const std::string& action : report.actions )
            actions.append( action );
        root["actions"] = std::move( actions );
    }
    root["caseName"] = report.caseName;
    if ( !cfg.unknownFields.empty() )
        root["unknown_fields"] = Io::toJson( cfg.unknownFields );
    if ( !cfg.outputPly.empty() )
        root["output_ply"] = cfg.outputPly;
    if ( !cfg.outputBin.empty() )
        root["output_bin"] = cfg.outputBin;

    Json::Value teeth( Json::arrayValue );
    for ( const ToothReport& t : report.teeth )
    {
        Json::Value tooth;
        tooth["fdi"] = t.fdi;
        tooth["class"] = std::string( toString( t.toothClass ) );
        tooth["confidence"] = t.confidence;
        tooth["faces"] = Json::UInt64( t.faceCount );
        tooth["origin"] = t.origin;
        teeth.append( std::move( tooth ) );
    }
    root["teeth"] = std::move( teeth );

    auto text = MR::serializeJsonValue( root );
    return text ? *text : std::string( "{\"status\":\"error\",\"error\":\"failed to serialize the report\"}" );
}

MR::Expected<void> deliverReport(
    const TaskConfig& cfg, const std::string& body, const fs::path& tempFolder )
{
    // only the choice of target belongs to the segmentation task; the delivery itself is shared with
    // every other task of the service, so that one hook behaves one way everywhere
    return Io::deliverReport( { statusTarget( cfg ), cfg.hookUrl, cfg.hookToken }, body, tempFolder );
}

} // namespace Tasks
