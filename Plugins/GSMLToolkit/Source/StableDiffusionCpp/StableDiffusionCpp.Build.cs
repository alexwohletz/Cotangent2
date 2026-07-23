// Copyright Gradientspace Corp. All Rights Reserved.

using UnrealBuildTool;

public class StableDiffusionCpp : ModuleRules
{
	public StableDiffusionCpp(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"Projects",
				"ImageCore",
				"MLWeightsDownloader",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"StableDiffusionCppLibrary",
				// Direct GgmlLibrary dep so UBT stages ggml-*.dll into
				// Binaries/ThirdParty/GgmlLibrary/Win64/. The transitive
				// StableDiffusionCppLibrary (External) → GgmlLibrary (External)
				// chain propagates includes + defines but NOT
				// RuntimeDependencies, so we have to repeat it explicitly here.
				"GgmlLibrary",
				"RHI",
			}
		);
	}
}
