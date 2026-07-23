// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "RuntimePlatform/GSRuntimePlatformAPI.h"

#if PLATFORM_WINDOWS
#include "GSRuntimePlatformAPI_Win64.h"
#else
#error("GSRuntimePlatformAPI: Current Platform is not supported yet!")
#endif

