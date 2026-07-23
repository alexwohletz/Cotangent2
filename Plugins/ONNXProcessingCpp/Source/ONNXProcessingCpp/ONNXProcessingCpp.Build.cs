// Copyright Gradientspace Corp. All Rights Reserved.

using UnrealBuildTool;

public class ONNXProcessingCpp : ModuleRules
{
	public ONNXProcessingCpp(ReadOnlyTargetRules Target) : base(Target)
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
				"NNE",
				"MLWeightsDownloader",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"RHI",
			}
		);
	}
}
