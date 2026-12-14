#pragma once
#ifdef _WIN32
#ifdef UTILS_EXPORT
#define UTILS_API __declspec( dllexport )
#else
#define UTILS_API __declspec( dllimport )
#endif
#define UTILS_CLASS
#else
#ifndef EMSCRIPTEN
// to fix undefined reference to `typeinfo/vtable
#define UTILS_API __attribute__( ( visibility( "default" ) ) )
#define UTILS_CLASS __attribute__( ( visibility( "default" ) ) )
#else
#ifdef UTILS_EXPORT
#define UTILS_API __declspec( dllexport )
#else
#define UTILS_API
#endif
#define UTILS_CLASS
#endif // EMSCRIPTEN
#endif
