#include "WebLogger.h"

#include "SystemUtils.h"

#include "MRMesh/MRSystem.h"

namespace
{

static const char* logLevels[spdlog::level::level_enum::n_levels] = { "TRACE", "DEBUG",    "INFO", "WARN",
                                                                      "ERROR", "CRITICAL", "OFF" };
}

namespace Logs
{

WebLogger& WebLogger::instance()
{
    static WebLogger instance;
    return instance;
}

void WebLogger::log( const std::string& message, spdlog::level::level_enum level )
{
    if ( !enabled_ || level < LogLevel_ )
        return;

    const auto now = std::chrono::system_clock::now();

    Log log;
    log.timestamp = std::format( "{:%FT%TZ}", now );
    log.logLevel = std::string( logLevels[level] );
    log.serviceName = Utils::System::applicationName();
    log.serviceVersion = Utils::System::applicationVersion();
    log.platform = MR::getOSNoSpaces();
    log.environment = Environment_;
    log.message = message;
    // Add metadata to custom fields
    log.customFields.caseId = CaseId_;

    std::lock_guard<std::mutex> lock( mutex_ );
    buffer_.push_back( log );
}

void WebLogger::metric( const std::string& name, float value )
{
    if ( !enabled_ )
        return;

    const auto now = std::chrono::system_clock::now();

    Metric metric;
    metric.timestamp = std::format( "{:%FT%TZ}", now );
    metric.serviceName = Utils::System::applicationName();
    metric.serviceVersion = Utils::System::applicationVersion();
    metric.platform = MR::getOSNoSpaces();
    metric.sessionId = CaseId_;
    metric.metricName = name;
    metric.metricValue = value;

    log( fmt::format( "Metric: name: {}, value: {:.2f}", metric.metricName, metric.metricValue ),
         spdlog::level::level_enum::info );

    std::lock_guard<std::mutex> lock( mutex_ );
    bufferMetrics_.push_back( metric );
}

void WebLogger::setEnabled( bool enabled )
{
    enabled_ = enabled;

    if ( !enabled_ )
    {
        buffer_.clear();
    }
}

std::vector<Log> WebLogger::extractBatch( int maxBatch )
{
    if ( !enabled_ || LogLevel_ == spdlog::level::level_enum::off )
        return {};

    std::vector<Log> batch;

    {
        std::lock_guard<std::mutex> lock( mutex_ );
        if ( buffer_.size() < maxBatch )
            return {};

        batch.swap( buffer_ );
    }

    return batch;
}

std::vector<Metric> WebLogger::extractBatchMetric( int maxBatch )
{
    if ( !enabled_ )
        return {};

    std::vector<Metric> batch;

    {
        std::lock_guard<std::mutex> lock( mutex_ );
        if ( bufferMetrics_.size() < maxBatch )
            return {};

        batch.swap( bufferMetrics_ );
    }

    return batch;
}

} // namespace Logs
