#include "EmpiricalFilter.h"

#include <Utils/Logs.h>

#include <MRMesh/MRBox.h>
#include <MRMesh/MRMesh.h>
#include <MRMesh/MRMeshComponents.h>
#include <MRMesh/MRMeshPart.h>

namespace
{
// how a tooth is named before the arch numbering has given it a number: its place in the answer and
// the class the network guessed
std::string segmentName( size_t index, const ToothSegment& tooth )
{
    return fmt::format( "segment {} ({})", index + 1, toString( tooth.cls.toothClass ) );
}
} // namespace

std::vector<std::string> applyEmpiricalFilter(
    const MR::Mesh& scan, const MR::Vector3f& occlusal, SegmentedJaw& jaw, const EmpiricalFilterParams& params )
{
    std::vector<std::string> actions;
    std::vector<ToothSegment> kept;
    kept.reserve( jaw.teeth.size() );

    for ( size_t i = 0; i < jaw.teeth.size(); ++i )
    {
        ToothSegment& tooth = jaw.teeth[i];
        const std::string name = segmentName( i, tooth );

        // 1. one piece: the largest component stands for the tooth, the rest is noise
        int smallerComponents = 0;
        MR::FaceBitSet largest = MR::MeshComponents::getLargestComponent(
            MR::MeshPart{ scan, &tooth.faces }, MR::MeshComponents::FaceIncidence::PerEdge, nullptr, 0.f,
            &smallerComponents );
        if ( smallerComponents > 0 )
        {
            actions.push_back( fmt::format(
                "{}: {} components, the largest kept ({} of {} faces)", name, smallerComponents + 1,
                largest.count(), tooth.faces.count() ) );
            tooth.faces = std::move( largest );
        }

        // 2. faces the opposing jaw: the summed normal of a tooth has an occlusal component; a segment
        // whose faces mostly look the other way is the base of the scan or the gum seen from below
        MR::Vector3f normalSum;
        for ( const MR::FaceId f : tooth.faces )
            normalSum += scan.normal( f );
        if ( MR::dot( normalSum, occlusal ) < 0.f )
        {
            actions.push_back(
                fmt::format( "{} dropped: its summed normal points against the occlusal direction", name ) );
            continue;
        }

        // 3. tooth-sized: no tooth spans more than the box allows
        if ( params.maxBoxDiagonal > 0.f )
        {
            const float diagonal = scan.computeBoundingBox( &tooth.faces ).diagonal();
            if ( diagonal > params.maxBoxDiagonal )
            {
                actions.push_back( fmt::format(
                    "{} dropped: bounding box diagonal {:.1f} mm exceeds {:.1f} mm", name, diagonal,
                    params.maxBoxDiagonal ) );
                continue;
            }
        }

        kept.push_back( std::move( tooth ) );
    }
    jaw.teeth = std::move( kept );

    for ( const std::string& action : actions )
        Logs::info( "Empirical filter: {}", action );
    return actions;
}
