# ArticulationTasks

The production side of the articulation pipeline: one task takes two jaw scans and answers with the
rigid transform that closes their bite.

It runs from the same executable as the segmentation task and reports through the same two channels;
what it does not share with it is the task.json, because the two have no field in common but the
transport ones. Which of the two formats a file is in is said by the command line flag that names it -
`-articulation` against `-segmentation` - so each task validates its own fields on load rather than
half way through the work.

```
DgmlService -articulation <path to task.json>
```

## task.json

Relative paths (`scan_upper`/`scan_lower`/`output_status`/`output_image`) are resolved against the
task.json's own directory, so a case folder is self-contained; urls and absolute paths are used as-is.
Every url may be an http(s) link (GET to download, PUT to upload) or a local file path (optionally
`file://`, copied instead of transferred). Example — [task.example.json](task.example.json):

```json
{
  "caseName": "some-case",
  "scan_upper": "upper.ctm",
  "scan_lower": "lower.ctm",
  "output_status": "status.json",
  "output_image": "pair.png",
  "occlusalAiUrl": "http://localhost:9002/2015-03-31/functions/function/invocations",
  "articulationAiUrl": "http://localhost:9200/2015-03-31/functions/function/invocations",
  "hook": "https://my.service/notify?case=some-case",
  "hookToken": "my-secret-token",
  "occlusal_upper": [0.0, 0.0, -1.0],
  "occlusal_lower": [0.0, 0.0, 1.0],
  "postprocess": true
}
```

- `scan_upper` / `scan_lower` — **both required**. The two jaws (`stl`/`ply`/`obj`/`ctm`/…), each in
  its own coordinate space. Which file is which is what the field names say, and it is what the tooth
  numbering follows; the predicted tooth classes are checked against it and a disagreement is reported
  as a warning on that jaw, never acted on.
- `output_status` — **required**. Where the report goes: a local path, or a url taking an HTTP PUT.
  Unlike the segmentation task this one produces no result files to fall back to a folder of, and the
  report **is** the answer - so a task that named no target has asked for nothing, and is refused on
  load rather than running for a minute and dropping the result on the floor.
- `output_image` — optional. The picture the network was shown, kept for looking at afterwards. Not
  part of the answer, and nothing downstream reads it.
- `output_ply_upper` / `output_bin_upper` / `output_ply_lower` / `output_bin_lower` — optional. The
  teeth each jaw was segmented into on the way, in the files the segmentation task answers with (the
  colored ply and the per-face tooth numbers, [their format](../Tasks/TaskOutputs.h)), so that one run
  gives the case both answers. Each is written as soon as its jaw is segmented, so a run that fails
  later still leaves them. Like the segmentation task, a bin asked for a scan that lost faces on load
  fails the task: it addresses faces by index.
- `occlusalAiUrl` — the segmentation network, asked **once a jaw**. Default: the local endpoint
  `http://localhost:9002/2015-03-31/functions/function/invocations`.
- `articulationAiUrl` — the articulation network: ml-ios-articulation `model_v1`
  (github.com/MeshInspector/ml-ios-articulation), run locally as a container. Default: the local
  endpoint on port `9200`. The special value `"none"` asks no network at all: the answer is then the
  coarse alignment alone, the correction is the identity, and `fallback` in the report says so - the
  way to look at the alignment by itself.
- `hook` / `hookToken` — the completion webhook and its authorization, exactly as in the segmentation
  task: an HTTP **POST** with `Content-Type: application/json`, the token sent as the bare value of the
  **`X-Authorization`** header (not a bearer scheme, so no `Bearer ` prefix).
- `caseName` — for the log and the report; `"Unknown"` when omitted.
- `occlusal_upper` / `occlusal_lower` — optional. The occlusal direction of each jaw, in that scan's
  own coordinates, pointing out of the jaw towards the opposing one. Normalized on read. When a jaw
  does not state one it is estimated from the scan with `Geometry::estimateOcclusalDirection` - which
  is the normal case, and the one the whole scheme was measured on.

- `postprocess` — optional, default `true`: the settling after the network. The upper teeth are dropped
  onto the lower ones as a rigid body from where the network left them, gravity along the upper jaw's
  occlusal direction, so the cusps find the fossae the network only got them near
  (`Geometry::simulateCollision`, [Geometry/Physics/README.md](../Geometry/Physics/README.md)).
  `false` leaves the answer at the network's.
- `metadata` — optional. The case parameters as the caller stated them — `caseName`, `postprocess`,
  `occlusal_upper`, `occlusal_lower` — as an inline object, the way workflow-jobs-service hands over the
  client's start body. Whatever it states overrides the fields above, field by field. A field neither the task nor the metadata is read for — a misspelling, or a
  parameter this binary does not know yet — is ignored and listed in the report under `unknown_fields`.

There is no `method`: nothing here has two ways of being asked for, and `metadata` overrides the task
rather than duplicating it.

## The answer

One json report, delivered exactly the way the segmentation task delivers its own - written to
`output_status` first, then POSTed to `hook` if there is one, byte for byte the same body. It is built
on success **and** on failure, so a caller never has to wait out a task that died halfway.

```json
{
  "status": "ok",
  "task": "articulation",
  "caseName": "some-case",
  "unknown_fields": { "metadata": [ "postprocces" ] },
  "transform": {
    "quaternion": { "w": .., "x": .., "y": .., "z": .. },
    "translation": { "x": .., "y": .., "z": .. },
    "matrix": [ [..,..,..,..], [..,..,..,..], [..,..,..,..] ],
    "applies_to": "the points of scan_upper, in its own coordinates",
    "yields": "those points in the coordinates of scan_lower, in occlusion",
    "convention": "p' = quaternion * p + translation"
  },
  "alignment": { "quaternion": {..}, "translation": {..} },
  "settle": {
    "asked": true, "applied": true,
    "quaternion": {..}, "translation": {..}, "matrix": [ [..], [..], [..] ],
    "applies_to": "the points of scan_upper after alignment and the network's correction, in the coordinates of scan_lower",
    "down": {..}, "steps": 96, "at_rest": true, "contacts": 41, "seconds": 0.8,
    "moved_deg": 0.9, "moved_mm": 0.4
  },
  "network": {
    "asked": true, "answered": true, "url": "...",
    "png_bytes": 201344, "http_code": 200, "seconds": 0.25,
    "model_id": "articulation_model_v1",
    "quaternion": {..}, "translation": {..}, "degenerate_rotation": false,
    "frame": "the lower jaw's frame the picture is drawn in: x across it, y up it, z down the rays, ...",
    "origin_canvas_mm": { "x": 41.6, "y": 41.6, "z": 15.0 },
    "origin_world": { "x": .., "y": .., "z": .. }
  },
  "jaws": {
    "upper": { "occlusal": {..}, "occlusal_source": "estimated from the scan", "teeth": [11, 12, ..] },
    "lower": { "occlusal": {..}, "occlusal_source": "the task", "teeth": [31, 32, ..] }
  },
  "picture": { "width": 640, "height": 640, "depth_used_mm": { "from": .., "to": .. }, "...": ".." },
  "log": [ "..." ]
}
```

- `transform` — **the answer**, and the only field a caller has to read. The whole transform, in the
  space the two files arrived in: apply it to the points of `scan_upper` and they land on `scan_lower`
  in occlusion. Given twice, as the seven numbers about the origin and as three rows of four, so that
  neither side has to convert.
- `alignment`, `network` and `settle` — the three parts `transform` is made of, kept apart because they
  are the things that can be wrong separately: the coarse step that sets the upper jaw down, the
  network's correction on top of it, and the settling on top of that. `settle` says whether it was
  asked for and applied, the correction it put on the network's answer (in `scan_lower`'s coordinates),
  the gravity axis it ran with, the faces of the two chewing surfaces it ran on (what the picture is
  drawn from, grown by a small margin), how many steps it took, whether the jaw was at rest when it stopped -
  a jaw still moving when the steps ran out is applied all the same and says so - the contacts of the
  last step, the time, and how far it moved the jaw from the network's answer. With
  `"postprocess": false` it is `{ "asked": false, "applied": false, "reason": ... }`. The network speaks the **picture's own frame** - the lower jaw's,
  its origin in the middle of the picture - and its numbers are reported as they came; the service takes
  them back into the world before composing, and `transform` is the result of that. `transform` carries
  no center and no frame of its own: it is a motion of the coordinates the files arrived in.
- `network.asked` is `false` when the task asked for no network, and `fallback` then says that the
  answer is the alignment alone. When one was asked, `network` also carries the exchange - the size of
  the png sent, the HTTP code, the seconds it took - and `answered` says whether a prediction came
  back. A network that **was** asked and failed is an **error**, not a fallback: an answer of "no
  correction" and a network that saw a pair already in occlusion would otherwise be
  indistinguishable. The report then has no `transform` - there is no answer - but keeps
  `alignment`, `picture` and the exchange, with `network.error` saying why in the model's own words
  (`ClientInputError: Expected a 640x640 image`) and `network.response` holding the body as it came.
- `network.degenerate_rotation` is the model's own flag: its raw rotation could not be normalized and
  the identity stands in for it, the translation kept. Not a confidence - the model reports none -
  but an answer to review rather than trust. `confidence` appears only if a network reports one.
- `jaws` — what each jaw was found to be: the direction it faces, where that came from, and the teeth
  the segmentation network found on it. A jaw whose predicted classes disagree with the field it
  arrived in carries a `warning`.
- `picture` — the geometry of the picture the network was shown, so the depth window and the framing
  can be judged from the report without opening the png.
- `unknown_fields` — only when the task.json or the metadata carried a field this task does not read,
  listed per source. Ignored, never an error, and named here so that a misspelled one is not mistaken
  for an applied default.
- `log` — every line the task printed. Without it a failed run leaves the caller with a message and no
  account of how far it got.
- `status` is `"ok"` or `"error"`; on `"error"` an `"error"` field carries the message, and every field
  above is present as far as the task got before failing.

## The pipeline (`runArticulationTask`)

1. Create a `MR::UniqueTemporaryFolder` (auto-deleted).
2. Download both scans, one after the other - `MR::WebRequest` is not safe for two downloads at once.
   Then each jaw on its own, the two in parallel (`prepareJaw`): `loadScan`, settle the occlusal direction
   (given, or `Geometry::estimateOcclusalDirection`), `runOcclusalStage` for the teeth, write its ply
   and bin when they were asked for, and check the predicted classes against the field the scan
   arrived in. Nothing in this step knows about the other
   jaw, and nothing in it knows where the jaw stands - that is the job's business, below.
3. `Articulation::articulate` — and everything from here on is that one call, the same one the
   **Articulation Service** plugin makes, so what is looked at in the viewer is what runs here: the two
   jaw frames, the coarse alignment, the picture, the network and the composed answer. See
   [its README](../Articulation/README.md) for what it does and why in that order.
4. The report. `transform` is `articulate`'s answer, and `alignment` / `network` / `settle` are the
   three parts it was made of.

## Where the code lives

| Piece | File |
|---|---|
| exe entry: read the flag, call the task | `source/DgmlService/DgmlService.cpp` |
| the task: the flow | `source/ArticulationTasks/ArticulationTask.cpp` |
| the job the flow is built on | `source/Articulation/Articulate.cpp` - the same call the plugin makes |
| the task.json | `source/ArticulationTasks/ArticulationTaskConfig.*` |
| its metadata and the fields nobody reads, shared with the segmentation task | `source/Io/TaskMetadata.*` |
| the report and the log inside it | `source/ArticulationTasks/ArticulationReport.*` |
| the ply and the bin of each jaw, shared with the segmentation task | `source/Tasks/TaskOutputs.*` |
| the articulation network | `source/Io/AiArticulation.*` |
| the settling after it | `source/Geometry/Physics/CollisionSimulator.*`, called through `Articulation::settlePair` |
| status json + hook, shared with the segmentation task | `source/Io/ReportDelivery.*` |
| the geometry of the pair | `source/Articulation/*` — see [its README](../Articulation/README.md) |
| the teeth of one jaw | `source/Jobs/Segmentation/OcclusalStage.cpp` |

## What is not here yet

**The network** now exists: ml-ios-articulation `model_v1` (`C:\source\ml-ios-articulation`), a
ResNet34 over the blue and green channels of the picture - the two depths and the two masks derived
from them; the red channel is ignored - trained on the labels this repository writes. Checked against
its code and README on 2026-09-10: the request is the envelope `Io::runArticulationImage` sends; the
png it insists on is the one `PairCanvas` draws (640 x 640, 16 bits, RGB, every depth value on the
level grid `65535 - 32 k`, both channels non-empty); the answer is `prediction.quaternion` (`wxyz`,
`w >= 0`) and `prediction.translation` in millimetres, in the picture's frame; it reports **no
confidence**; and it answers a refused request as an HTTP 200 whose body is
`{"error": {"type", "message"}}`. Sent the data set's own pictures, the running container
reproduces their labels to 0.3 degrees and 0.1-0.3 mm - the same frame, the same convention, not
the inverse. Its README runs the container on port 9000; the service defaults to **9200**, so
`docker run -p 9200:8080`. Still to be measured is how it does on the pictures the *service* draws -
the crowns-against-network question in [Articulation/README.md](../Articulation/README.md) - and the
**Articulation Service** plugin now prints what it said next to what it should have said.

**A 16 bit picture through the Lambda.** The picture is a 16 bit RGB png, because a millimetre of
depth in 256 levels is not what the answer is measured in. MeshLib's own image type is 8 bit RGBA, so
the picture goes to the network as bytes rather than as an `MR::Image` — and the model side reads them:
`model_v1` refuses anything but a 16 bit RGB png.

**Two segmentation calls a task.** The teeth of both jaws come from the occlusal network, one request
each, sent at the same time: on a warm model two run in the time of one (~10 s). On a cold start each
lands in its own container, so that is two model loads, paid for twice, though no longer waited for twice.
