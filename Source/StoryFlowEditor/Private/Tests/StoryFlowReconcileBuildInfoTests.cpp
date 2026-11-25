// Copyright 2026 StoryFlow. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Import/StoryFlowBuildInfo.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

/**
 * StoryFlowReadBuildInfo: what a build says about itself, the input every Live Sync reconcile starts from.
 *
 * Fixture builds are written by hand under Saved/Temp in the shapes StoryFlow Editor exports: one that lists its
 * contents in project.json, with character-index.json and data-assets.json beside it, and an older one that lists
 * nothing. Then every way a build can be there but unreadable: each refuses the read, names the file and leaves
 * nothing half-read behind, because a reconcile that saw half a build would take the other half for deleted.
 *
 * Run via: Session Frontend > Automation > "StoryFlow.Reconcile", or
 *   UnrealEditor-Cmd.exe StoryFlow.uproject -ExecCmds="Automation RunTests StoryFlow.Reconcile.BuildInfo" -TestExit="Automation Test Queue Empty" -unattended -nullrhi
 */

namespace StoryFlowReconcileBuildInfoTestHelpers
{
	// A build from a StoryFlow Editor that lists its contents. An export writes created and modified as the same
	// export time; they differ here so the test can tell which one Modified reads.
	const TCHAR* const ProjectWithContents = TEXT(R"JSON({
		"version": "1.8.3",
		"apiVersion": "1.0",
		"metadata": {
			"title": "Build Info Fixture",
			"description": "",
			"created": "2026-11-17T09:00:00.000Z",
			"modified": "2026-11-18T10:30:00.000Z",
			"maxScriptNesting": 0,
			"dialogueRollback": {}
		},
		"startupScript": "scripts/main.json",
		"projectId": "6f1c2a4e-8b3d-4c5e-9f70-1a2b3c4d5e6f",
		"dataOnly": true,
		"contents": {
			"scripts": [
				{ "path": "act1/intro.json", "id": "0123456789abcdef0123456789abcdef" },
				{ "path": "scripts/main.json", "id": "fedcba9876543210fedcba9876543210" }
			],
			"media": ["audio/intro/intro_01.mp3", "images/bg.png"]
		}
	})JSON");

	const TCHAR* const TwoCharacterIndex = TEXT(R"JSON({"schemaVersion":"1","characters":{"da_hero0001":"characters\\hero.sfc","da_elder002":"characters\\npc\\elder.sfc"}})JSON");

	const TCHAR* const TwoDataAssets = TEXT(R"JSON({
		"localizationVersion": 2,
		"dataAssets": {
			"da_sword0001": { "id": "da_sword0001", "name": "Sword", "parent": null, "variables": [] },
			"da_blade0002": { "id": "da_blade0002", "name": "Blade", "parent": "da_sword0001", "variables": [] }
		},
		"strings": { "en": {} },
		"assets": {}
	})JSON");

	// A build from a StoryFlow Editor before this one: no project id, no dataOnly, no contents, and from before the
	// character index and Data Assets too, so no sidecars either.
	const TCHAR* const OlderProject = TEXT(R"JSON({
		"version": "1.8.2",
		"apiVersion": "1.0",
		"metadata": {
			"title": "Older Build Fixture",
			"description": "",
			"created": "2026-10-01T08:00:00.000Z",
			"modified": "2026-10-01T08:00:00.000Z",
			"maxScriptNesting": 0,
			"dialogueRollback": {}
		},
		"startupScript": "scripts/main.json"
	})JSON");

	// Listed scripts with no id and with a malformed one.
	const TCHAR* const ProjectWithBadIds = TEXT(R"JSON({"projectId":"6f1c2a4e-8b3d-4c5e-9f70-1a2b3c4d5e6f","contents":{"scripts":[{"path":"scripts/main.json"},{"path":"scripts/other.json","id":"not-an-id"}],"media":[]}})JSON");

	// The smallest readable build with contents, and empty sidecars: each refusal below breaks one part of it.
	const TCHAR* const SmallProject = TEXT(R"JSON({"projectId":"6f1c2a4e-8b3d-4c5e-9f70-1a2b3c4d5e6f","contents":{"scripts":[{"path":"scripts/main.json","id":"fedcba9876543210fedcba9876543210"}],"media":[]}})JSON");
	const TCHAR* const EmptyCharacterIndex = TEXT(R"JSON({"schemaVersion":"1","characters":{}})JSON");
	const TCHAR* const EmptyDataAssets = TEXT(R"JSON({"dataAssets":{}})JSON");

	struct FRefusal
	{
		const TCHAR* What;
		/** The file the reason must name. */
		const TCHAR* File;
		/** Null writes no project.json at all. */
		const TCHAR* ProjectJson;
		const TCHAR* CharacterIndexJson;
		const TCHAR* DataAssetsJson;
	};

	const FRefusal Refusals[] = {
		{ TEXT("no project.json"), TEXT("project.json"), nullptr, EmptyCharacterIndex, EmptyDataAssets },
		{ TEXT("project.json is not JSON"), TEXT("project.json"), TEXT(R"JSON({"projectId":)JSON"), EmptyCharacterIndex, EmptyDataAssets },
		{ TEXT("contents is not an object"), TEXT("project.json"),
			TEXT(R"JSON({"projectId":"6f1c2a4e-8b3d-4c5e-9f70-1a2b3c4d5e6f","contents":[]})JSON"), EmptyCharacterIndex, EmptyDataAssets },
		{ TEXT("contents has no scripts list"), TEXT("project.json"),
			TEXT(R"JSON({"projectId":"6f1c2a4e-8b3d-4c5e-9f70-1a2b3c4d5e6f","contents":{"media":[]}})JSON"), EmptyCharacterIndex, EmptyDataAssets },
		{ TEXT("contents has no media list"), TEXT("project.json"),
			TEXT(R"JSON({"projectId":"6f1c2a4e-8b3d-4c5e-9f70-1a2b3c4d5e6f","contents":{"scripts":[]}})JSON"), EmptyCharacterIndex, EmptyDataAssets },
		{ TEXT("a listed script is not an object"), TEXT("project.json"),
			TEXT(R"JSON({"projectId":"6f1c2a4e-8b3d-4c5e-9f70-1a2b3c4d5e6f","contents":{"scripts":["scripts/main.json"],"media":[]}})JSON"), EmptyCharacterIndex, EmptyDataAssets },
		{ TEXT("a listed script has no path"), TEXT("project.json"),
			TEXT(R"JSON({"projectId":"6f1c2a4e-8b3d-4c5e-9f70-1a2b3c4d5e6f","contents":{"scripts":[{"id":"fedcba9876543210fedcba9876543210"}],"media":[]}})JSON"), EmptyCharacterIndex, EmptyDataAssets },
		{ TEXT("a listed media entry is not a path"), TEXT("project.json"),
			TEXT(R"JSON({"projectId":"6f1c2a4e-8b3d-4c5e-9f70-1a2b3c4d5e6f","contents":{"scripts":[],"media":[{}]}})JSON"), EmptyCharacterIndex, EmptyDataAssets },
		{ TEXT("character-index.json is not JSON"), TEXT("character-index.json"), SmallProject, TEXT(R"JSON({"schemaVersion":)JSON"), EmptyDataAssets },
		{ TEXT("character-index.json declares no schemaVersion"), TEXT("character-index.json"), SmallProject, TEXT(R"JSON({"characters":{}})JSON"), EmptyDataAssets },
		{ TEXT("character-index.json declares a schemaVersion this plugin does not read"), TEXT("character-index.json"), SmallProject,
			TEXT(R"JSON({"schemaVersion":"2","characters":{}})JSON"), EmptyDataAssets },
		{ TEXT("character-index.json has no characters object"), TEXT("character-index.json"), SmallProject, TEXT(R"JSON({"schemaVersion":"1"})JSON"), EmptyDataAssets },
		{ TEXT("character-index.json maps an id to something other than a record key"), TEXT("character-index.json"), SmallProject,
			TEXT(R"JSON({"schemaVersion":"1","characters":{"da_hero0001":{}}})JSON"), EmptyDataAssets },
		{ TEXT("data-assets.json is not JSON"), TEXT("data-assets.json"), SmallProject, EmptyCharacterIndex, TEXT(R"JSON({"dataAssets":)JSON") },
		{ TEXT("data-assets.json has no dataAssets object"), TEXT("data-assets.json"), SmallProject, EmptyCharacterIndex, TEXT(R"JSON({"localizationVersion":2})JSON") },
		// Every export that lists its contents writes both sidecars first, so one missing is a damaged build
		{ TEXT("contents listed without character-index.json"), TEXT("character-index.json"), SmallProject, nullptr, EmptyDataAssets },
		{ TEXT("contents listed without data-assets.json"), TEXT("data-assets.json"), SmallProject, EmptyCharacterIndex, nullptr },
		{ TEXT("skippedSources is not a list"), TEXT("project.json"),
			TEXT(R"JSON({"projectId":"6f1c2a4e-8b3d-4c5e-9f70-1a2b3c4d5e6f","contents":{"scripts":[],"media":[]},"skippedSources":"global-variables.json"})JSON"), EmptyCharacterIndex, EmptyDataAssets },
		{ TEXT("skippedSources lists something other than a path"), TEXT("project.json"),
			TEXT(R"JSON({"projectId":"6f1c2a4e-8b3d-4c5e-9f70-1a2b3c4d5e6f","contents":{"scripts":[],"media":[]},"skippedSources":[{}]})JSON"), EmptyCharacterIndex, EmptyDataAssets },
		{ TEXT("skippedSources lists a number"), TEXT("project.json"),
			TEXT(R"JSON({"projectId":"6f1c2a4e-8b3d-4c5e-9f70-1a2b3c4d5e6f","contents":{"scripts":[],"media":[]},"skippedSources":[42]})JSON"), EmptyCharacterIndex, EmptyDataAssets },
		{ TEXT("skippedSources lists an empty path"), TEXT("project.json"),
			TEXT(R"JSON({"projectId":"6f1c2a4e-8b3d-4c5e-9f70-1a2b3c4d5e6f","contents":{"scripts":[],"media":[]},"skippedSources":[""]})JSON"), EmptyCharacterIndex, EmptyDataAssets },
	};

	// A build whose export skipped sources it could not read, listed as the editor's file index names them.
	const TCHAR* const ProjectWithSkippedSources = TEXT(R"JSON({"projectId":"6f1c2a4e-8b3d-4c5e-9f70-1a2b3c4d5e6f","contents":{"scripts":[],"media":[]},"skippedSources":["characters/hero.sfc","global-variables.json"]})JSON");
	const TCHAR* const ProjectWithNoSkippedSources = TEXT(R"JSON({"projectId":"6f1c2a4e-8b3d-4c5e-9f70-1a2b3c4d5e6f","contents":{"scripts":[],"media":[]},"skippedSources":[]})JSON");
	// The export never writes null, but the Unity and Godot plugins read it as the key absent too
	const TCHAR* const ProjectWithNullSkippedSources = TEXT(R"JSON({"projectId":"6f1c2a4e-8b3d-4c5e-9f70-1a2b3c4d5e6f","contents":{"scripts":[],"media":[]},"skippedSources":null})JSON");

	FString FixtureBuildDir()
	{
		return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Temp/StoryFlowReconcileBuildInfoFixture"));
	}

	/** Write a fresh fixture build, each file only when its text is given. False if a write failed. */
	bool WriteBuild(const TCHAR* ProjectJson, const TCHAR* CharacterIndexJson, const TCHAR* DataAssetsJson)
	{
		struct FFixtureFile
		{
			const TCHAR* Name;
			const TCHAR* Text;
		};
		const FFixtureFile Files[] = {
			{ TEXT("project.json"), ProjectJson },
			{ TEXT("character-index.json"), CharacterIndexJson },
			{ TEXT("data-assets.json"), DataAssetsJson },
		};

		const FString Dir = FixtureBuildDir();
		IFileManager::Get().DeleteDirectory(*Dir, /*RequireExists*/ false, /*Tree*/ true);
		IFileManager::Get().MakeDirectory(*Dir, /*Tree*/ true);
		for (const FFixtureFile& File : Files)
		{
			if (File.Text && !FFileHelper::SaveStringToFile(File.Text, *FPaths::Combine(Dir, File.Name)))
			{
				return false;
			}
		}
		return true;
	}

	/** True when Info holds nothing, as a fresh FStoryFlowBuildInfo. */
	bool IsEmpty(const FStoryFlowBuildInfo& Info)
	{
		return Info.ProjectId.IsEmpty() && Info.Modified.IsEmpty() && !Info.bDataOnly && !Info.bHasContents
			&& Info.Scripts.Num() == 0 && Info.Media.Num() == 0 && Info.CharacterIdToKey.Num() == 0 && Info.DataAssetIds.Num() == 0
			&& Info.SkippedSources.Num() == 0;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileBuildInfoTest,
	"StoryFlow.Reconcile.BuildInfo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileBuildInfoTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcileBuildInfoTestHelpers;

	ON_SCOPE_EXIT
	{
		IFileManager::Get().DeleteDirectory(*FixtureBuildDir(), /*RequireExists*/ false, /*Tree*/ true);
	};

	// A build that lists its contents: every field as the build wrote it.
	if (!TestTrue(TEXT("the build with contents is written"), WriteBuild(ProjectWithContents, TwoCharacterIndex, TwoDataAssets)))
	{
		return false;
	}
	FStoryFlowBuildInfo Info;
	FString Error;
	TestTrue(TEXT("a build with contents reads"), StoryFlowReadBuildInfo(FixtureBuildDir(), Info, Error));
	TestEqual(TEXT("a build with contents reads without an error"), Error, TEXT(""));
	TestEqual(TEXT("the project id"), Info.ProjectId, TEXT("6f1c2a4e-8b3d-4c5e-9f70-1a2b3c4d5e6f"));
	TestEqual(TEXT("the export time is metadata.modified"), Info.Modified, TEXT("2026-11-18T10:30:00.000Z"));
	TestTrue(TEXT("dataOnly"), Info.bDataOnly);
	TestTrue(TEXT("the build lists its contents"), Info.bHasContents);
	if (TestEqual(TEXT("both listed scripts"), Info.Scripts.Num(), 2))
	{
		TestEqual(TEXT("the first script's path, as written"), Info.Scripts[0].Path, TEXT("act1/intro.json"));
		TestEqual(TEXT("the first script's id"), Info.Scripts[0].Id, TEXT("0123456789abcdef0123456789abcdef"));
		TestEqual(TEXT("the second script's path, as written"), Info.Scripts[1].Path, TEXT("scripts/main.json"));
		TestEqual(TEXT("the second script's id"), Info.Scripts[1].Id, TEXT("fedcba9876543210fedcba9876543210"));
	}
	if (TestEqual(TEXT("both listed media"), Info.Media.Num(), 2))
	{
		TestEqual(TEXT("the first media path, as written"), Info.Media[0], TEXT("audio/intro/intro_01.mp3"));
		TestEqual(TEXT("the second media path, as written"), Info.Media[1], TEXT("images/bg.png"));
	}
	TestEqual(TEXT("both characters of the index"), Info.CharacterIdToKey.Num(), 2);
	const FString* HeroKey = Info.CharacterIdToKey.Find(TEXT("da_hero0001"));
	if (TestNotNull(TEXT("the hero's id is in the index"), HeroKey))
	{
		TestEqual(TEXT("the hero's record key, as written"), *HeroKey, TEXT("characters\\hero.sfc"));
	}
	const FString* ElderKey = Info.CharacterIdToKey.Find(TEXT("da_elder002"));
	if (TestNotNull(TEXT("the elder's id is in the index"), ElderKey))
	{
		TestEqual(TEXT("the elder's record key, as written"), *ElderKey, TEXT("characters\\npc\\elder.sfc"));
	}
	TestEqual(TEXT("both Data Assets"), Info.DataAssetIds.Num(), 2);
	TestTrue(TEXT("the sword's id"), Info.DataAssetIds.Contains(TEXT("da_sword0001")));
	TestTrue(TEXT("the blade's id"), Info.DataAssetIds.Contains(TEXT("da_blade0002")));
	TestEqual(TEXT("an export that skipped nothing lists no skipped sources"), Info.SkippedSources.Num(), 0);

	// The sources an export skipped, as written, in order. An empty list skipped nothing.
	if (!TestTrue(TEXT("the build with skipped sources is written"), WriteBuild(ProjectWithSkippedSources, EmptyCharacterIndex, EmptyDataAssets)))
	{
		return false;
	}
	TestTrue(TEXT("a build with skipped sources reads"), StoryFlowReadBuildInfo(FixtureBuildDir(), Info, Error));
	if (TestEqual(TEXT("both skipped sources"), Info.SkippedSources.Num(), 2))
	{
		TestEqual(TEXT("the first skipped source, as written"), Info.SkippedSources[0], TEXT("characters/hero.sfc"));
		TestEqual(TEXT("the second skipped source, as written"), Info.SkippedSources[1], TEXT("global-variables.json"));
	}
	if (!TestTrue(TEXT("the build with an empty skipped list is written"), WriteBuild(ProjectWithNoSkippedSources, EmptyCharacterIndex, EmptyDataAssets)))
	{
		return false;
	}
	TestTrue(TEXT("a build with an empty skipped list reads"), StoryFlowReadBuildInfo(FixtureBuildDir(), Info, Error));
	TestEqual(TEXT("an empty skipped list skips nothing"), Info.SkippedSources.Num(), 0);
	if (!TestTrue(TEXT("the build with a null skipped list is written"), WriteBuild(ProjectWithNullSkippedSources, EmptyCharacterIndex, EmptyDataAssets)))
	{
		return false;
	}
	TestTrue(TEXT("a build with a null skipped list reads"), StoryFlowReadBuildInfo(FixtureBuildDir(), Info, Error));
	TestEqual(TEXT("a build with a null skipped list reads without an error"), Error, TEXT(""));
	TestEqual(TEXT("a null skipped list skips nothing"), Info.SkippedSources.Num(), 0);

	// An older build reads, it just lists nothing. Read into the same Info: nothing of the build above may survive.
	if (!TestTrue(TEXT("the older build is written"), WriteBuild(OlderProject, nullptr, nullptr)))
	{
		return false;
	}
	TestTrue(TEXT("an older build reads"), StoryFlowReadBuildInfo(FixtureBuildDir(), Info, Error));
	TestEqual(TEXT("an older build reads without an error"), Error, TEXT(""));
	TestFalse(TEXT("an older build lists no contents"), Info.bHasContents);
	TestEqual(TEXT("an older build has no project id"), Info.ProjectId, TEXT(""));
	TestEqual(TEXT("an older build's export time"), Info.Modified, TEXT("2026-10-01T08:00:00.000Z"));
	TestFalse(TEXT("an older build is not data only"), Info.bDataOnly);
	TestEqual(TEXT("an older build lists no scripts"), Info.Scripts.Num(), 0);
	TestEqual(TEXT("an older build lists no media"), Info.Media.Num(), 0);
	TestEqual(TEXT("no character index, no characters"), Info.CharacterIdToKey.Num(), 0);
	TestEqual(TEXT("no data-assets.json, no Data Assets"), Info.DataAssetIds.Num(), 0);

	// A listed script with no id or a malformed one is kept as written: the reconcile refuses such a build by its ids,
	// where a dropped entry would read as a deleted script.
	if (!TestTrue(TEXT("the build with bad ids is written"), WriteBuild(ProjectWithBadIds, EmptyCharacterIndex, EmptyDataAssets)))
	{
		return false;
	}
	TestTrue(TEXT("a build with bad ids reads"), StoryFlowReadBuildInfo(FixtureBuildDir(), Info, Error));
	if (TestEqual(TEXT("both scripts with bad ids are kept"), Info.Scripts.Num(), 2))
	{
		TestEqual(TEXT("the script with no id keeps its path"), Info.Scripts[0].Path, TEXT("scripts/main.json"));
		TestEqual(TEXT("the script with no id has an empty id"), Info.Scripts[0].Id, TEXT(""));
		TestEqual(TEXT("the malformed id is kept as written"), Info.Scripts[1].Id, TEXT("not-an-id"));
	}

	// Every way a build can be there but unreadable refuses the read.
	for (const FRefusal& Row : Refusals)
	{
		if (!TestTrue(FString::Printf(TEXT("%s: the build is written"), Row.What), WriteBuild(Row.ProjectJson, Row.CharacterIndexJson, Row.DataAssetsJson)))
		{
			return false;
		}
		FStoryFlowBuildInfo Refused;
		FString Reason;
		TestFalse(FString::Printf(TEXT("%s: the read is refused"), Row.What), StoryFlowReadBuildInfo(FixtureBuildDir(), Refused, Reason));
		TestTrue(FString::Printf(TEXT("%s: the reason names %s"), Row.What, Row.File), Reason.Contains(Row.File));
		TestTrue(FString::Printf(TEXT("%s: nothing half-read is left behind"), Row.What), IsEmpty(Refused));
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
