using UnrealBuildTool;
using System.Collections.Generic;

public class Cotangent2Target : TargetRules
{
	public Cotangent2Target(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.V5;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_5;

		ExtraModuleNames.Add("GSModelGridApp");

		// These three modify the *shared* build environment. A source-built engine (including
		// the GSUnrealEngine fork) allows that, because the engine is recompiled alongside the
		// project. An installed (Launcher) engine ships precompiled UnrealGame build products
		// and rejects the target outright:
		//
		//   "Cotangent2 modifies the values of properties: [ bUseIris, bUseLoggingInShipping,
		//    bUseConsoleInShipping ]. This is not allowed, as Cotangent2 has build products in
		//    common with UnrealGame."
		//
		// TargetBuildEnvironment.Unique is not an escape hatch here - UBT rejects that too
		// ("Targets with a unique build environment cannot be built with an installed engine"),
		// and bOverrideBuildEnvironment would compile our modules with logging macros the
		// prebuilt engine libs were built without. So on an installed engine we simply take the
		// engine defaults. Cost: Shipping builds lose UE_LOG output and the ~ console. Build
		// Development instead if you need either - both are on by default there.
		if (!bIsEngineInstalled)
		{
			bUseLoggingInShipping = true;
			bUseConsoleInShipping = true;
			bUseIris = false;
		}
	}
}
