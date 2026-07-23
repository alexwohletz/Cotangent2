// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"

/**
 * Runtime wrapper around leejet/stable-diffusion.cpp.
 *
 * The native shared library (stable-diffusion.dll + ggml backend DLLs) is loaded
 * lazily on module startup; see StartupModule for the exact load-path. Generation
 * itself lives on UStableDiffusionCppSubsystem (which owns the cached sd_ctx_t and
 * the worker thread).
 */
class STABLEDIFFUSIONCPP_API FStableDiffusionCppModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	static FStableDiffusionCppModule& Get();

	/** True once the native shared library has been successfully resolved. */
	bool IsLibraryLoaded() const { return bLibraryLoaded; }

private:
	void LoadNativeLibrary();
	void UnloadNativeLibrary();

	/** DLL handles in load order (loaded first, freed last in reverse). */
	TArray<void*> DllHandles;
	/** DLL search-path entries pushed in StartupModule; popped in LIFO order in ShutdownModule. */
	TArray<FString> PushedDllDirs;
	bool bLibraryLoaded = false;
};
