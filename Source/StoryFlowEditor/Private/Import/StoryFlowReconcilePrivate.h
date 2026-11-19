// Copyright 2026 StoryFlow. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "AssetRegistry/AssetData.h"
#include "Data/StoryFlowProjectAsset.h"

/**
 * The parts of a sync's removals that Clean Up Leftovers runs as well, defined in StoryFlowReconcile.cpp, so both remove an
 * asset one way: the same checks, the same delete and the same words for what keeps an asset.
 */
namespace StoryFlowReconcilePrivate
{
	/** True when the asset is of a class the import makes for Kind. */
	bool IsOfKind(const FAssetData& Asset, EStoryFlowOwnedKind Kind);

	/**
	 * Whether the asset registry is still discovering assets, as it does after the editor starts: until it is done, an
	 * asset it can't find may only be one it has not found yet.
	 */
	bool IsAssetRegistryLoading();

	/** Wait until the asset registry has discovered every asset, as an import does before it judges where any asset is. */
	void WaitForAssetRegistry();

	/** "A", "A and B", "A, B and C". */
	FString JoinNames(const TArray<FString>& Names);

	/** "<names> still uses it" or "<names> still use it". */
	FString StillUse(const TArray<FString>& Names);

	/** Why an asset a native class default refers to stays: the editor asks before moving it, and C++ or a config expects it. */
	FString CodeUseReason(const FString& ClassName);

	/**
	 * The packages of Packages that a native class's default object refers to, hard or soft, each with that class's name:
	 * such an asset is in use, since C++ code or a config file expects it where it is.
	 */
	TMap<FName, FString> NativeDefaultsReferring(const TSet<FName>& Packages);

	/** What the asset registry says uses the package, itself aside. */
	TArray<FString> UsersOf(FName PackageName);

	/**
	 * Remove the asset alone, the way the Content Browser deletes one, through ObjectTools::DeleteObjects: only when
	 * nothing uses it by the asset registry, by a native class default (CodeUses, from NativeDefaultsReferring) or in
	 * memory, revision control or a read-only file does not stop its delete, and the editor allows it. Nothing asks
	 * anything. False, with OutBlocker saying what keeps it, when it stays. The registry must have read again the files
	 * that may still name it, or a stale one counts as a user.
	 */
	bool RemoveAsset(const FAssetData& Asset, const TMap<FName, FString>& CodeUses, FString& OutBlocker);

	/**
	 * Prune, deepest first, each of Folders once no asset is left in it, a StoryFlow Editor one or not, then its parents
	 * the same way. Only folders under the output folder ContentPath, never that folder itself or its Lipsync folder.
	 */
	void PruneFolders(const TSet<FString>& Folders, const FString& ContentPath);

	/**
	 * Drop from Project's IgnoredLeftovers each object its ownership record owns again and each one gone, following a
	 * redirector a move by hand left. Nothing while the asset registry is still discovering assets, when one not found
	 * yet would look gone. True when the list changed.
	 */
	bool DropStaleIgnoredLeftovers(UStoryFlowProjectAsset& Project);
}
