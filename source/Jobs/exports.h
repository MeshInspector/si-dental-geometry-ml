#pragma once
#ifdef _WIN32
#ifdef JOBS_EXPORTS
#define JOBS_API __declspec( dllexport )
#else
#define JOBS_API __declspec( dllimport )
#endif
#define JOBS_CLASS
#else
#ifndef EMSCRIPTEN
// to fix undefined reference to `typeinfo/vtable
#define JOBS_API __attribute__( ( visibility( "default" ) ) )
#define JOBS_CLASS __attribute__( ( visibility( "default" ) ) )
#else
#ifdef JOBS_EXPORTS
#define JOBS_API __declspec( dllexport )
#else
#define JOBS_API
#endif
#define JOBS_CLASS
#endif // EMSCRIPTEN
#endif
