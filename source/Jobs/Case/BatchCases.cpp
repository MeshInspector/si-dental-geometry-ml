#include "BatchCases.h"

#include <Jobs/Case/SegmentedPly.h>
#include <Utils/Logs.h>
#include <Utils/PathUtils.h>

#include <MRMesh/MRStringConvert.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <map>
#include <system_error>

namespace
{
std::string lowerExtension( const std::filesystem::path& file )
{
    std::string ext = MR::utf8string( file.extension() );
    std::transform(
        ext.begin(), ext.end(), ext.begin(), []( unsigned char c ) { return char( std::tolower( c ) ); } );
    return ext;
}

bool isZip( const std::filesystem::path& file )
{
    return lowerExtension( file ) == ".zip";
}

// the cases right in `dir`: every zip a case, the plys grouped into cases by the case name in front of
// the jaw. `plyCases` remembers where in `out` the case of a name went, so the second jaw joins the first
void collectIn(
    const std::filesystem::path& dir, CaseKinds kinds, std::vector<CaseSource>& out,
    std::map<std::string, size_t>& plyCases )
{
    std::error_code ec;
    for ( const auto& entry : std::filesystem::directory_iterator( dir, ec ) )
    {
        if ( !entry.is_regular_file( ec ) )
            continue;
        const std::filesystem::path& file = entry.path();
        const std::string ext = lowerExtension( file );
        if ( ext == ".zip" )
        {
            out.push_back( { { file } } );
        }
        else if ( ext == ".ply" && kinds == CaseKinds::ZipsAndPlys )
        {
            if ( SegmentedPly::jawOf( file ) == JawType::Unknown )
            {
                out.push_back( { { file } } ); // a case of its own, to be refused with the reason
                continue;
            }
            const auto [it, inserted] = plyCases.try_emplace( SegmentedPly::caseNameOf( file ), out.size() );
            if ( inserted )
                out.push_back( {} );
            out[it->second].files.push_back( file );
        }
    }
}
} // namespace

std::string CaseSource::name() const
{
    if ( files.empty() )
        return {};
    const std::filesystem::path& first = files.front();
    return isZip( first ) ? MR::utf8string( first.stem() ) : SegmentedPly::caseNameOf( first );
}

std::vector<CaseSource> collectCaseSources( const std::filesystem::path& folder, CaseKinds kinds )
{
    std::vector<CaseSource> sources;
    std::error_code ec;

    // every directory groups its own plys: the same case name in two folders is two cases
    std::map<std::string, size_t> plyCases;
    collectIn( folder, kinds, sources, plyCases );
    for ( const auto& entry : std::filesystem::directory_iterator( folder, ec ) )
    {
        if ( !entry.is_directory( ec ) )
            continue;
        plyCases.clear();
        collectIn( entry.path(), kinds, sources, plyCases );
    }

    for ( CaseSource& source : sources )
        std::sort( source.files.begin(), source.files.end() );
    std::sort(
        sources.begin(), sources.end(),
        []( const CaseSource& a, const CaseSource& b ) { return a.files.front() < b.files.front(); } );
    return sources;
}

MR::Expected<void> loadCase( const CaseSource& source, CaseData& caseData )
{
    if ( source.files.empty() )
        return MR::unexpected( "a case without files" );
    if ( isZip( source.files.front() ) )
        return SICase::loadFromZip( source.files.front(), caseData );

    // the plys, a jaw each. Both jaws of a case are in one coordinate space, so their occlusal estimates
    // are two readings of one direction and average into the case's
    MR::Vector3f occlusal;
    for ( const std::filesystem::path& file : source.files )
    {
        auto loaded = SegmentedPly::loadJaw( file, caseData );
        if ( !loaded )
            return MR::unexpected( loaded.error() );
        occlusal += *loaded;
    }
    const float len = occlusal.length();
    if ( len <= 0 )
        return MR::unexpected( source.name() + ": the jaws disagree about the occlusal direction" );
    caseData.globalOcclusal = occlusal / len;
    caseData.globalFacial = {}; // the plys state none; the consumers pick a perpendicular themselves
    return {};
}

BatchCasesReport runOverCases(
    const std::filesystem::path& folder,
    const std::function<MR::Expected<void>( const CaseData& )>& processCase,
    const BatchCasesCallbacks& callbacks, CaseKinds kinds )
{
    BatchCasesReport report;
    if ( folder.empty() || !std::filesystem::is_directory( folder ) )
        return report;

    const std::vector<CaseSource> sources = collectCaseSources( folder, kinds );
    if ( sources.empty() )
    {
        Logs::info(
            "ML Segmentation: no {} found under {}", kinds == CaseKinds::Zips ? ".zip cases" : ".zip cases or .ply scans",
            PathUtils::pathToString( folder ) );
        return report;
    }

    const int total = int( sources.size() );
    for ( int i = 0; i < total; ++i )
    {
        if ( callbacks.canceled && callbacks.canceled() )
        {
            report.canceled = true;
            break;
        }

        const auto startTime = std::chrono::steady_clock::now();
        const CaseSource& source = sources[i];
        const std::string where = PathUtils::pathToString( source.files.front() );
        CaseData caseData;
        if ( const auto loaded = loadCase( source, caseData ); !loaded )
        {
            ++report.failed;
            Logs::error( "ML Segmentation: {} ({})", loaded.error(), where );
        }
        else if ( const auto res = processCase( caseData ); !res )
        {
            ++report.failed;
            Logs::error( "ML Segmentation: {} ({})", res.error(), where );
        }
        ++report.processed;

        const std::chrono::duration<float> elapsed = std::chrono::steady_clock::now() - startTime;
        Logs::info( "ML Segmentation: case {} processed in {:.1f} s", source.name(), elapsed.count() );
        if ( callbacks.onCaseDone )
            callbacks.onCaseDone( i + 1, total );
    }
    Logs::info(
        "ML Segmentation: batch finished - {} processed, {} failed{}", report.processed, report.failed,
        report.canceled ? ", canceled" : "" );
    return report;
}
