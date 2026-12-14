# Articulation

The geometric wrapper of the articulation network: it draws the two chewing surfaces of a jaw pair into
one picture, knocks the upper jaw out of place by a known amount, and hands the network that picture
along with the seven numbers that put the jaw back.

It shares the code base with the segmentation, and keeps its own projects inside it: its own libraries
and its own plugin dll, in `DentalGeometryML.sln` and in the same `Dgml.exe`. It reads `Utils`,
`Geometry` and `Jobs::Case` and changes nothing in them, so nothing here is needed to build or to ship
`DgmlService` - and nothing here can break it.

## The picture

Nothing is rotated into place. The two jaws stay where the case has them, one over the other; the upper
one is then knocked out of place, and a single set of rays is cast through the pair.

| | |
|---|---|
| rays | down the occlusal direction of the **lower** jaw, from a plane above it |
| frame | set by the lower jaw alone - it never moves, and at inference it is the only jaw whose place is known. `facial` is the up direction of the picture |
| holds | `640 x 640` pixels at `0.13 mm/pixel` = `83 x 83 mm` |
| green | the lower jaw, the faces the rays meet **head on** |
| blue | the upper jaw, the faces the rays meet **from behind** |
| red | which two teeth the pixel came from: upper FDI x 1000 + lower FDI x 10. Empty at 8 bits - the largest code is 28480, and even sixteen teeth plus "none" a jaw make 289 pairs, which is over a byte |
| `0` | no surface |
| depth | `1..maxLevel` over the window, the brighter the nearer; 8 or 16 bits a channel, a setting |
| zero of depth | the ray plane, which stands `planeHeadroomMm` above the lower jaw's **fitted** occlusal plane |
| step | never finer than `depthStepMm`; the levels tile the channel, so the bits under a step are always zero |

The two face sets are the point of the whole scheme. Rays travelling downwards meet the lower jaw's
chewing surface head on and the upper jaw's chewing surface from behind, so those two filters leave
exactly the surfaces that have to come together - the base of the lower jaw and the vault of the upper
one never enter the picture at all. Each channel stays a single valued height map: no ray meets either
jaw's kept faces more than once.

The scales of the red channel are chosen so that the codes reach across it rather than huddling at its
bottom. Every viewer that shows a 16 bit channel as 8 takes the high byte, so `lower * 100 + upper`,
whose largest code was 4848 of 65535, collapsed all 289 pairs into seven shades - a channel that looked
broken and was not. `upper * 1000 + lower * 10` runs to 28480, which leaves 45 of them: still not the
289 the data has, but enough that the channel answers for itself at a glance. The upper quadrants being
1 and 2 is what caps it - the thousands never pass 28, so 37% of the channel is unreachable by
construction.

Both jaws are measured in **one** coordinate system, so the millimetre scale of the two of them is the
same by construction. That is what lets the answer be a distance in millimetres.

The rays start from a plane parallel to the lower jaw's own occlusal plane, `planeHeadroomMm` above it.
Above the **plane**, not above the topmost point of the teeth: the plane is a fit through all the cusps
and holds still, while a single extreme point - a spike, a shred of an artefact - would drag the whole
scale with it. With the two jaws seated on each other, 15 mm of headroom and a 30 mm window hold the
pair with a few millimetres to spare.

The window is a constant, never fitted to the pair at hand - a scale that breathes takes the millimetre
back out of the picture. The ray plane stands `planeHeadroomMm` above the most occlusal
point of the lower jaw and has only to clear the upper jaw - a surface in front of it is dropped, and
the report says so. `depthRangeMm` is what has to cover the pair, now measured from its own top rather
than from the plane. `PairImage` reports the depths actually
used and the pixels lost past the window, every sample carries them in its json, and a batch run
summarises both - so the two constants get chosen from data rather than guessed.

Precision is not simply the window over the channel. Storing depth finer than the scan is noisy costs
file size and buys nothing: below the noise the low bits are random, and random is exactly what does not
compress - in a 16 bit picture half the bytes are low bytes, so that noise was most of the file.

So the depth is rounded first. `depthStepMm` says how fine it may be stored at all, `levelCount()` is
the number of steps that asks for, rounded **down to a power of two**, and `levelStride()` is what one
step is worth in stored value - also a power of two, the largest that still fits. The two together tile
the channel: the picture runs the whole way from 1 to `maxLevel` and so keeps its contrast in any
viewer, while the bits under one step are always zero and cost nothing to compress. With a 90 mm window
at 16 bits and a 10 micrometre request that comes out as 8192 levels of 11 micrometres, stride 8 - the
low three bits of every sample gone, at a precision still five times finer than 50 micrometres and
twelve times finer than the 0.13 mm pixel grid.

When the asked step is finer than the channel can hold the channel simply wins, with stride 1 and no
rounding: at 8 bits a 90 mm window is 0.35 mm a level and there is nothing to give away. That is why
the bit depth is a knob - 16 bits to train on, 8 to look at.

## The emulated pipeline (`Pipeline.h`)

`runPipeline` puts a case through everything a pair of separately taken scans will go through, and it
does so with the real code rather than a model of it:

| | |
|---|---|
| **A** | the upper scan is thrown somewhere arbitrary - the turn uniform over all of them, the shift bounded for tidiness (`randomScatter`) |
| 3 | `estimateOcclusalDirection` on each jaw on its own, from the mesh alone. Nothing below this line knows the case |
| 4 | the guess refit through the teeth: the topmost point of every segment, a plane through those points, its normal turned to agree with the guess. The plane is kept whole - its offset is what seats the pair later (`JawFrame.h`) |
| 5 | the facial direction off the arch: `Geometry`'s `archFacial` over the box centers of the segments |
| 6 | **B**: the upper jaw turned to face the lower, then placed - across the occlusal direction by the boxes of the teeth, along it by laying the two cusp planes on each other (`alignUpperToLower`) |
| 7 | optionally lifted until it stops running through the lower jaw (`pushOutDistance`), one pass, no search |
| 8 | **C**: the pair stirred inside the limits the network has to hold up on - one sample without it, `stirredSamples` with |
| 9 | the picture, and the label `L = ( C * B * A )` inverted |

Two things about **B** are worth stating, because both were got wrong first. The boxes are compared only
*after* the turn: both jaws stand the same way up by then, so a box taken along the world axes means the
same for the two of them, while a box taken before still carries whatever arbitrary pose the scan
arrived in - and the pair would land a few millimetres differently on every run. And along the occlusal
direction the boxes have no say at all: two jaws in occlusion are stacked, not concentric, so matching
their centers sinks one into the other by about a centimetre. That is what the planes are for. Cusps
interdigitate, so a correctly seated pair still overlaps a little - and only a little; much more than
that means the planes were not found properly.

The point of running the estimators rather than modelling their error: whatever they get wrong stays in
the residual, and `L` carries it exactly. The network is trained on the errors it will meet, not on a
guess at them - and the rotation of the label stops being the constant it used to be, because it is now
made of what the estimators did.

A and B are baked into the points of a copy of the upper scan, C rides along as a transform, and the
case's own meshes are never touched - so the plugin can put each composition on them in turn and see
where each step went.

The limits of C are a statement about where the algorithm has to work, not a measurement of how well the
alignment does. They are chosen from the range of cases it must hold up on, and may be wider or
narrower than the residual the cases at hand happen to show.

## The seven numbers (`Pose.h`)

The label is the plain inverse of the disturbance, so it is exact by construction: the case itself never
has to be trusted for more than being in occlusion to begin with.

A `Pose` is a unit quaternion (real part first, as `MR::Quaternionf` orders it) and a translation in
millimetres, the rotation happening about the origin of the frame the pose is written in.

**That frame is the lower jaw's own, the one the picture is drawn in** - not the coordinates of the scan
file. Its axes are the canvas axes: x across the picture, y up it (the facial direction), z down the rays
(against the occlusal direction). Its origin is the point that lands in the middle of the picture, on the
lower jaw's fitted occlusal plane - `canvasCenter` in the world, `canvasOriginMm` in canvas coordinates,
where it is the same point for every picture: half the width, half the height, `planeHeadroomMm` deep.
`PairImage::localFromWorld` is the transform into it, and `inFrame` / `inWorld` take a motion of the
world into that frame and back.

Why not file coordinates: a spin about the occlusal direction is a turn about *that direction*, and in
file coordinates that direction is a different vector in every case - the same motion, different numbers,
and the picture shows nothing that would tell them apart. Rotate a whole case in its file and the picture
does not change by a pixel, while a file-coordinate label does. In the picture's own frame the same spin
is a turn about z in every case, and the label is a function of the picture alone. The service does the
reverse: the network speaks this frame, and `inWorld` takes its answer back out before it moves a mesh.

## The data set (`Dataset.h`)

`DatasetWriter` puts every case of a folder through `runPipeline` and writes, per case, one png a sample
and **one json** listing them - never a merged one, so a folder can be added to later without rewriting
anything:

```json
{
  "case_name": "...", "case_id": "...",
  "width": 640, "height": 640,
  "mm_per_pixel": 0.13,
  "bits_per_channel": 16,
  "mm_per_level": 0.010988, "max_level": 65535, "level_stride": 8,
  "depth_range_mm": 30.0,
  "plane_headroom_mm": 15.0,
  "pushed_out_mm": 0.0,
  "label_frame": {
    "what": "the lower jaw's own frame: x across the picture, y up it (the facial direction), z down the rays ...",
    "origin_canvas_mm": { "x": 41.6, "y": 41.6, "z": 15.0 },
    "origin_px": { "x": 320, "y": 320 },
    "pixel_to_canvas_mm": "rays start at pixel centers: column i is x = (i + 0.5) * mm_per_pixel, row j counted from the BOTTOM ...",
    "depth": "depth_mm = (max_level - value) / level_stride * mm_per_level; 0 is no surface"
  },
  "channels": { "red": "upper tooth fdi * 1000 + lower tooth fdi * 10, 0 where no tooth", "...": "..." },
  "stirring_limits": { "shift_mm": 10.0, "spin_deg": 30.0, "tilt_deg": 0.0 },
  "samples": [ {
      "file_name": "articulation_<case>_<caseId>_0.png",
      "stirred": false,
      "depth_used_mm": { "from": 12.30, "to": 26.70 },
      "clipped_pixels": 0,
      "quaternion": { "w": .., "x": .., "y": .., "z": .. },
      "translation": { "x": .., "y": .., "z": .. }
  } ]
}
```

## The production path (`Articulate.h`)

`articulate` is what closes the bite of one pair, and it is the whole of it: two meshes and their teeth
in, the transform that occludes them out. **The service and the plugin make the same call**, so what is
looked at in the one is what runs in the other - the same alignment, the same picture, the same request.

| | |
|---|---|
| in | a mesh, its teeth and its first occlusal guess, for each jaw. Where the teeth came from is the caller's business: a case has crowns, a pair of scans has the segmentation network |
| 1 | `estimateJawFrame` on each jaw - the same estimators the emulated pipeline runs |
| 2 | `alignUpperToLower` - the coarse alignment. This is what brings a pair that arrived anywhere at all inside the limits the network was trained on, so it is load bearing and not a convenience |
| 3 | `renderPair` - the alignment rides in the canvas transform and is never baked into the points, because the answer has to come back out in the coordinates the meshes arrived in |
| 4 | the picture to the network as bytes (`encodeRgbPng`, no file anywhere), and its correction composed onto the alignment |
| 5 | `settlePair` - the settling: the upper teeth dropped onto the lower ones from where the network left them, gravity along the upper jaw's occlusal direction, `Geometry::simulateCollision` under it ([Geometry/Physics](../Geometry/Physics/README.md)). It runs on what the picture is drawn from and nothing else: the faces the rays meet head on (lower) and from behind (upper), grown by `marginMm` over the teeth and cut out into meshes of their own - the two chewing surfaces, small trees, no gum. On by default, `settle = false` skips it; never a failure - a jaw still moving when the steps run out is applied and reported as such, and only a pair with no chewing surface at all is skipped with a reason |
| out | `answer = settle * inWorld( toXf( prediction ), picture.localFromWorld ) * alignment` - the network speaks the picture's frame, the answer moves the world - and all three parts of it separately |

The emulated pipeline (`runPipeline`) is deliberately **not** built on this: it generates the
disturbance, draws two samples and knows the ground truth, none of which the production path has. What
the two share is every piece below them, so they cannot drift apart in the geometry.

A network that was asked and failed is an error, never a silent identity: "no correction" and "the pair
was already in occlusion" must not be confusable. `articulate` itself hands that back as `networkError`
with the picture and the alignment intact - they are what the failure has to be looked into with - and
the service task turns it into the error of the task. Asking for no network at all is a setting of its
own.

## The plugins

`ArticulationPlugins` adds an **Articulation** tab to the viewer. It is a plugin dll of its own with its
own `.ui.json`, so the viewer picks it up without a line changing anywhere else.

- **Articulation Data** - the same pipeline over a whole folder of cases, into pngs and jsons. Nothing
  is shown case by case here; that is what the other ones are for. The statistics of the run land in a
  window with a *Copy all* button and in `articulation_samples.txt` next to the pictures.
- **Articulation Round Trip** - the emulated *training* pipeline, one stage at a time. Radio buttons put
  `A`, `B*A`, `C*B*A`, `L*C*B*A`, `N*C*B*A` and `P*N*C*B*A` on the case's own scans in turn, so each
  step can be looked at. `P` is the settling on top of the network's answer, run on the case's crowns the
  moment its button is pressed, with the simulator's defaults; the dialog says how many steps it took,
  how far it moved the network's answer and what it leaves on the upper teeth against the original bite,
  next to the same number for `N`. The last two are the same composition with the same seven numbers in it and differ only in
  who supplied them: `L` is the label, which has to come out the original bite exactly, and `N` is the
  real network asked the very picture that label belongs to - so this is the one place where what the
  network says and what it should have said are read off one case, one picture and one scene.

  The network is asked about **every sample of the run at once**, as the run ends, on the port next to
  the pipeline's own settings: the point of the dialog is to switch between the samples and look, and a
  request per glance would only get in the way. What it then says is one comparison and nothing else -
  the label and the network each as a turn and a shift, the turn and shift still missing between them,
  and that same miss where it matters, on the worst point of the upper teeth. Every sample also leaves
  its own line in the log, so a whole case can be read without touching the radio buttons. The wire,
  the picture's own checks and the seven numbers themselves are the Service plugin's business; here they
  would only be in the way. The timing of every stage is printed too.
- **Articulation Service** - the *production* path, and two buttons whose difference is the whole point
  of the dialog.

  **Load task** takes an articulation task.json and hands it to `DgmlService.exe` from this folder - the
  real binary, called the way the Lambda calls it. The dialog's *Postprocess* checkbox is written into
  a copy of the task.json next to the original (`<name>.run.json`, `"postprocess"`), and the service is
  run on that copy, so it is told the way the Lambda would tell it; the original is never touched. Nothing of the answer is worked out in the viewer:
  the transform is read back out of the status json the service wrote, so what is checked is the
  service, not the code the service happens to share with the viewer. The two scans the task names are
  loaded onto the scene while the service is busy with them, and the answer lands on the upper one.

  **Articulate active** runs the same job on two objects already in the scene, inside this process
  (`Articulation::articulate`) - no task.json, no exe, nothing written anywhere. Which of the two is the
  upper jaw is not asked: the occlusal network predicts tooth classes, and the incisor classes belong to
  one jaw each, so the pair tells the dialog itself (the names, and failing those the order of
  selection, are only the tie-break). Both objects keep the transforms they arrived with - the answer
  speaks the lower jaw's own coordinates and is composed onto where the lower jaw actually stands.

  *Apply result* puts the answer on the upper jaw and takes it off again, back to exactly where the jaw
  stood. Nothing else is done to the data: no scattering, no crowns, no baking, no files. The dialog
  says what was run, how it went and the one number that is the answer - the turn and the shift it
  gives the upper jaw.

- **Rigid Body** - the collision simulator of `Geometry/Physics/` by itself, on any two objects of the
  scene: one taken as the lower jaw, which stands still, the other as the upper one, which falls onto
  it; the counterpart of SmileInspector's Mechanical Articulator plugin. Every knob of
  `CollisionSimulatorParams` is in the dialog, one folding section a group, each with its own
  *Defaults*; the one thing the simulator has to be told - which way is down - the dialog works out from
  the two boxes, standing in for the upper jaw's occlusal direction until the pipeline supplies it. The
  steps are watched one at a time, played until the body is still, or run through to rest in one go -
  the call the service will make; the triangles in contact, grown by a couple of rings so they can be
  seen, become the selection of the two objects, and the dialog says what the last step summed up. See
  [Geometry/Physics/README.md](../Geometry/Physics/README.md) for the model. Nothing of it lives in this
  library: `Articulation` is the coarse alignment and the picture, and nothing else.

## What is not here yet

The network exists - ml-ios-articulation `model_v1`, see
[ArticulationTasks/README.md](../ArticulationTasks/README.md) for what was checked against it - and so
do `ArticulationTasks` and the service. What is left here is measurement.

**The tail of the coarse alignment.** `alignUpperToLower` is the load bearing piece: the limits the
network is trained on - 10 mm of shift, 30 degrees of spin - say that it is only ever shown an upper
jaw that already stands roughly right. How well it does is known, and it was not a plugin that said so:
the label of every plain sample **is** the alignment's own error, so the data set answered it. Median
3.9 degrees and 2.0 mm, nine cases in ten inside 11.4 degrees and 4.8 mm - and a tail that runs to 69
degrees on partial arches. Those cases are outside the domain the network was trained on, and no amount
of training fixes that; they belong in `archFacial`, where the facial direction of a broken arch is
guessed.

**Crowns against the network, on the same case.** The training set takes its teeth from the crowns and
the service takes them from the occlusal network. That those are regions of the same kind is an
assertion in this file rather than a measurement, and nothing in the viewer runs one case both ways any
more - Round Trip is crowns, Service is the network, and they are two dialogs. To measure it, the
pictures of one case have to be drawn both ways and compared; if they differ, the fix belongs on the
training side: build the set from network-grown segments too, so that both halves feed on the same
thing.
