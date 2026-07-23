using UnrealBuildTool;
using System.Collections.Generic;

public class Cotangent2Target : TargetRules
{
	public Cotangent2Target(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.V5;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_5;
		bUseLoggingInShipping = true;

		bUseIris = false;

		ExtraModuleNames.Add("GSModelGridApp");

		bUseConsoleInShipping = true;
		//GlobalDefinitions.Add("ALLOW_CONSOLE_IN_SHIPPING=1");
	}
}
