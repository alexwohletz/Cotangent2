// Copyright Gradientspace Corp. All Rights Reserved.

#include "StableDiffusionCpp.h"

#include "Modules/ModuleManager.h"
#include "Interfaces/IPluginManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformFileManager.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "Misc/Paths.h"

THIRD_PARTY_INCLUDES_START
#include "stable-diffusion.h"
#include "ggml-backend.h"
THIRD_PARTY_INCLUDES_END

// Set by StableDiffusionCppLibrary.Build.cs: 1 only when stable-diffusion.lib AND the
// shared ggml-base.lib are both staged. When 0 (fresh checkout with no prebuilt binaries)
// every sd_*/ggml_* call below is compiled out so the module links; the runtime then
// reports the library as unavailable and all generation requests fail gracefully. Fallback
// covers a stale UBT cache where the define hasn't propagated yet. Mirrors SAM3_CPP_HAVE_LIB.
#ifndef SD_CPP_HAVE_LIB
#define SD_CPP_HAVE_LIB 0
#endif

DEFINE_LOG_CATEGORY_STATIC(LogStableDiffusionCpp, Log, All);

#define LOCTEXT_NAMESPACE "FStableDiffusionCppModule"

#if SD_CPP_HAVE_LIB
namespace
{
	void SDLogCallback(sd_log_level_t Level, const char* Text, void* /*Data*/)
	{
		if (Text == nullptr) return;
		FString Msg = FString(ANSI_TO_TCHAR(Text)).TrimEnd();
		switch (Level)
		{
			case SD_LOG_DEBUG: UE_LOG(LogStableDiffusionCpp, Verbose, TEXT("%s"), *Msg); break;
			case SD_LOG_INFO:  UE_LOG(LogStableDiffusionCpp, Log,     TEXT("%s"), *Msg); break;
			case SD_LOG_WARN:  UE_LOG(LogStableDiffusionCpp, Warning, TEXT("%s"), *Msg); break;
			case SD_LOG_ERROR: UE_LOG(LogStableDiffusionCpp, Error,   TEXT("%s"), *Msg); break;
			default:           UE_LOG(LogStableDiffusionCpp, Log,     TEXT("%s"), *Msg); break;
		}
	}
}
#endif // SD_CPP_HAVE_LIB

FStableDiffusionCppModule& FStableDiffusionCppModule::Get()
{
	return FModuleManager::LoadModuleChecked<FStableDiffusionCppModule>(TEXT("StableDiffusionCpp"));
}

void FStableDiffusionCppModule::StartupModule()
{
	LoadNativeLibrary();

	if (bLibraryLoaded)
	{
#if SD_CPP_HAVE_LIB
		sd_set_log_callback(&SDLogCallback, nullptr);
		UE_LOG(LogStableDiffusionCpp, Log,
			TEXT("stable-diffusion.cpp loaded (backend=%s, version=%s, ggml backends=%d)"),
			ANSI_TO_TCHAR(STABLE_DIFFUSION_CPP_BACKEND_NAME), ANSI_TO_TCHAR(sd_version()),
			(int32)ggml_backend_reg_count());
#endif
	}
#if !SD_CPP_HAVE_LIB
	UE_LOG(LogStableDiffusionCpp, Warning,
		TEXT("StableDiffusionCpp library not built - image generation disabled. Run "
		     "Plugins/GSMLToolkit/_build_ggml + _build_stablediffusioncpp build.bat + "
		     "install.bat, then rebuild."));
#endif
}

void FStableDiffusionCppModule::ShutdownModule()
{
	UnloadNativeLibrary();
}

void FStableDiffusionCppModule::LoadNativeLibrary()
{
#if !SD_CPP_HAVE_LIB
	// Library not built into this configuration; nothing to load. bLibraryLoaded stays
	// false and the subsystem reports generation as unavailable.
	return;
#elif PLATFORM_WINDOWS
	// Dependency chain (see LlamaCpp.cpp::LoadNativeLibrary for the long form):
	// stable-diffusion.dll → ggml-base.dll (import-table); ggml-base.dll loads
	// the backend plugin DLLs (ggml-cpu-*.dll, ggml-cuda.dll) from the directory
	// passed to ggml_backend_load_all_from_path().
	const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("GSMLToolkit"));
	if (!Plugin.IsValid())
	{
		UE_LOG(LogStableDiffusionCpp, Error, TEXT("GSMLToolkit plugin not found"));
		return;
	}

	const FString PluginBase = Plugin->GetBaseDir();
	const FString GgmlDir    = FPaths::Combine(PluginBase, TEXT("Binaries/ThirdParty/GgmlLibrary/Win64"));
	const FString SDDir      = FPaths::Combine(PluginBase, TEXT("Binaries/ThirdParty/StableDiffusionCppLibrary/Win64"));

	IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
	if (!PlatformFile.DirectoryExists(*GgmlDir))
	{
		UE_LOG(LogStableDiffusionCpp, Error,
			TEXT("ggml DLL directory not present: %s. Run Plugins/GSMLToolkit/_build_ggml/build_*.bat + install.bat."),
			*GgmlDir);
		return;
	}
	if (!PlatformFile.DirectoryExists(*SDDir))
	{
		UE_LOG(LogStableDiffusionCpp, Error,
			TEXT("stable-diffusion DLL directory not present: %s. Run Plugins/GSMLToolkit/_build_stablediffusioncpp/build.bat + install.bat."),
			*SDDir);
		return;
	}

	FPlatformProcess::PushDllDirectory(*GgmlDir);
	PushedDllDirs.Add(GgmlDir);
	FPlatformProcess::PushDllDirectory(*SDDir);
	PushedDllDirs.Add(SDDir);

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
			UE_LOG(LogStableDiffusionCpp, Error, TEXT("Failed to load %s"), *FullPath);
			return nullptr;
		}
		DllHandles.Add(Handle);
		return Handle;
	};

	if (LoadOne(GgmlDir, TEXT("ggml-base.dll")) == nullptr)
	{
		UE_LOG(LogStableDiffusionCpp, Error, TEXT("ggml-base.dll missing from %s"), *GgmlDir);
		UnloadNativeLibrary();
		return;
	}
	LoadOne(GgmlDir, TEXT("ggml.dll"));  // umbrella loader, optional

	// Discover backend plugins from the staged dir. Gated on registry size so
	// only the first runtime module to start does the work.
	if (ggml_backend_reg_count() == 0)
	{
		const FTCHARToUTF8 GgmlDirUtf8(*GgmlDir);
		ggml_backend_load_all_from_path(GgmlDirUtf8.Get());
		UE_LOG(LogStableDiffusionCpp, Log, TEXT("ggml: loaded %d backend(s) from %s"),
			(int32)ggml_backend_reg_count(), *GgmlDir);
	}

	if (LoadOne(SDDir, TEXT("stable-diffusion.dll")) == nullptr)
	{
		UE_LOG(LogStableDiffusionCpp, Error, TEXT("Failed to load stable-diffusion.dll from %s"), *SDDir);
		UnloadNativeLibrary();
		return;
	}

	bLibraryLoaded = true;
#else
	UE_LOG(LogStableDiffusionCpp, Warning, TEXT("StableDiffusionCpp: only Win64 is wired up."));
#endif
}

void FStableDiffusionCppModule::UnloadNativeLibrary()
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

IMPLEMENT_MODULE(FStableDiffusionCppModule, StableDiffusionCpp)
