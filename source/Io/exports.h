#pragma once
#ifdef _WIN32
#ifdef IO_EXPORTS
#define IO_API __declspec( dllexport )
#else
#define IO_API __declspec( dllimport )
#endif
#define IO_CLASS
#else
#ifndef EMSCRIPTEN
// to fix undefined reference to `typeinfo/vtable
#define IO_API __attribute__( ( visibility( "default" ) ) )
#define IO_CLASS __attribute__( ( visibility( "default" ) ) )
#else
#ifdef IO_EXPORTS
#define IO_API __declspec( dllexport )
#else
#define IO_API
#endif
#define IO_CLASS
#endif // EMSCRIPTEN
#endif
