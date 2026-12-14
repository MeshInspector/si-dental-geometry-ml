#pragma once
#include <Geometry/exports.h>
#include <Geometry/Dental/ToothClass.h>
#include <MRMesh/MRBitSet.h>
#include <MRMesh/MRColor.h>
#include <MRMesh/MRMeshFwd.h>
#include <string_view>
#include <vector>

// Which network recognized the tooth. The two-stage pipeline is the only place where this is a real
// question; a single-network answer is simply Occlusal or Cylindrical throughout
enum class SegmentOrigin
{
    Both,        // both networks found the tooth
    Occlusal,    // only the occlusal (first-stage) network found it
    Cylindrical, // only the cylindrical (second-stage) network found it
    Reference,   // no network found it: it was taken from a trusted answer about the same scan (the
                 // case's crowns in the debugging UI, see Jobs/Segmentation/ReferenceTeeth.h)
};

// the name of the origin as it goes into logs and json reports
[[nodiscard]] GEOMETRY_API std::string_view toString( SegmentOrigin origin );

// one recognized tooth on a scan: the faces it occupies, the color that identifies it in the network
// answer (and in every coloring built from it) and what the networks think it is
struct ToothSegment
{
    MR::Color color;
    MR::FaceBitSet faces;
    SegmentClass cls;                              // tooth class + confidence + fdi (0 = not numbered)
    SegmentOrigin origin = SegmentOrigin::Occlusal;
};

// the answer about one jaw, whatever produced it: this is what every stage returns and what every
// consumer (the service outputs, the plugin coloring, the reports) reads
struct SegmentedJaw
{
    std::vector<ToothSegment> teeth;
    JawType jawType = JawType::Unknown;
};

// per-face colors of the whole scan: every face of a tooth gets that tooth's color, the rest stays
// `background`
[[nodiscard]] GEOMETRY_API MR::FaceColors toothColors(
    const MR::Mesh& mesh, const SegmentedJaw& jaw, const MR::Color& background = MR::Color::gray() );

// the faces of every tooth, in order - the form the mesh algorithms take
[[nodiscard]] GEOMETRY_API std::vector<MR::FaceBitSet> toothRegions( const SegmentedJaw& jaw );
