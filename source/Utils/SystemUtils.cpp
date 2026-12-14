#include "SystemUtils.h"

#include "JsonUtils.h"
#include "Logs.h"

#include "MRViewer/MRCommandLoop.h"
#include "MRMesh/MRSerializer.h"
#include "MRMesh/MRStringConvert.h"
#include "MRMesh/MRUniqueTemporaryFolder.h"

namespace
{

std::string appUIName = "SmileInspectorAppUI.json";
std::string themeName = "SmileInspectorTheme.json";
std::string itemsName = "SmileInspectorItems.json";
std::string layoutName = "SmileInspectorLayout.json";
std::string stylesName = "SmileInspectorStyles.json";
std::vector<std::string> configNames = { "GeneralConfig.json" };

std::pair<std::shared_ptr<MR::UniqueTemporaryFolder>, std::vector<std::filesystem::path>> webConfigPaths;
std::pair<std::unique_ptr<MR::UniqueTemporaryFolder>, std::vector<std::filesystem::path>> cmdConfigPaths;
std::pair<std::shared_ptr<MR::UniqueTemporaryFolder>, std::filesystem::path> webThemePath;
std::pair<std::shared_ptr<MR::UniqueTemporaryFolder>, std::filesystem::path> webStylesPath;

std::string appName;
std::string appVersion;

std::filesystem::path pathFolderApp;
std::filesystem::path pathFolderAutosave;
std::filesystem::path pathFolderLibrariesTeeth;
std::filesystem::path pathFolderLibrariesAttachments;

std::filesystem::path createTempFolderIfNeeded(
    const std::filesystem::path& parentFolder, const std::string& folderName )
{
    std::error_code ec;
    const auto backup = folderName.empty() ? parentFolder : parentFolder / folderName;

    if ( std::filesystem::exists( backup, ec ) )
        return backup;

    if ( !create_directories( backup, ec ) )
    {
        Logs::error(
            "Cannot create temporary directory {} : {}", MR::utf8string( backup ), MR::systemToUtf8( ec.message() ) );
        return {};
    }
    Logs::info( "Temporary directory {} created successfully", MR::utf8string( backup ) );

    return backup;
}

std::filesystem::path createTempAppFolderIfNeeded( const std::string& appName )
{
    std::error_code ec;
    const auto tmp = std::filesystem::temp_directory_path( ec );
    if ( ec )
    {
        Logs::error( "Cannot get temporary directory : {}", MR::systemToUtf8( ec.message() ) );
        return {};
    }

    return createTempFolderIfNeeded( tmp / appName, "" );
}

} // namespace

namespace Utils
{

namespace System
{

bool isMainThread()
{
    return MR::CommandLoop::getMainThreadId() == std::this_thread::get_id();
}

bool isSingleThread()
{
#if defined( __EMSCRIPTEN__ ) && !defined( __EMSCRIPTEN_PTHREADS__ )
    return true;
#else
    return false;
#endif
}

bool isMultiThread()
{
    return !isSingleThread();
}

int getSystemBitness()
{
#if defined( __LP64__ ) || defined( _WIN64 ) || defined( __x86_64__ ) || defined( _M_X64 ) || defined( __ia64 ) || \
    defined( _M_IA64 ) || defined( __aarch64__ ) || defined( __powerpc64__ )
    return 64;
#else
    // return sizeof(size_t) * 8;
    return 32;
#endif
}

void setApplicationName( const std::string& s )
{
    appName = s;
}

void setApplicationVersion( const std::string& s )
{
    appVersion = s;
}

std::string applicationName()
{
    return appName;
}

std::string applicationVersion()
{
    return appVersion;
}

void createApplicationTempFolders()
{
    pathFolderApp = createTempAppFolderIfNeeded( applicationName() );
    if ( !pathFolderApp.empty() )
    {
        pathFolderAutosave = createTempFolderIfNeeded( pathFolderApp, "Autosave" );
        pathFolderLibrariesTeeth = createTempFolderIfNeeded( pathFolderApp, "LibrariesTeeth" );
        pathFolderLibrariesAttachments = createTempFolderIfNeeded( pathFolderApp, "LibrariesAttachments" );
    }
}

std::filesystem::path& applicationTempFolder()
{
    return pathFolderApp;
}

std::filesystem::path& applicationTempFolderAutosave()
{
    return pathFolderAutosave;
}

std::filesystem::path& applicationTempFolderLibrariesTeeth()
{
    return pathFolderLibrariesTeeth;
}

std::filesystem::path& applicationTempFolderLibrariesAttachments()
{
    return pathFolderLibrariesAttachments;
}

bool isSmileInspectorApp()
{
    if ( applicationName() == "SmileInspector" )
        return true;
    return false;
}

bool isDoctorViewerApp()
{
    if ( applicationName() == "SmileInspectorViewer" )
        return true;
    return false;
}

bool isOraCadApp()
{
    if ( applicationName() == "OraCAD" )
        return true;
    return false;
}

void setupInitialLocale()
{
    // try set utf8 locale for functions (ifstream, ofstream and other) which convert strings to Windows locale when
    // "Use Unicode UTF-8 for worldwide language support" checkbox is not set
    try
    {
        std::setlocale( LC_CTYPE, ".utf8" );
    }
    catch ( ... )
    {}
}

// .first - original path, second - temporary path
std::unique_ptr<
    std::pair<std::filesystem::path, std::filesystem::path>,
    std::function<void( std::pair<std::filesystem::path, std::filesystem::path>* )>>
temporaryRenameFile( const std::filesystem::path& path, const std::filesystem::path& tempPath )
{
    if ( !std::filesystem::exists( path ) )
    {
        Logs::error( "File to rename does not exist: {}", MR::utf8string( path ) );
        return nullptr;
    }

    std::error_code ec;
    std::filesystem::rename( path, tempPath, ec );
    if ( ec )
    {
        Logs::error(
            "Cannot rename file {} to {} : {}", MR::utf8string( path ), MR::utf8string( tempPath ),
            MR::systemToUtf8( ec.message() ) );
        return nullptr;
    }

    return std::unique_ptr<
        std::pair<std::filesystem::path, std::filesystem::path>,
        std::function<void( std::pair<std::filesystem::path, std::filesystem::path>* )>>(
        new std::pair<std::filesystem::path, std::filesystem::path>( path, tempPath ),
        []( std::pair<std::filesystem::path, std::filesystem::path>* p )
        {
            std::error_code ec;
            if ( std::filesystem::exists( p->second, ec ) && !ec )
            {
                std::filesystem::rename( p->second, p->first, ec );
                if ( ec )
                {
                    Logs::error(
                        "Cannot restore original name of file {} from {} ", MR::utf8string( p->first ),
                        MR::utf8string( p->second ) );
                }
            }
            else if ( ec )
            {
                Logs::error(
                    "Error checking existence of file {}: {}", MR::utf8string( p->second ),
                    MR::systemToUtf8( ec.message() ) );
            }
            delete p;
        } );
}

namespace Configs
{

std::string appUI()
{
    return appUIName;
}

std::string theme()
{
    return themeName;
}

const std::filesystem::path& webTheme()
{
    return webThemePath.second;
}

UTILS_API const std::filesystem::path& webStyles()
{
    return webStylesPath.second;
}

std::string items()
{
    return itemsName;
}

std::string layout()
{
    return layoutName;
}

std::string styles()
{
    return stylesName;
}

const std::vector<std::string>& config()
{
    return configNames;
}

const std::vector<std::filesystem::path>& webConfig()
{
    return webConfigPaths.second;
}

const std::vector<std::filesystem::path>& cmdConfig()
{
    return cmdConfigPaths.second;
}

void setAppUI( const std::string& name )
{
    appUIName = name;
}

void setTheme( const std::string& name )
{
    themeName = name;
}

void setItems( const std::string& name )
{
    itemsName = name;
}

void setLayout( const std::string& name )
{
    layoutName = name;
}

void setStyles( const std::string& name )
{
    stylesName = name;
}

void setConfig( std::vector<std::string>&& files )
{
    configNames = std::move( files );
}

void setWebConfig( std::vector<std::filesystem::path>&& files, std::shared_ptr<MR::UniqueTemporaryFolder> folder )
{
    if ( files.empty() || !( folder && *folder ) )
    {
        Logs::error(
            "Set web config: files paths should exist with folder for them, files number: {}, folder: {}", files.size(),
            !folder ? "empty" : MR::utf8string( *folder ) );
    }
    webConfigPaths = { std::move( folder ), std::move( files ) };
}

void setWebTheme( std::filesystem::path&& file, std::shared_ptr<MR::UniqueTemporaryFolder> folder )
{
    if ( file.empty() || !( folder && *folder ) )
    {
        Logs::error(
            "Set web theme: files paths should exist with folder for them, file: {}, folder: {}",
            MR::utf8string( file ), !folder ? "empty" : MR::utf8string( *folder ) );
    }
    webThemePath = { std::move( folder ), std::move( file ) };
}

void setWebStyles( std::filesystem::path&& file, std::shared_ptr<MR::UniqueTemporaryFolder> folder )
{
    if ( file.empty() || !( folder && *folder ) )
    {
        Logs::error(
            "Set web styles: files paths should exist with folder for them, file: {}, folder: {}",
            MR::utf8string( file ), !folder ? "empty" : MR::utf8string( *folder ) );
    }
    webStylesPath = { std::move( folder ), std::move( file ) };
}

void setConfigFromCommandLine( int argc, char** argv )
{
    Json::Value jsonConfig;

    std::vector<std::filesystem::path> paths;

    static std::string configPrefix = "-config.";
    bool nextV{ false };
    std::string key;
    for ( int i = 1; i < argc; ++i )
    {
        std::string flag( argv[i] );
        if ( nextV )
        {
            if ( key == "file" )
            {
                paths.push_back( flag );
            }
            else
            {
                Json::Value val;
                Json::Reader reader;
                auto& jsonKey = JsonUtils::getOrAddJsonSubtree( jsonConfig, key );
                if ( reader.parse( flag, val ) )
                {
                    jsonKey = val;
                }
                else
                {
                    jsonKey = flag;
                }
            }
            nextV = false;
        }
        if ( flag.starts_with( configPrefix ) )
        {
            key = flag.substr( configPrefix.length() );
            nextV = true;
        }
    }

    std::unique_ptr<MR::UniqueTemporaryFolder> tempFolder;
    if ( jsonConfig )
    {
        tempFolder = std::make_unique<MR::UniqueTemporaryFolder>( MR::FolderCallback{} );
        std::filesystem::path path = *tempFolder / u8"cmd_config.json";
        (void)MR::serializeJsonValue( jsonConfig, path );
        paths.push_back( path );
    }
    if ( !paths.empty() )
        cmdConfigPaths = { std::move( tempFolder ), std::move( paths ) };
}

} // namespace Configs
} // namespace System

} // namespace Utils