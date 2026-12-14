#pragma once
#include <Articulation/Pose.h>
#include <Articulation/Raster.h>
#include <Articulation/Segments.h>
#include <MRMesh/MRMeshPart.h>
#include <MRMesh/MRVector.h>
#include <MRMesh/MRVector2.h>

namespace Articulation
{

// The canvas both jaws are drawn on. One set of rays, one coordinate system, one millimetre scale - the
// answer is a distance in millimetres, and two pictures taken separately could not state one.
struct CanvasParams
{
    MR::Vector2i resolution{ 640, 640 };
    float mmPerPixel = 0.13f;  // 83 x 83 mm of the real world
    int bitsPerChannel = 16;   // 8 or 16, both plain PNG

    // The rays start from a plane parallel to the lower jaw's own occlusal plane, this far above it.
    // Above the *plane*, not above the topmost point: the plane is a fit through all the cusps and so
    // holds still, while a single extreme point - a spike, a shred of an artefact - would drag the whole
    // scale with it
    float planeHeadroomMm = 15.f;
    // a surface deeper than this below the ray plane is not drawn at all
    float depthRangeMm = 30.f;

    // Depth is never stored finer than this. Finer costs file size and buys nothing: below the noise of
    // the scan the low bits are random, and random is exactly what does not compress. The step actually
    // used is mmPerLevel(), which is this one rounded up to where the levels tile the channel evenly
    float depthStepMm = 0.01f;

    [[nodiscard]] int maxLevel() const { return bitsPerChannel == 8 ? 255 : 65535; }

    // How many depths the picture tells apart. Rounded down to a power of two, which is what lets the
    // stride below be a power of two as well and still fill the channel: with an arbitrary count the
    // largest stride that fits would leave half the range unused, and the picture would come out washed
    // out in any viewer. When the asked step is finer than the channel can hold, the channel wins
    [[nodiscard]] ARTICULATION_API int levelCount() const;

    // What one depth step is worth in stored value. A power of two, so the bits below a step are always
    // zero - they are the ones that used to carry noise and cost a third of the file
    [[nodiscard]] int levelStride() const
    {
        int stride = 1;
        while ( 2 * stride * ( levelCount() - 1 ) <= maxLevel() - 1 )
            stride *= 2;
        return stride;
    }

    // millimetres one step stands for - the real precision of the picture
    [[nodiscard]] float mmPerLevel() const { return depthRangeMm / float( levelCount() - 1 ); }
};

// The pair as the canvas takes it. The lower jaw sets the frame and never moves; the upper one is
// wherever `upperXf` puts it, and that is what the network has to undo.
struct PairInput
{
    MR::MeshPart lowerTeeth;
    MR::MeshPart upperTeeth;
    MR::AffineXf3f upperXf; // applied to the coordinates of the upper mesh itself
    MR::Vector3f occlusal;  // of the lower jaw, pointing at the upper one
    MR::Vector3f facial;    // of the lower jaw; it is the up direction of the picture
    MR::Vector3f seat;      // any point of the lower jaw's occlusal plane; the rays start above it

    // face -> FDI over each scan, for the red channel. Null leaves it empty, which is also what happens
    // at 8 bits a channel, where the largest code (28480) does not fit
    const MR::Vector<int, MR::FaceId>* lowerToothIds = nullptr;
    const MR::Vector<int, MR::FaceId>* upperToothIds = nullptr;
};

struct PairImage
{
    Raster raster;
    // world -> canvas: x and y across the picture in millimetres from its lower left corner, z the
    // depth below the ray plane. The rays start at pixel centers, so pixel (i, j) of the raster - row 0
    // at the bottom of the picture - is canvas ( (i + 0.5) * mmPerPixel, (j + 0.5) * mmPerPixel )
    MR::AffineXf3f canvasFromWorld;

    // World -> the lower jaw's own frame, the one the label is written in and the network speaks. The
    // canvas axes - x across the picture, y up it, z down the rays - with the origin moved to the point
    // that lands in the middle of the picture, canvasOriginMm() in canvas coordinates. Everything about
    // it follows from the lower jaw alone, and its origin is the same canvas point in every picture
    MR::AffineXf3f localFromWorld;

    // the depths the two surfaces really took up, so the window can be judged from the data
    float minDepthMm = 0.f;
    float maxDepthMm = 0.f;
    size_t lowerPixels = 0;   // pixels the lower jaw drew on
    size_t upperPixels = 0;   // pixels the upper jaw drew on
    size_t clippedPixels = 0; // hits dropped for falling outside the depth window
};

// Both chewing surfaces in one projection. The rays run down the occlusal direction of the lower jaw
// from a plane above it, and only two sets of faces are kept: the ones of the lower jaw that meet the
// rays head on, and the ones of the upper jaw the rays meet from behind. Those are exactly the two
// surfaces that have to come together - the base of the lower jaw and the vault of the upper one never
// enter the picture. Green takes the lower jaw, blue the upper one, red stays empty.
[[nodiscard]] ARTICULATION_API PairImage renderPair( const PairInput& pair, const CanvasParams& params = {} );

// The world point that lands in the middle of the picture: under the box center of the lower jaw's
// teeth, on its fitted occlusal plane. It follows from the lower jaw alone, so both sides of the network
// know it without being told, and it is the one point everything here turns about - the origin of the
// frame the label is written in, and the center of the stirring that widens it.
[[nodiscard]] ARTICULATION_API MR::Vector3f canvasCenter( const PairInput& pair, const CanvasParams& params = {} );

// The same point in canvas coordinates - the origin of the lower jaw's frame - and it is a constant of
// the picture's parameters rather than of the pair: half the width, half the height, and the depth of
// the occlusal plane, which is the headroom by construction. So the network's side needs nothing from
// the case to know where the label turns
[[nodiscard]] ARTICULATION_API MR::Vector3f canvasOriginMm( const CanvasParams& params = {} );

// How far the upper jaw has to rise along the occlusal direction to stop running through the lower one.
// Both are projected into the frame the picture uses, and the deepest overlap over the pixels they
// share is the answer: one pass, no search. A pair that then touches in one place only stays that way -
// settling it properly is iterative, and that is deliberately not what this does.
[[nodiscard]] ARTICULATION_API float pushOutDistance( const PairInput& pair, const CanvasParams& params = {} );

} // namespace Articulation
