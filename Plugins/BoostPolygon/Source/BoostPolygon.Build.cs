using System.IO;
using UnrealBuildTool;

public class BoostPolygon : ModuleRules
{
	public BoostPolygon(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.NoPCHs;

		PublicDefinitions.Add("BOOST_POLYGON_NO_DEPS"); 

		PublicDependencyModuleNames.AddRange(
			new string[] {
				"Core"
			} );
			
		PrivateDependencyModuleNames.AddRange(
			new string[] {
			} );

	}
}
