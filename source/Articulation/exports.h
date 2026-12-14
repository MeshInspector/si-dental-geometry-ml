#pragma once
#ifdef _WIN32
#ifdef ARTICULATION_EXPORTS
#define ARTICULATION_API __declspec( dllexport )
#else
#define ARTICULATION_API __declspec( dllimport )
#endif
#define ARTICULATION_CLASS
#else
#ifndef EMSCRIPTEN
// to fix undefined reference to `typeinfo/vtable
#define ARTICULATION_API __attribute__( ( visibility( "default" ) ) )
#define ARTICULATION_CLASS __attribute__( ( visibility( "default" ) ) )
#else
#ifdef ARTICULATION_EXPORTS
#define ARTICULATION_API __declspec( dllexport )
#else
#define ARTICULATION_API
#endif
#define ARTICULATION_CLASS
#endif // EMSCRIPTEN
#endif
