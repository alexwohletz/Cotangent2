// Copyright Gradientspace Corp. All Rights Reserved.

#include "Sam3Cpp.h"

#include "Modules/ModuleManager.h"
#include "Interfaces/IPluginManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformFileManager.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "Misc/Paths.h"

THIRD_PARTY_INCLUDES_START
#include "ggml-backend.h"
THIRD_PARTY_INCLUDES_END

// Fallbacks if Sam3CppLibrary.Build.cs's PublicDefinitions haven't propagated
// yet (stale UBT module cache after first checkout, etc.). Real values come
// from PublicDefinitions in the ThirdParty module — these only kick in when
// the module dependency is in a half-formed state.
#ifndef SAM3_CPP_BACKEND_NAME
#define SAM3_CPP_BACKEND_NAME "Unknown"
#endif
#ifndef SAM3_CPP_HAVE_LIB
#define SAM3_CPP_HAVE_LIB 0
#endif

DEFINE_LOG_CATEGORY_STATIC(LogSam3Cpp, Log, All);

#define LOCTEXT_NAMESPACE "FSam3CppModule"

FSam3CppModule& FSam3CppModule::Get()
{
	return FModuleManager::LoadModuleChecked<FSam3CppModule>(TEXT("Sam3Cpp"));
}

void FSam3CppModule::StartupModule()
{
	LoadNativeLibrary();

#if SAM3_CPP_HAVE_LIB
	const TCHAR* LibStatus = bLibraryLoaded ? TEXT("loaded") : TEXT("FAILED");
#else
	const TCHAR* LibStatus = TEXT("MISSING - run Plugins/GSMLToolkit/_build_sam3cpp/build.bat + install.bat then rebuild");
#endif
	UE_LOG(LogSam3Cpp, Log, TEXT("Sam3Cpp (backend=%s, lib=%s)"),
		ANSI_TO_TCHAR(SAM3_CPP_BACKEND_NAME), LibStatus);

	if (bLibraryLoaded)
	{
#if SAM3_CPP_HAVE_LIB
		// Registry-based device probe. Replaces the old direct call to
		// ggml_backend_cuda_get_device_count(), which doesn't link in
		// GGML_BACKEND_DL=ON builds — the CUDA backend is a CMake MODULE with no
		// import library. The registry exposes the same info uniformly across
		// all backends (CPU + whichever GPU backends were staged + scored > 0).
		const size_t DevCount = ggml_backend_dev_count();
		UE_LOG(LogSam3Cpp, Log, TEXT("Sam3Cpp: ggml registry reports %d device(s)"), (int32)DevCount);
		for (size_t i = 0; i < DevCount; ++i)
		{
			ggml_backend_dev_t Dev = ggml_backend_dev_get(i);
			if (!Dev) continue;
			const char* TypeStr = "?";
			switch (ggml_backend_dev_type(Dev))
			{
				case GGML_BACKEND_DEVICE_TYPE_CPU:   TypeStr = "CPU";   break;
				case GGML_BACKEND_DEVICE_TYPE_GPU:   TypeStr = "GPU";   break;
				case GGML_BACKEND_DEVICE_TYPE_IGPU:  TypeStr = "iGPU";  break;
				case GGML_BACKEND_DEVICE_TYPE_ACCEL: TypeStr = "ACCEL"; break;
			}
			UE_LOG(LogSam3Cpp, Log, TEXT("Sam3Cpp:   device %d: %s [%s] %s"),
				(int32)i, ANSI_TO_TCHAR(TypeStr),
				ANSI_TO_TCHAR(ggml_backend_dev_name(Dev)),
				ANSI_TO_TCHAR(ggml_backend_dev_description(Dev)));
		}
#endif // SAM3_CPP_HAVE_LIB
	}
}

void FSam3CppModule::GetGgmlBackendInfo(TArray<FString>& OutLines)
{
#if SAM3_CPP_HAVE_LIB
	if (ggml_backend_reg_count() == 0)
	{
		OutLines.Add(TEXT("SAM3 backend: ggml not loaded"));
		return;
	}

	// SAM3 loads with use_gpu=true (Sam3CppSubsystem), so it runs on a GPU device whenever the
	// registry has one - i.e. a GPU backend DLL (ggml-cuda / ggml-vulkan) loaded AND found a
	// usable device - otherwise sam3 falls back to CPU. Mirror that selection here to report the
	// backend SAM3 actually uses, rather than just what's compiled in.
	ggml_backend_dev_t Dev = ggml_backend_dev_by_type(GGML_BACKEND_DEVICE_TYPE_GPU);
	if (!Dev)
		Dev = ggml_backend_dev_by_type(GGML_BACKEND_DEVICE_TYPE_IGPU);

	if (!Dev)
	{
		OutLines.Add(TEXT("SAM3 backend: CPU  (no GPU backend loaded)"));
		return;
	}

	// Backend name (CUDA, Vulkan, ...) comes from the device's owning registry entry.
	const char* BackendUtf8 = "GPU";
	if (ggml_backend_reg_t Reg = ggml_backend_dev_backend_reg(Dev))
		BackendUtf8 = ggml_backend_reg_name(Reg);

	const char* DescUtf8 = ggml_backend_dev_description(Dev);
	if (!DescUtf8) DescUtf8 = ggml_backend_dev_name(Dev);

	OutLines.Add(FString::Printf(TEXT("SAM3 backend: %s  (%s)"),
		ANSI_TO_TCHAR(BackendUtf8),
		DescUtf8 ? ANSI_TO_TCHAR(DescUtf8) : TEXT("?")));
#else
	OutLines.Add(TEXT("SAM3 backend: library not built"));
#endif // SAM3_CPP_HAVE_LIB
}

void FSam3CppModule::ShutdownModule()
{
	UnloadNativeLibrary();
}

void FSam3CppModule::LoadNativeLibrary()
{
#if !SAM3_CPP_HAVE_LIB
	// Library not built into this configuration; nothing to load. bLibraryLoaded stays
	// false and the subsystem reports segmentation as unavailable.
	return;
#elif PLATFORM_WINDOWS
	// Dependency chain (see LlamaCpp.cpp::LoadNativeLibrary for the long form):
	// sam3.dll → ggml-base.dll (import-table); ggml-base.dll then loads the
	// backend plugin DLLs (ggml-cpu-*.dll, ggml-cuda.dll) from the directory
	// passed to ggml_backend_load_all_from_path().
	const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("GSMLToolkit"));
	if (!Plugin.IsValid())
	{
		UE_LOG(LogSam3Cpp, Error, TEXT("GSMLToolkit plugin not found"));
		return;
	}

	const FString PluginBase = Plugin->GetBaseDir();
	const FString GgmlDir    = FPaths::Combine(PluginBase, TEXT("Binaries/ThirdParty/GgmlLibrary/Win64"));
	const FString Sam3Dir    = FPaths::Combine(PluginBase, TEXT("Binaries/ThirdParty/Sam3CppLibrary/Win64"));

	IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
	if (!PlatformFile.DirectoryExists(*GgmlDir))
	{
		UE_LOG(LogSam3Cpp, Error,
			TEXT("ggml DLL directory not present: %s. Run Plugins/GSMLToolkit/_build_ggml/build_*.bat + install.bat."),
			*GgmlDir);
		return;
	}
	if (!PlatformFile.DirectoryExists(*Sam3Dir))
	{
		UE_LOG(LogSam3Cpp, Error,
			TEXT("sam3 DLL directory not present: %s. Run Plugins/GSMLToolkit/_build_sam3cpp/build.bat + install.bat."),
			*Sam3Dir);
		return;
	}

	FPlatformProcess::PushDllDirectory(*GgmlDir);
	PushedDllDirs.Add(GgmlDir);
	FPlatformProcess::PushDllDirectory(*Sam3Dir);
	PushedDllDirs.Add(Sam3Dir);

	auto LoadOne = [&](const FString& Dir, const TCHAR* Name) -> void*
	{
		const FString FullPath = FPaths::Combine(Dir, Name);
		if (!PlatformFile.FileExists(*FullPath))
		{
			return nullptr;
		}
		void* Handle = FPlatformProcess::GetDllHandle(*FullPath);
		if (Handle == nullptr)
		{
			UE_LOG(LogSam3Cpp, Error, TEXT("Failed to load %s"), *FullPath);
			return nullptr;
		}
		DllHandles.Add(Handle);
		return Handle;
	};

	if (LoadOne(GgmlDir, TEXT("ggml-base.dll")) == nullptr)
	{
		UE_LOG(LogSam3Cpp, Error, TEXT("ggml-base.dll missing from %s"), *GgmlDir);
		UnloadNativeLibrary();
		return;
	}
	LoadOne(GgmlDir, TEXT("ggml.dll"));  // umbrella loader, optional

	// Discover backend plugins. Gated on registry size so the first runtime
	// module to start populates everyone's shared registry.
	if (ggml_backend_reg_count() == 0)
	{
		const FTCHARToUTF8 GgmlDirUtf8(*GgmlDir);
		ggml_backend_load_all_from_path(GgmlDirUtf8.Get());
		UE_LOG(LogSam3Cpp, Log, TEXT("ggml: loaded %d backend(s) from %s"),
			(int32)ggml_backend_reg_count(), *GgmlDir);
	}

	if (LoadOne(Sam3Dir, TEXT("sam3.dll")) == nullptr)
	{
		UE_LOG(LogSam3Cpp, Error, TEXT("Failed to load sam3.dll from %s"), *Sam3Dir);
		UnloadNativeLibrary();
		return;
	}

	bLibraryLoaded = true;
#else
	UE_LOG(LogSam3Cpp, Warning, TEXT("Sam3Cpp: only Win64 is wired up."));
#endif
}

void FSam3CppModule::UnloadNativeLibrary()
{
	for (int32 i = DllHandles.Num() - 1; i >= 0; --i)
	{
		if (DllHandles[i])
		{
			FPlatformProcess::FreeDllHandle(DllHandles[i]);
		}
	}
	DllHandles.Reset();

#if PLATFORM_WINDOWS
	for (int32 i = PushedDllDirs.Num() - 1; i >= 0; --i)
	{
		FPlatformProcess::PopDllDirectory(*PushedDllDirs[i]);
	}
	PushedDllDirs.Reset();
#endif

	bLibraryLoaded = false;
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FSam3CppModule, Sam3Cpp)
