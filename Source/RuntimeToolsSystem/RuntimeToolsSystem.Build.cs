using UnrealBuildTool;

public class RuntimeToolsSystem : ModuleRules
{
	public RuntimeToolsSystem(ReadOnlyTargetRules Target) : base(Target)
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
			"ImageCore",
			"DeveloperSettings",

			"InteractiveToolsFramework",
			"MeshDescription",
			"StaticMeshDescription",
			"GeometryCore",
			"DynamicMesh",
			"GeometryFramework",

			"MeshConversion",
			"ModelingComponents",
			"MeshModelingTools",
			"MeshModelingToolsExp",
			"RuntimeGeometryUtils",

			"GradientspaceCore",
			"GradientspaceGrid",
			"GradientspaceIO",
            "GradientspaceUI",
            "GradientspaceUECore",
            "GradientspaceUEScene",
            "GradientspaceUEToolCore",

             "ImGui",
             "ImGuiLibrary"
        });

		 PrivateDependencyModuleNames.AddRange(new string[] {
			 "Slate",
			 "SlateCore",
			 "SQLiteCore",
			 "ApplicationCore",         // FPlatformApplicationMisc::Clipboard{Copy,Paste} for the ImGui clipboard hook
			 "ImageWrapper",            // PNG encoding for GLB texture export
			 "RHI",                     // RHIGetTextureMemoryStats + GRHIVendorId/GRHIDeviceId for Debug > Render Info

             "CSharpContainerPlugin",
			 "GeometryBuffersUE"
         });

		// dxgi.lib: IDXGIAdapter3::QueryVideoMemoryInfo for the GPU usage/budget readout in Debug > Render Info
		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			PublicSystemLibraries.Add("dxgi.lib");
		}
    }
}
