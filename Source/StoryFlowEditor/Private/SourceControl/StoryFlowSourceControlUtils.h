// Copyright 2026 StoryFlow. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "SourceControlHelpers.h"

/**
 * Thin wrapper around the editor's revision-control provider used by the
 * importer's save path, so a sync behaves like a well-mannered editor tool:
 * files checked into source control are checked out before being
 * overwritten, and newly created files are marked for add. The changed
 * files land in the user's pending changelist to review and submit.
 *
 * Every function is a success no-op when no provider is enabled, so users
 * without source control see no behavior change. Filenames may be relative;
 * the provider, and every test hook below, is given the full path.
 */
namespace StoryFlowSourceControl
{
	/** Test seam: replaces the real provider calls in automation tests. */
	struct FTestOverrides
	{
		TFunction<bool(const FString& Filename, FString& OutError)> EnsureWritable;
		TFunction<bool(const FString& Filename, FString& OutError)> MarkForAdd;

		/**
		 * A stand-in provider the real EnsureWritable runs against, when EnsureWritable above is unset and
		 * QueryFileState is set (revision control then counts as enabled). RevertFile and CheckOutFile return
		 * whether they succeeded, and fail when unset.
		 */
		TFunction<FSourceControlState(const FString& Filename)> QueryFileState;
		TFunction<bool(const FString& Filename)> RevertFile;
		TFunction<bool(const FString& Filename)> CheckOutFile;

		/** Stand in for CanMove and CanDelete whole, given the asset's file. */
		TFunction<bool(const FString& Filename, FString& OutReason)> CanMove;
		TFunction<bool(const FString& Filename, FString& OutReason)> CanDelete;
	};

	/** Install overrides for a test; pass an unset optional to restore the real behavior. */
	void SetTestOverrides(const TOptional<FTestOverrides>& Overrides);

	/**
	 * Make an existing tracked file writable (checkout). Returns false with a
	 * user-facing reason when it cannot (e.g. exclusively checked out by a
	 * teammate). True for untracked files, missing files and no provider. A
	 * missing file the provider has open for delete is reverted, which puts
	 * it back, and then checked out.
	 */
	bool EnsureWritable(const FString& Filename, FString& OutError);

	/** Register a newly created file with the provider (mark for add). */
	bool MarkForAdd(const FString& Filename, FString& OutError);

	/**
	 * Whether the editor can move the asset saved in Filename, and save the files that refer to it, without stopping or
	 * asking anything. False, with the reason as a phrase, when a teammate has the file checked out, it is not at the
	 * latest revision, revision control can't tell its state or isn't available, or, with revision control off, it or
	 * one of ReferencerFilenames is read-only, which the editor would refuse to make writable. Under revision control a
	 * move of a submitted asset leaves a redirector and saves no referencer, so only Filename counts then. A file that
	 * isn't on disk has nothing to check.
	 */
	bool CanMove(const FString& Filename, const TArray<FString>& ReferencerFilenames, FString& OutReason);

	/**
	 * Whether the editor can delete the asset saved in Filename without stopping or asking anything, as CanMove judges
	 * Filename. With revision control off a read-only file is refused, where the delete would ask to make it writable.
	 */
	bool CanDelete(const FString& Filename, FString& OutReason);

	/**
	 * Whether the editor can point what uses the asset saved in Filename at another asset without stopping or asking
	 * anything. Replace References saves the asset's file as a redirector and each file in ReferencerFilenames it has
	 * loaded, checking them out under revision control, so each counts as CanMove counts a new asset's.
	 */
	bool CanReplaceReferences(const FString& Filename, const TArray<FString>& ReferencerFilenames, FString& OutReason);
}
