#include <Jobs/Learning/CaseDatasets.h>

#include <MRMesh/MRImageSave.h>
#include <MRMesh/MRStringConvert.h>
#include <json/json.h>
#include <MRMesh/MRSerializer.h>

namespace
{
MR::Expected<void> saveImage( const MR::Image& image, const std::filesystem::path& path )
{
    if ( auto res = MR::ImageSave::toAnySupportedFormat( image, path ); !res )
        return MR::unexpected( "failed to save " + MR::utf8string( path ) + ": " + res.error() );
    return {};
}
} // namespace

MR::Expected<void> processCaseTwoStages( const CaseData& caseData, const std::filesystem::path& outputFolder )
{
    constexpr bool kLowerJawFacialDown = true;
    constexpr int resolution = 1024;
    constexpr int closeHops = 3;

    std::filesystem::path caseOutputDir = outputFolder;

    const CylinderImageBuilder::CylinderBuilderInput::Params cylinderParams;
    const auto& globalOcclusal = caseData.globalOcclusal;
    const std::optional<MR::Vector3f> facial = facialOf( caseData );
    const auto& caseName = caseData.caseName;
    const auto& caseId = caseData.caseId;

    Json::Value images( Json::arrayValue );
    Json::Value imagesCyl( Json::arrayValue );
    for ( const auto& scan : { caseData.scanLower, caseData.scanUpper } )
    {
        if ( !scan )
            continue;

        bool upper = scan == caseData.scanUpper;
        std::string jawTypeStr = upper ? "Upper" : "Lower";
        const Geometry::MLSegmentation::Learning::LabelRegions labels = jawLabels( caseData, upper, closeHops );
        const Geometry::MLSegmentation::Learning::CylinderSample sample =
            Geometry::MLSegmentation::Learning::buildCylinderDataset(
                *scan, labels, globalOcclusal, facial, upper, resolution, cylinderParams, kLowerJawFacialDown );

        {
            const std::string baseName = caseName + "_" + jawTypeStr;
            const std::string suffix = "_0_0";
            const std::string hmName = "occlusal_" + baseName + "_hm" + suffix + ".png";
            const std::string gtName = "occlusal_" + baseName + "_gt" + suffix + ".png";

            if ( auto res = saveImage( sample.occlusalHeightMap, caseOutputDir / hmName ); !res )
                return res;
            if ( auto res = saveImage( sample.occlusalLabel, caseOutputDir / gtName ); !res )
                return res;

            Json::Value entry( Json::objectValue );
            entry["file_name_hm"] = hmName;
            entry["file_name_gt"] = gtName;
            entry["case_name"] = caseName;
            entry["case_id"] = caseId;
            entry["jaw"] = jawTypeStr;
            entry["width"] = resolution;
            entry["height"] = resolution;
            entry["phi"] = 0;
            entry["theta"] = 0;
            images.append( std::move( entry ) );
        }

        const std::filesystem::path hmPath =
            caseOutputDir / ( "cylindrical_" + caseName + "_" + caseId + "_hm_" + jawTypeStr + ".png" );
        const std::filesystem::path gtPath =
            caseOutputDir / ( "cylindrical_" + caseName + "_" + caseId + "_gt_" + jawTypeStr + ".png" );
        if ( auto res = saveImage( sample.heightMap, hmPath ); !res )
            return res;
        if ( auto res = saveImage( sample.label, gtPath ); !res )
            return res;

        Json::Value entry( Json::objectValue );
        entry["file_name_hm"] = hmPath.filename().string();
        entry["file_name_gt"] = gtPath.filename().string();
        entry["case_name"] = caseName;
        entry["case_id"] = caseId;
        entry["jaw"] = jawTypeStr;
        entry["width"] = cylinderParams.xRes;
        entry["height"] = cylinderParams.phiRes;
        entry["phi"] = 0;
        entry["theta"] = 0;
        imagesCyl.append( std::move( entry ) );
    }

    Json::Value root( Json::objectValue );
    root["images"] = std::move( imagesCyl );

    std::filesystem::path jsonPath = caseOutputDir / ( "cylindrical_" + caseName + ".json" );
    if ( const auto res = MR::serializeJsonValue( root, jsonPath ); !res )
        return MR::unexpected(
            "ML Segmentation: failed to write " + MR::utf8string( jsonPath ) + "\nError " + res.error() );

    root["images"] = std::move( images );
    jsonPath = caseOutputDir / ( "occlusal_" + caseName + ".json" );
    if ( const auto res = MR::serializeJsonValue( root, jsonPath ); !res )
        return MR::unexpected(
            "ML Segmentation: failed to write " + MR::utf8string( jsonPath ) + "\nError " + res.error() );
    return {};
}

MR::Expected<void> processCaseCylindrical( const CaseData& caseData, const std::filesystem::path& outputFolder )
{
    constexpr int closeHops = 3;
    const CylinderImageBuilder::CylinderBuilderInput::Params cylinderParams;

    std::error_code ec;
    std::filesystem::create_directories( outputFolder, ec );

    Json::Value images( Json::arrayValue );
    for ( const auto& scan : { caseData.scanLower, caseData.scanUpper } )
    {
        if ( !scan )
            continue;
        const bool upper = scan == caseData.scanUpper;
        const std::string jawTypeStr = upper ? "Upper" : "Lower";
        // the arch of the unwrap and the GT label share the same source: the case's teeth on the scan (the
        // crowns projected onto it, or the teeth marked right there), no occlusal stage at all
        const Geometry::MLSegmentation::Learning::LabelRegions labels = jawLabels( caseData, upper, closeHops );
        if ( labels.regions.empty() )
            continue;

        CylinderImageBuilder::CylinderBuilderInput input;
        input.scan = *scan;
        input.occlusal = upper ? -caseData.globalOcclusal : caseData.globalOcclusal;
        input.regions = labels.regions;
        input.params = cylinderParams;
        const CylinderImageBuilder::CylinderBuilderOutput out = CylinderImageBuilder::build( input );
        if ( out.image.pixels.empty() )
            return MR::unexpected(
                "empty cylindrical image for " + caseData.caseName + " " + jawTypeStr );

        const MR::Image label = Geometry::MLSegmentation::Learning::renderLabelImage(
            out.pixelFaces, labels.regions, labels.colors, out.image.resolution );

        // the legacy grayscale variant: the distance channel replicated to all three
        MR::Image gray = out.image;
        for ( auto& c : gray.pixels )
        {
            c.g = c.r;
            c.b = c.r;
        }

        const std::string baseName = "cylindrical_" + caseData.caseName + "_" + caseData.caseId;
        const std::string hmName = baseName + "_hm_" + jawTypeStr + ".png";
        const std::string colorName = baseName + "_hm_color_" + jawTypeStr + ".png";
        const std::string gtName = baseName + "_gt_" + jawTypeStr + ".png";

        if ( auto res = saveImage( gray, outputFolder / hmName ); !res )
            return res;
        if ( auto res = saveImage( out.image, outputFolder / colorName ); !res )
            return res;
        if ( auto res = saveImage( label, outputFolder / gtName ); !res )
            return res;

        Json::Value entry( Json::objectValue );
        entry["file_name_hm"] = hmName;
        entry["file_name_hm_color"] = colorName;
        entry["file_name_gt"] = gtName;
        entry["case_name"] = caseData.caseName;
        entry["case_id"] = caseData.caseId;
        entry["jaw"] = jawTypeStr;
        entry["width"] = out.image.resolution.x;
        entry["height"] = out.image.resolution.y;
        images.append( std::move( entry ) );
    }

    Json::Value root( Json::objectValue );
    root["images"] = std::move( images );
    const std::filesystem::path jsonPath = outputFolder / ( "cylindrical_" + caseData.caseName + ".json" );
    if ( const auto res = MR::serializeJsonValue( root, jsonPath ); !res )
        return MR::unexpected(
            "ML Segmentation: failed to write " + MR::utf8string( jsonPath ) + "\nError " + res.error() );
    return {};
}

MR::Expected<void> processCaseOcclusalAugmentation(
    const CaseData& caseData, const std::filesystem::path& outputFolder,
    const Geometry::MLSegmentation::Learning::AugmentationParams& augmentation, bool test )
{
    constexpr bool kLowerJawFacialDown = true;
    constexpr int resolution = 1024;
    constexpr int closeHops = 3;

    std::filesystem::path caseOutputDir = outputFolder;
    if ( !test )
    {
        std::error_code ec;
        std::filesystem::create_directories( outputFolder, ec );
        caseOutputDir = outputFolder / ( caseData.caseName + "_" + caseData.caseId );
        std::filesystem::create_directories( caseOutputDir, ec );
    }

    Json::Value images( Json::arrayValue );
    for ( const auto& scan : { caseData.scanLower, caseData.scanUpper } )
    {
        if ( !scan )
            continue;

        const bool upper = scan == caseData.scanUpper;
        const std::string jawTypeStr = upper ? "Upper" : "Lower";
        const Geometry::MLSegmentation::Learning::LabelRegions labels = jawLabels( caseData, upper, closeHops );

        const std::vector<Geometry::MLSegmentation::Learning::OcclusalSample> samples =
            Geometry::MLSegmentation::Learning::buildOcclusalDataset(
                *scan, labels, caseData.globalOcclusal, facialOf( caseData ), upper, resolution, augmentation,
                kLowerJawFacialDown );

        const std::string baseName = caseData.caseName + "_" + jawTypeStr;
        for ( const auto& sample : samples )
        {
            const std::string suffix = "_" + std::to_string( sample.phiDeg ) + "_" + std::to_string( sample.thetaDeg );
            const std::string hmName = "occlusal_" + baseName + "_hm" + suffix + ".png";
            const std::string gtName = "occlusal_" + baseName + "_gt" + suffix + ".png";

            if ( auto res = saveImage( sample.heightMap, caseOutputDir / hmName ); !res )
                return res;
            if ( auto res = saveImage( sample.label, caseOutputDir / gtName ); !res )
                return res;

            Json::Value entry( Json::objectValue );
            entry["file_name_hm"] = hmName;
            entry["file_name_gt"] = gtName;
            entry["case_name"] = caseData.caseName;
            entry["case_id"] = caseData.caseId;
            entry["jaw"] = jawTypeStr;
            entry["width"] = resolution;
            entry["height"] = resolution;
            entry["phi"] = sample.phiDeg;
            entry["theta"] = sample.thetaDeg;
            images.append( std::move( entry ) );
        }
    }

    Json::Value root( Json::objectValue );
    root["images"] = std::move( images );

    const std::filesystem::path jsonPath = caseOutputDir / ( "occlusal_" + caseData.caseName + ".json" );
    if ( const auto res = MR::serializeJsonValue( root, jsonPath ); !res )
        return MR::unexpected(
            "ML Segmentation: failed to write " + MR::utf8string( jsonPath ) + "\nError " + res.error() );
    return {};
}
