// Copyright Gradientspace Corp. All Rights Reserved.
using System;
using System.IO;
using UnrealBuildTool;

/**
 * stable-diffusion.cpp built as a shared library (stable-diffusion.dll)
 * against the external ggml provided by the sibling GgmlLibrary module —
 * SD_BUILD_SHARED_LIBS=ON + SD_USE_SYSTEM_GGML=ON in
 * Plugins/GSMLToolkit/_build_stablediffusioncpp/build.bat.
 *
 * Pre-consolidation, this dll embedded ggml privately. Migrating it to
 * external ggml removes the duplicate ggml copy and lets sd share GPU
 * state (backend allocator, etc.) with the other two consumers.
 */
public class StableDiffusionCppLibrary : ModuleRules
{
	// Subdirectory under Binaries/ThirdParty/<Platform> where stable-diffusion.dll is staged.
	public const string StagedSubdir = "StableDiffusionCppLibrary";

	public StableDiffusionCppLibrary(ReadOnlyTargetRules Target) : base(Target)
	{
		Type = ModuleType.External;

		PublicSystemIncludePaths.Add(Path.Combine(ModuleDirectory, "include"));

		// stable-diffusion.h's SD_API expands to __declspec(dllimport) when
		// SD_BUILD_SHARED_LIB is defined on the consumer side.
		PublicDefinitions.Add("SD_BUILD_SHARED_LIB=1");

		// Backend is now runtime-discovered via ggml_backend_load_all() (no
		// compile-time CUDA/Vulkan toggle anymore), but the old log message
		// still expects a compile-time backend name string.
		PublicDefinitions.Add("STABLE_DIFFUSION_CPP_BACKEND_NAME=\"Auto\"");

		// ggml dependency: stages ggml-*.dll + cudart/cublas DLLs alongside
		// stable-diffusion.dll and gives consumers the ggml include path
		// (stable-diffusion.h doesn't include ggml.h directly, but the dep
		// also drives runtime DLL staging).
		PublicDependencyModuleNames.Add("GgmlLibrary");

		// Toggled by StableDiffusionCpp.cpp / StableDiffusionCppSubsystem.cpp's
		// #if SD_CPP_HAVE_LIB blocks, which compile out every sd_*/ggml_* call when it's 0
		// so a fresh checkout with no prebuilt binaries still links. Set to 1 only when
		// stable-diffusion.lib is on disk (and, below, the shared ggml-base.lib too).
		bool bFoundSD = false;

		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			string LibDir = Path.Combine(ModuleDirectory, "lib", "Win64");
			string BinDir = Path.Combine(ModuleDirectory, "bin", "Win64");

			string ImportLib = Path.Combine(LibDir, "stable-diffusion.lib");
			if (File.Exists(ImportLib))
			{
				PublicAdditionalLibraries.Add(ImportLib);
				bFoundSD = true;
			}
			else
			{
				Console.WriteLine("[StableDiffusionCppLibrary] WARNING: missing import lib " + ImportLib +
					" - run Plugins/GSMLToolkit/_build_stablediffusioncpp/build.bat + install.bat");
			}

			// stable-diffusion.dll is delay-loaded (the runtime
			// StableDiffusionCpp module pre-resolves it via GetDllHandle in
			// StartupModule after pushing the staged DLL dir onto the loader
			// search path).
			string Dll = Path.Combine(BinDir, "stable-diffusion.dll");
			if (File.Exists(Dll))
			{
				PublicDelayLoadDLLs.Add("stable-diffusion.dll");
				RuntimeDependencies.Add(
					"$(PluginDir)/Binaries/ThirdParty/" + StagedSubdir + "/Win64/stable-diffusion.dll",
					Dll);
			}
			else
			{
				Console.WriteLine("[StableDiffusionCppLibrary] WARNING: missing stable-diffusion.dll " + Dll +
					" - run Plugins/GSMLToolkit/_build_stablediffusioncpp/build.bat + install.bat");
			}
		}
		else
		{
			Console.WriteLine("[StableDiffusionCppLibrary] WARNING: only Win64 is wired up; current platform: " + Target.Platform);
		}

		// Require BOTH stable-diffusion.lib and the shared ggml-base.lib: StableDiffusionCpp.cpp
		// calls ggml_* directly (backend probe/loader) alongside sd_*, so the wrapper lib alone
		// can't link without ggml. Gate on both via the shared GgmlLibrary.HasBinaries probe.
		bool bHaveGgml = GgmlLibrary.HasBinaries(Path.Combine(ModuleDirectory, ".."), Target);
		PublicDefinitions.Add("SD_CPP_HAVE_LIB=" + ((bFoundSD && bHaveGgml) ? "1" : "0"));
	}
}
