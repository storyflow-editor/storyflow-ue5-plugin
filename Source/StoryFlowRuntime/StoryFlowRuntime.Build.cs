// Copyright 2026 StoryFlow. All Rights Reserved.

using UnrealBuildTool;

public class StoryFlowRuntime : ModuleRules
{
	public StoryFlowRuntime(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"UMG",
				"Slate",
				"SlateCore",
				"Json",
				"JsonUtilities",
				// Live source taps and the submix fallback need no per-asset audio analysis.
				"AudioMixer",
				"SignalProcessing"
			}
		);
		PrivateDependencyModuleNames.Add("AnimGraphRuntime");
		// The dialogue templates read their keys as EKeys
		PrivateDependencyModuleNames.Add("InputCore");
		// The Side Log upper-cases speaker names by ICU's invariant rules
		if (Target.bCompileICU)
		{
			AddEngineThirdPartyPrivateStaticDependencies(Target, "ICU");
		}
	}
}
