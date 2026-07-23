// Copyright Gradientspace Corp. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"

/**
 * Runtime wrapper around the rms80/sam3.cpp fork (a Gradientspace fork of
 * PABannier/sam3.cpp).
 *
 * sam3.dll is loaded dynamically here against the shared ggml-base.dll +
 * backend-plugin DLLs staged by the sibling GgmlLibrary module. The
 * StartupModule pushes BOTH staged dirs onto the loader search path so:
 *   1. Windows can resolve sam3.dll's import-table reference to ggml-base.dll
 *      (which lives in GgmlLibrary/Win64, not Sam3CppLibrary/Win64), and
 *   2. ggml_backend_load_all_from_path() can find the backend plugin DLLs
 *      (ggml-cpu-*.dll, ggml-cuda.dll) by directory enumeration.
 * Inference itself lives on USam3CppSubsystem.
 */
class SAM3CPP_API FSam3CppModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	static FSam3CppModule& Get();

	/** True once sam3.dll + ggml-base.dll have been resolved. */
	bool IsLibraryLoaded() const { return bLibraryLoaded; }

	/**
	 * Append a single line describing the ggml backend SAM3 actually runs on - "CUDA"/"Vulkan"
	 * (+ GPU device name) when a GPU backend DLL loaded and found a usable device, or "CPU"
	 * when SAM3 falls back. Mirrors sam3's use_gpu=true device selection against the shared
	 * ggml registry. Safe to call from any module that depends on Sam3Cpp.
	 */
	static void GetGgmlBackendInfo(TArray<FString>& OutLines);

private:
	void LoadNativeLibrary();
	void UnloadNativeLibrary();

	/** DLL handles in load order (loaded first, freed last in reverse). */
	TArray<void*> DllHandles;
	/** DLL search-path entries pushed in StartupModule; popped in LIFO order in ShutdownModule. */
	TArray<FString> PushedDllDirs;
	bool bLibraryLoaded = false;
};
