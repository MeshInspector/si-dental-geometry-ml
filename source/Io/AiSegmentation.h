#pragma once
#include <Io/exports.h>
#include <MRMesh/MRImage.h>
#include <optional>
#include <string>
#include <vector>

namespace Io
{

// one segmented instance from a network answer: the mask color it owns and its predicted class
struct AiInstance
{
    MR::Color color;         // RGB the instance occupies in the mask image
    int classId = -1;        // predicted class id (-1 if unknown)
    std::string className;   // predicted class name (empty if unknown)
    float confidence = 0.f;  // prediction confidence
};

// a network answer: the instance-mask image plus the per-instance predicted classes. Both networks
// (occlusal stage 1 and cylindrical stage 2) share this contract - see the READMEs of
// stage1_occlusal_model_v3 / stage2_cylindrical_model_v2 in the ml-ios-segmentation repo
struct InstanceSegmentationResult
{
    MR::Image mask;
    std::vector<AiInstance> instances;
};

// sends the occlusal height map to the first-stage network and returns its instance mask + class
// metadata. aiUrl is the network endpoint; if empty, a default local endpoint is used.
IO_API std::optional<InstanceSegmentationResult> runOcclusalImage(
    const MR::Image& heightMap, const std::string& aiUrl = {} );

// sends the cylindrical unwrap image to the second-stage network and returns its instance mask + class
// metadata. The network expects a 1280x320 PNG (a grayscale image is replicated to three channels on its
// side); another size only costs an internal resize. aiUrl is the network endpoint; if empty, a default
// local endpoint is used.
IO_API std::optional<InstanceSegmentationResult> runCylindricalImage(
    const MR::Image& unwrap, const std::string& aiUrl = {} );

} // namespace Io
