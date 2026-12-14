#pragma once
#ifdef _WIN32
#ifdef TASKS_EXPORTS
#define TASKS_API __declspec( dllexport )
#else
#define TASKS_API __declspec( dllimport )
#endif
#define TASKS_CLASS
#else
#ifndef EMSCRIPTEN
// to fix undefined reference to `typeinfo/vtable
#define TASKS_API __attribute__( ( visibility( "default" ) ) )
#define TASKS_CLASS __attribute__( ( visibility( "default" ) ) )
#else
#ifdef TASKS_EXPORTS
#define TASKS_API __declspec( dllexport )
#else
#define TASKS_API
#endif
#define TASKS_CLASS
#endif // EMSCRIPTEN
#endif
