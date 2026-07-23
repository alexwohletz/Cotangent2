using UnrealBuildTool;

public class CotangentAppCore : ModuleRules
{
	public CotangentAppCore(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		// comment out if not using GSUnrealEngine fork
		// todo auto-detect htis somehow...
        PublicDefinitions.Add("USING_GSENGINE");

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
			 "StableDiffusionCpp",
			 "FalAI",
			 "Sam3Cpp",
			 "ONNXProcessingCpp",
			 "LlamaCpp",

			 "BoostPolygon",
			 "Clipper2"			// to move to algo module
         });

		if (Target.bBuildEditor == true) {
			PrivateDependencyModuleNames.Add("UnrealEd");
		}
	}
}
