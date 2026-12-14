#include <Jobs/Case/SegmentedPly.h>

#include <Geometry/MLSegmentation/MLSegmentationPalette.h>
#include <Geometry/OcclusalDirection.h>

#include <MRMesh/MRColor.h>
#include <MRMesh/MRMesh.h>
#include <MRMesh/MRMeshLoad.h>
#include <MRMesh/MRMeshLoadSettings.h>
#include <MRMesh/MRStringConvert.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <map>
#include <optional>
#include <string_view>

namespace SegmentedPly
{
namespace
{
using namespace Geometry::MLSegmentation;

constexpr std::string_view cLowerSuffix = "_lower";
constexpr std::string_view cUpperSuffix = "_upper";

std::string lowerStem( const std::filesystem::path& file )
{
    std::string stem = MR::utf8string( file.stem() );
    std::transform(
        stem.begin(), stem.end(), stem.begin(), []( unsigned char c ) { return char( std::tolower( c ) ); } );
    return stem;
}

// what one face color says about its face
enum class ColorKind
{
    Background, // gum and everything else that is not a tooth
    Tooth,      // a palette shade: the arch position of the tooth
    White,      // a tooth the segmentation left without a number
    Unknown,    // none of the above - the file is not what this loader expects
};
struct ReadColor
{
    ColorKind kind = ColorKind::Unknown;
    int cls = 0; // the palette class, Tooth only
};

// per channel; the ply stores the palette bytes as written, so this only covers a rounding on the way
constexpr int cTolerance = 4;
bool near( int a, int b )
{
    return std::abs( a - b ) <= cTolerance;
}

ReadColor readColor( const MR::Color& c )
{
    // the background: gray, as the batch writes the rest of the scan and Refine paints a removed tooth,
    // or the palette's own black of the gum class
    const MR::Color gray = MR::Color::gray();
    if ( near( c.r, gray.r ) && near( c.g, gray.g ) && near( c.b, gray.b ) )
        return { ColorKind::Background };
    if ( c.r < 16 && c.g < 16 && c.b < 16 )
        return { ColorKind::Background };
    if ( c.r > 200 && c.g > 200 && c.b > 200 )
        return { ColorKind::White };
    // a palette shade is pure green at exactly one of the class intensities: classByColor picks the
    // nearest class of any greenish color, so the pick is checked against the shade it stands for
    if ( c.r < 16 && c.b < 16 && c.g >= 16 )
    {
        const int cls = classByColor( c );
        if ( cls >= 1 && cls <= kClassCount && near( c.g, classColor( cls ).g ) )
            return { ColorKind::Tooth, cls };
    }
    return { ColorKind::Unknown };
}

std::string toString( const MR::Color& c )
{
    return "(" + std::to_string( c.r ) + ", " + std::to_string( c.g ) + ", " + std::to_string( c.b ) + ")";
}

// the occlusal direction of a jaw scan, pointing out of the teeth: the algorithmic estimate, or the
// plain average normal of the scan when the estimate finds nothing to work with
MR::Vector3f outwardOcclusal( const MR::Mesh& mesh )
{
    if ( const auto estimated = Geometry::estimateOcclusalDirection( mesh ) )
        return estimated->direction;
    MR::Vector3f sum;
    for ( const MR::FaceId f : mesh.topology.getValidFaces() )
        sum += mesh.normal( f );
    const float len = sum.length();
    return len > 0 ? sum / len : MR::Vector3f::plusZ();
}
} // namespace

JawType jawOf( const std::filesystem::path& file )
{
    const std::string stem = lowerStem( file );
    if ( stem.ends_with( cLowerSuffix ) )
        return JawType::Lower;
    if ( stem.ends_with( cUpperSuffix ) )
        return JawType::Upper;
    return JawType::Unknown;
}

std::string caseNameOf( const std::filesystem::path& file )
{
    std::string stem = MR::utf8string( file.stem() );
    if ( jawOf( file ) != JawType::Unknown )
        stem.resize( stem.size() - cLowerSuffix.size() ); // both suffixes are as long
    return stem;
}

MR::Expected<MR::Vector3f> loadJaw( const std::filesystem::path& file, CaseData& caseData )
{
    const std::string name = MR::utf8string( file.filename() );
    const JawType jaw = jawOf( file );
    if ( jaw == JawType::Unknown )
        return MR::unexpected( name + ": no jaw in the name, expected <case>_Lower.ply or <case>_Upper.ply" );
    const bool upper = jaw == JawType::Upper;

    MR::FaceColors colors;
    MR::MeshLoadSettings settings;
    settings.faceColors = &colors;
    auto loaded = MR::MeshLoad::fromAnySupportedFormat( file, settings );
    if ( !loaded )
        return MR::unexpected( name + ": " + loaded.error() );
    auto mesh = std::make_shared<MR::Mesh>( std::move( *loaded ) );
    if ( colors.size() < mesh->topology.faceSize() )
        return MR::unexpected( name + ": no face colors, so no teeth" );

    // every face by what its color says; a single face of a wrong color is enough to reject the file
    std::map<int, MR::FaceBitSet> facesByClass;
    size_t whiteFaces = 0;
    size_t unknownFaces = 0;
    std::optional<MR::Color> unknownSample;
    for ( const MR::FaceId f : mesh->topology.getValidFaces() )
    {
        const ReadColor read = readColor( colors[f] );
        switch ( read.kind )
        {
        case ColorKind::Background:
            break;
        case ColorKind::Tooth:
        {
            MR::FaceBitSet& faces = facesByClass[read.cls];
            if ( faces.empty() )
                faces.resize( mesh->topology.faceSize() );
            faces.set( f );
            break;
        }
        case ColorKind::White:
            ++whiteFaces;
            break;
        case ColorKind::Unknown:
            ++unknownFaces;
            if ( !unknownSample )
                unknownSample = colors[f];
            break;
        }
    }
    if ( whiteFaces > 0 )
        return MR::unexpected( name + ": " + std::to_string( whiteFaces ) + " faces of a white (unnumbered) tooth" );
    if ( unknownFaces > 0 )
        return MR::unexpected(
            name + ": " + std::to_string( unknownFaces ) + " faces of a color outside the palette, e.g. " +
            toString( *unknownSample ) );
    if ( facesByClass.empty() )
        return MR::unexpected( name + ": no teeth, the whole scan is background" );

    // a shade is an arch position; the universal number adds the jaw to it, the way universalToClass
    // folds the two jaws onto the same 16 shades
    std::vector<Geometry::MLSegmentation::Learning::ScanTooth> teeth;
    for ( auto& [cls, faces] : facesByClass )
        teeth.push_back( { std::move( faces ), upper ? cls : cls + kClassCount } );

    ( upper ? caseData.scanUpper : caseData.scanLower ) = mesh;
    ( upper ? caseData.teethUpper : caseData.teethLower ) = std::move( teeth );
    if ( caseData.caseName.empty() )
        caseData.caseName = caseNameOf( file );
    if ( caseData.caseId.empty() )
        caseData.caseId = caseData.caseName;

    // the estimate points out of the teeth: the lower jaw's own direction, the upper jaw's reversed
    const MR::Vector3f outward = outwardOcclusal( *mesh );
    return upper ? -outward : outward;
}

} // namespace SegmentedPly
