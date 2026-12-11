// Copyright 2026 StoryFlow. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/** One script file a build lists in project.json's contents, with the id StoryFlow Editor gave the script. */
struct FStoryFlowBuildScript
{
	/** The build-relative file path exactly as written (lowercase, forward slashes, `.json`). */
	FString Path;

	/** The script's id as written: empty when the entry has none, never checked here. */
	FString Id;
};

/**
 * What a build says about itself, the input every Live Sync reconcile starts from: project.json's project id, export
 * time, dataOnly flag and contents list, plus the character ids of character-index.json and the Data Asset ids of
 * data-assets.json.
 */
struct FStoryFlowBuildInfo
{
	/** project.json's projectId: empty when the project has none. */
	FString ProjectId;

	/** project.json's metadata.modified, the export time. */
	FString Modified;

	/** True when the export copied no media (a data-only sync). */
	bool bDataOnly = false;

	/** True when project.json lists its contents; false for a build from an older StoryFlow Editor. */
	bool bHasContents = false;

	/** contents.scripts, in the build's order. */
	TArray<FStoryFlowBuildScript> Scripts;

	/** contents.media: every media path the build references, copied or not. */
	TArray<FString> Media;

	/** character-index.json: character id (`da_`) to its characters.json record key, as written. */
	TMap<FString, FString> CharacterIdToKey;

	/** The keys of data-assets.json's dataAssets. */
	TSet<FString> DataAssetIds;

	/**
	 * project.json's skippedSources: the files of the StoryFlow Editor project its export could not read and left out
	 * (an unreadable global-variables.json, character, Data Asset or UI document), project-relative as written. Empty
	 * when the key is absent, null or empty: the export skipped nothing.
	 */
	TArray<FString> SkippedSources;
};

/**
 * Read the build info of the build folder BuildDir.
 *
 * A build from an older StoryFlow Editor reads with bHasContents false, and its absent character-index.json or
 * data-assets.json reads as empty, as the importer reads them. Script entries are kept as written, a missing or
 * malformed id included: the reconcile refuses such a build by its ids, where a dropped entry would read as a
 * deleted script.
 *
 * Returns false, with OutError naming the file and Out left empty, when project.json is missing or is not JSON, when
 * its contents list, its skippedSources list or a sidecar is there but can't be read whole, or when a build that lists
 * its contents lacks a sidecar, which every such export writes first: a reconcile that saw half a build would take the
 * other half for deleted.
 */
STORYFLOWEDITOR_API bool StoryFlowReadBuildInfo(const FString& BuildDir, FStoryFlowBuildInfo& Out, FString& OutError);
