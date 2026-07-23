// Copyright Gradientspace Corp. All Rights Reserved.
using System;
using System.IO;
using UnrealBuildTool;

/**
 * Shared ggml backend, consumed by LlamaCppLibrary / Sam3CppLibrary /
 * StableDiffusionCppLibrary in the same plugin.
 *
 * ggml is built as DLLs by ../../_build_ggml (BUILD_SHARED_LIBS=ON,
 * GGML_BACKEND_DL=ON) and staged into bin/Win64 + lib/Win64 + include/.
 * BACKEND_DL means only ggml-base.lib is link-time; the backend plugin
 * DLLs (ggml-cpu.dll, ggml-cuda.dll, ggml-vulkan.dll) are loaded at
 * runtime by ggml_backend_load_all() from the same directory as
 * ggml-base.dll.
 *
 * Other Library modules in this plugin add this as a public dependency so
 * the ggml DLLs get staged into Binaries/ThirdParty alongside their own
 * llama.dll / sam3.dll / stable-diffusion.dll — one ggml-base.dll shared
 * by all consumers, eliminating the duplicate-static-ggml hazard the
 * pre-consolidation layout had.
 */
public class GgmlLibrary : ModuleRules
{
	// Subdirectory under Binaries/ThirdParty/<Platform> where ggml DLLs are
	// staged. Kept distinct from the per-library subdirs (LlamaCppLibrary,
	// Sam3CppLibrary, ...) so the ggml install is visibly a separate
	// concern from each consumer's wrapper DLL.
	public const string StagedSubdir = "GgmlLibrary";

	// Link-time presence check for the shared ggml import library (ggml-base.lib).
	// The three consumer wrappers (LlamaCppLibrary / Sam3CppLibrary /
	// StableDiffusionCppLibrary) AND this into their own <X>_CPP_HAVE_LIB define:
	// even with a wrapper's own .lib staged, its ggml_* calls won't link unless
	// ggml-base.lib is here too. Single source of truth so the three can't disagree
	// about whether ggml is available. PluginSourceDir is the plugin's Source/ dir;
	// consumers pass Path.Combine(ModuleDirectory, "..").
	public static bool HasBinaries(string PluginSourceDir, ReadOnlyTargetRules Target)
	{
		if (Target.Platform != UnrealTargetPlatform.Win64)
			return false;
		string LibPath = Path.GetFullPath(
			Path.Combine(PluginSourceDir, "GgmlLibrary", "lib", "Win64", "ggml-base.lib"));
		return File.Exists(LibPath);
	}

	public GgmlLibrary(ReadOnlyTargetRules Target) : base(Target)
	{
		Type = ModuleType.External;

		PublicSystemIncludePaths.Add(Path.Combine(ModuleDirectory, "include"));

		// Headers don't reference dllimport explicitly (ggml.h's GGML_API
		// expands to __declspec(dllimport) only when GGML_SHARED is defined
		// on the consumer side). Tell the consumers we're linking shared.
		PublicDefinitions.Add("GGML_SHARED=1");

		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			string LibDir = Path.Combine(ModuleDirectory, "lib", "Win64");
			string BinDir = Path.Combine(ModuleDirectory, "bin", "Win64");

			// Link-time: only ggml-base.lib (and the friendly umbrella
			// ggml.lib if cmake emitted it). Backend plugin DLLs aren't
			// link-time deps — they're loaded by ggml_backend_load_all().
			// Glob to tolerate upstream renames; in practice this finds
			// ggml-base.lib + ggml.lib + the backend import libs (which
			// the linker can keep, harmless, since nothing references
			// them).
			string[] Libs = Directory.Exists(LibDir)
				? Directory.GetFiles(LibDir, "*.lib")
				: Array.Empty<string>();
			foreach (string LibPath in Libs)
			{
				PublicAdditionalLibraries.Add(LibPath);
			}
			if (Libs.Length == 0)
			{
				Console.WriteLine("[GgmlLibrary] WARNING: no .lib files in " + LibDir +
					" - see Plugins/GSMLToolkit/_build_ggml/README.md");
			}

			// Stage every DLL from bin/Win64 into the plugin's Binaries
			// directory. ggml-base.dll is delay-loaded (each consumer
			// module pre-resolves it via GetDllHandle in StartupModule);
			// backend plugin DLLs are NOT delay-loaded — ggml itself
			// loads them via LoadLibrary at backend_load_all() time, so
			// the OS doesn't need an import-table entry for them.
			string[] Dlls = Directory.Exists(BinDir)
				? Directory.GetFiles(BinDir, "*.dll")
				: Array.Empty<string>();
			foreach (string DllPath in Dlls)
			{
				string DllName = Path.GetFileName(DllPath);
				RuntimeDependencies.Add(
					"$(PluginDir)/Binaries/ThirdParty/" + StagedSubdir + "/Win64/" + DllName,
					DllPath);

				// Only delay-load the ones that show up in import tables.
				// Backend plugins (ggml-cuda.dll etc.) aren't linked
				// against by anything in the UE process at compile time;
				// adding them here would cause UBT to emit useless
				// delay-load stubs.
				if (DllName.Equals("ggml-base.dll", StringComparison.OrdinalIgnoreCase) ||
				    DllName.Equals("ggml.dll", StringComparison.OrdinalIgnoreCase))
				{
					PublicDelayLoadDLLs.Add(DllName);
				}
			}

			if (Dlls.Length == 0)
			{
				Console.WriteLine("[GgmlLibrary] WARNING: no DLLs in " + BinDir +
					" - run Plugins/GSMLToolkit/_build_ggml/build_*.bat + install.bat");
			}
		}
		else
		{
			Console.WriteLine("[GgmlLibrary] WARNING: only Win64 is wired up; current platform: " + Target.Platform);
		}
	}
}
