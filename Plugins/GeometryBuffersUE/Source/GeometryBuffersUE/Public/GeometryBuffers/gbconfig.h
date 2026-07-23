#pragma once

#ifdef GS_EMBEDDED_UE_BUILD

#include "HAL/Platform.h"

#define GEOMETRYBUFFERS_API GEOMETRYBUFFERSUE_API

#else   // ! GS_EMBEDDED_UE_BUILD

#ifdef GEOMETRYBUFFERS_EXPORT
#define GEOMETRYBUFFERS_API __declspec(dllexport)
#else
#define GEOMETRYBUFFERS_API __declspec(dllimport)
#endif

#endif