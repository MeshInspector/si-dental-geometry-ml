# DgmlService

Headless console tool, the entry point of the production side. Two tasks live in it:

- **segmentation** - download a scan + metadata, segment the teeth, upload a colored mesh. The batch /
  server-side counterpart of the interactive plugin (`MLDataPreparePlugin`, the "Segment active object"
  button), reusing the same geometry code. That is the task this README describes.
- **articulation** - take two jaw scans and answer with the transform that closes their bite. Its own
  task.json and its own report, both described in
  [ArticulationTasks/README.md](../ArticulationTasks/README.md).

## Command line

```
DgmlService -segmentation <path to task.json>    segment one jaw scan
DgmlService -articulation <path to task.json>    close the bite of a pair of scans
DgmlService -task         <path to task.json>    deprecated spelling of -segmentation
```

Exactly one of them. That one flag says both which file to read and which of the two task.json formats
it is in - the format is deliberately **not** a field of the file, so that each task validates its own
fields when it loads them instead of sharing a schema in which everything would have to be optional and
the checks would run halfway through the work.

`-task` is the old spelling of `-segmentation` and still works, with a warning; it goes away once the
callers have moved.

Beyond the flag there is nothing on the command line: one file describes the task. Everything that used
to be a flag is a field of the task.json below.

## task.json

Relative paths (`scan`/`output_ply`/`output_bin`/`output_status`) are resolved against the
task.json's own directory, so a case folder is self-contained; urls and absolute paths are used as-is.
Every url may be an http(s) link (downloaded via GET / uploaded via PUT) or a local file path
(optionally `file://`, copied instead of transferred). Example —
[task.example.json](task.example.json):

```json
{
  "scan": "1_source scan Mandibular.ctm",
  "output_ply": "o.ply",
  "output_bin": "o.bin",
  "output_status": "status.json",
  "occlusalAiUrl": "http://localhost:9002/2015-03-31/functions/function/invocations",
  "cylindricalAiUrl": "http://localhost:9102/2015-03-31/functions/function/invocations",
  "hook": "https://my.service/notify?case=ServiceTestCase-0",
  "hookToken": "my-secret-token",

  "method": "occlusal",
  "caseName": "some-case",
  "jawType": "Lower",
  "occlusal": [0.0, 0.0, 1.0],
  "facial": [0.0, 1.0, 0.0],

  "metadata": { "caseName": "some-case", "method": "cylindrical" }
}
```

- `scan` — **required**. The scan to segment (`stl`/`ply`/`obj`/`ctm`/…).
- `output_ply` — where to upload the resulting colored `.ply`.
- `output_bin` — where to upload the resulting `.bin` (per-face tooth numbers, see below).
- **At least one of `output_ply` / `output_bin` is required**; giving neither is an error.
- `output_status` — where to put the status json — the very same report the hook is sent (see below).
  Defaults to `status.json` next to a local `output_ply`, or, failing that, next to a local
  `output_bin`; with both of them remote there is no obvious folder left and no status json is written.
- `occlusalAiUrl` — occlusal segmentation network endpoint (the height map is POSTed here).
  Default: local endpoint `http://localhost:9002/2015-03-31/functions/function/invocations`.
- `cylindricalAiUrl` — cylindrical segmentation network endpoint (`cylindrical` method only; the
  grayscale unwrap image is POSTed here).
  Default: local endpoint `http://localhost:9102/2015-03-31/functions/function/invocations`.
- `hook` — optional completion webhook (see below).
- `hookToken` — optional webhook authorization, sent in the `X-Authorization` header.
- `method` / `caseName` / `jawType` / `occlusal` / `facial` — the case parameters, all optional, all
  described below.
- `metadata` — optional: an inline object with the same case parameters, the way workflow-jobs-service
  hands over what the client stated at start. Whatever it states overrides the task, field by field. A
  field this task does not read, in the task.json or in the metadata, is ignored and listed in the report
  under `unknown_fields`, so a misspelled one is never mistaken for an applied default.

## The report: status json (`output_status`) and webhook (`hook`)

Once the task ends — after a successful upload *and* after a failure, so the caller never has to wait
out a task that died halfway — the service builds one json report and delivers it twice:

- **to the status file**, written to `output_status` (a local path, or an HTTP **PUT**
  when it is a url). Written first, so that whoever the hook wakes up already finds it in place.
- **to the webhook**, if `hook` is set: an HTTP **POST** with `Content-Type: application/json`. When
  `hookToken` is set it is sent as the bare token in the **`X-Authorization`** header — this is not a
  bearer scheme, so there is no `Bearer ` prefix.

Both are optional and independent; the body is byte-for-byte the same:

```json
{
  "status": "ok",
  "method": "occlusal",
  "fallback": "the cylindrical network gave no regions ...",
  "actions": [ "segment 3 (molar) dropped: its summed normal points against the occlusal direction" ],
  "caseName": "some-case",
  "unknown_fields": { "metadata": [ "postprocces" ] },
  "output_ply": "https://.../o.ply",
  "output_bin": "https://.../o.bin",
  "teeth": [
    { "fdi": 36, "class": "molar", "confidence": 0.97, "faces": 12043, "origin": "both" }
  ]
}
```

- `status` — `"ok"` or `"error"`; on `"error"` an extra `"error"` field carries the message.
- `fallback` — present only when the requested method could not be carried out to the end and a simpler
  answer was reported instead. `cylindrical` does this when its network fails or finds no teeth: the
  task still succeeds, with the occlusal answer as its result (every tooth then has
  `"origin": "occlusal_only"`).
- `actions` — present only when the method did something to the teeth beyond the networks themselves:
  one line per action, in order. Today these are the cuts of the empirical filter of the `cylindrical`
  method (`source/Jobs/Segmentation/EmpiricalFilter.h`: a segment trimmed to one piece, a segment dropped
  for facing away from the occlusal direction or for being too large), so a tooth the network drew that
  is missing from `teeth` is explained here. The same lines are printed to the log.
- `caseName` — from the case parameters, `"Unknown"` when none was given or the task failed before
  reading them.
- `unknown_fields` — present only when the task.json or the metadata carried a field this task does not
  read, listed per source. Such a field is ignored, never an error — a caller ahead of this binary still
  gets its answer — but it is named here so that a misspelled one is not mistaken for an applied default.
- `output_ply` / `output_bin` — the upload targets, present only when they were requested.
- `teeth` — one entry per segmented tooth: the FDI id, the network's `class_name`, its confidence
  and the face count of the grown region. Empty when the task failed before segmenting.
- `origin` — `cylindrical` method only: which network found the tooth — `both`, `occlusal_only`
  (the cylindrical network missed it, so it was taken from the occlusal answer) or `cylindrical_only`
  (the occlusal stage missed it).

Reporting may itself fail — an unwritable status file, an unreachable hook. That fails an otherwise
successful task, but never masks an earlier error: when the task had already failed, the reporting
failure is only logged as a warning and the original error is what gets reported.

## Output files

### `output_ply`

The scan itself, saved with per-face colors (`SaveSettings::primitiveColors`): every face of a
segment gets that segment's mask color from the network, the rest stays gray. Self-contained — it
carries its own geometry.

### `output_bin`

The tooth numbers only, **indexed by face**: one `uint8_t` per face of the loaded scan, in `FaceId`
order, holding the number of the tooth inside its jaw and `0` where there is no tooth. The whole
byte array is then LZMA-compressed (`compressLzma`, an `.xz` stream).

| byte | upper jaw | lower jaw |
|---|---|---|
| `1 … 8` | `18 17 16 15 14 13 12 11` | `38 37 36 35 34 33 32 31` |
| `9 … 16` | `21 22 23 24 25 26 27 28` | `41 42 43 44 45 46 47 48` |
| `0` | no tooth (gum, or a segment left without a number) | |

The consumer is `WebServices::extractBinResult` in SmileInspector
(`source/DataModelUtils/WebServices/SegmentationProcessor.cpp`), which maps the byte to an FDI id
through its own per-jaw table — so the values must stay in `1..16` and must stay one byte wide.
`Base/LzmaCodec.*` is a copy of SmileInspector's `WebServices/LzmaCodec.*`; the two must stay
compatible.

Because this file addresses faces by index, it is only valid while the face order of the uploaded
scan is preserved. The loader is therefore asked for `MeshLoadSettings::skippedFaceCount`, and if it
skipped anything the task **fails** when `output_bin` was requested (with `output_ply` alone it is only a
warning, since the ply carries its own faces).

## Case parameters (task.json and metadata json)

What the task knows about the scan itself. Every one of them is optional, and every one may be stated
**either** directly in the task.json **or** in the metadata json the task refers to — and the metadata
wins over the task, field by field:

```json
{
  "occlusal": [0.0, 0.0, 1.0],
  "facial":   [0.0, 1.0, 0.0],
  "caseName": "some-case",
  "jawType":  "Upper",
  "method":   "cylindrical"
}
```

- `occlusal` — occlusal direction in the scan's **local** coordinates. When it is missing, the direction
  is estimated from the scan itself with `Geometry::estimateOcclusalDirection`
  (`source/Geometry/OcclusalDirection.h`, default parameters) and the task fails only if that estimation
  fails.
- `facial` — up direction of the projected image; a random perpendicular to `occlusal` when omitted.
- `caseName` — for the console log and the `caseName` of the report; `"Unknown"` when omitted.
- `jawType` — `"Upper"` or `"Lower"` (case-insensitive). When omitted, the jaw is recognized from the
  predicted tooth classes (the two incisor classes belong to one jaw each), and a jaw that stays
  unrecognized is numbered as the upper one. Any other spelling fails the task.
- `method` — `occlusal` or `cylindrical`; the `method` of the task.json
  otherwise. An unknown name fails the task.

The metadata is the same set as the caller stated it: workflow-jobs-service hands it over as an object
from the client's start body, inline in the task.json. It is an object and nothing else - there is no
separate metadata file any more, so a task is one file. Whatever it mentions overrides the task, and
what it does not mention is left as the task stated it. The console prints the resolved set
(`Case parameters:`), says when the metadata overrode the method, and lists the fields it ignored
(`ignored = ...`), which the report repeats under `unknown_fields`. The articulation task reads its own
metadata the same way; its fields are its own ([ArticulationTasks/README.md](../ArticulationTasks/README.md)).

## Where the code lives (and why)

The executable does **only argument parsing**: it picks one of the two tasks by the flag and hands
everything else over. The segmentation task lives in the `Tasks` library and the articulation one in
`ArticulationTasks`, the work itself in `Jobs`, and everything either of them touches outside the
process in `Io` - so the same jobs run in the interactive plugins without a line of UI code reaching
the service.
See [the module map](../README.md) for the whole picture.

| Piece | File | Notes |
|---|---|---|
| exe entry: read the flag, call the task | `source/DgmlService/DgmlService.cpp` | the whole command line |
| the task: the flow | `source/Tasks/SegmentationTask.cpp` | exported `TASKS_API Tasks::runSegmentationTask(...)` |
| the task.json | `source/Tasks/TaskConfig.*` | fields, validation, the log of them |
| the case parameters | `source/Tasks/CaseParams.*` | parse / override / print |
| the methods | `source/Tasks/SegmentationMethods.*` | `occlusal`, `cylindrical`; a new method goes here |
| the outputs | `source/Tasks/TaskOutputs.*` | the colored ply and the per-face bin |
| the report | `source/Tasks/TaskReport.*` | the status json and the hook |
| occlusal stage (network 1) | `source/Jobs/Segmentation/OcclusalStage.cpp` | `runOcclusalStage(scan, occlusal, params)` |
| cylindrical stage (network 2) | `source/Jobs/Segmentation/CylindricalStage.cpp` | `runCylindricalStage(...)`, merge included |
| both stages together | `source/Jobs/Segmentation/TwoStageSegmentation.cpp` | `runTwoStageSegmentation(...)`, the fallback policy is a flag |
| the AI networks | `source/Io/AiSegmentation.cpp` | `Io::runOcclusalImage`, `Io::runCylindricalImage` |
| downloads / uploads / hook | `source/Io/FileTransfer.cpp` | http(s) or a local path, same call |
| geometry of the answer | `source/Geometry/MLSegmentation/*` | projection, unwrap, decode, graph-cut growing |
| the answer type, classes, numbering | `source/Geometry/Dental/*` | `SegmentedJaw`, `ToothClass`, FDI notation, arch numbering |
| lzma for the bin result | `source/Utils/LzmaCodec.cpp` | copy of SmileInspector's `WebServices/LzmaCodec` |
| interactive counterpart | `source/DgmlPlugins/*Plugin.cpp` | the same jobs, driven from the viewer |

## Pipeline (`runSegmentationTask`)

1. Create a `MR::UniqueTemporaryFolder` (auto-deleted).
2. `Io::download` fetches `scan` → `scan.<ext>` and `metadata` → `metadata.json` (GET or local copy).
3. `parseMetadataValue` → optional occlusal (+ optional facial), case ids.
4. `loadScan` loads the mesh and reports the faces the loader skipped; without an occlusal direction in
   the metadata, `Geometry::estimateOcclusalDirection` computes one from the loaded mesh.
5. `segment(cfg, mesh, meta, details)` dispatches by method → a `SegmentedJaw` (the teeth, grown over the
   scan, with their classes, FDI numbers and origins); `details` collects the stage timings of the jobs,
   reported as children of the `segmentation` stage.
   - `occlusal`: `runOcclusalStage` — occlusal height map → the network at `occlusalAiUrl` → color
     segments, each linked by mask color to its `class_id`/`class_name`/`confidence` → `growSegments`
     grows the eroded segment cores into whole teeth → `refineBordersByCurvature` snaps their borders
     onto the concave lines around them → arch numbering.
   - `cylindrical`: `runTwoStageSegmentation` — the occlusal stage as above, then `runCylindricalStage`:
     the cylindrical unwrap image → the network at `cylindricalAiUrl` → decode (reinforced by the raw
     occlusal segments) → `refineSegmentBorders` → merge with the occlusal answer (a tooth the cylindrical
     network missed is added from it, a tooth only it found is kept and marked) →
     `refineBordersByCurvature` → arch numbering.
     The grayscale unwrap is sent as is (`invertGrayInput` is off by default). A failed request or an
     empty answer is not an error: the task sets `fallbackToOcclusal`, so the occlusal answer is reported
     instead and `fallback` in the report says so.
   - The teeth and their classes are currently **logged** (`printTeeth`) besides the report.
6. If `output_ply` is set: `toothColors` builds the per-face colors, `output.ply` is saved with
   `SaveSettings::primitiveColors` and uploaded (PUT or local copy).
7. If `output_bin` is set: build the per-face tooth numbers, compress them with `compressLzma` into
   `output.bin` and upload it.
8. Build the json report — on success **and** on failure of any step above — write it to the status
   file (`output_status`, or next to a local output) and, if `hook` is set, POST it there.

Everything returns `MR::Expected<void>`; failures surface as a message + non-zero exit.

## The AI models

`Io::runOcclusalImage` / `Io::runCylindricalImage` POST the PNG (base64 inside JSON) to an AWS Lambda
segmentation model and receive back both the instance-mask PNG and a `prediction.instances[]` array
(per instance: mask `color`, `class_id`, `class_name`, `confidence`) — the latter is what links each
segment to its predicted tooth class. Both networks share this contract. The endpoints come from
`occlusalAiUrl` / `cylindricalAiUrl`; when omitted they default to the local AWS Lambda Runtime
Interface Emulator:

```
http://localhost:9002/2015-03-31/functions/function/invocations   (stage1_occlusal_model_v3)
http://localhost:9102/2015-03-31/functions/function/invocations   (stage2_cylindrical_model_v2)
```

The model repo (with its own README and the exact request/response contract) is at
`C:\source\ml-ios-segmentation`. The server of every method used must be running.

## Adding a new segmentation method

1. Write the work as a job under `source/Jobs/` (or compose the existing ones), returning a
   `SegmentedJaw`.
2. Add a branch for the method name in `segment(...)` of `source/Tasks/SegmentationTask.cpp`.
3. If it needs extra inputs, extend `Metadata` + `parseMetadataValue` (and this README's json section).

## Build / linking notes

- `Utils`, `Geometry`, `Io`, `Jobs` and `Tasks` are **DLLs**. Anything crossing a DLL boundary must be
  exported: `TASKS_API`, `JOBS_API`, `IO_API`, `GEOMETRY_API`, `UTILS_API` (each library's `exports.h`).
- The exe links `Tasks` via `<ProjectReference>` plus the libs in `source/common.props`
  (`MRMesh`, `MRViewer`, …). `MRViewer` is needed for `MR::WebRequest`; its **sync**
  mode (`setAsync(false)`) runs headless — no viewer/GL is initialized.
- Headers are included cross-project as `<Jobs/…>`, `<Io/…>`, `<Geometry/…>`, `<Utils/…>`, resolved
  through `$(SolutionDir)` (= `source/`).
- `common.props` sets **W4 + TreatWarningAsError** — keep new code warning-clean.
- Build order: `Utils` → `Geometry` / `Io` → `Jobs` → `Tasks` / `Articulation` → `ArticulationTasks`
  → `DgmlService`. The plugin projects are **not** part of this chain.
