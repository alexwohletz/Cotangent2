// Copyright Gradientspace Corp. All Rights Reserved.
using System;
using System.IO;
using UnrealBuildTool;

/**
 * sam3.cpp built as a shared library (sam3.dll) against the external ggml
 * provided by the sibling GgmlLibrary module — SAM3_USE_EXTERNAL_GGML=ON +
 * BUILD_SHARED_LIBS=ON in Plugins/GSMLToolkit/_build_sam3cpp/build.bat
 * (requires the rms80/sam3.cpp fork which carries the matching CMake +
 * SAM3_API patch).
 *
 * Only sam3.dll + sam3.lib live here. ggml DLLs + CUDA runtime DLLs come
 * from GgmlLibrary via PublicDependencyModuleNames.
 */
public class Sam3CppLibrary : ModuleRules
{
	// Subdirectory under Binaries/ThirdParty/<Platform> where sam3.dll is staged.
	public const string StagedSubdir = "Sam3CppLibrary";

	public Sam3CppLibrary(ReadOnlyTargetRules Target) : base(Target)
	{
		Type = ModuleType.External;

		PublicSystemIncludePaths.Add(Path.Combine(ModuleDirectory, "include"));

		// sam3.h checks SAM3_SHARED to switch SAM3_API to __declspec(dllimport).
		// Matches the SAM3_SHARED define the build sets PUBLIC on the sam3
		// target via target_compile_definitions.
		PublicDefinitions.Add("SAM3_SHARED=1");

		// Backend is now runtime-discovered via ggml_backend_load_all() in the
		// runtime Sam3Cpp module, but the old SAM3_CPP_BACKEND_NAME log call
		// still expects a compile-time string. "Auto" reflects the new
		// reality (whichever ggml-*.dll plugins are present at load time).
		PublicDefinitions.Add("SAM3_CPP_BACKEND_NAME=\"Auto\"");

		// Toggled by sam3.cpp's runtime module's #if SAM3_CPP_HAVE_LIB blocks
		// (which stubs out sam3 API calls when the prebuilt lib isn't staged
		// yet, so a fresh checkout compiles). We only set this to 1 when
		// sam3.lib is actually present on disk — keeps the half-built-checkout
		// graceful-degradation path intact.
		bool bFoundSam3 = false;

		// ggml dependency: stages ggml-*.dll + cudart/cublas DLLs alongside
		// sam3.dll and gives consumers the ggml include path.
		PublicDependencyModuleNames.Add("GgmlLibrary");

		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			string LibDir = Path.Combine(ModuleDirectory, "lib", "Win64");
			string BinDir = Path.Combine(ModuleDirectory, "bin", "Win64");

			string ImportLib = Path.Combine(LibDir, "sam3.lib");
			if (File.Exists(ImportLib))
			{
				PublicAdditionalLibraries.Add(ImportLib);
				bFoundSam3 = true;
			}
			else
			{
				Console.WriteLine("[Sam3CppLibrary] WARNING: missing import lib " + ImportLib +
					" - run Plugins/GSMLToolkit/_build_sam3cpp/build.bat + install.bat");
			}

			// sam3.dll is delay-loaded (the runtime Sam3Cpp module
			// pre-resolves it via GetDllHandle in StartupModule after
			// pushing the staged DLL dir onto the loader search path).
			string Dll = Path.Combine(BinDir, "sam3.dll");
			if (File.Exists(Dll))
			{
				PublicDelayLoadDLLs.Add("sam3.dll");
				RuntimeDependencies.Add(
					"$(PluginDir)/Binaries/ThirdParty/" + StagedSubdir + "/Win64/sam3.dll",
					Dll);
			}
			else
			{
				Console.WriteLine("[Sam3CppLibrary] WARNING: missing sam3.dll " + Dll +
					" - run Plugins/GSMLToolkit/_build_sam3cpp/build.bat + install.bat");
			}
		}
		else
		{
			Console.WriteLine("[Sam3CppLibrary] WARNING: only Win64 is wired up; current platform: " + Target.Platform);
		}

		// Also require the shared ggml-base.lib. sam3.cpp's device probe and backend
		// loader in Sam3Cpp.cpp call ggml_* directly, so sam3.lib alone isn't enough to
		// link when ggml itself isn't staged (as in a fresh public checkout). Gate on
		// both via the shared GgmlLibrary.HasBinaries probe.
		bool bHaveGgml = GgmlLibrary.HasBinaries(Path.Combine(ModuleDirectory, ".."), Target);
		PublicDefinitions.Add("SAM3_CPP_HAVE_LIB=" + ((bFoundSam3 && bHaveGgml) ? "1" : "0"));
	}
}
