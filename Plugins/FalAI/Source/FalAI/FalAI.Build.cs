// Copyright Gradientspace Corp. All Rights Reserved.

using UnrealBuildTool;

public class FalAI : ModuleRules
{
	public FalAI(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"ImageCore",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"HTTP",
				"Json",
				"ImageWrapper",
			}
		);
	}
}
