using System.IO;
using UnrealBuildTool;

public class MeshmixerAPI : ModuleRules
{
	public MeshmixerAPI(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDefinitions.Add("USING_MM_COMMAND_API");

		PublicDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"GeometryCore"
			} );
			
		
		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Projects"		// do we need this??
			} );

	}
}
