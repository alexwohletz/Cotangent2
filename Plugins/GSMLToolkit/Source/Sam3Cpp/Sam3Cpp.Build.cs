// Copyright Gradientspace Corp. All Rights Reserved.

using UnrealBuildTool;

public class Sam3Cpp : ModuleRules
{
	public Sam3Cpp(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		// sam3.h pulls in <memory>, <string>, <vector>; allow standard C++ exceptions
		// since the public API uses STL types that may throw on allocation failure.
		bEnableExceptions = true;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"Projects",
				"ImageCore",
				"MLWeightsDownloader",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Sam3CppLibrary",
				// Direct GgmlLibrary dep so UBT stages ggml-*.dll into
				// Binaries/ThirdParty/GgmlLibrary/Win64/. The transitive
				// Sam3CppLibrary (External) → GgmlLibrary (External) chain
				// propagates includes + defines but NOT RuntimeDependencies,
				// so we have to repeat it explicitly here.
				"GgmlLibrary",
				"RHI",
			}
		);
	}
}
