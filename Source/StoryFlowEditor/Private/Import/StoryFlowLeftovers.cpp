// Copyright 2026 StoryFlow. All Rights Reserved.

#include "Import/StoryFlowLeftovers.h"
#include "Import/StoryFlowImporter.h"
#include "Import/StoryFlowReconcilePrivate.h"
#include "StoryFlowRuntime.h"
#include "Data/StoryFlowCharacterAsset.h"
#include "Data/StoryFlowDataAssetAsset.h"
#include "Data/StoryFlowScriptAsset.h"
#include "SourceControl/StoryFlowSourceControlUtils.h"
#include "AssetRegistry/ARFilter.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "EditorAssetLibrary.h"
#include "EditorFramework/AssetImportData.h"
#include "Editor.h"
#include "Engine/Texture.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/RedirectCollector.h"
#include "ObjectTools.h"
#include "Sound/SoundBase.h"

namespace StoryFlowLeftoversPrivate
{
	constexpr EStoryFlowOwnedKind Kinds[] = { EStoryFlowOwnedKind::Script, EStoryFlowOwnedKind::Character, EStoryFlowOwnedKind::DataAsset, EStoryFlowOwnedKind::Media };

	/** Why a leftover is one, in the report's lines: an earlier sync left it, or it was imported on its own. */
	const TCHAR* const LeftBehind = TEXT("no sync tracks it");

	/**
	 * True for a package a leftover may be at: anywhere under the output folder ContentPath, where every version of the
	 * import has put what it makes, but not in its Lipsync folder.
	 */
	bool IsLeftoverPlace(const FString& PackageName, const FString& ContentPath)
	{
		return PackageName.StartsWith(ContentPath + TEXT("/"), ESearchCase::IgnoreCase)
			&& !PackageName.StartsWith(ContentPath / TEXT("Lipsync/"), ESearchCase::IgnoreCase);
	}

	/** The ASCII letters and digits of Text, lowercase: what every version of the import keeps of a path in a name. */
	FString Spelling(const FString& Text)
	{
		FString Letters;
		for (const TCHAR Char : Text)
		{
			if (Char < 128 && FChar::IsAlnum(Char))
			{
				Letters.AppendChar(FChar::ToLower(Char));
			}
		}
		return Letters;
	}

	/** The kind of item the import makes an asset of the asset's class for, if any. */
	TOptional<EStoryFlowOwnedKind> KindOf(const FAssetData& Asset)
	{
		for (const EStoryFlowOwnedKind Kind : Kinds)
		{
			if (StoryFlowReconcilePrivate::IsOfKind(Asset, Kind))
			{
				return Kind;
			}
		}
		return {};
	}

	/**
	 * True for a texture or sound imported, as a sync imports one, from a file in a StoryFlow Editor build folder: one
	 * whose path in the build the asset is named after, as every version of the import names it ("images/my-bg.png"
	 * became images_mybg before 1.0.5 and images_my_bg since), or the WAV the import writes beside an MP3 to import it
	 * through. The user's own media in the output folder are never imported so.
	 */
	bool ImportedFromBuild(const FAssetData& Asset)
	{
		FString Json;
		if (!Asset.GetTagValue(UObject::SourceFileTagName(), Json))
		{
			return false;
		}
		const TOptional<FAssetImportInfo> Info = FAssetImportInfo::FromJson(Json);
		if (!Info.IsSet())
		{
			return false;
		}
		for (const FAssetImportInfo::FSourceFile& Source : Info->SourceFiles)
		{
			TArray<FString> Segments;
			Source.RelativeFilename.Replace(TEXT("\\"), TEXT("/")).ParseIntoArray(Segments, TEXT("/"));
			FString InBuild;
			for (int32 Index = Segments.Num() - 1; Index > 0; --Index)
			{
				InBuild = InBuild.IsEmpty() ? Segments[Index] : Segments[Index] / InBuild;
				if (Segments[Index - 1].Equals(TEXT("build"), ESearchCase::IgnoreCase)
					&& (Spelling(FPaths::GetBaseFilename(InBuild, /*bRemovePath*/ false)) == Spelling(Asset.AssetName.ToString())
						|| FPaths::GetCleanFilename(InBuild).StartsWith(TEXT("sf_mp3_"))))
				{
					return true;
				}
			}
		}
		return false;
	}

	/**
	 * The packages that are no leftovers of Project: what its ownership record lists and what it leaves alone
	 * (IgnoredLeftovers), each also where a move by hand took it, and what its maps hold.
	 */
	TSet<FName> ProjectPackages(const UStoryFlowProjectAsset& Project)
	{
		IAssetRegistry& Registry = IAssetRegistry::GetChecked();
		TSet<FName> Packages;
		const auto AddObject = [&Registry, &Packages](const FString& Object)
		{
			const FSoftObjectPath Path(Object);
			if (!Path.IsNull())
			{
				Packages.Add(Path.GetLongPackageFName());
				Packages.Add(Registry.GetRedirectedObjectPath(Path).GetLongPackageFName());
			}
		};
		for (const FStoryFlowOwnedEntry& Entry : Project.OwnedEntries)
		{
			AddObject(Entry.Object);
		}
		for (const FString& Object : Project.IgnoredLeftovers)
		{
			AddObject(Object);
		}
		const auto AddMedia = [&Packages](const TMap<FString, TSoftObjectPtr<UObject>>& Resolved)
		{
			for (const TPair<FString, TSoftObjectPtr<UObject>>& Pair : Resolved)
			{
				Packages.Add(Pair.Value.ToSoftObjectPath().GetLongPackageFName());
			}
		};
		AddMedia(Project.ResolvedAssets);
		for (const TPair<FString, UStoryFlowScriptAsset*>& Pair : Project.Scripts)
		{
			if (Pair.Value)
			{
				Packages.Add(Pair.Value->GetOutermost()->GetFName());
				AddMedia(Pair.Value->ResolvedAssets);
			}
		}
		for (const TPair<FString, UStoryFlowCharacterAsset*>& Pair : Project.Characters)
		{
			if (Pair.Value)
			{
				Packages.Add(Pair.Value->GetOutermost()->GetFName());
				AddMedia(Pair.Value->ResolvedAssets);
			}
		}
		for (const TPair<FString, UStoryFlowDataAssetAsset*>& Pair : Project.DataAssets)
		{
			if (Pair.Value)
			{
				Packages.Add(Pair.Value->GetOutermost()->GetFName());
			}
		}
		return Packages;
	}

	/** The SF_Project syncs keep in the output folder ContentPath, as the asset registry has it, or invalid when none. */
	FAssetData ProjectAssetAt(const FString& ContentPath)
	{
		TArray<FAssetData> There;
		IAssetRegistry::GetChecked().GetAssetsByPackageName(FName(*(ContentPath / TEXT("SF_Project"))), There);
		for (const FAssetData& Asset : There)
		{
			if (Asset.IsInstanceOf(UStoryFlowProjectAsset::StaticClass()))
			{
				return Asset;
			}
		}
		return FAssetData();
	}

	/** The output folder PackageName is in: the nearest folder above it that holds an SF_Project, or empty when none. */
	FString OutputFolderOf(const FString& PackageName)
	{
		for (FString Folder = FPaths::GetPath(PackageName); !Folder.IsEmpty(); Folder = FPaths::GetPath(Folder))
		{
			if (ProjectAssetAt(Folder).IsValid())
			{
				return Folder;
			}
		}
		return FString();
	}

	/** The asset of Kind at PackageName, not a redirector, or invalid when there is none. */
	FAssetData AssetOfKindAt(const FString& PackageName, EStoryFlowOwnedKind Kind)
	{
		TArray<FAssetData> There;
		IAssetRegistry::GetChecked().GetAssetsByPackageName(FName(*PackageName), There);
		for (const FAssetData& Asset : There)
		{
			if (!Asset.IsRedirector() && StoryFlowReconcilePrivate::IsOfKind(Asset, Kind))
			{
				return Asset;
			}
		}
		return FAssetData();
	}

	/** The one current script that shares a node id other than the start node's "0" with Old, as a moved script does. */
	const UStoryFlowScriptAsset* ScriptPairOf(const UStoryFlowScriptAsset* Old, const UStoryFlowProjectAsset& Project)
	{
		if (!Old)
		{
			return nullptr;
		}
		const UStoryFlowScriptAsset* Pair = nullptr;
		for (const TPair<FString, UStoryFlowScriptAsset*>& Current : Project.Scripts)
		{
			const UStoryFlowScriptAsset* Script = Current.Value;
			if (!Script || Script == Pair)
			{
				continue;
			}
			for (const TPair<FString, FStoryFlowNode>& Node : Old->Nodes)
			{
				if (Node.Key != TEXT("0") && Script->Nodes.Contains(Node.Key))
				{
					if (Pair)
					{
						// Node ids shared with two scripts tell neither apart
						return nullptr;
					}
					Pair = Script;
					break;
				}
			}
		}
		return Pair;
	}

	/**
	 * The current character the da_ id of Old's name key names, "<da_ id>.cf_name": a name is keyed on the character that
	 * declares it. None when another current character has that name key too: it is inherited then, and the id may name
	 * another character than the one Old was a copy of.
	 */
	const UStoryFlowCharacterAsset* CharacterPairOf(const UStoryFlowCharacterAsset* Old, const UStoryFlowProjectAsset& Project)
	{
		if (!Old || !Old->Name.StartsWith(TEXT("da_")))
		{
			return nullptr;
		}
		FString Id;
		if (!Old->Name.Split(TEXT("."), &Id, nullptr))
		{
			Id = Old->Name;
		}
		const FString* Key = Project.CharacterIdToPath.Find(Id);
		const UStoryFlowCharacterAsset* Pair = Key ? Project.Characters.FindRef(*Key) : nullptr;
		for (const TPair<FString, UStoryFlowCharacterAsset*>& Current : Project.Characters)
		{
			if (Current.Value && Current.Value != Pair && Current.Value->Name == Old->Name)
			{
				return nullptr;
			}
		}
		return Pair;
	}

	/** A chosen leftover as the asset registry has it now, with the output folder it is in. */
	struct FTarget
	{
		FStoryFlowLeftover Leftover;
		FAssetData Asset;
		FString ContentPath;
	};

	/**
	 * Point what uses the leftover at its pair with the editor's own Replace References, UEditorAssetLibrary::
	 * ConsolidateAssets, which saves every loaded user and leaves in the leftover's place a redirector to the pair, for the
	 * users it did not load. Only when the editor asks nothing on the way: no C++ class default refers to the leftover, and
	 * revision control or a read-only file stops neither its file nor a user's. Never when a loaded user has unsaved
	 * changes, which that save would write without asking. False, with OutBlocker saying what keeps the leftover, when it
	 * stays.
	 */
	bool MoveReferencesToPair(const FTarget& Target, const TArray<FString>& Users, const TMap<FName, FString>& CodeUses, FString& OutBlocker)
	{
		using namespace StoryFlowReconcilePrivate;

		const FString PackageName = Target.Asset.PackageName.ToString();
		const FString& PairPackage = Target.Leftover.PairedWith;
		if (const FString* ClassName = CodeUses.Find(Target.Asset.PackageName))
		{
			OutBlocker = CodeUseReason(*ClassName);
			return false;
		}
		OutBlocker = StillUse(Users);
		const FAssetData Pair = AssetOfKindAt(PairPackage, Target.Leftover.Kind);
		if (!Pair.IsValid())
		{
			OutBlocker += FString::Printf(TEXT(", and its pair %s is gone"), *PairPackage);
			return false;
		}
		const FString Filename = FPaths::ConvertRelativePathToFull(FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension()));
		TArray<FString> Files;
		for (const FString& User : Users)
		{
			FString File;
			if (FPackageName::DoesPackageExist(User, &File))
			{
				Files.Add(FPaths::ConvertRelativePathToFull(File));
			}
		}
		FString Reason;
		if (!StoryFlowSourceControl::CanReplaceReferences(Filename, Files, Reason))
		{
			OutBlocker += FString::Printf(TEXT(", and its references can't move to %s because %s"), *PairPackage, *Reason);
			return false;
		}
		UObject* Leftover = Target.Asset.GetAsset();
		UObject* Current = Pair.GetAsset();
		if (!Leftover || !Current)
		{
			OutBlocker += TEXT(", and it or its pair could not be loaded");
			return false;
		}
		// Replace References saves every package it points at the pair, so the user's unsaved changes there would be saved
		// with it. A user loaded with such changes keeps the leftover, as does one only in memory.
		TArray<FString> Unsaved;
		for (const FString& User : Users)
		{
			const UPackage* Loaded = FindPackage(nullptr, *User);
			if (Loaded && Loaded->IsDirty())
			{
				Unsaved.AddUnique(User);
			}
		}
		bool bReferenced = false;
		bool bReferencedByUndo = false;
		FReferencerInformationList InMemory;
		ObjectTools::GatherObjectReferencersForDeletion(Leftover, bReferenced, bReferencedByUndo, &InMemory);
		for (const FReferencerInformation& Reference : InMemory.ExternalReferences)
		{
			const UPackage* Loaded = Reference.Referencer ? Reference.Referencer->GetOutermost() : nullptr;
			if (Loaded && Loaded != Leftover->GetOutermost() && Loaded->IsDirty())
			{
				Unsaved.AddUnique(Loaded->GetName());
			}
		}
		if (Unsaved.Num() > 0)
		{
			OutBlocker += FString::Printf(TEXT(", and %s %s unsaved changes. Save or discard them, then run Clean Up Leftovers again"),
				*JoinNames(Unsaved), Unsaved.Num() == 1 ? TEXT("has") : TEXT("have"));
			return false;
		}
		// A package not fully loaded makes the editor ask to load it
		Leftover->GetOutermost()->FullyLoad();
		Current->GetOutermost()->FullyLoad();
		UEditorAssetLibrary::ConsolidateAssets(Current, { Leftover });
		// What is left decides, not the call: done, the leftover's package holds a redirector to the pair, and no asset
		if (AssetOfKindAt(PackageName, Target.Leftover.Kind).IsValid())
		{
			OutBlocker += FString::Printf(TEXT(", and the editor could not move its references to %s"), *PairPackage);
			return false;
		}
		// The editor learns of a redirector it made only when it next reads it from disk. Until then soft paths to the
		// leftover would not follow it on save, and removing the redirector trips an engine ensure (UE 5.3), so it is
		// registered here as the editor's own rename registers the redirectors it makes.
		GRedirectCollector.AddAssetPathRedirection(Target.Asset.GetSoftObjectPath(), Pair.GetSoftObjectPath());
		// The registry learns what the files it saved use now
		Files.Add(Filename);
		IAssetRegistry::GetChecked().ScanFilesSynchronous(Files, /*bForceRescan*/ true);
		return true;
	}

	/** Log the clean up's report as a sync logs its own. */
	void LogCleanUp(const FStoryFlowReconcileReport& Report)
	{
		if (!Report.NotReconciledReason.IsEmpty())
		{
			UE_LOG(LogStoryFlow, Display, TEXT("StoryFlow: Nothing was removed. %s"), *Report.NotReconciledReason);
		}
		for (const FString& Line : Report.Removed)
		{
			UE_LOG(LogStoryFlow, Display, TEXT("StoryFlow: %s"), *Line);
		}
		for (const FString& Line : Report.Kept)
		{
			UE_LOG(LogStoryFlow, Warning, TEXT("StoryFlow: %s"), *Line);
		}
	}
}

TArray<FStoryFlowLeftover> StoryFlowFindLeftovers(const FString& InContentPath, const UStoryFlowProjectAsset& Project)
{
	using namespace StoryFlowLeftoversPrivate;

	const FString ContentPath = InContentPath.EndsWith(TEXT("/")) ? InContentPath.LeftChop(1) : InContentPath;
	IAssetRegistry& Registry = IAssetRegistry::GetChecked();
	const auto FindUnder = [&Registry, &ContentPath](const TArray<const UClass*>& Classes)
	{
		FARFilter Filter;
		for (const UClass* Class : Classes)
		{
			Filter.ClassPaths.Add(Class->GetClassPathName());
		}
		Filter.bRecursiveClasses = true;
		Filter.PackagePaths.Add(FName(*ContentPath));
		Filter.bRecursivePaths = true;
		TArray<FAssetData> Found;
		Registry.GetAssets(Filter, Found);
		return Found;
	};

	// Another project synced into a folder inside this one keeps its assets there
	TArray<FString> OtherOutputFolders;
	for (const FAssetData& Other : FindUnder({ UStoryFlowProjectAsset::StaticClass() }))
	{
		const FString Folder = Other.PackagePath.ToString();
		if (Other.AssetName == TEXT("SF_Project") && !Folder.Equals(ContentPath, ESearchCase::IgnoreCase))
		{
			OtherOutputFolders.Add(Folder + TEXT("/"));
		}
	}

	// The classes the import makes, anywhere under the output folder: earlier versions put them in other folders
	const TArray<FAssetData> Assets = FindUnder({ UStoryFlowScriptAsset::StaticClass(), UStoryFlowCharacterAsset::StaticClass(), UStoryFlowDataAssetAsset::StaticClass(), UTexture::StaticClass(), USoundBase::StaticClass() });
	const TSet<FName> Held = ProjectPackages(Project);
	const FName ProjectPackage = Project.GetOutermost()->GetFName();
	// With the output folder at the root of the content (/Game), a texture or sound from any build folder anywhere in the
	// project could be the user's own art: media are offered only from an output folder of their own
	const bool bOutputIsContentRoot = !ContentPath.RightChop(1).Contains(TEXT("/"));
	TArray<FStoryFlowLeftover> Leftovers;
	for (const FAssetData& Asset : Assets)
	{
		const FString PackageName = Asset.PackageName.ToString();
		const TOptional<EStoryFlowOwnedKind> Kind = KindOf(Asset);
		if (!Kind || Held.Contains(Asset.PackageName) || !IsLeftoverPlace(PackageName, ContentPath)
			|| OtherOutputFolders.ContainsByPredicate([&PackageName](const FString& Folder) { return PackageName.StartsWith(Folder, ESearchCase::IgnoreCase); })
			|| (*Kind == EStoryFlowOwnedKind::Media && (bOutputIsContentRoot || !ImportedFromBuild(Asset))))
		{
			continue;
		}
		FStoryFlowLeftover& Leftover = Leftovers.AddDefaulted_GetRef();
		Leftover.Asset = Asset;
		Leftover.Kind = *Kind;
		Registry.GetReferencers(Asset.PackageName, Leftover.UsedBy);
		// The project the last sync saved names no leftover, though the registry may not have read it since
		Leftover.UsedBy.Remove(Asset.PackageName);
		Leftover.UsedBy.Remove(ProjectPackage);
	}
	Leftovers.Sort([](const FStoryFlowLeftover& A, const FStoryFlowLeftover& B)
	{
		return A.Kind != B.Kind ? A.Kind < B.Kind : A.Asset.PackageName.Compare(B.Asset.PackageName) < 0;
	});
	return Leftovers;
}

void StoryFlowPairLeftovers(TArray<FStoryFlowLeftover>& Leftovers, const UStoryFlowProjectAsset& Project)
{
	using namespace StoryFlowLeftoversPrivate;

	for (FStoryFlowLeftover& Leftover : Leftovers)
	{
		const UObject* Pair = nullptr;
		if (Leftover.Kind == EStoryFlowOwnedKind::Script)
		{
			Pair = ScriptPairOf(Cast<UStoryFlowScriptAsset>(Leftover.Asset.GetAsset()), Project);
		}
		else if (Leftover.Kind == EStoryFlowOwnedKind::Character)
		{
			Pair = CharacterPairOf(Cast<UStoryFlowCharacterAsset>(Leftover.Asset.GetAsset()), Project);
		}
		Leftover.PairedWith = Pair ? Pair->GetOutermost()->GetName() : FString();
	}
}

FStoryFlowReconcileReport StoryFlowCleanUpLeftovers(const TArray<FStoryFlowLeftover>& Chosen)
{
	using namespace StoryFlowLeftoversPrivate;
	using namespace StoryFlowReconcilePrivate;

	FStoryFlowReconcileReport Report;
	// What a game runs must not go from under it, and the editor's Replace References refuses to run then
	if (GEditor && GEditor->IsPlaySessionInProgress())
	{
		Report.NotReconciledReason = TEXT("Play In Editor is running. Stop it, then clean up again.");
		LogCleanUp(Report);
		return Report;
	}

	IAssetRegistry& Registry = IAssetRegistry::GetChecked();
	TArray<FTarget> Targets;
	TSet<FString> ProjectFiles;
	for (const FStoryFlowLeftover& Leftover : Chosen)
	{
		FTarget Target{ Leftover, Registry.GetAssetByObjectPath(Leftover.Asset.GetSoftObjectPath()), OutputFolderOf(Leftover.Asset.PackageName.ToString()) };
		// One gone since it was found, or no longer where a leftover can be, is left as it is
		if (!Target.Asset.IsValid() || Target.Asset.IsRedirector() || !IsOfKind(Target.Asset, Leftover.Kind)
			|| Target.ContentPath.IsEmpty() || !IsLeftoverPlace(Target.Asset.PackageName.ToString(), Target.ContentPath))
		{
			continue;
		}
		FString ProjectFile;
		if (FPackageName::DoesPackageExist(Target.ContentPath / TEXT("SF_Project"), &ProjectFile))
		{
			ProjectFiles.Add(FPaths::ConvertRelativePathToFull(ProjectFile));
		}
		Targets.Add(MoveTemp(Target));
	}
	// The project the last sync saved names no leftover, but until the registry reads it again it may count as a user
	Registry.ScanFilesSynchronous(ProjectFiles.Array(), /*bForceRescan*/ true);

	TSet<FName> Packages;
	for (const FTarget& Target : Targets)
	{
		Packages.Add(Target.Asset.PackageName);
	}
	const TMap<FName, FString> CodeUses = NativeDefaultsReferring(Packages);

	// Scripts, characters and Data Assets before media, which they hold
	Targets.StableSort([](const FTarget& A, const FTarget& B) { return A.Leftover.Kind < B.Leftover.Kind; });
	TMap<FString, TSet<FString>> TouchedFolders;
	// What each output folder's project holds now: a sync may have taken a leftover on since the list was made
	TMap<FString, TSet<FName>> HeldNow;
	for (const FTarget& Target : Targets)
	{
		const FString PackageName = Target.Asset.PackageName.ToString();
		if (!HeldNow.Contains(Target.ContentPath))
		{
			const UStoryFlowProjectAsset* Project = Cast<UStoryFlowProjectAsset>(ProjectAssetAt(Target.ContentPath).GetAsset());
			HeldNow.Add(Target.ContentPath, Project ? ProjectPackages(*Project) : TSet<FName>());
		}
		if (HeldNow.FindChecked(Target.ContentPath).Contains(Target.Asset.PackageName))
		{
			Report.Kept.Add(FString::Printf(TEXT("Kept %s: a sync tracks it now, so it is no leftover."), *PackageName));
			continue;
		}
		const TArray<FString> Users = UsersOf(Target.Asset.PackageName);
		FString Blocker;
		if (Users.Num() > 0 && !Target.Leftover.PairedWith.IsEmpty())
		{
			if (MoveReferencesToPair(Target, Users, CodeUses, Blocker))
			{
				Report.Removed.Add(FString::Printf(TEXT("Removed %s: %s, and what used it now uses %s."), *PackageName, LeftBehind, *Target.Leftover.PairedWith));
				continue;
			}
		}
		else if (RemoveAsset(Target.Asset, Target.ContentPath, CodeUses, Blocker))
		{
			Report.Removed.Add(FString::Printf(TEXT("Removed %s: %s and nothing uses it."), *PackageName, LeftBehind));
			TouchedFolders.FindOrAdd(Target.ContentPath).Add(FPackageName::GetLongPackagePath(PackageName));
			continue;
		}
		Report.Kept.Add(FString::Printf(TEXT("Kept %s: %s, but %s."), *PackageName, LeftBehind, *Blocker));
	}
	for (const TPair<FString, TSet<FString>>& Folders : TouchedFolders)
	{
		PruneFolders(Folders.Value, Folders.Key);
	}
	LogCleanUp(Report);
	return Report;
}

void StoryFlowLeaveLeftoversAlone(UStoryFlowProjectAsset& Project, const TArray<FStoryFlowLeftover>& LeftAlone)
{
	const TArray<FString> Before = Project.IgnoredLeftovers;
	for (const FStoryFlowLeftover& Leftover : LeftAlone)
	{
		Project.IgnoredLeftovers.AddUnique(Leftover.Asset.GetSoftObjectPath().ToString());
	}
	StoryFlowReconcilePrivate::DropStaleIgnoredLeftovers(Project);
	if (!(Project.IgnoredLeftovers == Before))
	{
		// Dirty, so a save that fails here leaves it for the next save to write, as the record does
		Project.MarkPackageDirty();
		UStoryFlowImporter::SaveProjectAsset(Project);
	}
}

UStoryFlowProjectAsset* StoryFlowSyncedProject(const FString& ContentPath)
{
	return Cast<UStoryFlowProjectAsset>(StoryFlowLeftoversPrivate::ProjectAssetAt(ContentPath.EndsWith(TEXT("/")) ? ContentPath.LeftChop(1) : ContentPath).GetAsset());
}
