// Copyright Gradientspace Corp. All Rights Reserved.
using System;
using System.IO;
using UnrealBuildTool;

/**
 * llama.cpp built as a shared library (llama.dll) against the external ggml
 * provided by the sibling GgmlLibrary module — LLAMA_USE_SYSTEM_GGML=ON in
 * Plugins/GSMLToolkit/_build_llamacpp/build.bat.
 *
 * Only llama.dll + llama.lib live here; ggml DLLs / headers come from
 * GgmlLibrary via the PublicDependencyModuleNames link below.
 */
public class LlamaCppLibrary : ModuleRules
{
	// Subdirectory under Binaries/ThirdParty/<Platform> where llama.dll is staged.
	public const string StagedSubdir = "LlamaCppLibrary";

	public LlamaCppLibrary(ReadOnlyTargetRules Target) : base(Target)
	{
		Type = ModuleType.External;

		PublicSystemIncludePaths.Add(Path.Combine(ModuleDirectory, "include"));

		// llama.h checks LLAMA_SHARED to switch its LLAMA_API decoration to
		// __declspec(dllimport). Matches GGML_SHARED defined by GgmlLibrary.
		PublicDefinitions.Add("LLAMA_SHARED=1");

		// Propagate the ggml dependency. UE's RuntimeDependencies on
		// GgmlLibrary will stage ggml-*.dll alongside llama.dll, and
		// GgmlLibrary's PublicSystemIncludePaths gives consumers (and llama.h
		// itself, which transitively #includes ggml.h) the right include
		// path.
		PublicDependencyModuleNames.Add("GgmlLibrary");

		// Toggled by LlamaCpp.cpp / LlamaCppSubsystem.cpp's #if LLAMA_CPP_HAVE_LIB blocks,
		// which compile out every llama_*/ggml_* call when it's 0 so a fresh checkout with
		// no prebuilt binaries still links. Set to 1 only when llama.lib is actually on
		// disk (and, below, the shared ggml-base.lib too). Mirrors Sam3CppLibrary.
		bool bFoundLlama = false;

		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			string LibDir = Path.Combine(ModuleDirectory, "lib", "Win64");
			string BinDir = Path.Combine(ModuleDirectory, "bin", "Win64");

			string ImportLib = Path.Combine(LibDir, "llama.lib");
			if (File.Exists(ImportLib))
			{
				PublicAdditionalLibraries.Add(ImportLib);
				bFoundLlama = true;
			}
			else
			{
				Console.WriteLine("[LlamaCppLibrary] WARNING: missing import lib " + ImportLib +
					" - run Plugins/GSMLToolkit/_build_llamacpp/build.bat + install.bat");
			}

			// llama.dll is delay-loaded (the runtime LlamaCpp module
			// pre-resolves it via GetDllHandle in StartupModule after
			// pushing the staged DLL dir onto the loader search path).
			string Dll = Path.Combine(BinDir, "llama.dll");
			if (File.Exists(Dll))
			{
				PublicDelayLoadDLLs.Add("llama.dll");
				RuntimeDependencies.Add(
					"$(PluginDir)/Binaries/ThirdParty/" + StagedSubdir + "/Win64/llama.dll",
					Dll);
			}
			else
			{
				Console.WriteLine("[LlamaCppLibrary] WARNING: missing llama.dll " + Dll +
					" - run Plugins/GSMLToolkit/_build_llamacpp/build.bat + install.bat");
			}
		}
		else
		{
			Console.WriteLine("[LlamaCppLibrary] WARNING: only Win64 is wired up; current platform: " + Target.Platform);
		}

		// Require BOTH llama.lib and the shared ggml-base.lib: LlamaCpp.cpp calls ggml_*
		// directly (backend probe/loader) alongside llama_*, so llama.lib alone can't link
		// without ggml. Gate on both via the shared GgmlLibrary.HasBinaries probe.
		bool bHaveGgml = GgmlLibrary.HasBinaries(Path.Combine(ModuleDirectory, ".."), Target);
		PublicDefinitions.Add("LLAMA_CPP_HAVE_LIB=" + ((bFoundLlama && bHaveGgml) ? "1" : "0"));
	}
}
