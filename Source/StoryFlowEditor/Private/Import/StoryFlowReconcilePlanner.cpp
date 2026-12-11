// Copyright 2026 StoryFlow. All Rights Reserved.

#include "Import/StoryFlowReconcilePlanner.h"
#include "StoryFlowRuntime.h"

namespace StoryFlowReconcilePlannerPrivate
{
	/** True for a script id as StoryFlow Editor gives one: 32 lowercase hex characters. */
	bool IsScriptId(const FString& Id)
	{
		if (Id.Len() != 32)
		{
			return false;
		}
		for (const TCHAR Char : Id)
		{
			if (!((Char >= TEXT('0') && Char <= TEXT('9')) || (Char >= TEXT('a') && Char <= TEXT('f'))))
			{
				return false;
			}
		}
		return true;
	}

	/** True for a contents path that would be read from outside the build: absolute, or climbing out with "..". */
	bool IsOutsideBuild(const FString& Path)
	{
		// Rooted, on a share or on a drive.
		if (Path.StartsWith(TEXT("/")) || Path.StartsWith(TEXT("\\")) || (Path.Len() >= 2 && Path[1] == TEXT(':')))
		{
			return true;
		}
		TArray<FString> Segments;
		Path.Replace(TEXT("\\"), TEXT("/")).ParseIntoArray(Segments, TEXT("/"));
		int32 Depth = 0;
		for (const FString& Segment : Segments)
		{
			if (Segment == TEXT(".."))
			{
				if (--Depth < 0)
				{
					return true;
				}
			}
			else if (Segment != TEXT("."))
			{
				++Depth;
			}
		}
		return false;
	}

	/** Why the build reconciles nothing, or empty when it reconciles. The reasons are checked in this order. */
	FString SkipReason(const UStoryFlowProjectAsset& Previous, const FStoryFlowBuildInfo& Build)
	{
		if (Build.ProjectId.IsEmpty() || !Build.bHasContents)
		{
			return StoryFlowReconcileSkip::NoManifest;
		}

		// A script with no id, a malformed one or another script's would match no entry and read as deleted.
		TSet<FString> Ids;
		for (const FStoryFlowBuildScript& Script : Build.Scripts)
		{
			bool bShared = false;
			Ids.Add(Script.Id, &bShared);
			if (bShared || !IsScriptId(Script.Id))
			{
				return StoryFlowReconcileSkip::InvalidIds;
			}
		}

		for (const FStoryFlowBuildScript& Script : Build.Scripts)
		{
			if (IsOutsideBuild(Script.Path))
			{
				return StoryFlowReconcileSkip::PathOutsideBuild;
			}
		}
		for (const FString& Media : Build.Media)
		{
			if (IsOutsideBuild(Media))
			{
				return StoryFlowReconcileSkip::PathOutsideBuild;
			}
		}

		// ISO 8601 UTC times, as StoryFlow Editor writes them, sort as text.
		if (!Previous.LastReconciledExport.IsEmpty() && Build.Modified.Compare(Previous.LastReconciledExport, ESearchCase::CaseSensitive) < 0)
		{
			return StoryFlowReconcileSkip::OlderBuild;
		}
		return FString();
	}

	/**
	 * The items of one kind in the build: each one's path by identity, every path taken and those an entry carries on,
	 * with the record entry chosen to carry each item, by its index in the record.
	 */
	struct FKindItems
	{
		TMap<FString, FString> PathById;
		TSet<FString> Paths;
		TSet<FString> Carried;
		TMap<FString, int32> Carriers;

		void Add(const FString& Identity, const FString& Path)
		{
			PathById.Add(Identity, Path);
			Paths.Add(Path);
		}
	};

	/** The build's items by kind, with identities and paths in the form the record keeps them. */
	struct FBuildItems
	{
		FKindItems Scripts;
		FKindItems Characters;
		FKindItems DataAssets;
		FKindItems Media;

		explicit FBuildItems(const FStoryFlowBuildInfo& Build)
		{
			for (const FStoryFlowBuildScript& Script : Build.Scripts)
			{
				Scripts.Add(Script.Id, NormalizeScriptPath(Script.Path));
			}
			for (const TPair<FString, FString>& Character : Build.CharacterIdToKey)
			{
				Characters.Add(Character.Key, Character.Value);
			}
			for (const FString& Id : Build.DataAssetIds)
			{
				DataAssets.Add(Id, Id);
			}
			for (const FString& Path : Build.Media)
			{
				Media.Add(Path, Path);
			}
		}

		FKindItems& Of(EStoryFlowOwnedKind Kind)
		{
			switch (Kind)
			{
			case EStoryFlowOwnedKind::Script:
				return Scripts;
			case EStoryFlowOwnedKind::Character:
				return Characters;
			case EStoryFlowOwnedKind::DataAsset:
				return DataAssets;
			case EStoryFlowOwnedKind::Media:
				break;
			}
			return Media;
		}
	};

	/**
	 * One kind's aliases after this build: the record's own, each following the item it leads to, plus one from the old
	 * path of each item whose path changed, less those leading to their own path and those whose old path, free in the
	 * previous build, is a real item's again. A record's alias whose old path another item had in the previous build is
	 * not carried on: it never led anywhere there, and once that item is gone it would send the path to the older one.
	 */
	TMap<FString, FString> PlanAliases(const TMap<FString, FString>& OldAliases, const TArray<FStoryFlowOwnedEntry>& OldEntries,
		EStoryFlowOwnedKind Kind, const FKindItems& Now)
	{
		// The item at each path of the previous build. A pending entry's item had already left it.
		TMap<FString, FString> PreviousAt;
		for (const FStoryFlowOwnedEntry& Entry : OldEntries)
		{
			if (Entry.Kind == Kind && !Entry.bPending && !PreviousAt.Contains(Entry.SourcePath))
			{
				PreviousAt.Add(Entry.SourcePath, Entry.Identity);
			}
		}

		TMap<FString, FString> Aliases;
		for (const TPair<FString, FString>& Alias : OldAliases)
		{
			// A swap's or a rotation's alias from a path another item held: a deleted item there must leave the path empty
			if (PreviousAt.Contains(Alias.Key))
			{
				continue;
			}
			const FString* Identity = PreviousAt.Find(Alias.Value);
			if (const FString* Path = Identity ? Now.PathById.Find(*Identity) : nullptr)
			{
				Aliases.Add(Alias.Key, *Path);
			}
		}
		for (const FStoryFlowOwnedEntry& Entry : OldEntries)
		{
			const FString* Path = Entry.Kind == Kind ? Now.PathById.Find(Entry.Identity) : nullptr;
			if (Path && !Path->Equals(Entry.SourcePath))
			{
				Aliases.Add(Entry.SourcePath, *Path);
			}
		}
		for (auto It = Aliases.CreateIterator(); It; ++It)
		{
			if (It->Key.Equals(It->Value) || (Now.Paths.Contains(It->Key) && !PreviousAt.Contains(It->Key)))
			{
				It.RemoveCurrent();
			}
		}
		return Aliases;
	}
}

FStoryFlowReconcilePlan StoryFlowPlanReconcile(
	const UStoryFlowProjectAsset& Previous,
	const FStoryFlowBuildInfo& Build,
	TFunctionRef<EStoryFlowEntryLocation(const FStoryFlowOwnedEntry&)> LocationOf,
	const TMap<FString, FString>& BuildMediaHashes)
{
	using namespace StoryFlowReconcilePlannerPrivate;

	FStoryFlowReconcilePlan Plan;
	Plan.Skip = SkipReason(Previous, Build);
	if (!Plan.Skip.IsEmpty())
	{
		Plan.NewEntries = Previous.OwnedEntries;
		Plan.ScriptAliases = Previous.ScriptAliases;
		Plan.CharacterAliases = Previous.CharacterAliases;
		return Plan;
	}

	Plan.bSwitchedProject = !Previous.SyncedProjectId.IsEmpty() && !Previous.SyncedProjectId.Equals(Build.ProjectId, ESearchCase::IgnoreCase);
	Plan.bMediaHeld = Build.bDataOnly
		|| Build.Media.ContainsByPredicate([&BuildMediaHashes](const FString& Path) { return !BuildMediaHashes.Contains(Path); });

	// A switch starts the record over: the previous project's entries and aliases are forgotten, its assets left alone.
	const TArray<FStoryFlowOwnedEntry> NoEntries;
	const TMap<FString, FString> NoAliases;
	const TArray<FStoryFlowOwnedEntry>& OldEntries = Plan.bSwitchedProject ? NoEntries : Previous.OwnedEntries;

	FBuildItems Items(Build);

	// A media file's content hash recognizes it renamed only when no other media entry of the record and no other media
	// file of the build has it.
	TMap<FString, int32> RecordHashCounts;
	for (const FStoryFlowOwnedEntry& Entry : OldEntries)
	{
		if (Entry.Kind == EStoryFlowOwnedKind::Media && !Entry.ContentHash.IsEmpty())
		{
			++RecordHashCounts.FindOrAdd(Entry.ContentHash);
		}
	}
	TMap<FString, int32> BuildHashCounts;
	TMap<FString, FString> BuildPathByHash;
	for (const FString& Path : Items.Media.Paths)
	{
		if (const FString* Hash = BuildMediaHashes.Find(Path))
		{
			++BuildHashCounts.FindOrAdd(*Hash);
			BuildPathByHash.Add(*Hash, Path);
		}
	}

	// Where each entry's asset is, asked once per entry.
	TArray<EStoryFlowEntryLocation> Locations;
	Locations.Reserve(OldEntries.Num());
	for (const FStoryFlowOwnedEntry& Entry : OldEntries)
	{
		Locations.Add(LocationOf(Entry));
	}

	// One entry carries each item on, the first by this rank: an asset still in the output folder (Inside or
	// InsideElsewhere) before one Missing or Outside, then an entry that is not pending, then a pending one already at
	// the item's path in this build, so a restored item keeps the asset at its path. A Missing or Outside entry carries
	// only when none of the item's assets is in the folder, and is then dropped or released, the item recorded fresh.
	// Any other entry is a kept copy, an asset the caller kept for that item, and goes as an item gone from the build.
	const auto CarryRank = [&Items, &OldEntries, &Locations](int32 Index)
	{
		const FStoryFlowOwnedEntry& Entry = OldEntries[Index];
		const bool bInFolder = Locations[Index] == EStoryFlowEntryLocation::Inside || Locations[Index] == EStoryFlowEntryLocation::InsideElsewhere;
		const FString* Path = Items.Of(Entry.Kind).PathById.Find(Entry.Identity);
		const int32 Standing = !Entry.bPending ? 2 : (Path && Path->Equals(Entry.SourcePath) ? 1 : 0);
		return (bInFolder ? 3 : 0) + Standing;
	};
	for (int32 Index = 0; Index < OldEntries.Num(); ++Index)
	{
		const FStoryFlowOwnedEntry& Entry = OldEntries[Index];
		TMap<FString, int32>& Carriers = Items.Of(Entry.Kind).Carriers;
		if (int32* Carrier = Carriers.Find(Entry.Identity))
		{
			if (CarryRank(Index) > CarryRank(*Carrier))
			{
				*Carrier = Index;
			}
		}
		else
		{
			Carriers.Add(Entry.Identity, Index);
		}
	}

	TArray<const FStoryFlowOwnedEntry*> MediaNotListed;
	for (int32 Index = 0; Index < OldEntries.Num(); ++Index)
	{
		const FStoryFlowOwnedEntry& Entry = OldEntries[Index];
		const EStoryFlowEntryLocation Location = Locations[Index];
		if (Location == EStoryFlowEntryLocation::Missing)
		{
			// Deleted by hand: nothing is left to move or remove.
			continue;
		}
		if (Location == EStoryFlowEntryLocation::Outside)
		{
			Plan.Releases.Add(Entry);
			continue;
		}

		FKindItems& Kind = Items.Of(Entry.Kind);
		const bool bMedia = Entry.Kind == EStoryFlowOwnedKind::Media;
		const bool bKeptCopy = Kind.Carriers.FindChecked(Entry.Identity) != Index;
		if (const FString* Path = bKeptCopy ? nullptr : Kind.PathById.Find(Entry.Identity))
		{
			// Still in the build: carried on at its path now, its asset moved there when it isn't.
			Kind.Carried.Add(Entry.Identity);
			if ((!Path->Equals(Entry.SourcePath) || Location == EStoryFlowEntryLocation::InsideElsewhere) && !(bMedia && Plan.bMediaHeld))
			{
				Plan.Moves.Emplace(Entry, *Path);
			}
			FStoryFlowOwnedEntry& Next = Plan.NewEntries.Add_GetRef(Entry);
			Next.SourcePath = *Path;
			Next.bPending = false;
			if (bMedia)
			{
				Next.Identity = *Path;
				if (const FString* Hash = BuildMediaHashes.Find(*Path))
				{
					Next.ContentHash = *Hash;
				}
			}
		}
		else if (bMedia && !bKeptCopy)
		{
			// Renamed, removed or held: decided once every media file of the build has been matched by its path.
			MediaNotListed.Add(&Entry);
		}
		else if (bMedia && Plan.bMediaHeld)
		{
			// A media copy stays as it is while media are held.
			Plan.NewEntries.Add(Entry);
		}
		else if (Location == EStoryFlowEntryLocation::Inside && Kind.Paths.Contains(Entry.SourcePath))
		{
			Plan.Vacate.Emplace(Entry, Entry.SourcePath);
		}
		else
		{
			Plan.Removals.Add(Entry);
		}
	}

	for (const FStoryFlowOwnedEntry* Entry : MediaNotListed)
	{
		if (Plan.bMediaHeld)
		{
			Plan.NewEntries.Add(*Entry);
			continue;
		}
		const FString& Hash = Entry->ContentHash;
		const FString* Renamed = !Hash.IsEmpty() && RecordHashCounts.FindRef(Hash) == 1 && BuildHashCounts.FindRef(Hash) == 1
			? BuildPathByHash.Find(Hash)
			: nullptr;
		if (Renamed && !Items.Media.Carried.Contains(*Renamed))
		{
			Items.Media.Carried.Add(*Renamed);
			Plan.Moves.Emplace(*Entry, *Renamed);
			FStoryFlowOwnedEntry& Next = Plan.NewEntries.Add_GetRef(*Entry);
			Next.Identity = *Renamed;
			Next.SourcePath = *Renamed;
			Next.bPending = false;
		}
		else
		{
			Plan.Removals.Add(*Entry);
		}
	}

	// Every item of the build no entry carries on is new to the record: the import makes its asset.
	const auto RecordNew = [&Plan](FKindItems& Kind, EStoryFlowOwnedKind KindOf, const FString& Identity, const FString& Path, const FString& ContentHash)
	{
		bool bCarried = false;
		Kind.Carried.Add(Identity, &bCarried);
		if (!bCarried)
		{
			FStoryFlowOwnedEntry& New = Plan.NewEntries.AddDefaulted_GetRef();
			New.Kind = KindOf;
			New.Identity = Identity;
			New.SourcePath = Path;
			New.ContentHash = ContentHash;
		}
	};
	for (const FStoryFlowBuildScript& Script : Build.Scripts)
	{
		RecordNew(Items.Scripts, EStoryFlowOwnedKind::Script, Script.Id, NormalizeScriptPath(Script.Path), FString());
	}
	for (const TPair<FString, FString>& Character : Build.CharacterIdToKey)
	{
		RecordNew(Items.Characters, EStoryFlowOwnedKind::Character, Character.Key, Character.Value, FString());
	}
	for (const FString& Id : Build.DataAssetIds)
	{
		RecordNew(Items.DataAssets, EStoryFlowOwnedKind::DataAsset, Id, Id, FString());
	}
	for (const FString& Path : Build.Media)
	{
		// A media file not in the build gets no entry: the import makes no asset for it.
		if (const FString* Hash = BuildMediaHashes.Find(Path))
		{
			RecordNew(Items.Media, EStoryFlowOwnedKind::Media, Path, Path, *Hash);
		}
	}

	Plan.ScriptAliases = PlanAliases(Plan.bSwitchedProject ? NoAliases : Previous.ScriptAliases, OldEntries, EStoryFlowOwnedKind::Script, Items.Scripts);
	Plan.CharacterAliases = PlanAliases(Plan.bSwitchedProject ? NoAliases : Previous.CharacterAliases, OldEntries, EStoryFlowOwnedKind::Character, Items.Characters);
	return Plan;
}
