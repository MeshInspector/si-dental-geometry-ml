# si-dental-geometry-ml

Dental scan **segmentation and articulation** as a headless service, built on
[MeshLib](https://github.com/MeshInspector/MeshLib).

Given a jaw scan it segments the teeth (numbered in FDI notation) and, given a pair of scans, computes
the transform that closes their bite. The geometry and the two AI networks are driven from one console
executable, `DgmlService`, intended to run server-side (e.g. inside an AWS Lambda container).

## Layout

```
source/
  Utils/              logs, paths, file/json helpers, Timings, the lzma codec of the bin result
  Geometry/           the algorithms: ML segmentation geometry, the tooth domain (SegmentedJaw,
                      ToothClass, FDI notation, arch numbering), physics (rigid body + collision)
  Io/                 everything that leaves the process: the AI networks and the file transfers
  Jobs/               units of work: the occlusal / cylindrical segmentation stages, case loading
  Tasks/              the segmentation task: config, orchestration, report (status json + webhook)
  Articulation/       the articulation geometry pipeline
  ArticulationTasks/  the articulation task
  DgmlService/        the console executable (entry point); see source/DgmlService/README.md
geom-lambda/          Python wrapper that runs DgmlService inside an AWS Lambda container
thirdparty/MeshLib/   MeshLib, as a git submodule
```

Four dependency levels, each allowed to depend only on the levels below it:
`Utils` -> `Geometry` / `Io` -> `Jobs` -> `Tasks` / `Articulation` -> `ArticulationTasks` -> `DgmlService`.

## Build (Linux)

MeshLib is a submodule, so clone recursively:

```bash
git clone --recurse-submodules https://github.com/MeshInspector/si-dental-geometry-ml.git
```

The build has two stages — build MeshLib once, then build this stack against it. CI does exactly this
inside MeshLib's public prebuilt image (`meshlib/meshinspector-ubuntu24`, which ships the compiled
thirdparty libraries); see [.github/workflows/build-ubuntu.yml](.github/workflows/build-ubuntu.yml) for
the reference recipe and [source/DgmlService/README.md](source/DgmlService/README.md) for what the
service does and how to run it.

```bash
# 1) MeshLib (into thirdparty/MeshLib/build/Release/bin)
cmake -S thirdparty/MeshLib -B thirdparty/MeshLib/build/Release -G Ninja -D CMAKE_BUILD_TYPE=Release
cmake --build thirdparty/MeshLib/build/Release --target MRMesh MRViewer MRVoxels MRIOExtras imgui

# 2) the service stack
cmake -S . -B build_linux -G Ninja -D CMAKE_BUILD_TYPE=Release
cmake --build build_linux
```

`scripts/bundle_linux.sh build_linux/bin dist/DgmlService-linux-x64` produces a relocatable,
self-contained bundle.

## Relationship to the desktop tooling

This repository is the service stack only. The interactive desktop application and plugins used to tune
and debug the algorithms live in a separate, private repository that consumes this one as a submodule.

# License

The source code in this repository is licensed under the GNU General Public License v3.0 only (`GPL-3.0-only`). The full text is in [LICENSE](LICENSE).
