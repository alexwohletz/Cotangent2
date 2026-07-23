using System.IO;
using UnrealBuildTool;

public class Clipper2 : ModuleRules
{
	public Clipper2(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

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
