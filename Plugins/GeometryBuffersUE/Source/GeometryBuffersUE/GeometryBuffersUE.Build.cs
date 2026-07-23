using System.IO;
using UnrealBuildTool;

public class GeometryBuffersUE : ModuleRules
{
	public GeometryBuffersUE(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		bool bDebug = (Target.Configuration == UnrealTargetConfiguration.Debug && Target.bDebugBuildsActuallyUseDebugCRT);
		string DeploymentDirectory = Path.Combine(ModuleDirectory, "..", "..", "Thirdparty", "geometrybuffers");

		
		PublicDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"GeometryCore"
			} );
			
		
		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Projects"		// do we need this??
			} );


		bool bUsePrecompiled = false;
		if (bUsePrecompiled)
		{
			PublicSystemIncludePaths.Add(Path.Combine(DeploymentDirectory, "include"));
			PublicDelayLoadDLLs.Add("geometrybuffers.dll");
			string baseLibraryPath = Path.Combine(DeploymentDirectory, "lib", bDebug ? "Debug" : "Release");
			PublicAdditionalLibraries.Add(Path.Combine(baseLibraryPath, "geometrybuffers.lib"));
			RuntimeDependencies.Add("$(PluginDir)/ThirdParty/geometrybuffers/lib/Release/geometrybuffers.dll");
		}
		else
		{
            PublicDefinitions.Add("GS_EMBEDDED_UE_BUILD");
        }

	}
}
