#include <zip.h>
#include <Jobs/Case/CaseData.h>
#include <Geometry/Learning/MLSegmentationLearningUtils.h>
#include <MRMesh/MRStringConvert.h>
#include <json/json.h>
#include <MRMesh/MRMeshLoad.h>

#include <iostream>
#include <string>
#include <fstream>

namespace SICase
{

// move-only RAII for an opened archive so it is closed on every return path
struct ZipHandle
{
    zip_t* handle = nullptr;
    ZipHandle() = default;
    ZipHandle( const ZipHandle& ) = delete;
    ZipHandle& operator=( const ZipHandle& ) = delete;
    ZipHandle( ZipHandle&& other ) noexcept : handle( other.handle ) { other.handle = nullptr; }
    ZipHandle& operator=( ZipHandle&& other ) noexcept
    {
        if ( this != &other )
        {
            if ( handle )
                zip_close( handle );
            handle = other.handle;
            other.handle = nullptr;
        }
        return *this;
    }
    ~ZipHandle()
    {
        if ( handle )
            zip_close( handle );
    }
};

MR::Expected<ZipHandle> openZip( const std::filesystem::path& path, const char* password )
{
    int err = 0;
    ZipHandle zip;
    zip.handle = zip_open( MR::utf8string( path ).c_str(), ZIP_RDONLY, &err );
    if ( !zip.handle )
        return MR::unexpected( "Error opening zip file" );
    if ( password )
        zip_set_default_password( zip.handle, password );
    return zip;
}

// reads one entry by name from an already-open archive (zip_name_locate is O(1), no full scan)
MR::Expected<void> readEntry( zip_t* handle, const char* name, std::vector<char>& fileBufer )
{
    const zip_int64_t index = zip_name_locate( handle, name, 0 );
    if ( index < 0 )
        return MR::unexpected( std::string( "zip entry not found: " ) + name );

    zip_stat_t stats;
    if ( zip_stat_index( handle, index, 0, &stats ) == -1 )
        return MR::unexpected( std::string( "cannot stat zip entry: " ) + name );

    zip_file_t* zfile = zip_fopen_index( handle, index, 0 );
    if ( !zfile )
        return MR::unexpected( std::string( "cannot open zip entry: " ) + name );

    fileBufer.resize( stats.size );
    const zip_int64_t bytesRead = zip_fread( zfile, fileBufer.data(), fileBufer.size() );
    zip_fclose( zfile );
    if ( bytesRead != (zip_int64_t)stats.size )
        return MR::unexpected( std::string( "cannot read zip entry: " ) + name );
    return {};
}

bool parse( std::string_view sv, Json::Value& out, std::string& errs )
{
    Json::CharReaderBuilder b;
    auto r = std::unique_ptr<Json::CharReader>( b.newCharReader() );
    return r->parse( sv.data(), sv.data() + sv.size(), &out, &errs );
}

// scene nodes carry a Type list, e.g. ["Object","VisualObject","MeshHolder","ObjectMesh","JawScan"]
bool hasType( const Json::Value& node, const char* type )
{
    const Json::Value& types = node["Type"];
    if ( !types.isArray() )
        return false;
    for ( const auto& t : types )
        if ( t.asString() == type )
            return true;
    return false;
}

MR::Vector3f parseVec3( const Json::Value& arr )
{
    if ( !arr.isArray() || arr.size() < 3 )
        return {};
    return { arr[0].asFloat(), arr[1].asFloat(), arr[2].asFloat() };
}

// ToothID is stored as an FDI number (11..18, 21..28, 31..38, 41..48)
int toothFdi( const Json::Value& node )
{
    const Json::Value& id = node["ToothID"];
    if ( id.isIntegral() )
        return id.asInt();
    if ( id.isString() )
        return std::atoi( id.asString().c_str() );
    return 0;
}

// FDI -> universal (1..32): upper right 18..11 -> 1..8, upper left 21..28 -> 9..16,
// lower left 38..31 -> 17..24, lower right 41..48 -> 25..32; 0 for invalid codes
int fdiToUniversal( int fdi )
{
    const int quadrant = fdi / 10;
    const int tooth = fdi % 10;
    if ( quadrant < 1 || quadrant > 4 || tooth < 1 || tooth > 8 )
        return 0;
    switch ( quadrant )
    {
    case 1:
        return 9 - tooth;
    case 2:
        return 8 + tooth;
    case 3:
        return 25 - tooth;
    default:
        return 24 + tooth; // quadrant 4
    }
}

// in-zip path of a node's mesh: node.Link + ".ctm" if linked to a shared model, else the node's place in
// the scene-mirroring folder tree (dirChain already ends with '/')
MR::Expected<MR::Mesh> loadNodeMesh( zip_t* handle, const Json::Value& node, const std::string& dirChain )
{
    const Json::Value& link = node["Link"];
    const std::string entry = ( link.isString() && !link.asString().empty() )
        ? link.asString() + ".ctm"
        : dirChain + node["Key"].asString() + ".ctm";

    std::vector<char> buffer;
    if ( auto res = readEntry( handle, entry.c_str(), buffer ); !res )
        return MR::unexpected( res.error() );

    std::istringstream stream( std::string( buffer.begin(), buffer.end() ), std::ios::in | std::ios::binary );
    return MR::MeshLoad::fromAnySupportedFormat( stream, ".ctm" );
}

MR::Expected<void> loadFromZip( std::filesystem::path path, CaseData& caseData )
{
    auto zip = openZip( path, nullptr );
    if ( !zip )
        return MR::unexpected( zip.error() );
    zip_t* handle = zip->handle;

    std::vector<char> fileBufer;
    if ( auto res = readEntry( handle, "Root.json", fileBufer ); !res )
        return MR::unexpected( res.error() );

    Json::Value root;
    std::string errs;
    std::string_view sv( fileBufer.data(), fileBufer.size() );
    parse( sv, root, errs );
    if ( !errs.empty() )
        return MR::unexpected( errs );

    const Json::Value& children = root["Children"];
    const Json::Value* metadata = nullptr;
    std::vector<const Json::Value*> jawPairs;
    for ( const auto& key : children.getMemberNames() )
    {
        const Json::Value& child = children[key];
        if ( hasType( child, "CaseMetadata" ) )
            metadata = &child;
        else if ( hasType( child, "JawPair" ) )
            jawPairs.push_back( &child );
    }
    if ( !metadata )
        return MR::unexpected( "Root.json: no CaseMetadata" );
    if ( jawPairs.empty() )
        return MR::unexpected( "Root.json: no JawPair" );

    caseData.caseName = ( *metadata )["caseName"].asString();
    caseData.caseId = ( *metadata )["cloudCMSId"].asString();
    if ( caseData.caseId.empty() )
        caseData.caseId = caseData.caseName;

    // pick the main jaw pair by uid (fall back to the first one)
    const std::string mainUid = ( *metadata )["mainJawPairUid"].asString();
    const Json::Value* jawPair = jawPairs.front();
    for ( const Json::Value* p : jawPairs )
        if ( ( *p )["Uid"].asString() == mainUid )
        {
            jawPair = p;
            break;
        }

    caseData.globalOcclusal = parseVec3( ( *jawPair )["GlobalOcclusalDirection"] );
    caseData.globalFacial = parseVec3( ( *jawPair )["GlobalFacialDirection"] );

    const std::string pairDir = root["Key"].asString() + "/" + ( *jawPair )["Key"].asString() + "/";
    const Json::Value& jaws = ( *jawPair )["Children"];
    for ( const auto& jk : jaws.getMemberNames() )
    {
        const Json::Value& jaw = jaws[jk];
        if ( !hasType( jaw, "Jaw" ) )
            continue;
        const bool upper = jaw["JawType"].asString() == "Upper";
        const std::string jawDir = pairDir + jaw["Key"].asString() + "/";
        std::shared_ptr<MR::Mesh>& outScan = upper ? caseData.scanUpper : caseData.scanLower;
        auto& outCrowns = upper ? caseData.crownsUpper : caseData.crownsLower;

        const Json::Value& jawKids = jaw["Children"];
        for ( const auto& nk : jawKids.getMemberNames() )
        {
            const Json::Value& node = jawKids[nk];
            if ( hasType( node, "JawScan" ) )
            {
                auto mesh = loadNodeMesh( handle, node, jawDir );
                if ( !mesh )
                    return MR::unexpected( mesh.error() );
                outScan = std::make_shared<MR::Mesh>( std::move( *mesh ) );
            }
            else if ( hasType( node, "Crowns" ) )
            {
                const std::string crownsDir = jawDir + node["Key"].asString() + "/";
                const Json::Value& crownKids = node["Children"];
                for ( const auto& ck : crownKids.getMemberNames() )
                {
                    const Json::Value& crown = crownKids[ck];
                    if ( !hasType( crown, "Crown" ) )
                        continue;
                    auto mesh = loadNodeMesh( handle, crown, crownsDir );
                    if ( !mesh )
                        return MR::unexpected( mesh.error() );
                    outCrowns.push_back( { std::move( *mesh ), fdiToUniversal( toothFdi( crown ) ) } );
                }
            }
        }
    }

    return {};
}

MR::Expected<CaseData> extractCaseNameFromZip( const std::filesystem::path& zipFile )
{
    auto zip = openZip( zipFile, nullptr );
    if ( !zip )
        return MR::unexpected( zip.error() );
    zip_t* handle = zip->handle;

    std::vector<char> fileBufer;
    if ( auto res = readEntry( handle, "Root.json", fileBufer ); !res )
        return MR::unexpected( res.error() );

    Json::Value root;
    std::string errs;
    std::string_view sv( fileBufer.data(), fileBufer.size() );
    parse( sv, root, errs );
    if ( !errs.empty() )
        return MR::unexpected( errs );

    const Json::Value& children = root["Children"];
    const Json::Value* metadata = nullptr;
    std::vector<const Json::Value*> jawPairs;
    for ( const auto& key : children.getMemberNames() )
    {
        const Json::Value& child = children[key];
        if ( hasType( child, "CaseMetadata" ) )
            metadata = &child;
        else if ( hasType( child, "JawPair" ) )
            jawPairs.push_back( &child );
    }
    if ( !metadata )
        return MR::unexpected( "Root.json: no CaseMetadata" );
    if ( jawPairs.empty() )
        return MR::unexpected( "Root.json: no JawPair" );
    CaseData caseData;
    caseData.caseId = ( *metadata )["cloudCMSId"].asString(); // maybe empty
    caseData.caseName = ( *metadata )["caseName"].asString(); // actually maybe empty also
    return caseData;
}

} // namespace SICase

bool readNamesToCaseIDs( const std::filesystem::path& path, std::map<std::string, std::string>& result )
{
    std::ifstream in( path );
    if ( !in )
        return false;

    std::string line;
    while ( std::getline( in, line ) )
    {
        if ( !line.empty() && line.back() == '\r' )
            line.pop_back();
        if ( line.empty() )
            continue;

        const auto pos = line.rfind( ' ' );
        if ( pos == std::string::npos )
            continue;

        std::string name = line.substr( 0, pos );
        std::string id = line.substr( pos + 1 );
        if ( !name.empty() && !id.empty() )
            result.emplace( std::move( name ), std::move( id ) );
    }
    return true;
}

std::optional<MR::Vector3f> facialOf( const CaseData& caseData )
{
    if ( caseData.globalFacial.lengthSq() > 0 )
        return caseData.globalFacial;
    return std::nullopt;
}

Geometry::MLSegmentation::Learning::LabelRegions jawLabels( const CaseData& caseData, bool upper, int closeHops )
{
    using namespace Geometry::MLSegmentation::Learning;
    const auto& teeth = upper ? caseData.teethUpper : caseData.teethLower;
    if ( !teeth.empty() )
        return labelRegionsOfTeeth( teeth );
    const auto& scan = upper ? caseData.scanUpper : caseData.scanLower;
    const auto& crowns = upper ? caseData.crownsUpper : caseData.crownsLower;
    if ( !scan || crowns.empty() )
        return {};
    return labelRegionsOfCrowns( *scan, crowns, closeHops );
}
