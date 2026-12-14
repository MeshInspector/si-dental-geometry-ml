#pragma once
#include "exports.h"

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace MR
{
class UniqueTemporaryFolder;
}

namespace Utils
{
namespace System
{

UTILS_API bool isMainThread();
UTILS_API bool isSingleThread();
UTILS_API bool isMultiThread();
UTILS_API int getSystemBitness();

UTILS_API void setApplicationName( const std::string& s );
UTILS_API void setApplicationVersion( const std::string& s );
UTILS_API std::string applicationName();
UTILS_API std::string applicationVersion();
UTILS_API void createApplicationTempFolders();
UTILS_API std::filesystem::path& applicationTempFolder();
UTILS_API std::filesystem::path& applicationTempFolderAutosave();
UTILS_API std::filesystem::path& applicationTempFolderLibrariesTeeth();
UTILS_API std::filesystem::path& applicationTempFolderLibrariesAttachments();
UTILS_API std::unique_ptr<
    std::pair<std::filesystem::path, std::filesystem::path>,
    std::function<void( std::pair<std::filesystem::path, std::filesystem::path>* )>>
temporaryRenameFile( const std::filesystem::path& path, const std::filesystem::path& tempPath );

UTILS_API bool isSmileInspectorApp();
UTILS_API bool isDoctorViewerApp();
UTILS_API bool isOraCadApp();

UTILS_API void setupInitialLocale();

namespace Configs
{
UTILS_API std::string appUI();
UTILS_API std::string theme();
UTILS_API std::string items();
UTILS_API std::string layout();
UTILS_API std::string styles();
UTILS_API const std::vector<std::string>& config();
UTILS_API const std::vector<std::filesystem::path>& webConfig();
UTILS_API const std::vector<std::filesystem::path>& cmdConfig();
UTILS_API const std::filesystem::path& webTheme();
UTILS_API const std::filesystem::path& webStyles();

UTILS_API void setAppUI( const std::string& name );
UTILS_API void setTheme( const std::string& name );
UTILS_API void setItems( const std::string& name );
UTILS_API void setLayout( const std::string& name );
UTILS_API void setStyles( const std::string& name );
UTILS_API void setConfig( std::vector<std::string>&& files );
UTILS_API void setWebConfig(
    std::vector<std::filesystem::path>&& files, std::shared_ptr<MR::UniqueTemporaryFolder> folder );
UTILS_API void setWebTheme( std::filesystem::path&& file, std::shared_ptr<MR::UniqueTemporaryFolder> folder );
UTILS_API void setWebStyles( std::filesystem::path&& file, std::shared_ptr<MR::UniqueTemporaryFolder> folder );

UTILS_API void setConfigFromCommandLine( int argc, char** argv );

} // namespace Configs

} // namespace System

} // namespace Utils
