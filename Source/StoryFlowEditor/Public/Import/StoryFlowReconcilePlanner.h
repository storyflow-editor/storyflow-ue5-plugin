// Copyright 2026 StoryFlow. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Data/StoryFlowProjectAsset.h"
#include "Import/StoryFlowBuildInfo.h"
#include "Templates/Function.h"

/** Why a build reconciles nothing: the values of FStoryFlowReconcilePlan::Skip. */
namespace StoryFlowReconcileSkip
{
	/** project.json has no projectId or no contents list: a build from an older StoryFlow Editor. */
	inline constexpr const TCHAR* NoManifest = TEXT("noManifest");

	/** A contents.scripts id is not 32 lowercase hex characters, or two scripts share one. */
	inline constexpr const TCHAR* InvalidIds = TEXT("invalidIds");

	/** A contents path, a script's or a media file's, is absolute or climbs out of the build with "..". */
	inline constexpr const TCHAR* PathOutsideBuild = TEXT("pathOutsideBuild");

	/** metadata.modified is older than the last build reconciled. */
	inline constexpr const TCHAR* OlderBuild = TEXT("olderBuild");
}

/** Where an ownership record entry's asset is now, as the caller finds it. */
enum class EStoryFlowEntryLocation : uint8
{
	/** In the output folder, where the sync put it for its path. */
	Inside,
	/** In the output folder, somewhere else: moved there by hand. */
	InsideElsewhere,
	/** Outside the output folder: moved out by hand. */
	Outside,
	/** Gone: deleted by hand. */
	Missing
};

/**
 * What a sync does with the assets of the ownership record, planned before the import.
 *
 * Paths are in the form SF_Project uses for each kind: a script's is its contents path without ".json" (scripts/main,
 * the Scripts map's key), a character's is its record key from character-index.json (characters\hero.sfc), a Data
 * Asset's is its id, which names its asset, and a media file's is its contents.media path (images/bg.png). A media
 * entry's identity is its path too.
 */
struct FStoryFlowReconcilePlan
{
	/** Empty when the build reconciles, else why it doesn't (StoryFlowReconcileSkip). Nothing is planned then. */
	FString Skip;

	/** True when the build is another project's than the record's: the folder switches to it, nothing moves or goes. */
	bool bSwitchedProject = false;

	/** Entries whose asset moves, with the path it moves to: the item's path changed, or its asset is InsideElsewhere. */
	TArray<TPair<FStoryFlowOwnedEntry, FString>> Moves;

	/**
	 * Entries of items gone from the build, and kept copies, whose asset is Inside at a path an item of the build now
	 * takes, with that path. The caller clears each path before the moves and the import.
	 */
	TArray<TPair<FStoryFlowOwnedEntry, FString>> Vacate;

	/** Entries of items gone from the build, and kept copies, whose asset holds no path the build takes. */
	TArray<FStoryFlowOwnedEntry> Removals;

	/** Entries whose asset was moved out of the output folder: dropped from the record and never touched again. */
	TArray<FStoryFlowOwnedEntry> Releases;

	/** A script's old path to its path now. */
	TMap<FString, FString> ScriptAliases;

	/** A character's old record key to its record key now. */
	TMap<FString, FString> CharacterAliases;

	/** True when media are neither moved nor removed: a data-only sync, or a media file the build lists is not in it. */
	bool bMediaHeld = false;

	/**
	 * The record once every move, vacate and removal of the plan is carried out: one entry for each item of the build,
	 * at its path now, plus the media entries held. An entry new to the record has no object yet: the import makes its
	 * asset. An entry carried on keeps its object: the caller writes where a move put it, or the asset the import made
	 * when the move failed.
	 *
	 * Every owned asset the caller keeps goes back in, pending, at its current object: a removal refused, a vacate moved
	 * aside, a blocked move's old asset, a moved script's old asset whose delete was refused. One that shares its item
	 * with an entry of the build is a kept copy to the next plan.
	 */
	TArray<FStoryFlowOwnedEntry> NewEntries;
};

/**
 * Plan what a sync does with the assets Previous's ownership record lists, from the record and the build. Pure: it
 * reads the record, the build info, where each entry's asset is (LocationOf, asked once per entry, never on a skip or
 * a switch) and the content hash of each media file the build holds (BuildMediaHashes, by contents.media path, absent
 * for a file not in the build), and touches no asset.
 *
 * Skip: a build reconciles only when it has a project id and a contents list (else noManifest), its scripts' ids are
 * 32 lowercase hex characters and unique (invalidIds), every contents path stays inside it (pathOutsideBuild) and its
 * metadata.modified is not older than the record's LastReconciledExport (olderBuild; both ISO 8601 UTC times, which
 * sort as text), checked in that order. A skipped plan plans nothing and gives back the record's entries and aliases
 * as they are.
 *
 * Project: a record with no SyncedProjectId adopts the build's project. A record of another project switches: the plan
 * starts the record over with the build's items, forgets the previous project's entries and aliases and leaves their
 * assets as they are.
 *
 * Otherwise each entry is looked for in the build by its identity: a script by its id, a character by its id through
 * character-index.json, a Data Asset by its id, a media file by its path or, failing that, by its content hash when no
 * other media entry of the record and no other media file of the build has that hash.
 * - An entry whose asset is Missing is dropped, and one whose asset is Outside is released. Neither is moved, vacated or
 *   removed. An item of theirs still in the build is carried on by another of its entries, or gets a new entry.
 * - One entry carries each item on, chosen first among the entries whose asset is still in the output folder (Inside
 *   or InsideElsewhere): the first that is not pending, else the first pending one whose path is the item's path in
 *   this build, else the first in record order. An entry whose asset is Missing or Outside carries only when none of
 *   the item's assets is in the folder, and is then dropped or released as above, the item getting a new entry. So
 *   when the live asset is gone or moved out, a kept copy in the folder carries the item. Any other entry is a kept
 *   copy: it goes as an item gone from the build would, so it is never moved, carried on or made not pending, and a
 *   media copy is never taken for a renamed file.
 * - An item still in the build is carried on at its path now, no longer pending, a media file with the hash its file
 *   has now. Its asset moves there when its path changed or the asset is InsideElsewhere.
 * - An item gone from the build is vacated when its asset is Inside at a path an item of the build now takes, and
 *   removed otherwise. A kept copy is vacated from a path its own item takes too, a media copy included.
 * - Media are held in a data-only sync or when a media file the build lists is not in it: none is moved, vacated or
 *   removed, an entry gone from the build and a media copy are kept as they are, and only the media files in the build
 *   get new entries.
 * - Aliases, for scripts and characters: an item whose path changed gets an alias from its old path to its path now,
 *   wherever its asset is. An alias the record has follows the item it led to, the one whose entry was at its path and
 *   not pending (a pending entry's item had already left the build): to that item's path now when the item moved
 *   again (A to B, then B to C, gives A to C and B to C), and gone when the item left the build. An alias goes as well
 *   when its old path, free in the previous build, is a real item's again, since a lookup finds the real item first.
 *   The aliases of a swap or a rotation stay in the sync that makes them, though neither old path is free. The next
 *   plan carries on no alias of the record whose old path another item had in the previous build: such an alias never
 *   led anywhere, and once that item is deleted it would send its path to the older item.
 *
 * The caller acts on the plan: when Skip is empty it records Build.ProjectId and Build.Modified, and it carries out
 * removals only after an import that read every script the contents list and finished with no errors.
 */
STORYFLOWEDITOR_API FStoryFlowReconcilePlan StoryFlowPlanReconcile(
	const UStoryFlowProjectAsset& Previous,
	const FStoryFlowBuildInfo& Build,
	TFunctionRef<EStoryFlowEntryLocation(const FStoryFlowOwnedEntry&)> LocationOf,
	const TMap<FString, FString>& BuildMediaHashes);
