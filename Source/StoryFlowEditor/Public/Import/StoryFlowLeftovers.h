// Copyright 2026 StoryFlow. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "AssetRegistry/AssetData.h"
#include "Data/StoryFlowProjectAsset.h"
#include "Import/StoryFlowReconcile.h"

/**
 * An asset in the output folder that no sync can attribute: syncs from before the ownership record left it there, or a
 * script was imported on its own, and neither the record nor the project's maps list it.
 */
struct FStoryFlowLeftover
{
	FAssetData Asset;
	EStoryFlowOwnedKind Kind = EStoryFlowOwnedKind::Script;

	/** The package of the current asset it is an older copy of (StoryFlowPairLeftovers), or empty when it has none. */
	FString PairedWith;

	/** The packages that use it, by the asset registry. */
	TArray<FName> UsedBy;
};

/**
 * The leftovers in the output folder ContentPath, which Project is synced into: the scripts, characters, Data Assets,
 * textures and sounds anywhere under it, where every version of the import has put them, that neither Project's
 * ownership record nor its maps hold and that Project does not leave alone (IgnoredLeftovers). A texture or sound counts
 * only when it was imported from a file in a StoryFlow Editor build folder, as a sync imports one, so the user's own stay
 * out, and never when the output folder is a content root such as /Game, where any build folder's media may be the
 * user's own art. So do SF_Project, the Lipsync folder, the folder of any other project synced inside this one and
 * everything outside the output folder. Asset registry queries only, nothing is loaded, so every sync can count them.
 * Not paired yet.
 */
STORYFLOWEDITOR_API TArray<FStoryFlowLeftover> StoryFlowFindLeftovers(const FString& ContentPath, const UStoryFlowProjectAsset& Project);

/**
 * Pair each leftover with the current asset it is an older copy of, where that can be told. A script pairs with the one
 * current script it shares a node id other than the start's "0" with, since a moved script keeps its node ids. A
 * character pairs with the current character whose da_ id its name's string key names ("<da_ id>.cf_name"), unless
 * another current character has that name too: the name is then inherited, and the id may not be the leftover's own.
 * Loads the leftovers, so only Clean Up Leftovers runs it, never a sync.
 */
STORYFLOWEDITOR_API void StoryFlowPairLeftovers(TArray<FStoryFlowLeftover>& Leftovers, const UStoryFlowProjectAsset& Project);

/**
 * Clean up the leftovers chosen, one at a time, scripts, characters and Data Assets before media. Once the output
 * folder's SF_Project is read again, so the registry no longer counts it as a user, a leftover nothing uses is removed as
 * a sync removes an asset and its emptied folders are pruned. One something uses moves those references to its pair with
 * the editor's own Replace References (UEditorAssetLibrary::ConsolidateAssets), which leaves a redirector to the pair in
 * its place. Only when the editor can do that without asking anything: no C++ class default refers to it, revision
 * control or a read-only file stops neither its file nor one that uses it, and no loaded user has unsaved changes, which
 * that would save. Any other one is kept, and the report says why and what uses it. A leftover gone since it was found, or
 * no longer where a leftover can be, is left alone, and so is one its output folder's project holds again by the time
 * this runs, which the report says: a sync may have taken it on while the list was open. Nothing is done during Play In
 * Editor. Logs the report.
 */
STORYFLOWEDITOR_API FStoryFlowReconcileReport StoryFlowCleanUpLeftovers(const TArray<FStoryFlowLeftover>& Chosen);

/**
 * Leave these leftovers alone from now on, as the user chose in Clean Up Leftovers: Project's IgnoredLeftovers lists them,
 * so neither a sync's count nor the command offers them again. The list forgets what the record owns again or is gone,
 * but nothing while the asset registry is still discovering assets, and Project is saved the way a sync saves it when the
 * list changed.
 */
STORYFLOWEDITOR_API void StoryFlowLeaveLeftoversAlone(UStoryFlowProjectAsset& Project, const TArray<FStoryFlowLeftover>& LeftAlone);

/** The SF_Project syncs keep in the output folder ContentPath, loaded, or null when there is none. */
STORYFLOWEDITOR_API UStoryFlowProjectAsset* StoryFlowSyncedProject(const FString& ContentPath);
