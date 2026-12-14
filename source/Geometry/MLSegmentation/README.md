# Geometry/MLSegmentation

Mesh-level building blocks for **ML-based tooth segmentation of intra-oral scans**.

Self-contained: depends only on **MeshLib** (`MR::Mesh`, `MR::Image`, `MR::FaceBitSet`, colors). No
`MR::Object`, no `DataModel`, no tooth-numbering type, no file/case handling. Everything takes **meshes +
dental directions** (occlusal, facial) as input, so this folder can be lifted as-is into a separate
**inference service**. The dental/app glue (reading directions/meshes from the data model, tooth IDs, case
files, saving images, painting the scene) stays in `DentalGeometry` and `SmileInspectorPlugins`.

## The problem

Teeth are segmented by going through 2D images and **two** neural networks:

1. **Network 1 (occlusal).** Render a grayscale **height map** of the jaw seen from the occlusal side, run
   the net, map the returned color image back onto the scan triangles → per-tooth **regions**
   (`FaceBitSet`s). Separates the arch into teeth but is weak on exact borders.
2. **Network 2 (cylindrical).** Using those regions, wrap a tube around the arch and render a
   **cylindrical unwrap** height map (each tooth seen from its own side), run the second net, map the
   answer back onto the scan → refined regions.

Two directions through the same geometry:

- **Inference / production** — the goal; the service does the whole thing with this layer (below).
- **Training-data prep** — offline, on cases where the teeth are known, as crown meshes or as faces marked
  on the scan; lives in the `Learning` namespace.

## Coordinate space & the network contract

- **One space.** Every function works in the scan's own coordinate space; all directions you pass
  (`occlusal`, `facial`, `viewDir`, `up`) must be in that same space. Do any world/local transform before
  calling.
- **Round-trip consistency.** A `pixelFaces` map is only valid for the projection that produced its image.
  To decode a network answer, reuse the `pixelFaces` from the projection you sent to that network; keep it
  while the image is off at the net.
- **Image resolution** of the occlusal height map is fixed by the trained model — see `kOcclusalResolution`
  (1024). The training set is built at this size; inference must match it.
- **Occlusal view orientation** (which is part of the trained-net contract) is `Learning::occlusalView`:
  `viewDir = +occlusal` (upper jaw) / `-occlusal` (lower); `up = facial`, negated for the lower jaw when
  `lowerJawFacialDown`. In production the facial direction is usually unknown and estimated heuristically —
  pass your best estimate; the round-trip stays correct because decode uses the matching `pixelFaces`, and
  orientation only affects how "net-like" the image looks.

## Inference pipeline (what a service calls — all here)

```
scan + occlusal + facial (+ which jaw)
  1. view   = Learning::occlusalView(occlusal, facial, upperJaw)
     params = makeOcclusalProjection(scan, view.viewDir, view.up, {kOcclusalResolution, kOcclusalResolution})
     proj   = projectScanOcclusal(scan, params)                      -> {heightMap, pixelFaces1}
  2. (service) net1(heightMap) -> colorImage1
  3. answer1 = decodeOcclusalColorSegments(scan, pixelFaces1, colorImage1)      // arbitrary net colors
     teeth1  = growSegments(scan, answer1)                             // the spots grown into teeth
  4. out     = CylinderImageBuilder::build({scan, occlusal, teeth1})    -> {image, pixelFaces, ...}
  5. (service) net2(out.image) -> colorImage2
  6. answer2 = decodeCylindricalColorSegments(scan, out.pixelFaces, colorImage2,
                                              { .reference = &answer1, .referenceUse = MergeSpots })
     final   = refineSegmentBorders(scan, answer2) -> merge with teeth1 -> refineBordersByCurvature
```

`teeth1` turns arbitrary net-1 colors into the arch the cylinder is built around; the raw spots of
`answer1` go to step 6 as the `reference`, matched tooth by tooth with the net-2 segments
(`matchReferences`). What the match does is `ReferenceUse`: `MergeSpots` (production) merges the
occlusal spot into the net-2 segment, so what net 2 missed comes from net 1; `SinkSurroundings` merges
nothing and hands the segment the occlusal spot's `surroundingFaces` - the faces the occlusal view saw
and said are not this tooth - which `refineSegmentBorders` then takes out of the core and puts into the
sink, cutting away what net 2 spilt over the visible surface while the undercuts, invisible from above,
stay as net 2 drew them. Steps 3-6 are exactly what `Jobs/Segmentation/*` does - see the jobs for the
parameters.

## Training-data generation — `namespace Geometry::MLSegmentation::Learning`

Produces the datasets for both networks from meshes + directions; the app only extracts inputs and saves
the returned images. Tilt augmentation lives here.

- `struct CrownPart { MR::Mesh mesh; int universal; }` — a crown mesh plus its universal tooth number
  (1..32). Color = `classColor(universalToClass(universal))`.
- `struct ScanTooth { MR::FaceBitSet faces; int universal; }` — the other form of the per-tooth GT: a tooth
  marked right on the scan's faces (a colored ply), with the same universal number.
- `struct LabelRegions { vector<FaceBitSet> regions; vector<Color> colors; }` — what the renderers take:
  one region of the scan per tooth and its palette color. `labelRegionsOfCrowns(scan, crowns, closeHops)`
  projects the crowns onto the scan (`computePartRegions`), `labelRegionsOfTeeth(teeth)` takes the teeth
  as they are. The dataset builders below never see which form they were given.
- `struct AugmentationParams { int phiCount=3; int phiStepDeg=5; int thetaSteps=6; }` — occlusal-tilt views:
  base straight-down plus, for each magnitude `phi=k*phiStepDeg` (`k=1..phiCount`), `thetaSteps` azimuths
  over 360°.
- `occlusalView(occlusal, optional facial, upperJaw, lowerJawFacialDown=true) -> {viewDir, up}` — see the
  contract above. Without a facial direction the up is a perpendicular of the occlusal the geometry picks
  itself: the training data no longer fixes the image up, the network side rotates the images in an
  augmentation of its own.
- `buildOcclusalDataset(scan, labels, occlusal, optional facial, upperJaw, resolution, augmentation,
   lowerJawFacialDown=true) -> vector<OcclusalSample{heightMap,label,phiDeg,thetaDeg}>`
  Stage I: base + every augmentation angle; the label is the labels' colors over their regions.
- `buildCylinderDataset(scan, labels, occlusal, optional facial, upperJaw, resolution, cylinderParams,
   lowerJawFacialDown=true) -> {heightMap, label}`
  Stage II: builds the occlusal GT color image (standing in for net 1), decodes it back to regions, wraps
  the cylinder around them and renders the cylindrical height map + GT label.

## Files

| File | What it is |
|---|---|
| `MLAutoSegmentation.{h,cpp}` | Core geometry: crown→regions, occlusal projection, project scan, decode a label image back to regions, combine/clean. |
| `MLSegmentationPalette.{h,cpp}` | Class ↔ color palette (green shades) + `universalToClass`. Single source of truth for GT rendering and decoding. |
| `CylinderImageBuilder.{h,cpp}` | Cylindrical unwrap: arch + guidelines + tube + height map (+ optional GT label) + pixel→face map. Namespace `CylinderImageBuilder`. |
| `../Learning/MLSegmentationLearningUtils.{h,cpp}` | Training-data generation (`Learning`): label image, the label regions from crowns or from teeth marked on the scan, augmentation, view convention, Stage I / Stage II dataset producers. |
| `../Dental/*` | The tooth domain on top of the geometry: `ToothClass`/`JawType`, FDI notation, arch numbering (`recognizeToothIDs`) and `SegmentedJaw` - the answer type the jobs and the service pass around. |
| `MLSegmentationMeshMath.h` | Small self-contained mesh/vector helpers (header-only), so the folder needs only MeshLib. |

## Core API — `namespace Geometry::MLSegmentation`

- `computePartRegions(scan, parts, closeHops = 3) -> vector<FaceBitSet>` — one region per part mesh; part
  vertices projected onto the scan, hit faces marked, small holes closed by expand/shrink of `closeHops`.
  Non-overlapping (first part wins). Parts must be in the scan's space.
- `makeOcclusalProjection(mesh, viewDir, up, resolution) -> MeshToDistanceMapParams` — projection basis;
  rows of the rotation are x=right, y=up, z=view ray; `up` re-perpendicularized to `viewDir`.
- `projectScanOcclusal(mesh, params) -> ProjectedScan{ Image heightMap; Vector<FaceId,PixelId> pixelFaces; }`
  — one pass gives the height map + per-pixel hit face (row-major, invalid where nothing was hit).
- `decodeOcclusalColorSegments(mesh, pixelFaces, labels, OcclusalDecodeParams) -> vector<ColorSegment>` —
  group faces by the exact color of the first pixel that hits them; every segment also gets its eroded
  core and its surroundings.
- `decodeCylindricalColorSegments(mesh, pixelFaces, labels, CylindricalDecodeParams) -> vector<ColorSegment>`
  — the same, plus the optional action of another answer on it (`reference` + `referenceUse`, see the
  pipeline above) and the raw segments before it (`rawSegments`).
- `growSegments(mesh, segments, faceSet, SegmentGrowParams) -> vector<FaceBitSet>` — grows the chosen face
  set of every segment over the mesh by graph cut: the AI spots become whole teeth.
- `refineSegmentBorders(mesh, segments, SegmentGrowParams) -> vector<FaceBitSet>` — re-decides only the
  borders of an answer that is already close to the truth (the cylindrical one). A segment's
  `surroundingFaces`, when set, leave its core and join its sink.
- `refineBordersByCurvature(mesh, regions, params) -> vector<FaceBitSet>` — the last geometric step of a
  finished answer: inside a band of `searchDistance` around each region's border, a graph cut with a
  concavity-seeking metric decides where the border really goes, so it settles into the fissure (the gum
  margin above all). The border moves both ways; a region never takes a face another region owns. Only
  for grown regions, never for a raw network answer.
- `matchReferences(mesh, referenceRegions, targetRegions, shrinkHops, minOverlap = 0.3) -> vector<int>` —
  for every target the index of the (shrunk) reference it overlaps most, or -1; a match counts only when
  the two share at least `minOverlap` of the shrunk reference, so a target that merely touches a
  neighbouring tooth is not matched with it.
- `combineRegions(mesh, referenceRegions, targetRegions&, shrinkHops, minOverlap = 0.3)` — merge each
  matched reference (shrunk) into its target, in place.

### Palette — `MLSegmentationPalette.h`

- `classColor(int cls) -> Color`, `classByColor(Color) -> int` (inverse). `kGumClass=0` black,
  `1..kClassCount`(=16) green shades, `kWhiteClass=17` white.
- `universalToClass(int universal) -> int` — universal tooth number (1..32) → palette class 1..16 by arch
  position (out-of-range → `kWhiteClass`). Lets any caller color a crown by identity without a
  tooth-numbering type.
- **Class ≠ ToothID.** Mapping a class/region to a real tooth is dental logic, done by the app.

## Cylindrical unwrap — `namespace CylinderImageBuilder`

`build(const CylinderBuilderInput&) -> CylinderBuilderOutput`.

**Input**: `scan`, `occlusal` (scan space), `regions` (per-tooth, from network 1 — define the arch),
`Params`.

**Output**: `arch`, `guideInternal`/`guideExternal` (debug polylines), `tube` (debug mesh), `image` (net-2
input), `pixelFaces` (keep for step 6).

Cross-section angle: `theta=0` roots, `pi/2` internal (lingual), `pi` crown, `3pi/2` external (buccal);
the image rows cover `[phiSkipDeg .. 360 - phiSkipDeg]` (the roots-side sector is skipped) with all
`phiRes` rows inside the remaining range. By
default each circle plane is perpendicular to the occlusal plane. Every pixel's ray starts
`rayStartDistance` away from the arch (along the outward ring direction) and shoots back at it, so the
rays hit the outer side of the scan (back-side faces are transparent for the ray).

The image channels: **red** = remaining distance to the ray end (`maxRayDistance - hit distance`) in
units of two cross-section radii, so a closer surface is lighter and the black background reads as
"nothing within reach"; **green** = inverted smoothed mean curvature at the hit point (flat = 128,
convex darker, concave lighter, scaled by `curvatureRange`); **blue** = inverted cosine of the angle
between the surface anti-normal and the ray (0 = head-on, 255 = grazing).

`orderClockwise(scan, occlusal, regions)` orders the regions along the arch with the same walk `build`
uses; all its decisions are made in the occlusal plane, so tooth heights do not affect the order.

**Params:** see `CylinderBuilderInput::Params` in `CylinderImageBuilder.h` — every field is documented
there, and the defaults are the single source of truth.

## Still open for a full production service

- Robust per-face labeling (majority vote instead of first-pixel-wins for noisy predictions).
- Color tolerance / quantization after a PNG round-trip.
- In-memory PNG encode of the height map to POST to the net (likely in the service; no `std::thread` — WASM
  is single-threaded).
