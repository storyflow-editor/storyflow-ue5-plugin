// Copyright 2026 StoryFlow. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Data/StoryFlowProjectAsset.h"

/**
 * What one sync did with the assets earlier syncs made. Each line is a sentence for the Output Log, naming the asset by
 * its package: what it moved, removed, kept (with why and what still uses it), released and aliased. A sync that
 * reconciled nothing says why in NotReconciledReason.
 */
struct STORYFLOWEDITOR_API FStoryFlowReconcileReport
{
	TArray<FString> Moved;
	TArray<FString> Removed;
	TArray<FString> Kept;
	TArray<FString> Released;
	TArray<FString> Aliased;

	/** Empty when the sync reconciled, else a sentence naming the gate that stopped it. */
	FString NotReconciledReason;

	/**
	 * Empty unless the sync reconciled but held its media: why it neither moved nor removed any, a data-only sync or a
	 * media file the build lists without its file, which it names.
	 */
	FString MediaHeld;

	/**
	 * True when the reason was already shown this editor session: a build from an older StoryFlow Editor says so once a
	 * session. Summary() and the log leave it out then.
	 */
	bool bReasonAlreadyShown = false;

	/**
	 * Assets in the output folder that the record does not list, as a sync that reconciled counts them
	 * (StoryFlowFindLeftovers): what syncs from before the record left and scripts imported on their own. Summary() and
	 * the log then name Clean Up Leftovers.
	 */
	int32 Leftovers = 0;

	/**
	 * A short text for the sync notification: why nothing was moved or removed, or else what was moved, removed, kept and
	 * released ("Nothing to move or remove." when nothing was), then why media were held and the leftovers note, when
	 * there are any. Empty only when the reason nothing was moved or removed was already shown this editor session.
	 */
	FString Summary() const;
};

/**
 * One project import run as a Live Sync that follows moves and deletes. ImportProjectFromJson drives it: BeforeImport
 * before the import changes anything, AfterImport once the import has saved what it made.
 *
 * BeforeImport reads the build and checks the gates that need no import: not in Play In Editor, a build that lists its
 * contents with both sidecars beside it, valid ids and paths inside it, an export that left out no source it could not
 * read (skippedSources), not older than the last one reconciled, every listed script read and parsed. Then it plans
 * (StoryFlowPlanReconcile), moves aside each vacated character, Data Asset and media asset, and
 * moves the moved ones with IAssetTools::RenameAssets, so their references follow. What a refused move leaves at a path
 * the build gives to another item is moved aside last, as a vacated asset is. One that can't be moved aside never goes to
 * the item now at its path: it stays there, pending, and the import is refused at that path (GetRefusedImportPaths), so
 * that item is not imported this sync. Of two moves to one package, the second is refused and its item too (RefusalOf).
 * A move takes the place of a redirector only when the redirector leads to the moving asset or nothing uses it. Once
 * anything is renamed, the project is saved and what the renames rewrote is read again before the import. Scripts are
 * never renamed: the import makes a moved script at its new path, its old asset goes with the removals, and an alias
 * keeps its old path working.
 *
 * AfterImport removes, one asset at a time, what the plan removes, once the import made and saved every listed script and
 * every item of that kind, and only what nothing uses. Every error the import logs leaves that mark: an item it could not
 * make is missing, and one it could not save has lost its ImportedSourceHash. A redirector a move left where the asset
 * was does not count as a user, nor does one an earlier move left that leads to it through such redirectors: they go
 * first, the outermost first, when nothing else uses them. It prunes the folders that emptied, writes the record and
 * the aliases, counts the leftovers in the output folder and logs the report, which says why when media were held. An
 * asset it keeps goes back in the record pending, and the report says why. After a switch to another project, what the
 * previous project's record held is left alone by Clean Up Leftovers from then on (SF_Project's IgnoredLeftovers).
 *
 * No dialog ever opens: anything the editor would ask about first is left as it is and listed as kept. Nothing is ever
 * done during Play In Editor, to SF_Project or to anything under the output folder's Lipsync folder.
 */
class FStoryFlowReconcile
{
public:
	FStoryFlowReconcile(UStoryFlowProjectAsset& Project, const FString& BuildDirectory, const FString& ContentPath);
	~FStoryFlowReconcile();

	FStoryFlowReconcile(const FStoryFlowReconcile&) = delete;
	FStoryFlowReconcile& operator=(const FStoryFlowReconcile&) = delete;

	/**
	 * Before the import: read the build, check the gates, plan, then vacate and move. SaveProject saves SF_Project the way
	 * the import does: once renames have moved its assets, the sync saves it and reads it again, so that the project on
	 * disk names no redirector a rename left where the import makes an item.
	 */
	void BeforeImport(TFunction<bool()> SaveProject);

	/**
	 * After the import: remove, prune, write the record and log the report. True when the record changed: the caller saves
	 * SF_Project then, since the record is outside the hash that lets an unchanged import skip its save.
	 */
	bool AfterImport();

	const FStoryFlowReconcileReport& GetReport() const;

	/**
	 * The packages the import must not create at, set by BeforeImport, each with the reason the import's error gives: an
	 * asset of another item could not be moved aside from there. Refusing the item counts as an error of its kind, so
	 * that kind's removals wait.
	 */
	const TMap<FName, FString>& GetRefusedImportPaths() const;

	/**
	 * Why the import must not make the item at SourcePath, its build path, of Kind, or null when it may. Set by
	 * BeforeImport for a move blocked because another move of the sync claimed the package both flatten to: the item would
	 * go into the asset the other brings there. Refusing it counts as an error of its kind too.
	 */
	const FString* RefusalOf(EStoryFlowOwnedKind Kind, const FString& SourcePath) const;

private:
	struct FImpl;
	TUniquePtr<FImpl> Impl;
};

/** Tests only: the next sync of a build from an older StoryFlow Editor logs its once-a-session note again. */
void StoryFlowResetOlderEditorNote();

/**
 * Tests only: while bLoading is set, the asset registry counts as still discovering assets (true) or as done (false), as
 * it does after the editor starts. Unset, it counts as it is.
 */
void StoryFlowSetAssetRegistryLoadingForTests(const TOptional<bool>& bLoading);
