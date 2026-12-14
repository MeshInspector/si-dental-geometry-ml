#pragma once
#include <Io/exports.h>
#include <MRMesh/MRExpected.h>
#include <MRMesh/MRQuaternion.h>
#include <MRMesh/MRVector2.h>
#include <MRMesh/MRVector3.h>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace Io
{

// What the articulation network answers: the rigid correction that closes the bite of the pair it was
// shown, as the seven numbers the training labels are made of - a unit quaternion and a translation in
// millimetres, the rotation happening about the center of the picture. That center is not part of the
// answer: it follows from the lower jaw alone, so both sides know it without being told.
//
// The network is ml-ios-articulation `model_v1` (github.com/MeshInspector/ml-ios-articulation): a
// ResNet34 over the two depth channels of the picture, trained on the labels this repository writes.
// It reads the blue and green channels only and ignores the red one.
struct ArticulationPrediction
{
    MR::Quaternionf rotation; // real part first, as MR::Quaternionf orders it; unit, and w >= 0 as the model sends it
    MR::Vector3f translation; // millimetres

    // The model's own flag: the raw rotation it produced was too short to normalize and was replaced by
    // the identity, the translation kept as it was. Not a confidence - the model reports none - but an
    // answer to flag for review rather than to trust
    bool degenerateRotation = false;

    // set only when the network reports one; model_v1 does not
    std::optional<float> confidence;

    std::string modelId; // "articulation_model_v1" - as the response names itself
};

// Everything about one exchange with the network that is worth looking at when the answer is not what
// was expected: what was sent, what came back, how long it took. Filled as far as the call got, so a
// refused connection still says which url was tried and what the picture looked like.
struct ArticulationExchange
{
    std::string url;

    // The request: the png as the model checks it first - its size, and the header the model reads
    // before decoding anything. It accepts exactly 640 x 640, 16 bits a channel, color type 2 (RGB)
    size_t pngBytes = 0;
    MR::Vector2i pngSize;
    int pngBitDepth = 0;
    int pngColorType = -1;

    // The response: the transport's verdict and the body as it came, cut to a length worth showing. The
    // model answers HTTP 200 even to a request it refuses - the refusal is inside the body, as
    // `{"error": {"type", "message"}}` - so the body is the thing to read, not the code
    int httpCode = 0;
    float seconds = 0.f;
    std::string response;
};

// The endpoint the network answers on when the task names none - the local AWS Lambda Runtime Interface
// Emulator, on the port of the articulation model.
[[nodiscard]] IO_API const std::string& defaultArticulationUrl();

// The request body the network takes, and the one place it is written: `{"image_png_b64": <base64>}`,
// the same envelope both segmentation networks take. Exposed so that a picture can be saved as the
// request it became and sent again by hand (curl) when the answer needs looking into.
[[nodiscard]] IO_API std::string articulationRequestBody( const std::vector<std::uint8_t>& pngBytes );

// Sends the pair picture to the articulation network and returns its answer.
//
// `pngBytes` is the picture as PairCanvas drew it: a 16 bit RGB png, green the lower jaw, blue the upper
// one, red the two tooth numbers (which this model ignores). It is passed as bytes rather than as an
// MR::Image because MeshLib's image type is 8 bit RGBA and would throw away exactly the precision the
// answer is measured in.
//
// The error says what went wrong, in the network's own words where it has any: a connection nobody
// answered, an HTTP failure, a request the model refused (`ClientInputError: Expected a 640x640 image`),
// an answer that does not parse, a quaternion that is not a rotation. `exchange`, when given, is filled
// either way. Everything about the wire format is in this one function, so a change of contract is a
// change of one place.
[[nodiscard]] IO_API MR::Expected<ArticulationPrediction> runArticulationImage(
    const std::vector<std::uint8_t>& pngBytes, const std::string& aiUrl = {},
    ArticulationExchange* exchange = nullptr );

} // namespace Io
