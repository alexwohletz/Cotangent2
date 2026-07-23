// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class CSharpContainerPlugin : ModuleRules
{
	public CSharpContainerPlugin(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
		
		PublicIncludePaths.AddRange(
			new string[] {
				// ... add public include paths required here ...
			}
			);
				
		
		PrivateIncludePaths.AddRange(
			new string[] {
				// ... add other private include paths required here ...
			}
			);
			
		
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
                "CoreUObject",
                "Engine",
				"Projects",

                "GeometryCore",
                "DynamicMesh"
            }
            );
			
		
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"GeometryBuffersUE",
                "CSharpContainerPluginLibrary"

				// ... add private dependencies that you statically link with here ...	
			}
            );
		
		
		DynamicallyLoadedModuleNames.AddRange(
			new string[]
			{
				// ... add any modules that your module loads dynamically here ...
			}
			);
	}
}
