// Copyright Gradientspace Corp. All Rights Reserved.

using UnrealBuildTool;

public class LlamaCpp : ModuleRules
{
	public LlamaCpp(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		// llama.cpp + ggml are built with /EHsc (cmake default) and their sources
		// use throw / try / catch extensively. Matching that on the consuming side
		// silences the noexcept/EH-mode warnings (C4530, C4577) and aligns the CRT
		// default-lib selection so the static libs link cleanly. Same convention
		// as Sam3Cpp.Build.cs uses for its own ggml-bearing static lib.
		bEnableExceptions = true;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"Projects",
				"MLWeightsDownloader",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"LlamaCppLibrary",
				// Direct GgmlLibrary dep so UBT stages ggml-*.dll into
				// Binaries/ThirdParty/GgmlLibrary/Win64/. The transitive
				// LlamaCppLibrary (External) → GgmlLibrary (External) chain
				// propagates includes + defines but NOT RuntimeDependencies,
				// so we have to repeat it explicitly here.
				"GgmlLibrary",
			}
		);

		// In GSMLToolkit, LlamaCppLibrary is always the shared (DLL) build
		// against GgmlLibrary — the static-link option from the old
		// standalone LlamaCpp plugin is gone, and LlamaCpp.cpp's
		// LLAMACPP_LINK_STATIC branches were removed in Task 8.
	}
}
