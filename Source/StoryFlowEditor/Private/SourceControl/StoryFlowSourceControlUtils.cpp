// Copyright 2026 StoryFlow. All Rights Reserved.

#include "SourceControl/StoryFlowSourceControlUtils.h"
#include "StoryFlowRuntime.h"
#include "SourceControlHelpers.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"

namespace
{
	TOptional<StoryFlowSourceControl::FTestOverrides> GTestOverrides;

	/** True while a test stands in for the provider (FTestOverrides::QueryFileState). */
	bool IsStandInProvider()
	{
		return GTestOverrides.IsSet() && GTestOverrides->QueryFileState;
	}

	FSourceControlState QueryFileState(const FString& Filename)
	{
		return IsStandInProvider() ? GTestOverrides->QueryFileState(Filename) : USourceControlHelpers::QueryFileState(Filename, /*bSilent*/ true);
	}

	bool RevertFile(const FString& Filename)
	{
		if (IsStandInProvider())
		{
			return GTestOverrides->RevertFile && GTestOverrides->RevertFile(Filename);
		}
		return USourceControlHelpers::RevertFile(Filename, /*bSilent*/ true);
	}

	bool CheckOutFile(const FString& Filename)
	{
		if (IsStandInProvider())
		{
			return GTestOverrides->CheckOutFile && GTestOverrides->CheckOutFile(Filename);
		}
		return USourceControlHelpers::CheckOutFile(Filename, /*bSilent*/ true);
	}

	bool IsRevisionControlOn()
	{
		return IsStandInProvider() || USourceControlHelpers::IsEnabled();
	}

	/** With revision control off: false, with the reason, for a file on disk that is read-only. */
	bool IsWritableOrAbsent(const FString& Filename, bool bAssetsOwnFile, FString& OutReason)
	{
		if (!FPaths::FileExists(Filename) || !IFileManager::Get().IsReadOnly(*Filename))
		{
			return true;
		}
		OutReason = bAssetsOwnFile ? FString(TEXT("its file is read-only")) : FString::Printf(TEXT("%s, a file that uses it, is read-only"), *Filename);
		return false;
	}

	/**
	 * With revision control on: false, with the reason, for a file the provider has that a teammate has checked out or
	 * that is not at the latest revision, the states in which the editor's own move or delete stops or leaves it behind.
	 * The file's state is given back for the caller.
	 */
	bool IsFreeInRevisionControl(const FString& Filename, bool bAssetsOwnFile, FSourceControlState& OutState, FString& OutReason)
	{
		if (!FPaths::FileExists(Filename))
		{
			OutState = FSourceControlState();
			return true;
		}
		if (!IsStandInProvider() && !USourceControlHelpers::IsAvailable())
		{
			OutReason = TEXT("revision control is not available");
			return false;
		}
		OutState = QueryFileState(Filename);
		const FString Which = bAssetsOwnFile ? FString(TEXT("its file")) : FString::Printf(TEXT("%s, a file that uses it,"), *Filename);
		if (!OutState.bIsValid)
		{
			OutReason = FString::Printf(TEXT("revision control could not tell the state of %s"), *Which);
			return false;
		}
		if (OutState.bIsSourceControlled && OutState.bIsCheckedOutOther)
		{
			OutReason = FString::Printf(TEXT("%s is checked out by %s"), *Which, *OutState.CheckedOutOther);
			return false;
		}
		if (OutState.bIsSourceControlled && !OutState.bIsAdded && !OutState.bIsCurrent)
		{
			OutReason = FString::Printf(TEXT("%s is not at the latest revision"), *Which);
			return false;
		}
		return true;
	}
}

namespace StoryFlowSourceControl
{

void SetTestOverrides(const TOptional<FTestOverrides>& Overrides)
{
	GTestOverrides = Overrides;
}

bool EnsureWritable(const FString& InFilename, FString& OutError)
{
	// The provider knows a file by its full path. Given a relative one (a save's is relative to the editor's binaries
	// folder), USourceControlHelpers qualifies a missing file against the engine's folder, where no provider has it.
	const FString Filename = FPaths::ConvertRelativePathToFull(InFilename);
	if (GTestOverrides.IsSet() && GTestOverrides->EnsureWritable)
	{
		return GTestOverrides->EnsureWritable(Filename, OutError);
	}
	if (!IsStandInProvider() && !USourceControlHelpers::IsEnabled())
	{
		return true;
	}
	if (!FPaths::FileExists(Filename))
	{
		// Missing but open for delete: this sync removed a redirector where it now writes an asset (deleting one
		// under revision control opens its file for delete, and p4 delete takes the local copy). Written as a new
		// file it would stay marked for delete, and submitting would delete the asset for everyone. So revert the
		// delete, which puts the depot's copy back, and check that out below, as the editor's own save does
		// (FEditorFileUtils::CheckoutPackages).
		const FSourceControlState Missing = QueryFileState(Filename);
		if (!Missing.bIsValid || !Missing.bIsDeleted)
		{
			return true; // brand-new file: nothing to check out
		}
		if (!RevertFile(Filename))
		{
			OutError = TEXT("it is marked for delete and the delete could not be reverted");
			return false;
		}
	}
	FSourceControlState State = QueryFileState(Filename);
	if (!State.bIsValid)
	{
		// State unreadable (provider unreachable, query failed). Attempting the
		// save is better than refusing the sync over a state we cannot see: it
		// succeeds whenever the file is writable anyway, and fails with the
		// existing read-only diagnosis when it is not.
		UE_LOG(LogStoryFlow, Log, TEXT("StoryFlow: Could not determine revision control state for '%s'; saving directly"), *Filename);
		return true;
	}
	if (!State.bIsSourceControlled)
	{
		return true; // untracked: plain save
	}
	if (State.bIsCheckedOut || State.bIsAdded)
	{
		return true; // already ours
	}
	if (State.bIsCheckedOutOther)
	{
		OutError = FString::Printf(TEXT("checked out by %s"), *State.CheckedOutOther);
		return false;
	}
	// Deliberately not a rung above: being out of date at head does not block a
	// checkout, and this payload is regenerated wholesale from the exported
	// JSON, so a stale local revision is resolved at submit time (where the user
	// can see both sides) rather than by refusing the sync here.
	if (!CheckOutFile(Filename))
	{
		OutError = USourceControlHelpers::LastErrorMsg().ToString();
		return false;
	}
	return true;
}

bool MarkForAdd(const FString& InFilename, FString& OutError)
{
	// Full path for the provider, as in EnsureWritable
	const FString Filename = FPaths::ConvertRelativePathToFull(InFilename);
	if (GTestOverrides.IsSet() && GTestOverrides->MarkForAdd)
	{
		return GTestOverrides->MarkForAdd(Filename, OutError);
	}
	if (!USourceControlHelpers::IsEnabled())
	{
		return true;
	}
	FSourceControlState State = USourceControlHelpers::QueryFileState(Filename, /*bSilent*/ true);
	if (!State.bIsValid)
	{
		// State unreadable: the file is already written, so there is nothing to
		// undo — report the gap and let the user add it by hand if needed.
		UE_LOG(LogStoryFlow, Log, TEXT("StoryFlow: Could not determine revision control state for '%s'; leaving it for you to add"), *Filename);
		return true;
	}
	if (State.bIsAdded)
	{
		return true; // already ours, pending add
	}
	if (State.bIsSourceControlled)
	{
		// This function only runs for files that did not exist locally before
		// the save, so a file the provider already tracks is the out-of-date
		// workspace signature: a teammate added this asset, and the local write
		// landed without a checkout because there was nothing here to check out.
		UE_LOG(LogStoryFlow, Warning, TEXT("StoryFlow: '%s' did not exist locally but revision control already tracks it, so your workspace is probably out of date. Sync and resolve this file in revision control before submitting."), *Filename);
		return true;
	}
	if (!USourceControlHelpers::MarkFileForAdd(Filename, /*bSilent*/ true))
	{
		OutError = USourceControlHelpers::LastErrorMsg().ToString();
		return false;
	}
	return true;
}

bool CanMove(const FString& InFilename, const TArray<FString>& ReferencerFilenames, FString& OutReason)
{
	// Full paths for the provider, as in EnsureWritable
	const FString Filename = FPaths::ConvertRelativePathToFull(InFilename);
	if (GTestOverrides.IsSet() && GTestOverrides->CanMove)
	{
		return GTestOverrides->CanMove(Filename, OutReason);
	}
	if (!IsRevisionControlOn())
	{
		// The move checks out, here makes writable, the asset and every file it saves that refers to it, and stops
		// at a read-only one (FAssetRenameManager::AutoCheckOut).
		if (!IsWritableOrAbsent(Filename, /*bAssetsOwnFile*/ true, OutReason))
		{
			return false;
		}
		for (const FString& Referencer : ReferencerFilenames)
		{
			if (!IsWritableOrAbsent(FPaths::ConvertRelativePathToFull(Referencer), /*bAssetsOwnFile*/ false, OutReason))
			{
				return false;
			}
		}
		return true;
	}
	FSourceControlState State;
	if (!IsFreeInRevisionControl(Filename, /*bAssetsOwnFile*/ true, State, OutReason))
	{
		return false;
	}
	// A submitted asset moves leaving a redirector, and no file that refers to it is touched. A new one (added or not in
	// revision control) has those files rewritten and checked out, which stops at one checked out elsewhere.
	if (State.bIsSourceControlled && !State.bIsAdded)
	{
		return true;
	}
	for (const FString& Referencer : ReferencerFilenames)
	{
		if (!IsFreeInRevisionControl(FPaths::ConvertRelativePathToFull(Referencer), /*bAssetsOwnFile*/ false, State, OutReason))
		{
			return false;
		}
	}
	return true;
}

bool CanDelete(const FString& InFilename, FString& OutReason)
{
	const FString Filename = FPaths::ConvertRelativePathToFull(InFilename);
	if (GTestOverrides.IsSet() && GTestOverrides->CanDelete)
	{
		return GTestOverrides->CanDelete(Filename, OutReason);
	}
	if (!IsRevisionControlOn())
	{
		// The delete would ask whether to make a read-only file writable (ObjectTools::DeleteObjectsUnchecked)
		return IsWritableOrAbsent(Filename, /*bAssetsOwnFile*/ true, OutReason);
	}
	FSourceControlState State;
	return IsFreeInRevisionControl(Filename, /*bAssetsOwnFile*/ true, State, OutReason);
}

bool CanReplaceReferences(const FString& InFilename, const TArray<FString>& ReferencerFilenames, FString& OutReason)
{
	// Full paths for the provider, as in EnsureWritable
	TArray<FString> Filenames = { FPaths::ConvertRelativePathToFull(InFilename) };
	for (const FString& Referencer : ReferencerFilenames)
	{
		Filenames.Add(FPaths::ConvertRelativePathToFull(Referencer));
	}
	const bool bRevisionControlOn = IsRevisionControlOn();
	for (int32 Index = 0; Index < Filenames.Num(); ++Index)
	{
		const bool bAssetsOwnFile = Index == 0;
		FSourceControlState State;
		if (bRevisionControlOn ? !IsFreeInRevisionControl(Filenames[Index], bAssetsOwnFile, State, OutReason) : !IsWritableOrAbsent(Filenames[Index], bAssetsOwnFile, OutReason))
		{
			return false;
		}
	}
	return true;
}

}
