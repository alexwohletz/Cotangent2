using UnrealBuildTool;

public class ToolsFrameworkDemo : ModuleRules
{
	public ToolsFrameworkDemo(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
	
		PublicDependencyModuleNames.AddRange(new string[] { 
			"Core", 
			"CoreUObject", 
			"Engine", 
			"InputCore",
			"RenderCore",
			"InteractiveToolsFramework",
			"MeshDescription",
			"StaticMeshDescription",
			"GeometryCore",
			"DynamicMesh",
			"MeshConversion",
			"ModelingComponents",
			"MeshModelingTools",
			"MeshModelingToolsExp",
			"RuntimeGeometryUtils",
			"RuntimeToolsSystem",

			"GradientspaceUEToolCore",
			"CotangentAppCore"
		});

		 PrivateDependencyModuleNames.AddRange(new string[] { 
			 "Slate", 
			 "SlateCore",

			 "ImGui",
			 "ImGuiLibrary"
		 });


		if (Target.bBuildEditor == true) {
			PrivateDependencyModuleNames.Add("UnrealEd");
		}

		// Uncomment if you are using online features
		// PrivateDependencyModuleNames.Add("OnlineSubsystem");

		// To include OnlineSubsystemSteam, add it to the plugins section in your uproject file with the Enabled attribute set to true
	}
}
