using UnrealBuildTool;

public class OFATest : ModuleRules
{
	public OFATest(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.NoPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "OnlineForAll" });
	}
}
