#pragma once
#ifdef _WIN32
#ifdef ARTICULATION_TASKS_EXPORTS
#define ARTICULATION_TASKS_API __declspec( dllexport )
#else
#define ARTICULATION_TASKS_API __declspec( dllimport )
#endif
#define ARTICULATION_TASKS_CLASS
#else
#ifndef EMSCRIPTEN
// to fix undefined reference to `typeinfo/vtable
#define ARTICULATION_TASKS_API __attribute__( ( visibility( "default" ) ) )
#define ARTICULATION_TASKS_CLASS __attribute__( ( visibility( "default" ) ) )
#else
#ifdef ARTICULATION_TASKS_EXPORTS
#define ARTICULATION_TASKS_API __declspec( dllexport )
#else
#define ARTICULATION_TASKS_API
#endif
#define ARTICULATION_TASKS_CLASS
#endif // EMSCRIPTEN
#endif
