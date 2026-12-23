using System.IO;
using UnrealBuildTool;

public class OnlineForAll : ModuleRules
{
	public OnlineForAll(ReadOnlyTargetRules Target) : base(Target)
	{
		// the core is plain C++: every file is compiled by itself and brings its own headers
		PCHUsage = PCHUsageMode.NoPCHs;
		bUseUnity = false;

		// put here by tools/package_unreal.ps1
		string Core = Path.Combine(ModuleDirectory, "Core");
		if (!Directory.Exists(Core))
		{
			throw new BuildException("OnlineForAll: the core is missing. Use the plugin made by tools/package_unreal.ps1.");
		}
		PublicIncludePaths.Add(Path.Combine(Core, "include"));
		PublicDefinitions.Add("OFA_API=ONLINEFORALL_API");
		PublicDefinitions.Add("OFA_CONFIG_HEADER=\"HAL/Platform.h\"");

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "DeveloperSettings" });
		PrivateDependencyModuleNames.AddRange(new string[] { "EngineSettings", "Sockets", "Voice" });
	}
}
