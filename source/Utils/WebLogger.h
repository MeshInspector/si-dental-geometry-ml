#pragma once
#include "exports.h"

#include "MRPch/MRSpdlog.h"

#include <json/json.h>

namespace Logs
{

struct Log
{
    struct CustomFileds
    {
        std::string caseId;
    };
    std::string serviceName;
    std::string serviceVersion;
    std::string platform;
    std::string timestamp;
    std::string logLevel;
    std::string environment;
    std::string message;
    CustomFileds customFields;
};

struct Metric
{
    struct CustomFileds
    {
        std::string field1; // todo: replace to real fields
    };
    std::string serviceName;
    std::string serviceVersion;
    std::string platform;
    std::string timestamp;
    std::string sessionId;
    std::string metricName;
    float metricValue;
    std::optional<CustomFileds> customFields;
};

class WebLogger
{
public:
    UTILS_API static WebLogger& instance();

    UTILS_API static void setLogLevel( spdlog::level::level_enum lvl ) { LogLevel_ = lvl; }
    UTILS_API static void setEnvironment( const std::string& env ) { Environment_ = env; }
    UTILS_API static void setCaseId( const std::string& caseId ) { CaseId_ = caseId; }
    UTILS_API void setEnabled( bool enabled );

    UTILS_API std::vector<Log> extractBatch( int maxBatch );
    UTILS_API std::vector<Metric> extractBatchMetric( int maxBatch );
    UTILS_API void log( const std::string& message, spdlog::level::level_enum level );
    UTILS_API void metric( const std::string& name, float value );
private:
    static inline std::string Environment_;
    static inline spdlog::level::level_enum LogLevel_ = spdlog::level::level_enum::info;
    static inline std::string CaseId_;

    bool enabled_ = true;
    std::mutex mutex_;

    std::vector<Log> buffer_;
    std::vector<Metric> bufferMetrics_;
};

} // namespace Logs
