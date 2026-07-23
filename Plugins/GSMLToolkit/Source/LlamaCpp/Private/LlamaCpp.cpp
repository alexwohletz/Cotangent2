// Copyright Gradientspace Corp. All Rights Reserved.

#include "LlamaCpp.h"

#include "Modules/ModuleManager.h"
#include "Interfaces/IPluginManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformFileManager.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "Misc/Paths.h"

THIRD_PARTY_INCLUDES_START
#include "llama.h"
#include "ggml.h"
#include "ggml-backend.h"
THIRD_PARTY_INCLUDES_END

// Set by LlamaCppLibrary.Build.cs: 1 only when llama.lib AND the shared ggml-base.lib
// are both staged. When 0 (fresh checkout with no prebuilt binaries) every llama_*/ggml_*
// call below is compiled out so the module links; the runtime then reports the library as
// unavailable and all generation requests fail gracefully. Fallback here covers a stale
// UBT cache where the define hasn't propagated yet. Mirrors SAM3_CPP_HAVE_LIB.
#ifndef LLAMA_CPP_HAVE_LIB
#define LLAMA_CPP_HAVE_LIB 0
#endif

DEFINE_LOG_CATEGORY_STATIC(LogLlamaCpp, Log, All);

// Shared-ggml log channel. llama_log_set() installs a single global callback
// that ggml-base.dll routes ALL of its messages through — sam3, stable-
// diffusion, and llama itself. Tagging that callback with LogLlamaCpp would
// misattribute every sam3/sd ggml diagnostic; route them to LogGgml instead.
// LogLlamaCpp is kept for this module's own status messages (DLL loading,
// llama backend init, etc.). The original ggml function name is preserved in
// the message body (e.g. "ggml_cuda_graph_evaluate_and_capture: ..."), so the
// originating subsystem is still visible per-line.
DEFINE_LOG_CATEGORY_STATIC(LogGgml, Log, All);

#define LOCTEXT_NAMESPACE "FLlamaCppModule"

#if LLAMA_CPP_HAVE_LIB
namespace
{
	void LlamaLogCallback(ggml_log_level Level, const char* Text, void* /*Data*/)
	{
		if (Text == nullptr) return;
		FString Msg = FString(ANSI_TO_TCHAR(Text)).TrimStartAndEnd();
		if (Msg.IsEmpty()) return;
		// llama.cpp streams a progress dot per chunk during model load / KV warmup,
		// each arriving as its own log call. Suppress messages that are nothing but
		// dots so they don't drown out the rest of the log.
		bool bDotsOnly = true;
		for (TCHAR C : Msg) {
			if (C != TEXT('.')) { bDotsOnly = false; break; }
		}
		if (bDotsOnly) return;
		switch (Level)
		{
			case GGML_LOG_LEVEL_DEBUG: UE_LOG(LogGgml, Verbose, TEXT("%s"), *Msg); break;
			case GGML_LOG_LEVEL_INFO:  UE_LOG(LogGgml, Log,     TEXT("%s"), *Msg); break;
			case GGML_LOG_LEVEL_WARN:  UE_LOG(LogGgml, Warning, TEXT("%s"), *Msg); break;
			case GGML_LOG_LEVEL_ERROR: UE_LOG(LogGgml, Error,   TEXT("%s"), *Msg); break;
			default:                   UE_LOG(LogGgml, Log,     TEXT("%s"), *Msg); break;
		}
	}
}
#endif // LLAMA_CPP_HAVE_LIB

FLlamaCppModule& FLlamaCppModule::Get()
{
	return FModuleManager::LoadModuleChecked<FLlamaCppModule>(TEXT("LlamaCpp"));
}

void FLlamaCppModule::StartupModule()
{
	LoadNativeLibrary();

	if (bLibraryLoaded)
	{
#if LLAMA_CPP_HAVE_LIB
		llama_log_set(&LlamaLogCallback, nullptr);
		// llama_backend_init() initializes f16 tables and calls
		// ggml_backend_load_all() only if no backends are registered yet —
		// we already loaded them from the GgmlLibrary dir in LoadNativeLibrary,
		// so the internal load is a no-op.
		llama_backend_init();
		UE_LOG(LogLlamaCpp, Log, TEXT("llama.cpp loaded (max_devices=%d, ggml backends=%d)"),
			(int32)llama_max_devices(), (int32)ggml_backend_reg_count());
#endif
	}
#if !LLAMA_CPP_HAVE_LIB
	UE_LOG(LogLlamaCpp, Warning,
		TEXT("LlamaCpp library not built - text generation disabled. Run "
		     "Plugins/GSMLToolkit/_build_ggml + _build_llamacpp build.bat + install.bat, "
		     "then rebuild."));
#endif
}

void FLlamaCppModule::ShutdownModule()
{
	if (bLibraryLoaded)
	{
#if LLAMA_CPP_HAVE_LIB
		llama_backend_free();
#endif
	}
	UnloadNativeLibrary();
}

void FLlamaCppModule::LoadNativeLibrary()
{
#if !LLAMA_CPP_HAVE_LIB
	// Library not built into this configuration; nothing to load. bLibraryLoaded stays
	// false and the subsystem reports generation as unavailable.
	return;
#elif PLATFORM_WINDOWS
	// Dependency chain at load time:
	//   llama.dll → ggml-base.dll (import-table, resolved by Windows DLL loader)
	//   ggml-base.dll → ggml-cpu-*.dll / ggml-cuda.dll (loaded by ggml's own
	//                   ggml_backend_load_all_from_path() via directory scan)
	//
	// llama.dll lives in LlamaCppLibrary/Win64; ggml-base.dll + the backend
	// plugins live in GgmlLibrary/Win64. We push both dirs so the OS DLL search
	// path can resolve the transitive import, then explicitly point ggml at
	// GgmlLibrary/Win64 for its directory-enumerated plugin loading.
	const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("GSMLToolkit"));
	if (!Plugin.IsValid())
	{
		UE_LOG(LogLlamaCpp, Error, TEXT("GSMLToolkit plugin not found"));
		return;
	}

	const FString PluginBase = Plugin->GetBaseDir();
	const FString GgmlDir    = FPaths::Combine(PluginBase, TEXT("Binaries/ThirdParty/GgmlLibrary/Win64"));
	const FString LlamaDir   = FPaths::Combine(PluginBase, TEXT("Binaries/ThirdParty/LlamaCppLibrary/Win64"));

	IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
	if (!PlatformFile.DirectoryExists(*GgmlDir))
	{
		UE_LOG(LogLlamaCpp, Error,
			TEXT("ggml DLL directory not present: %s. Run Plugins/GSMLToolkit/_build_ggml/build_*.bat + install.bat."),
			*GgmlDir);
		return;
	}
	if (!PlatformFile.DirectoryExists(*LlamaDir))
	{
		UE_LOG(LogLlamaCpp, Error,
			TEXT("llama DLL directory not present: %s. Run Plugins/GSMLToolkit/_build_llamacpp/build.bat + install.bat."),
			*LlamaDir);
		return;
	}

	// Push search dirs for the lifetime of the module — ggml may LoadLibrary
	// more backend plugins lazily (first GPU init, etc.).
	FPlatformProcess::PushDllDirectory(*GgmlDir);
	PushedDllDirs.Add(GgmlDir);
	FPlatformProcess::PushDllDirectory(*LlamaDir);
	PushedDllDirs.Add(LlamaDir);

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
			UE_LOG(LogLlamaCpp, Error, TEXT("Failed to load %s"), *FullPath);
			return nullptr;
		}
		DllHandles.Add(Handle);
		return Handle;
	};

	// Pin ggml-base.dll into the process. Also forces resolution of the
	// delay-loaded import (GgmlLibrary marks ggml-base.dll PublicDelayLoadDLL),
	// so subsequent ggml_backend_* calls in this TU don't have to trigger it.
	if (LoadOne(GgmlDir, TEXT("ggml-base.dll")) == nullptr)
	{
		UE_LOG(LogLlamaCpp, Error, TEXT("ggml-base.dll missing from %s"), *GgmlDir);
		UnloadNativeLibrary();
		return;
	}
	LoadOne(GgmlDir, TEXT("ggml.dll"));  // umbrella loader, optional

	// Discover backend plugins from the staged dir. Gated on registry size
	// so cross-module init order is irrelevant — first runtime module to
	// start does the work, others see reg_count > 0 and skip.
	if (ggml_backend_reg_count() == 0)
	{
		const FTCHARToUTF8 GgmlDirUtf8(*GgmlDir);
		ggml_backend_load_all_from_path(GgmlDirUtf8.Get());
		UE_LOG(LogLlamaCpp, Log, TEXT("ggml: loaded %d backend(s) from %s"),
			(int32)ggml_backend_reg_count(), *GgmlDir);
	}

	if (LoadOne(LlamaDir, TEXT("llama.dll")) == nullptr)
	{
		UE_LOG(LogLlamaCpp, Error, TEXT("Failed to load llama.dll from %s"), *LlamaDir);
		UnloadNativeLibrary();
		return;
	}

	bLibraryLoaded = true;
#else
	UE_LOG(LogLlamaCpp, Warning, TEXT("LlamaCpp: only Win64 is wired up."));
#endif
}

void FLlamaCppModule::UnloadNativeLibrary()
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
	// Pop in LIFO order to keep the search-path stack balanced for whatever
	// pushed before us.
	for (int32 i = PushedDllDirs.Num() - 1; i >= 0; --i)
	{
		FPlatformProcess::PopDllDirectory(*PushedDllDirs[i]);
	}
	PushedDllDirs.Reset();
#endif

	bLibraryLoaded = false;
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FLlamaCppModule, LlamaCpp)
