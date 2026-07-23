// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"

/**
 * Runtime wrapper around ggml-org/llama.cpp.
 *
 * The native shared library (llama.dll + ggml*.dll) is loaded lazily on module
 * startup; see StartupModule for the exact load-path. Inference itself lives on
 * ULlamaCppSubsystem (which owns the cached llama_model + llama_context and the
 * worker thread).
 */
class LLAMACPP_API FLlamaCppModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	static FLlamaCppModule& Get();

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
