// Copyright Gradientspace Corp. All Rights Reserved.

using UnrealBuildTool;

public class MLWeightsDownloader : ModuleRules
{
	public MLWeightsDownloader(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"Projects",
				"HTTP",
			}
		);
	}
}
