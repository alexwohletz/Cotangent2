using UnrealBuildTool;

public class CotangentAppCore : ModuleRules
{
	public CotangentAppCore(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		// Uncomment ONLY when building against the GSUnrealEngine fork (gs_apps branch).
		// Stock UE 5.5 lacks UDynamicMeshComponent::SetEnableBarycentricUVChannel and
		// ::SetEnableColorOverrideModeMaterial, so this must stay off for a stock-engine build.
        //PublicDefinitions.Add("USING_GSENGINE");

        PublicDependencyModuleNames.AddRange(new string[] { 
			"Core", 
			"CoreUObject", 
			"Engine", 
			"InputCore",
			"RenderCore",
			"DeveloperSettings",

			"InteractiveToolsFramework",
			"MeshDescription",
			"StaticMeshDescription",
			"GeometryCore",
			"DynamicMesh",
			"GeometryFramework",

			"MeshConversion",
			"ModelingComponents",
			"ModelingOperators",
			"MeshModelingTools",
			"MeshModelingToolsExp",
			"RuntimeGeometryUtils",

			"GradientspaceCore",
			"GradientspaceGrid",
            "GradientspaceUI",
            "GradientspaceUECore",
            "GradientspaceUEScene",
            "GradientspaceUEToolCore",

			"RuntimeToolsSystem",

             "ImGui",
             "ImGuiLibrary",

			 "Text3D"
        });

		 PrivateDependencyModuleNames.AddRange(new string[] {
			 "RHI",
			 "Slate",
			 "SlateCore",
			 "SQLiteCore",
			 "ApplicationCore",

			 "ImageCore",
			 "ImageWrapper",
			 "Json",

			 "GeometryAlgorithms",

             "CSharpContainerPlugin",
			 "GeometryBuffersUE",
			 "MeshmixerAPI",
			 "MLWeightsDownloader",
			 "FalAI",
			 "ONNXProcessingCpp",

			 "BoostPolygon",
			 "Clipper2"			// to move to algo module
         });

		if (Target.bBuildEditor == true) {
			PrivateDependencyModuleNames.Add("UnrealEd");
		}
	}
}
