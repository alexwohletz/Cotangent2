// Copyright Gradientspace Corp. All Rights Reserved.
using System.IO;
using UnrealBuildTool;

public class GradientspaceUI : ModuleRules
{
	public GradientspaceUI(ReadOnlyTargetRules Target) : base(Target)
	{
        //#UEPLUGINTOOL

        // string PluginDirectory = Path.Combine(ModuleDirectory, "..", "..");
        // bool bIsGSDevelopmentBuild = File.Exists(
            // Path.GetFullPath(Path.Combine(PluginDirectory, "..", "GRADIENTSPACE_DEV_BUILD.txt")));
		bool bIsGSDevelopmentBuild = true;

        if (bIsGSDevelopmentBuild) {
			PCHUsage = ModuleRules.PCHUsageMode.NoPCHs;
			bUseUnity = false;
		} else	{
            PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
        }

		// Determine if we have the precompiled-binaries module
		bool bUsingPrecompiledGSLibs = false;

		// module.cpp uses this to determine which dll path to load from
		bool bDebugConfig = (Target.Configuration == UnrealTargetConfiguration.Debug && Target.bDebugBuildsActuallyUseDebugCRT);
		if (bDebugConfig)
			PrivateDefinitions.Add("GSCORE_USING_DEBUG");

		// if we are building inside UE, some UE versions of defines/etc are enabled via this define
		if (bUsingPrecompiledGSLibs == false)
			PublicDefinitions.Add("GSUI_EMBEDDED_UE_BUILD");

        UnsafeTypeCastWarningLevel = WarningLevel.Error;

		PublicDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"GradientspaceCore"
			});
		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Projects"
			});


	}
}
