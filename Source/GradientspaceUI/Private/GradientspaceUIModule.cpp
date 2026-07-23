// Copyright Gradientspace Corp. All Rights Reserved.
#include "GradientspaceUIModule.h"

#ifdef WITH_ENGINE

#include "Interfaces/IPluginManager.h"
#include "Misc/Paths.h"
#include "HAL/PlatformProcess.h"

#define LOCTEXT_NAMESPACE "FGradientspaceUIModule"


void FGradientspaceUIModule::StartupModule()
{
#ifndef GSUI_EMBEDDED_UE_BUILD
	FString BaseDir = IPluginManager::Get().FindPlugin("GradientspaceUEToolbox")->GetBaseDir();
#ifdef GSUI_USING_DEBUG
	FString DLLPath = FPaths::Combine(*BaseDir, "gradientspace_distrib/Win64/Debug/gradientspace_ui.dll");
#else
	FString DLLPath = FPaths::Combine(*BaseDir, "gradientspace_distrib/Win64/Release/gradientspace_ui.dll");
#endif
	if (FPaths::FileExists(*DLLPath))
		PrecompiledDLLHandle = FPlatformProcess::GetDllHandle(*DLLPath);
	else
		UE_LOG(LogTemp, Error, TEXT("Could not find GradientspaceUI DLL at %s"), *DLLPath);
#endif
}

void FGradientspaceUIModule::ShutdownModule()
{
	if (PrecompiledDLLHandle != nullptr)
		FPlatformProcess::FreeDllHandle(PrecompiledDLLHandle);
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FGradientspaceUIModule, GradientspaceUI)

#endif
