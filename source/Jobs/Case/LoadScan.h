#pragma once
#include <Jobs/exports.h>
#include <MRMesh/MRExpected.h>
#include <MRMesh/MRMesh.h>
#include <filesystem>

struct LoadedScan
{
    MR::Mesh mesh;
    // faces the loader dropped. The per-face results (the bin output of the service) address faces by
    // index, so they are only meaningful while this is 0: a single skipped face shifts every number
    // after it on the consumer's side
    int skippedFaceCount = 0;
};

// loads a scan mesh in any supported format, reporting how many faces the loader had to skip
JOBS_API MR::Expected<LoadedScan> loadScan( const std::filesystem::path& file );
