// Copyright 2026 StoryFlow. All Rights Reserved.

#include "Import/StoryFlowReconcile.h"
#include "Import/StoryFlowBuildInfo.h"
#include "Import/StoryFlowImporter.h"
#include "Import/StoryFlowLeftovers.h"
#include "Import/StoryFlowReconcilePlanner.h"
#include "Import/StoryFlowReconcilePrivate.h"
#include "StoryFlowRuntime.h"
#include "Data/StoryFlowCharacterAsset.h"
#include "Data/StoryFlowDataAssetAsset.h"
#include "Data/StoryFlowScriptAsset.h"
#include "SourceControl/StoryFlowSourceControlUtils.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "Dom/JsonObject.h"
#include "Editor.h"
#include "Engine/Texture.h"
#include "HAL/FileManager.h"
#include "IAssetTools.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/RedirectCollector.h"
#include "Misc/SecureHash.h"
#include "ObjectTools.h"
#include "Serialization/ArchiveUObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Sound/SoundBase.h"
#include "UObject/ObjectRedirector.h"
#include "UObject/UObjectIterator.h"

namespace StoryFlowReconcilePrivate
{
	/** Whether this session has logged that a newer StoryFlow Editor enables cleanup. */
	bool bOlderEditorNoteLogged = false;

	/** Tests only: when set, whether the asset registry counts as still discovering assets. */
	TOptional<bool> RegistryLoadingForTests;

	bool IsAssetRegistryLoading()
	{
		return RegistryLoadingForTests.IsSet() ? RegistryLoadingForTests.GetValue() : IAssetRegistry::GetChecked().IsLoadingAssets();
	}

	void WaitForAssetRegistry()
	{
		IAssetRegistry& Registry = IAssetRegistry::GetChecked();
		if (Registry.IsLoadingAssets())
		{
			if (Registry.IsSearchAsync() && Registry.IsSearchAllAssets())
			{
				Registry.WaitForCompletion();
			}
			else
			{
				Registry.SearchAllAssets(/*bSynchronousSearch*/ true);
			}
		}
	}

	constexpr int32 KindCount = 4;

	int32 KindIndex(EStoryFlowOwnedKind Kind)
	{
		return FMath::Clamp(static_cast<int32>(Kind), 0, KindCount - 1);
	}

	const TCHAR* KindNoun(EStoryFlowOwnedKind Kind)
	{
		switch (Kind)
		{
		case EStoryFlowOwnedKind::Script:
			return TEXT("scripts");
		case EStoryFlowOwnedKind::Character:
			return TEXT("characters");
		case EStoryFlowOwnedKind::DataAsset:
			return TEXT("Data Assets");
		case EStoryFlowOwnedKind::Media:
			break;
		}
		return TEXT("media");
	}

	FString EntryKey(EStoryFlowOwnedKind Kind, const FString& Identity)
	{
		return FString::Printf(TEXT("%d:%s"), static_cast<int32>(Kind), *Identity);
	}

	/** True when the asset is of a class the import makes for Kind. */
	bool IsOfKind(const FAssetData& Asset, EStoryFlowOwnedKind Kind)
	{
		switch (Kind)
		{
		case EStoryFlowOwnedKind::Script:
			return Asset.IsInstanceOf(UStoryFlowScriptAsset::StaticClass());
		case EStoryFlowOwnedKind::Character:
			return Asset.IsInstanceOf(UStoryFlowCharacterAsset::StaticClass());
		case EStoryFlowOwnedKind::DataAsset:
			return Asset.IsInstanceOf(UStoryFlowDataAssetAsset::StaticClass());
		case EStoryFlowOwnedKind::Media:
			break;
		}
		return Asset.IsInstanceOf(UTexture::StaticClass()) || Asset.IsInstanceOf(USoundBase::StaticClass());
	}

	/** The file a path the build lists names, when it stays inside the build: false for an absolute one or one that climbs out. */
	bool FileInBuild(const FString& BuildDirectory, const FString& BuildPath, FString& OutFile)
	{
		if (BuildPath.IsEmpty() || !FPaths::IsRelative(BuildPath))
		{
			return false;
		}
		const FString Root = FPaths::ConvertRelativePathToFull(BuildDirectory);
		const FString File = FPaths::ConvertRelativePathToFull(Root, BuildPath);
		if (!FPaths::IsUnderDirectory(File, Root))
		{
			return false;
		}
		OutFile = File;
		return true;
	}

	FString PackageFilename(const FString& PackageName)
	{
		return FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
	}

	FString ObjectPathOf(const FString& PackageName)
	{
		return PackageName + TEXT(".") + FPackageName::GetShortName(PackageName);
	}

	/** "A", "A and B", "A, B and C". */
	FString JoinNames(const TArray<FString>& Names)
	{
		FString Joined;
		for (int32 Index = 0; Index < Names.Num(); ++Index)
		{
			if (Index > 0)
			{
				Joined += Index == Names.Num() - 1 ? TEXT(" and ") : TEXT(", ");
			}
			Joined += Names[Index];
		}
		return Joined;
	}

	/** "<names> still uses it" or "<names> still use it". */
	FString StillUse(const TArray<FString>& Names)
	{
		return FString::Printf(TEXT("%s still %s it"), *JoinNames(Names), Names.Num() == 1 ? TEXT("uses") : TEXT("use"));
	}

	/** Why an asset a native class default refers to stays: the editor asks before moving it, and C++ or a config expects it. */
	FString CodeUseReason(const FString& ClassName)
	{
		return FString::Printf(TEXT("the defaults of the C++ class %s refer to it"), *ClassName);
	}

	bool SameEntries(const TArray<FStoryFlowOwnedEntry>& A, const TArray<FStoryFlowOwnedEntry>& B)
	{
		if (A.Num() != B.Num())
		{
			return false;
		}
		for (int32 Index = 0; Index < A.Num(); ++Index)
		{
			const FStoryFlowOwnedEntry& X = A[Index];
			const FStoryFlowOwnedEntry& Y = B[Index];
			if (X.Kind != Y.Kind || X.bPending != Y.bPending
				|| !X.Identity.Equals(Y.Identity, ESearchCase::CaseSensitive)
				|| !X.SourcePath.Equals(Y.SourcePath, ESearchCase::CaseSensitive)
				|| !X.Object.Equals(Y.Object, ESearchCase::CaseSensitive)
				|| !X.ContentHash.Equals(Y.ContentHash, ESearchCase::CaseSensitive))
			{
				return false;
			}
		}
		return true;
	}

	bool SameAliases(const TMap<FString, FString>& A, const TMap<FString, FString>& B)
	{
		if (A.Num() != B.Num())
		{
			return false;
		}
		for (const TPair<FString, FString>& Alias : A)
		{
			const FString* Other = B.Find(Alias.Key);
			if (!Other || !Other->Equals(Alias.Value, ESearchCase::CaseSensitive))
			{
				return false;
			}
		}
		return true;
	}

	/** The packages an object's soft object paths name, collected as the editor's rename collects them from class defaults. */
	class FSoftPathCollector : public FArchiveUObject
	{
	public:
		using FArchiveUObject::operator<<;

		TSet<FName> Packages;

		FSoftPathCollector()
		{
			ArIsObjectReferenceCollector = true;
			ArIsModifyingWeakAndStrongReferences = true;
			SetIsSaving(true);
		}

		virtual bool ShouldSkipProperty(const FProperty* Property) const override
		{
			if (Property->HasAnyPropertyFlags(CPF_Transient | CPF_Deprecated | CPF_IsPlainOldData))
			{
				return true;
			}
			if (Property->GetClass()->GetCastFlags() & (CASTCLASS_FBoolProperty | CASTCLASS_FNameProperty | CASTCLASS_FStrProperty | CASTCLASS_FMulticastDelegateProperty))
			{
				return true;
			}
			if (const FArrayProperty* Array = CastField<FArrayProperty>(Property))
			{
				return ShouldSkipProperty(Array->Inner);
			}
			if (const FMapProperty* Map = CastField<FMapProperty>(Property))
			{
				return ShouldSkipProperty(Map->KeyProp) && ShouldSkipProperty(Map->ValueProp);
			}
			if (const FSetProperty* Set = CastField<FSetProperty>(Property))
			{
				return ShouldSkipProperty(Set->ElementProp);
			}
			return false;
		}

		virtual FArchive& operator<<(FSoftObjectPath& Value) override
		{
			Packages.Add(Value.GetLongPackageFName());
			return *this;
		}
	};

	/**
	 * The packages of Packages that a native class's default object refers to, hard or soft, each with that class's
	 * name. It is the check the editor's rename runs before it asks whether to go on (FAssetRenameManager::
	 * FindCDOReferences), and such an asset is in use: C++ code or a config file expects it where it is.
	 */
	TMap<FName, FString> NativeDefaultsReferring(const TSet<FName>& Packages)
	{
		TMap<FName, FString> Found;
		if (Packages.Num() == 0)
		{
			return Found;
		}
		for (TObjectIterator<UClass> It; It; ++It)
		{
			const UClass* Class = *It;
			UObject* Defaults = Class->GetDefaultObject(/*bCreateIfNeeded*/ false);
			if (!Defaults || !Defaults->HasAllFlags(RF_ClassDefaultObject) || !IsValid(Defaults) || Class->ClassGeneratedBy != nullptr
				|| Class->HasAnyClassFlags(CLASS_Deprecated | CLASS_NewerVersionExists))
			{
				continue;
			}
			for (TFieldIterator<FObjectProperty> Property(Class); Property; ++Property)
			{
				const UObject* Held = Property->GetObjectPropertyValue_InContainer(Defaults);
				if (Held && Packages.Contains(Held->GetOutermost()->GetFName()))
				{
					Found.FindOrAdd(Held->GetOutermost()->GetFName(), Class->GetName());
				}
			}
			FSoftPathCollector Collector;
			Defaults->Serialize(Collector);
			for (const FName& Package : Collector.Packages)
			{
				if (Packages.Contains(Package))
				{
					Found.FindOrAdd(Package, Class->GetName());
				}
			}
		}
		return Found;
	}

	TArray<FString> UsersOf(FName PackageName)
	{
		TArray<FName> Referencers;
		IAssetRegistry::GetChecked().GetReferencers(PackageName, Referencers);
		TArray<FString> Users;
		for (const FName& Referencer : Referencers)
		{
			if (Referencer != PackageName)
			{
				Users.Add(Referencer.ToString());
			}
		}
		return Users;
	}

	/**
	 * The redirector alone in the package User, in the output folder ContentPath but not its Lipsync folder, that leads to
	 * the asset, straight or through other redirectors, as a move leaves one where the asset was. Invalid when User is
	 * anything else.
	 */
	FAssetData RedirectorTo(const FAssetData& Asset, const FString& User, const FString& ContentPath)
	{
		if (!User.StartsWith(ContentPath + TEXT("/"), ESearchCase::IgnoreCase) || User.StartsWith(ContentPath / TEXT("Lipsync/"), ESearchCase::IgnoreCase))
		{
			return FAssetData();
		}
		IAssetRegistry& Registry = IAssetRegistry::GetChecked();
		TArray<FAssetData> There;
		Registry.GetAssetsByPackageName(FName(*User), There);
		if (There.Num() != 1 || !There[0].IsRedirector() || Registry.GetRedirectedObjectPath(There[0].GetSoftObjectPath()) != Asset.GetSoftObjectPath())
		{
			return FAssetData();
		}
		return There[0];
	}

	/**
	 * Delete the asset the way the Content Browser does, alone, through ObjectTools::DeleteObjects, which refuses
	 * anything referenced and handles revision control. False, with OutBlocker, when it stays.
	 */
	bool Delete(const FAssetData& Asset, FString& OutBlocker)
	{
		UObject* Object = Asset.GetAsset();
		if (!Object)
		{
			OutBlocker = TEXT("it could not be loaded to remove it");
			return false;
		}
		UPackage* Package = Object->GetOutermost();
		// A package not fully loaded makes the delete ask to load it
		Package->FullyLoad();

		bool bReferenced = false;
		bool bReferencedByUndo = false;
		FReferencerInformationList InMemory;
		ObjectTools::GatherObjectReferencersForDeletion(Object, bReferenced, bReferencedByUndo, &InMemory);
		TArray<FString> Users;
		for (const FReferencerInformation& Reference : InMemory.ExternalReferences)
		{
			if (Reference.Referencer && Reference.Referencer->GetOutermost() != Package)
			{
				Users.AddUnique(Reference.Referencer->GetOutermost()->GetName());
			}
		}
		if (Users.Num() > 0)
		{
			OutBlocker = StillUse(Users) + TEXT(" in memory");
			return false;
		}
		FCanDeleteAssetResult CanDelete;
		FEditorDelegates::OnAssetsCanDelete.Broadcast({ Object }, CanDelete);
		if (!CanDelete.Get())
		{
			OutBlocker = TEXT("the editor does not allow removing it right now");
			return false;
		}

		const FName PackageName = Package->GetFName();
		{
			// Anything the editor still asks takes its default answer, which never goes ahead
			TGuardValue<bool> NoDialogs(GIsRunningUnattendedScript, true);
			ObjectTools::DeleteObjects({ Object }, /*bShowConfirmation*/ false);
		}
		// What is left decides, not the call: a file still on disk would load the asset straight back in
		TArray<FAssetData> Left;
		IAssetRegistry::GetChecked().GetAssetsByPackageName(PackageName, Left);
		if (Left.Num() > 0 || FPackageName::DoesPackageExist(PackageName.ToString()))
		{
			OutBlocker = TEXT("the editor could not remove it");
			return false;
		}
		return true;
	}

	bool RemoveRedirector(const FAssetData& Redirector, FString& OutBlocker)
	{
		const TArray<FString> Users = UsersOf(Redirector.PackageName);
		if (Users.Num() > 0)
		{
			OutBlocker = StillUse(Users);
			return false;
		}
		if (!StoryFlowSourceControl::CanDelete(PackageFilename(Redirector.PackageName.ToString()), OutBlocker))
		{
			return false;
		}
		// The engine takes the redirection away with the redirector, and on UE 5.3 and 5.4 ensures it was registered
		const FSoftObjectPath From = Redirector.GetSoftObjectPath();
		const FSoftObjectPath To = IAssetRegistry::GetChecked().GetRedirectedObjectPath(From);
		if (!To.IsNull() && To != From)
		{
			GRedirectCollector.AddAssetPathRedirection(From, To);
		}
		return Delete(Redirector, OutBlocker);
	}

	bool RemoveAsset(const FAssetData& Asset, const FString& ContentPath, const TMap<FName, FString>& CodeUses, FString& OutBlocker)
	{
		// A redirector a move left where the asset was uses it only to lead to it, and so does one an earlier move left that
		// leads to it through that redirector: the chain of them, found from the asset outward. A package joins the chain
		// once, so the search ends even where redirectors lead in a circle.
		TArray<FAssetData> Chain;
		TSet<FName> InChain;
		// What uses the package other than the chain's redirectors, each of which joins the chain
		const auto OthersUsing = [&Asset, &ContentPath, &Chain, &InChain](FName Package)
		{
			TArray<FString> Others;
			for (const FString& User : UsersOf(Package))
			{
				if (InChain.Contains(FName(*User)))
				{
					continue;
				}
				const FAssetData Redirector = RedirectorTo(Asset, User, ContentPath);
				if (Redirector.IsValid())
				{
					InChain.Add(Redirector.PackageName);
					Chain.Add(Redirector);
				}
				else
				{
					Others.Add(User);
				}
			}
			return Others;
		};
		const TArray<FString> Users = OthersUsing(Asset.PackageName);
		// The first redirector of the chain something else uses, and what uses it
		FString UsedRedirector;
		TArray<FString> RedirectorUsers;
		for (int32 Index = 0; Index < Chain.Num(); ++Index)
		{
			const FName Package = Chain[Index].PackageName;
			TArray<FString> Others = OthersUsing(Package);
			if (RedirectorUsers.Num() == 0 && Others.Num() > 0)
			{
				UsedRedirector = Package.ToString();
				RedirectorUsers = MoveTemp(Others);
			}
		}
		if (Users.Num() > 0)
		{
			OutBlocker = StillUse(Users);
			return false;
		}
		if (const FString* ClassName = CodeUses.Find(Asset.PackageName))
		{
			OutBlocker = CodeUseReason(*ClassName);
			return false;
		}
		if (RedirectorUsers.Num() > 0)
		{
			OutBlocker = FString::Printf(TEXT("%s still %s the redirector at %s, which leads to it"), *JoinNames(RedirectorUsers),
				RedirectorUsers.Num() == 1 ? TEXT("uses") : TEXT("use"), *UsedRedirector);
			return false;
		}
		if (!StoryFlowSourceControl::CanDelete(PackageFilename(Asset.PackageName.ToString()), OutBlocker))
		{
			return false;
		}
		// Only once no other user, class default or revision control keeps the asset, so a redirector goes only for an asset
		// that can go. The outermost first: each was found after the one it leads through, and goes once nothing uses it.
		for (int32 Index = Chain.Num() - 1; Index >= 0; --Index)
		{
			const FAssetData& Redirector = Chain[Index];
			FString Why;
			if (!RemoveRedirector(Redirector, Why))
			{
				OutBlocker = FString::Printf(TEXT("the redirector at %s, which leads to it, can't be removed because %s"), *Redirector.PackageName.ToString(), *Why);
				return false;
			}
		}
		return Delete(Asset, OutBlocker);
	}

	void PruneFolders(const TSet<FString>& Folders, const FString& ContentPath)
	{
		IAssetRegistry& Registry = IAssetRegistry::GetChecked();
		const FString LipsyncFolder = ContentPath / TEXT("Lipsync");
		// Under the output folder but neither that folder itself nor in its Lipsync folder
		const auto IsPrunable = [&ContentPath, &LipsyncFolder](const FString& Folder)
		{
			return Folder.StartsWith(ContentPath + TEXT("/"), ESearchCase::IgnoreCase)
				&& !Folder.Equals(LipsyncFolder, ESearchCase::IgnoreCase)
				&& !Folder.StartsWith(LipsyncFolder + TEXT("/"), ESearchCase::IgnoreCase);
		};
		TArray<FString> Deepest = Folders.Array();
		Deepest.Sort([](const FString& A, const FString& B) { return A.Len() > B.Len(); });
		TSet<FString> Pruned;
		for (FString Folder : Deepest)
		{
			while (IsPrunable(Folder) && !Pruned.Contains(Folder) && !Registry.HasAssets(FName(*Folder), /*bRecursive*/ true))
			{
				const FString Directory = FPaths::ConvertRelativePathToFull(FPackageName::LongPackageNameToFilename(Folder + TEXT("/")));
				// Not a tree delete: a directory holding any file, an asset's or not, stays
				if (IFileManager::Get().DirectoryExists(*Directory) && !IFileManager::Get().DeleteDirectory(*Directory, /*RequireExists*/ false, /*Tree*/ false))
				{
					break;
				}
				Registry.RemovePath(Folder);
				Pruned.Add(Folder);
				Folder = FPaths::GetPath(Folder);
			}
		}
	}

	bool DropStaleIgnoredLeftovers(UStoryFlowProjectAsset& Project)
	{
		// An asset the registry has not found yet is not gone: dropping it would end for good what keeps another project's
		// assets out of the leftovers
		if (IsAssetRegistryLoading())
		{
			return false;
		}
		IAssetRegistry& Registry = IAssetRegistry::GetChecked();
		TSet<FName> Owned;
		for (const FStoryFlowOwnedEntry& Entry : Project.OwnedEntries)
		{
			const FSoftObjectPath Recorded(Entry.Object);
			if (!Recorded.IsNull())
			{
				Owned.Add(Recorded.GetLongPackageFName());
				Owned.Add(Registry.GetRedirectedObjectPath(Recorded).GetLongPackageFName());
			}
		}
		const int32 Before = Project.IgnoredLeftovers.Num();
		Project.IgnoredLeftovers.RemoveAll([&Registry, &Owned](const FString& Path)
		{
			const FSoftObjectPath Ignored(Path);
			const FSoftObjectPath Now = Registry.GetRedirectedObjectPath(Ignored);
			const FAssetData Asset = Registry.GetAssetByObjectPath(Now);
			return !Asset.IsValid() || Asset.IsRedirector() || Owned.Contains(Ignored.GetLongPackageFName()) || Owned.Contains(Now.GetLongPackageFName());
		});
		return Project.IgnoredLeftovers.Num() != Before;
	}

	/**
	 * What a reconciling sync says of the leftovers it counts, naming the command that cleans them up where the toolbar
	 * shows it: its main button reads Sync while connected and Connect while not.
	 */
	FString LeftoversNote(int32 Count)
	{
		const TCHAR* const Where = TEXT("choose Clean Up Leftovers... in the menu beside the Sync or Connect button on the toolbar.");
		return Count == 1
			? FString::Printf(TEXT("1 asset in the output folder is tracked by no sync: an earlier sync left it or it was imported on its own. To review it, %s"), Where)
			: FString::Printf(TEXT("%d assets in the output folder are tracked by no sync: earlier syncs left them or they were imported on their own. To review them, %s"), Count, Where);
	}

	/** "A" for one item, "A and 2 more" for three: the first of Names and how many more. */
	FString FirstAndMore(const TArray<FString>& Names, const TCHAR* MoreNoun = TEXT(""))
	{
		if (Names.Num() <= 1)
		{
			return Names.Num() == 1 ? Names[0] : FString();
		}
		return FString::Printf(TEXT("%s and %d more%s"), *Names[0], Names.Num() - 1, MoreNoun);
	}
}

struct FStoryFlowReconcile::FImpl
{
	UStoryFlowProjectAsset& Project;
	const FString BuildDirectory;
	const FString ContentPath;
	const FString LipsyncFolder;
	const FName ProjectPackage;
	IAssetRegistry& Registry;

	FStoryFlowBuildInfo Build;
	FStoryFlowReconcilePlan Plan;
	FStoryFlowReconcileReport Report;

	/** The content hash of each media file the build holds, by its contents.media path: none for one not in it. */
	TMap<FString, FString> BuildMediaHashes;

	/** True once the sync acts on the plan, which ends with writing the record. */
	bool bWritesRecord = false;

	/** True for a build from an older StoryFlow Editor, which logs a note once a session. */
	bool bOlderEditor = false;

	/** The record as the sync found it. */
	TArray<FStoryFlowOwnedEntry> PreviousEntries;
	TMap<FString, FString> PreviousScriptAliases;
	TMap<FString, FString> PreviousCharacterAliases;
	FString PreviousProjectId;
	FString PreviousExport;
	int32 PreviousVersion = 0;

	/** An owned asset to remove after the import: its entry, at where the asset is, and why it goes. */
	struct FCandidate
	{
		FStoryFlowOwnedEntry Entry;
		FString Why;
		/** Why the sync could not move it to its item's path, for an asset that stays behind its moved item. */
		FString MoveRefusal;
		/** A moved script's old asset: its move already says where it went, so its removal goes unlisted. */
		bool bPartOfMove = false;
	};
	TArray<FCandidate> Candidates;

	/** The files of what referred to each asset the sync renamed: the rename rewrote them. */
	TSet<FString> RewrittenReferencers;

	/** An asset the sync renames before the import: where it is, where it goes, and the files the rename rewrites. */
	struct FRename
	{
		FStoryFlowOwnedEntry Entry;
		/** The item's EntryKey under the identity it has now. */
		FString Key;
		FAssetData From;
		FString OriginalPackage;
		FString To;
		FString ItemPath;
		int32 CandidateIndex = INDEX_NONE;
		TArray<FString> ReferencerFiles;
	};

	/** The assets refused moves left at a path the build gives to another item, each with its candidate: vacated last. */
	TArray<FRename> LeftBehind;

	/** Where each moved item's asset went, by EntryKey: the record's object for it when the import then makes none. */
	TMap<FString, FString> MovedObjects;

	/** A moved script, by its EntryKey, and the package of its old asset: its Moved line waits for the import's new one. */
	struct FScriptMove
	{
		FString Key;
		FString From;
	};
	TArray<FScriptMove> ScriptMoves;

	/** Items whose asset the plan moves, by EntryKey under the identity they have now. */
	TSet<FString> MovingItems;

	/** The packages the build's items are made into. */
	TSet<FName> BuildPackages;

	/** After the import: each item's asset by EntryKey, and every package an item or a current source holds. */
	TMap<FString, FString> ItemObjects;
	TSet<FName> Held;

	/** Items whose asset the import could not save, by EntryKey. */
	TSet<FString> UnsavedItems;

	/** Folders that held an asset this sync moved or removed. */
	TSet<FString> TouchedFolders;

	/** Owned assets the sync keeps, back in the record pending. */
	TArray<FStoryFlowOwnedEntry> KeptEntries;

	/**
	 * The paths the import must not create at, each with the reason its error gives: an owned asset could not be moved
	 * aside from a path an item of the build now has, so that item is not imported this sync.
	 */
	TMap<FName, FString> RefusedImportPaths;

	/**
	 * The items the import must not make, by EntryKey of their kind and build path, each with the reason its error gives:
	 * another moved item claimed the package they flatten to.
	 */
	TMap<FString, FString> RefusedImportItems;

	/** Saves SF_Project the way the import does, for the sync to call once its renames have moved assets. */
	TFunction<bool()> SaveProject;

	/** True once this sync renamed an asset. */
	bool bRenamed = false;

	/** True until the project and the files renames rewrote are saved and read again, and after every rename since. */
	bool bRewritesUnread = true;

	FImpl(UStoryFlowProjectAsset& InProject, const FString& InBuildDirectory, const FString& InContentPath)
		: Project(InProject)
		, BuildDirectory(InBuildDirectory)
		, ContentPath(InContentPath.EndsWith(TEXT("/")) ? InContentPath.LeftChop(1) : InContentPath)
		, LipsyncFolder(ContentPath / TEXT("Lipsync"))
		, ProjectPackage(InProject.GetOutermost()->GetFName())
		, Registry(IAssetRegistry::GetChecked())
	{
	}

	void NotReconciled(const FString& Reason)
	{
		Report.NotReconciledReason = Reason;
	}

	FString SkipSentence(const FString& Skip) const
	{
		if (Skip == StoryFlowReconcileSkip::NoManifest)
		{
			return Build.bHasContents
				? TEXT("The project has no project id yet, which happens when its .storyflow file is read-only. Make that file writable, open the project in StoryFlow Editor and sync again.")
				: TEXT("The build comes from an older StoryFlow Editor, which lists no contents. A newer StoryFlow Editor build is needed to move and remove synced assets.");
		}
		if (Skip == StoryFlowReconcileSkip::InvalidIds)
		{
			return TEXT("The build lists a script with a missing or repeated id. Export it again from StoryFlow Editor.");
		}
		if (Skip == StoryFlowReconcileSkip::PathOutsideBuild)
		{
			return TEXT("The build lists a file outside its build folder.");
		}
		return TEXT("The build is older than the last one synced, so it removes nothing newer.");
	}

	/**
	 * Why a build whose export left out sources it could not read reconciles nothing: it may lack what they hold, which a
	 * sync would take for deleted. Names the first and how many more, in the words the other engines' plugins use.
	 */
	FString SkippedSourcesSentence() const
	{
		const TArray<FString>& Skipped = Build.SkippedSources;
		return Skipped.Num() == 1
			? FString::Printf(TEXT("StoryFlow Editor could not read %s when it exported this build. Fix it in StoryFlow Editor, then sync again."), *Skipped[0])
			: FString::Printf(TEXT("StoryFlow Editor could not read %s when it exported this build. Fix them in StoryFlow Editor, then sync again."),
				*StoryFlowReconcilePrivate::FirstAndMore(Skipped, Skipped.Num() == 2 ? TEXT(" file") : TEXT(" files")));
	}

	/**
	 * Why media are held this sync, in the words the other engines' plugins use: a data-only build holds none, or media
	 * files the build lists are not in it, which it names. StoryFlow Editor lists a medium whose file is missing from its
	 * project, so one broken reference holds every media move and removal.
	 */
	FString MediaHeldReason() const
	{
		if (Build.bDataOnly)
		{
			return TEXT("Media were neither moved nor removed: the build was exported with Data Only (Skip Assets), so it holds no media.");
		}
		TArray<FString> Missing;
		for (const FString& Path : Build.Media)
		{
			if (!BuildMediaHashes.Contains(Path))
			{
				Missing.Add(Path);
			}
		}
		if (Missing.Num() <= 1)
		{
			return Missing.Num() == 0 ? FString() : FString::Printf(TEXT("Media were neither moved nor removed: %s is listed in the build but isn't in it, as happens when its file is missing from the StoryFlow Editor project. Fix that reference in StoryFlow Editor, then sync again."),
				*Missing[0]);
		}
		return FString::Printf(TEXT("Media were neither moved nor removed: %s are listed in the build but aren't in it, as happens when their files are missing from the StoryFlow Editor project. Fix those references in StoryFlow Editor, then sync again."),
			*StoryFlowReconcilePrivate::FirstAndMore(Missing, Missing.Num() == 2 ? TEXT(" media file") : TEXT(" media files")));
	}

	/** True for a package syncs manage: under the output folder, and neither SF_Project nor in its Lipsync folder. */
	bool IsManaged(const FString& PackageName) const
	{
		return PackageName.StartsWith(ContentPath + TEXT("/"), ESearchCase::IgnoreCase)
			&& FName(*PackageName) != ProjectPackage
			&& !PackageName.StartsWith(LipsyncFolder + TEXT("/"), ESearchCase::IgnoreCase);
	}

	FString ItemPackage(EStoryFlowOwnedKind Kind, const FString& SourcePath) const
	{
		return UStoryFlowImporter::ItemPackageName(Kind, SourcePath, ContentPath);
	}

	bool IsItemOfBuild(const FStoryFlowOwnedEntry& Entry) const
	{
		switch (Entry.Kind)
		{
		case EStoryFlowOwnedKind::Script:
			return Build.Scripts.ContainsByPredicate([&Entry](const FStoryFlowBuildScript& Script) { return Script.Id == Entry.Identity; });
		case EStoryFlowOwnedKind::Character:
			return Build.CharacterIdToKey.Contains(Entry.Identity);
		case EStoryFlowOwnedKind::DataAsset:
			return Build.DataAssetIds.Contains(Entry.Identity);
		case EStoryFlowOwnedKind::Media:
			break;
		}
		return Build.Media.Contains(Entry.Identity);
	}

	/**
	 * Where an entry's asset is now: at its recorded object, or where a redirector a move by hand left there leads.
	 * False when nothing of the entry's kind is there. Asset registry only, nothing is loaded.
	 */
	bool FindAsset(const FStoryFlowOwnedEntry& Entry, FAssetData& OutAsset) const
	{
		const FSoftObjectPath Recorded(Entry.Object);
		if (Entry.Object.IsEmpty() || Recorded.IsNull())
		{
			return false;
		}
		const FAssetData Asset = Registry.GetAssetByObjectPath(Registry.GetRedirectedObjectPath(Recorded));
		if (!Asset.IsValid() || Asset.IsRedirector() || !StoryFlowReconcilePrivate::IsOfKind(Asset, Entry.Kind))
		{
			return false;
		}
		OutAsset = Asset;
		return true;
	}

	EStoryFlowEntryLocation Locate(const FStoryFlowOwnedEntry& Entry) const
	{
		FAssetData Asset;
		if (!FindAsset(Entry, Asset))
		{
			return EStoryFlowEntryLocation::Missing;
		}
		if (!IsManaged(Asset.PackageName.ToString()))
		{
			return EStoryFlowEntryLocation::Outside;
		}
		return Asset.PackageName == FSoftObjectPath(Entry.Object).GetLongPackageFName() ? EStoryFlowEntryLocation::Inside : EStoryFlowEntryLocation::InsideElsewhere;
	}

	/** The content hash of each media file the build holds, by its contents.media path. */
	TMap<FString, FString> HashBuildMedia() const
	{
		TMap<FString, FString> Hashes;
		for (const FString& Path : Build.Media)
		{
			FString File;
			if (StoryFlowReconcilePrivate::FileInBuild(BuildDirectory, Path, File) && FPaths::FileExists(File))
			{
				Hashes.Add(Path, LexToString(FMD5Hash::HashFile(*File)));
			}
		}
		return Hashes;
	}

	/** Gate 1: every script the build lists reads and parses, or OutUnread names the first that doesn't. */
	bool ReadEveryListedScript(FString& OutUnread) const
	{
		for (const FStoryFlowBuildScript& Script : Build.Scripts)
		{
			FString File;
			FString Text;
			TSharedPtr<FJsonObject> Json;
			if (!StoryFlowReconcilePrivate::FileInBuild(BuildDirectory, Script.Path, File) || !FFileHelper::LoadFileToString(Text, *File)
				|| !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json) || !Json.IsValid())
			{
				OutUnread = Script.Path;
				return false;
			}
		}
		return true;
	}

	void CollectBuildPackages()
	{
		for (const FStoryFlowBuildScript& Script : Build.Scripts)
		{
			BuildPackages.Add(FName(*ItemPackage(EStoryFlowOwnedKind::Script, NormalizeScriptPath(Script.Path))));
		}
		for (const TPair<FString, FString>& Character : Build.CharacterIdToKey)
		{
			BuildPackages.Add(FName(*ItemPackage(EStoryFlowOwnedKind::Character, Character.Value)));
		}
		for (const FString& Id : Build.DataAssetIds)
		{
			BuildPackages.Add(FName(*ItemPackage(EStoryFlowOwnedKind::DataAsset, Id)));
		}
		for (const FString& Path : Build.Media)
		{
			const FString Package = ItemPackage(EStoryFlowOwnedKind::Media, Path);
			if (!Package.IsEmpty())
			{
				BuildPackages.Add(FName(*Package));
			}
		}
	}

	int32 AddCandidate(const FStoryFlowOwnedEntry& Entry, const FAssetData& Asset, const FString& Why, bool bPartOfMove = false)
	{
		FCandidate& Candidate = Candidates.AddDefaulted_GetRef();
		Candidate.Entry = Entry;
		Candidate.Entry.Object = Asset.GetObjectPathString();
		Candidate.Why = Why;
		Candidate.bPartOfMove = bPartOfMove;
		return Candidates.Num() - 1;
	}

	/**
	 * Why an owned asset goes when its entry is not carried on: it is an older copy of an item of the build, or its item
	 * left the build. A script, character or Data Asset leaves when it is deleted. A media file leaves when nothing in
	 * StoryFlow Editor uses it any more, its file possibly still in the project.
	 */
	FString GoneWhy(const FStoryFlowOwnedEntry& Entry) const
	{
		if (IsItemOfBuild(Entry))
		{
			return TEXT("it is an older copy of an item the build has elsewhere");
		}
		return Entry.Kind == EStoryFlowOwnedKind::Media ? TEXT("nothing in StoryFlow Editor uses it any more") : TEXT("it was deleted in StoryFlow Editor");
	}

	/**
	 * Whether the editor can rename the asset without asking anything: no native class default refers to it, and
	 * revision control or a read-only file stops neither its own file nor one that refers to it. OutReferencerFiles
	 * gives the files of what refers to it, which the rename rewrites.
	 */
	bool CanRename(const FAssetData& Asset, const TMap<FName, FString>& CodeUses, TArray<FString>& OutReferencerFiles, FString& OutReason) const
	{
		if (const FString* ClassName = CodeUses.Find(Asset.PackageName))
		{
			OutReason = StoryFlowReconcilePrivate::CodeUseReason(*ClassName);
			return false;
		}
		TArray<FName> Referencers;
		Registry.GetReferencers(Asset.PackageName, Referencers);
		OutReferencerFiles.Reset();
		for (const FName& Referencer : Referencers)
		{
			FString File;
			if (Referencer != Asset.PackageName && FPackageName::DoesPackageExist(Referencer.ToString(), &File))
			{
				OutReferencerFiles.Add(File);
			}
		}
		return StoryFlowSourceControl::CanMove(StoryFlowReconcilePrivate::PackageFilename(Asset.PackageName.ToString()), OutReferencerFiles, OutReason);
	}

	/** Rename the asset once CanRename allows it, keeping the files the rename rewrites to read again before removals. */
	UObject* CheckedRenameTo(const FAssetData& Asset, const FString& PackageName, const TMap<FName, FString>& CodeUses, FString& OutReason)
	{
		TArray<FString> ReferencerFiles;
		if (!CanRename(Asset, CodeUses, ReferencerFiles, OutReason))
		{
			return nullptr;
		}
		UObject* Moved = RenameTo(Asset, PackageName, OutReason);
		if (Moved)
		{
			RewrittenReferencers.Append(ReferencerFiles);
		}
		return Moved;
	}

	/**
	 * Move the asset to the package PackageName with IAssetTools::RenameAssets, which fixes up and saves what refers to
	 * it and leaves a redirector when it must. The moved object, or null with the reason.
	 */
	UObject* RenameTo(const FAssetData& Asset, const FString& PackageName, FString& OutReason)
	{
		UObject* Object = Asset.GetAsset();
		if (!Object)
		{
			OutReason = TEXT("it could not be loaded");
			return nullptr;
		}
		// A package not fully loaded makes the rename ask to load it, the asset's own and one already at the destination
		Object->GetOutermost()->FullyLoad();
		if (UPackage* Existing = FindPackage(nullptr, *PackageName))
		{
			Existing->FullyLoad();
		}
		{
			// Anything the editor still asks takes its default answer, which never goes ahead
			TGuardValue<bool> NoDialogs(GIsRunningUnattendedScript, true);
			IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
			AssetTools.RenameAssets({ FAssetRenameData(Object, FPackageName::GetLongPackagePath(PackageName), FPackageName::GetShortName(PackageName)) });
		}
		if (Object->GetOutermost()->GetFName() != FName(*PackageName))
		{
			OutReason = TEXT("the editor could not move it");
			return nullptr;
		}
		bRenamed = true;
		bRewritesUnread = true;
		return Object;
	}

	/**
	 * Save the project and read again every file this sync's renames rewrote, so the registry knows what each uses now.
	 * RenameAssets points the project's loaded maps at the moved assets, but where it leaves a redirector it may save no
	 * file that refers to the asset (for one submitted to revision control it saves none), and it never tells the
	 * registry what the files it saved use now. A redirector a rename left is then used only by what the user made.
	 */
	void RefreshRewritten()
	{
		if (bRewritesUnread)
		{
			bRewritesUnread = false;
			if (SaveProject)
			{
				SaveProject();
			}
			RescanRewritten();
		}
	}

	/**
	 * Whether a move may put its asset in a redirector's place, as the editor's rename does with a redirector to an asset
	 * of its class (ObjectTools::RenameSingleObject), saving the asset over the redirector's file. One that leads to the
	 * moving asset may go. Another only when nothing uses it once the project and the files renames rewrote are read
	 * again, or what names it would get a different asset. Its file must be one the sync may write: under revision
	 * control it is checked out first.
	 */
	bool CanReplaceRedirector(const FAssetData& Redirector, bool bLeadsToMover, FString& OutReason)
	{
		using namespace StoryFlowReconcilePrivate;

		const FString PackageName = Redirector.PackageName.ToString();
		if (!bLeadsToMover)
		{
			TArray<FString> Users = UsersOf(Redirector.PackageName);
			if (Users.Num() > 0)
			{
				RefreshRewritten();
				Users = UsersOf(Redirector.PackageName);
			}
			if (Users.Num() > 0)
			{
				OutReason = FString::Printf(TEXT("the redirector at %s is in use by %s"), *PackageName, *JoinNames(Users));
				return false;
			}
		}
		const FString Filename = FPaths::ConvertRelativePathToFull(PackageFilename(PackageName));
		FString Reason;
		if (!StoryFlowSourceControl::CanDelete(Filename, Reason) || !StoryFlowSourceControl::EnsureWritable(Filename, Reason))
		{
			OutReason = FString::Printf(TEXT("the redirector at %s can't be replaced because %s"), *PackageName, *Reason);
			return false;
		}
		return true;
	}

	/** A package beside PackageName, its name with Suffix, that nothing holds and no item of the build is made into. */
	FString FreePackageBeside(const FString& PackageName, const TCHAR* Suffix) const
	{
		for (int32 Number = 1; ; ++Number)
		{
			const FString Name = Number == 1 ? PackageName + Suffix : FString::Printf(TEXT("%s%s%d"), *PackageName, Suffix, Number);
			TArray<FAssetData> There;
			Registry.GetAssetsByPackageName(FName(*Name), There);
			if (There.Num() == 0 && !FPackageName::DoesPackageExist(Name) && !FindPackage(nullptr, *Name) && !BuildPackages.Contains(FName(*Name)))
			{
				return Name;
			}
		}
	}

	enum class EOccupant : uint8
	{
		Free,
		/** An asset that moves away first. */
		Mover,
		Taken
	};

	/** What is at the package a move goes to, with OutReason saying why for one that is taken. */
	EOccupant OccupantAt(const FString& PackageName, const FAssetData& Moving, const TArray<FRename>& Pending, FString& OutReason)
	{
		TArray<FAssetData> There;
		Registry.GetAssetsByPackageName(FName(*PackageName), There);
		for (const FAssetData& Asset : There)
		{
			if (Asset.IsRedirector())
			{
				// One a move by hand left leads to the asset moving back. The move takes its place, or that of another nothing uses.
				const bool bLeadsToMover = Registry.GetRedirectedObjectPath(Asset.GetSoftObjectPath()) == Moving.GetSoftObjectPath();
				if (CanReplaceRedirector(Asset, bLeadsToMover, OutReason))
				{
					continue;
				}
				return EOccupant::Taken;
			}
			const bool bMovesAway = Pending.ContainsByPredicate([&Asset](const FRename& Other) { return Other.From.PackageName == Asset.PackageName; });
			OutReason = FString::Printf(TEXT("another asset is already at %s"), *PackageName);
			return bMovesAway ? EOccupant::Mover : EOccupant::Taken;
		}
		// A package only in memory with an asset in it takes the name too. A redirector does not: the registry has answered
		// for it, and one a move by hand left stays loaded for the rest of the editor session.
		const UPackage* InMemory = FindPackage(nullptr, *PackageName);
		const UObject* InMemoryAsset = InMemory ? InMemory->FindAssetInPackage() : nullptr;
		if (InMemoryAsset && !InMemoryAsset->IsA<UObjectRedirector>())
		{
			OutReason = FString::Printf(TEXT("another asset is already at %s"), *PackageName);
			return EOccupant::Taken;
		}
		return EOccupant::Free;
	}

	/**
	 * A move that can't happen: the import makes the item a new asset at its path, and the old one goes as a removal would.
	 * Left at a path the build gives to another item, the old one is vacated first, once every move is done.
	 */
	void RefuseMove(const FRename& Move, const FString& Reason)
	{
		const int32 Index = AddCandidate(Move.Entry, Move.From, FString::Printf(TEXT("its item is now at %s"), *Move.ItemPath));
		Candidates[Index].MoveRefusal = Reason;
		if (BuildPackages.Contains(Move.From.PackageName))
		{
			FRename& Left = LeftBehind.Add_GetRef(Move);
			Left.CandidateIndex = Index;
		}
	}

	/**
	 * An owned asset that could not be moved aside from the path an item of the build now has never goes to that item.
	 * The import is refused at the path, with an error that says why and what uses the asset, so the item is not imported
	 * this sync, and the asset stays in the record, pending, listed as kept.
	 */
	void RefuseImportOver(const FCandidate& Candidate, const FString& PackageName, const FString& Reason)
	{
		using namespace StoryFlowReconcilePrivate;

		// The project the last sync saved still names it, until this import saves it again
		TArray<FString> Users = UsersOf(FName(*PackageName));
		Users.Remove(ProjectPackage.ToString());
		const FString InUse = Users.Num() > 0 ? FString::Printf(TEXT(" %s."), *StillUse(Users)) : FString();
		const TCHAR* const Whose = IsItemOfBuild(Candidate.Entry) ? TEXT("is an older copy of an item the build has elsewhere")
			: Candidate.Entry.Kind == EStoryFlowOwnedKind::Media ? TEXT("is a media file nothing in StoryFlow Editor uses any more")
			: TEXT("belongs to an item that was deleted in StoryFlow Editor");
		RefusedImportPaths.Add(FName(*PackageName), FString::Printf(TEXT("the asset there %s, and the sync could not move it aside because %s.%s Move or delete that asset by hand, then sync again."),
			Whose, *Reason, *InUse));

		FStoryFlowOwnedEntry& Kept = KeptEntries.Add_GetRef(Candidate.Entry);
		Kept.bPending = true;
		FString CouldNot = FString::Printf(TEXT("the sync could not move it aside because %s"), *Reason);
		if (!Candidate.MoveRefusal.IsEmpty())
		{
			CouldNot = Candidate.MoveRefusal.Equals(Reason)
				? FString::Printf(TEXT("the sync could not move it there or aside because %s"), *Reason)
				: FString::Printf(TEXT("the sync could not move it there because %s, nor aside because %s"), *Candidate.MoveRefusal, *Reason);
		}
		Report.Kept.Add(FString::Printf(TEXT("Kept %s: %s, but %s, so the item now at its path was not imported.%s"),
			*PackageName, *Candidate.Why, *CouldNot, *InUse));
	}

	/**
	 * Vacate a path the build gives to another item: move the asset there aside, beside it, where it goes with the
	 * removals once the import has made that item. One that can't be moved stays, and the import is refused at its path.
	 */
	void MoveAside(const FRename& Aside, const TMap<FName, FString>& CodeUses)
	{
		FString Reason;
		const FString PackageName = Aside.From.PackageName.ToString();
		const FString AsidePackage = FreePackageBeside(PackageName, TEXT("_Replaced"));
		if (CheckedRenameTo(Aside.From, AsidePackage, CodeUses, Reason))
		{
			Candidates[Aside.CandidateIndex].Entry.Object = StoryFlowReconcilePrivate::ObjectPathOf(AsidePackage);
		}
		else
		{
			// Its candidate drops out after the import, as one a current source maps to: it is kept here instead
			RefuseImportOver(Candidates[Aside.CandidateIndex], PackageName, Reason);
		}
	}

	/**
	 * Before the import: move aside each vacated asset still at the path it frees, then move the moved characters, Data
	 * Assets and media assets, a move waiting while its destination holds an asset that moves away first, and last move
	 * aside what a refused move left at a path the build gives to another item. One that can't be moved aside stays, and
	 * the import is refused at its path: no item is imported into another item's asset. Scripts are never renamed: a
	 * vacated script's asset is taken over by the script now at its path, and a moved script's old asset goes with the
	 * removals once the import has made its new one.
	 */
	void MoveBeforeImport()
	{
		using namespace StoryFlowReconcilePrivate;

		TArray<FRename> Asides;
		for (const TPair<FStoryFlowOwnedEntry, FString>& Vacate : Plan.Vacate)
		{
			FAssetData Asset;
			if (!FindAsset(Vacate.Key, Asset))
			{
				continue;
			}
			const FString Why = IsItemOfBuild(Vacate.Key)
				? FString(TEXT("it is an older copy of an item the build has elsewhere, and another item now has its path"))
				: GoneWhy(Vacate.Key) + TEXT(" and another item now has its path");
			const int32 CandidateIndex = AddCandidate(Vacate.Key, Asset, Why);
			// An asset no longer at the path, as one an earlier sync moved aside, has nothing to free
			if (Vacate.Key.Kind != EStoryFlowOwnedKind::Script && Asset.PackageName == FName(*ItemPackage(Vacate.Key.Kind, Vacate.Value)))
			{
				FRename& Aside = Asides.AddDefaulted_GetRef();
				Aside.Entry = Vacate.Key;
				Aside.From = Asset;
				Aside.OriginalPackage = Asset.PackageName.ToString();
				Aside.ItemPath = Vacate.Value;
				Aside.CandidateIndex = CandidateIndex;
			}
		}

		TArray<FRename> Moves;
		for (const TPair<FStoryFlowOwnedEntry, FString>& Move : Plan.Moves)
		{
			const FStoryFlowOwnedEntry& Entry = Move.Key;
			const FString Key = EntryKey(Entry.Kind, Entry.Kind == EStoryFlowOwnedKind::Media ? Move.Value : Entry.Identity);
			MovingItems.Add(Key);
			FAssetData Asset;
			if (!FindAsset(Entry, Asset))
			{
				continue;
			}
			if (Entry.Kind == EStoryFlowOwnedKind::Script)
			{
				ScriptMoves.Add({ Key, Asset.PackageName.ToString() });
				AddCandidate(Entry, Asset, FString::Printf(TEXT("its script moved to %s"), *Move.Value), /*bPartOfMove*/ true);
				continue;
			}
			FRename Rename;
			Rename.Entry = Entry;
			Rename.Key = Key;
			Rename.From = Asset;
			Rename.OriginalPackage = Asset.PackageName.ToString();
			Rename.To = ItemPackage(Entry.Kind, Move.Value);
			Rename.ItemPath = Move.Value;
			if (Rename.To.IsEmpty())
			{
				RefuseMove(Rename, TEXT("its file is of a format the import makes no asset of"));
			}
			else if (Asset.PackageName != FName(*Rename.To))
			{
				Moves.Add(MoveTemp(Rename));
			}
		}

		// Two build paths that flatten to one package claim one path. The first move to it keeps it, and a later one is a
		// blocked move whose item is not imported there, so it never goes into the asset the first one brings.
		TMap<FName, FString> Claims;
		for (int32 Index = 0; Index < Moves.Num();)
		{
			const FRename& Move = Moves[Index];
			if (const FString* Claimant = Claims.Find(FName(*Move.To)))
			{
				RefuseMove(Move, FString::Printf(TEXT("another item of the build also goes to %s"), *Move.To));
				RefusedImportItems.Add(EntryKey(Move.Entry.Kind, Move.ItemPath), FString::Printf(
					TEXT("it would be made into %s, where %s goes too. Rename one of them in StoryFlow Editor, then sync again."), *Move.To, **Claimant));
				Moves.RemoveAt(Index);
				continue;
			}
			Claims.Add(FName(*Move.To), Move.ItemPath);
			++Index;
		}

		// The editor asks before renaming an asset a native class default refers to
		TSet<FName> Renaming;
		for (const FRename& Rename : Asides)
		{
			Renaming.Add(Rename.From.PackageName);
		}
		for (const FRename& Rename : Moves)
		{
			Renaming.Add(Rename.From.PackageName);
		}
		for (const FRename& Rename : LeftBehind)
		{
			Renaming.Add(Rename.From.PackageName);
		}
		const TMap<FName, FString> CodeUses = NativeDefaultsReferring(Renaming);

		for (const FRename& Aside : Asides)
		{
			MoveAside(Aside, CodeUses);
		}

		TArray<FRename> Pending;
		for (FRename& Move : Moves)
		{
			FString Reason;
			if (CanRename(Move.From, CodeUses, Move.ReferencerFiles, Reason))
			{
				Pending.Add(Move);
			}
			else
			{
				RefuseMove(Move, Reason);
			}
		}
		while (Pending.Num() > 0)
		{
			bool bProgress = false;
			for (int32 Index = 0; Index < Pending.Num();)
			{
				const FRename& Move = Pending[Index];
				FString Reason;
				const EOccupant Occupant = OccupantAt(Move.To, Move.From, Pending, Reason);
				if (Occupant == EOccupant::Mover)
				{
					++Index;
					continue;
				}
				if (Occupant == EOccupant::Taken)
				{
					RefuseMove(Move, Reason);
				}
				else if (RenameTo(Move.From, Move.To, Reason))
				{
					Report.Moved.Add(FString::Printf(TEXT("Moved %s to %s."), *Move.OriginalPackage, *Move.To));
					TouchedFolders.Add(FPackageName::GetLongPackagePath(Move.OriginalPackage));
					RewrittenReferencers.Append(Move.ReferencerFiles);
					MovedObjects.Add(Move.Key, ObjectPathOf(Move.To));
				}
				else
				{
					RefuseMove(Move, Reason);
				}
				Pending.RemoveAt(Index);
				bProgress = true;
			}
			if (!bProgress)
			{
				// Every move left waits on another. One whose path another waits on goes to a temporary name, which lets that
				// one move. Nothing waits on a temporary name, so no move goes to one twice and the moves end.
				const int32 Awaited = Pending.IndexOfByPredicate([&Pending](const FRename& Move)
				{
					return Pending.ContainsByPredicate([&Move](const FRename& Other) { return FName(*Other.To) == Move.From.PackageName; });
				});
				// A pass without progress always has one: a move waits only on an asset another pending move takes away
				const int32 Index = FMath::Max(Awaited, 0);
				FRename& Move = Pending[Index];
				FString Reason = TEXT("it waits on a move that never comes");
				if (UObject* Moved = Awaited == INDEX_NONE ? nullptr : RenameTo(Move.From, FreePackageBeside(Move.OriginalPackage, TEXT("_Moving")), Reason))
				{
					Move.From = FAssetData(Moved);
					RewrittenReferencers.Append(Move.ReferencerFiles);
				}
				else
				{
					RefuseMove(Move, Reason);
					Pending.RemoveAt(Index);
				}
			}
		}

		for (const FRename& Left : LeftBehind)
		{
			MoveAside(Left, CodeUses);
		}

		// The import may make an item where a rename left a redirector: the project on disk must not still name it
		if (bRenamed)
		{
			RefreshRewritten();
		}
	}

	/** After the import: each item's asset now, and every package that is an item's or that a current source maps to. */
	void CollectItems()
	{
		using namespace StoryFlowReconcilePrivate;

		// A save that failed cleared the asset's hash (SaveAssetRecordingHash): the item is there, but not as this build has it
		const auto Hold = [this](EStoryFlowOwnedKind Kind, const FString& Identity, const UObject* Asset, const FString* ImportedSourceHash)
		{
			if (Asset)
			{
				const FString Key = EntryKey(Kind, Identity);
				ItemObjects.Add(Key, Asset->GetPathName());
				Held.Add(Asset->GetOutermost()->GetFName());
				if (ImportedSourceHash && ImportedSourceHash->IsEmpty())
				{
					UnsavedItems.Add(Key);
				}
			}
		};
		for (const FStoryFlowBuildScript& Script : Build.Scripts)
		{
			const UStoryFlowScriptAsset* Asset = Project.Scripts.FindRef(NormalizeScriptPath(Script.Path));
			Hold(EStoryFlowOwnedKind::Script, Script.Id, Asset, Asset ? &Asset->ImportedSourceHash : nullptr);
		}
		for (const TPair<FString, FString>& Character : Build.CharacterIdToKey)
		{
			const UStoryFlowCharacterAsset* Asset = Project.Characters.FindRef(NormalizeCharacterPath(Character.Value));
			Hold(EStoryFlowOwnedKind::Character, Character.Key, Asset, Asset ? &Asset->ImportedSourceHash : nullptr);
		}
		for (const FString& Id : Build.DataAssetIds)
		{
			const UStoryFlowDataAssetAsset* Asset = Project.DataAssets.FindRef(Id);
			Hold(EStoryFlowOwnedKind::DataAsset, Id, Asset, Asset ? &Asset->ImportedSourceHash : nullptr);
		}
		for (const FString& Path : Build.Media)
		{
			const FString Package = ItemPackage(EStoryFlowOwnedKind::Media, Path);
			// At a path the import was refused, what is there is another item's asset, and a refused item made none
			if (Package.IsEmpty() || RefusedImportPaths.Contains(FName(*Package)) || RefusedImportItems.Contains(EntryKey(EStoryFlowOwnedKind::Media, Path)))
			{
				continue;
			}
			TArray<FAssetData> There;
			Registry.GetAssetsByPackageName(FName(*Package), There);
			for (const FAssetData& Asset : There)
			{
				if (!Asset.IsRedirector() && IsOfKind(Asset, EStoryFlowOwnedKind::Media))
				{
					ItemObjects.Add(EntryKey(EStoryFlowOwnedKind::Media, Path), Asset.GetObjectPathString());
					break;
				}
			}
		}

		// What a current source maps to stays even when the import made nothing there, as does anything the project holds
		Held.Append(BuildPackages);
		for (const TPair<FString, UStoryFlowScriptAsset*>& Pair : Project.Scripts)
		{
			if (Pair.Value)
			{
				Held.Add(Pair.Value->GetOutermost()->GetFName());
			}
		}
		for (const TPair<FString, UStoryFlowCharacterAsset*>& Pair : Project.Characters)
		{
			if (Pair.Value)
			{
				Held.Add(Pair.Value->GetOutermost()->GetFName());
			}
		}
		for (const TPair<FString, UStoryFlowDataAssetAsset*>& Pair : Project.DataAssets)
		{
			if (Pair.Value)
			{
				Held.Add(Pair.Value->GetOutermost()->GetFName());
			}
		}
		for (const TPair<FString, TSoftObjectPtr<UObject>>& Pair : Project.ResolvedAssets)
		{
			Held.Add(Pair.Value.ToSoftObjectPath().GetLongPackageFName());
		}
	}

	void ScriptMoveLines()
	{
		for (const FScriptMove& Move : ScriptMoves)
		{
			if (const FString* Object = ItemObjects.Find(Move.Key))
			{
				Report.Moved.Add(FString::Printf(TEXT("Moved %s to %s."), *Move.From, *FPackageName::ObjectPathToPackageName(*Object)));
			}
		}
	}

	/**
	 * Gate 2 for a kind: the import made and saved every listed script and every item of the kind. Every error the import
	 * logs leaves one of those marks, an item it could not make or one it could not save. Empty when the import went
	 * cleanly, else why nothing of the kind is removed, naming the first item that failed, as the build names it, and how
	 * many more: the import's own errors say what went wrong with each.
	 */
	FString UncleanImport(EStoryFlowOwnedKind Kind) const
	{
		using namespace StoryFlowReconcilePrivate;

		const auto Clean = [this](EStoryFlowOwnedKind ItemKind, const FString& Identity)
		{
			const FString Key = EntryKey(ItemKind, Identity);
			return ItemObjects.Contains(Key) && !UnsavedItems.Contains(Key);
		};
		TArray<FString> Failed;
		for (const FStoryFlowBuildScript& Script : Build.Scripts)
		{
			if (!Clean(EStoryFlowOwnedKind::Script, Script.Id))
			{
				Failed.Add(Script.Path);
			}
		}
		if (Failed.Num() > 0)
		{
			return FString::Printf(TEXT("this sync could not import and save every script the build lists (%s), so it removed nothing"), *FirstAndMore(Failed));
		}
		switch (Kind)
		{
		case EStoryFlowOwnedKind::Script:
			break;
		case EStoryFlowOwnedKind::Character:
			for (const TPair<FString, FString>& Character : Build.CharacterIdToKey)
			{
				if (!Clean(Kind, Character.Key))
				{
					Failed.Add(Character.Value);
				}
			}
			break;
		case EStoryFlowOwnedKind::DataAsset:
			for (const FString& Id : Build.DataAssetIds)
			{
				if (!Clean(Kind, Id))
				{
					Failed.Add(Id);
				}
			}
			break;
		case EStoryFlowOwnedKind::Media:
			// The import leaves a new texture or sound unsaved, so for media only what it made counts
			for (const FString& Path : Build.Media)
			{
				if (!ItemPackage(Kind, Path).IsEmpty() && !Clean(Kind, Path))
				{
					Failed.Add(Path);
				}
			}
			break;
		}
		return Failed.Num() == 0 ? FString() : FString::Printf(TEXT("this sync had errors importing %s (%s), so it removed none of them"), KindNoun(Kind), *FirstAndMore(Failed));
	}

	/**
	 * Read again the files this sync wrote, the import's and those its renames rewrote, so the asset registry knows what
	 * each uses now and no longer counts the old project as a user.
	 */
	void RescanRewritten() const
	{
		TArray<FString> Files;
		for (const FString& File : RewrittenReferencers)
		{
			if (FPaths::FileExists(File))
			{
				Files.Add(FPaths::ConvertRelativePathToFull(File));
			}
		}
		const auto Add = [&Files](const UObject* Asset)
		{
			FString File;
			if (Asset && FPackageName::DoesPackageExist(Asset->GetOutermost()->GetName(), &File))
			{
				Files.Add(FPaths::ConvertRelativePathToFull(File));
			}
		};
		Add(&Project);
		for (const TPair<FString, UStoryFlowScriptAsset*>& Pair : Project.Scripts)
		{
			Add(Pair.Value);
		}
		for (const TPair<FString, UStoryFlowCharacterAsset*>& Pair : Project.Characters)
		{
			Add(Pair.Value);
		}
		for (const TPair<FString, UStoryFlowDataAssetAsset*>& Pair : Project.DataAssets)
		{
			Add(Pair.Value);
		}
		Registry.ScanFilesSynchronous(Files, /*bForceRescan*/ true);
	}

	void Keep(const FCandidate& Candidate, const FString& PackageName, const FString& Blocker)
	{
		FStoryFlowOwnedEntry& Kept = KeptEntries.Add_GetRef(Candidate.Entry);
		Kept.bPending = true;
		if (Candidate.MoveRefusal.IsEmpty())
		{
			Report.Kept.Add(FString::Printf(TEXT("Kept %s: %s, but %s."), *PackageName, *Candidate.Why, *Blocker));
		}
		else if (Candidate.MoveRefusal.Equals(Blocker))
		{
			Report.Kept.Add(FString::Printf(TEXT("Kept %s: %s, but the sync could neither move it there nor remove it because %s."), *PackageName, *Candidate.Why, *Blocker));
		}
		else
		{
			Report.Kept.Add(FString::Printf(TEXT("Kept %s: %s. The sync could not move it there because %s, nor remove it because %s."),
				*PackageName, *Candidate.Why, *Candidate.MoveRefusal, *Blocker));
		}
	}

	void ReportRemoved(const FCandidate& Candidate, const FString& PackageName)
	{
		if (Candidate.MoveRefusal.IsEmpty())
		{
			Report.Removed.Add(FString::Printf(TEXT("Removed %s: %s."), *PackageName, *Candidate.Why));
		}
		else
		{
			Report.Removed.Add(FString::Printf(TEXT("Removed %s: %s, where the sync could not move it because %s."), *PackageName, *Candidate.Why, *Candidate.MoveRefusal));
		}
	}

	/**
	 * After the import: each candidate, one at a time, when the import of its kind went cleanly and nothing uses it.
	 * A candidate whose asset is gone (deleted by hand or with an earlier candidate) drops out without a word, as does one
	 * an item now has or a current source maps to and one outside what syncs manage.
	 */
	void Remove()
	{
		using namespace StoryFlowReconcilePrivate;

		const auto Removable = [this](const FCandidate& Candidate, FAssetData& OutAsset)
		{
			return FindAsset(Candidate.Entry, OutAsset) && !Held.Contains(OutAsset.PackageName) && IsManaged(OutAsset.PackageName.ToString());
		};
		TSet<FName> Packages;
		for (const FCandidate& Candidate : Candidates)
		{
			FAssetData Asset;
			if (Removable(Candidate, Asset))
			{
				Packages.Add(Asset.PackageName);
			}
		}
		if (Packages.Num() == 0)
		{
			return;
		}
		RescanRewritten();
		const TMap<FName, FString> CodeUses = NativeDefaultsReferring(Packages);

		FString Unclean[KindCount];
		for (int32 Index = 0; Index < KindCount; ++Index)
		{
			Unclean[Index] = UncleanImport(static_cast<EStoryFlowOwnedKind>(Index));
		}

		// Scripts, characters and Data Assets before media, which they hold
		Candidates.StableSort([](const FCandidate& A, const FCandidate& B) { return A.Entry.Kind < B.Entry.Kind; });
		for (FCandidate& Candidate : Candidates)
		{
			FAssetData Asset;
			if (!Removable(Candidate, Asset))
			{
				continue;
			}
			const FString PackageName = Asset.PackageName.ToString();
			Candidate.Entry.Object = Asset.GetObjectPathString();
			FString Blocker = Unclean[KindIndex(Candidate.Entry.Kind)];
			if (!Blocker.IsEmpty())
			{
				Keep(Candidate, PackageName, Blocker);
			}
			else if (!RemoveAsset(Asset, ContentPath, CodeUses, Blocker))
			{
				Keep(Candidate, PackageName, Blocker);
			}
			else
			{
				if (!Candidate.bPartOfMove)
				{
					ReportRemoved(Candidate, PackageName);
				}
				TouchedFolders.Add(FPackageName::GetLongPackagePath(PackageName));
			}
		}
	}

	void ReleaseLines()
	{
		for (const FStoryFlowOwnedEntry& Entry : Plan.Releases)
		{
			FAssetData Asset;
			const FString Where = FindAsset(Entry, Asset) ? Asset.PackageName.ToString() : FPackageName::ObjectPathToPackageName(Entry.Object);
			Report.Released.Add(FString::Printf(TEXT("Released %s: it is outside the assets syncs manage, so syncs leave it alone from now on."), *Where));
		}
	}

	void AliasLines()
	{
		const auto Lines = [this](const TMap<FString, FString>& Aliases, const TMap<FString, FString>& Previous, const TCHAR* What)
		{
			for (const TPair<FString, FString>& Alias : Aliases)
			{
				const FString* Before = Previous.Find(Alias.Key);
				if (!Before || !Before->Equals(Alias.Value, ESearchCase::CaseSensitive))
				{
					Report.Aliased.Add(FString::Printf(TEXT("Aliased the old %s %s to %s, so anything still naming it finds the moved item. Update those names when you can."),
						What, *Alias.Key, *Alias.Value));
				}
			}
		};
		Lines(Plan.ScriptAliases, PreviousScriptAliases, TEXT("script path"));
		Lines(Plan.CharacterAliases, PreviousCharacterAliases, TEXT("character key"));
	}

	/**
	 * The record after this sync: the plan's entries with the asset each item has now, and every owned asset the sync
	 * kept, pending. After a switch to another project, what the previous project's record held is left alone by Clean Up
	 * Leftovers from now on (IgnoredLeftovers), and that list forgets what the record owns again or is gone. True when the
	 * record or that list differs from what the sync found.
	 */
	bool WriteRecord()
	{
		using namespace StoryFlowReconcilePrivate;

		const TArray<FString> IgnoredBefore = Project.IgnoredLeftovers;
		TArray<FStoryFlowOwnedEntry> Entries;
		for (FStoryFlowOwnedEntry Entry : Plan.NewEntries)
		{
			if (Entry.bPending || !IsItemOfBuild(Entry))
			{
				// Media held, kept as they are
				Entries.Add(Entry);
				continue;
			}
			const FString Key = EntryKey(Entry.Kind, Entry.Identity);
			if (const FString* Object = ItemObjects.Find(Key))
			{
				Entry.Object = *Object;
				Entries.Add(Entry);
				continue;
			}
			// The import made no asset for the item. One the sync moved keeps the asset where it went, and one that wasn't
			// moving the asset it had, if that is still there; a moving one's old asset went with the removals.
			FAssetData Asset;
			if (const FString* Moved = MovedObjects.Find(Key))
			{
				Entry.Object = *Moved;
				Entries.Add(Entry);
			}
			else if (!MovingItems.Contains(Key) && FindAsset(Entry, Asset))
			{
				Entry.Object = Asset.GetObjectPathString();
				Entries.Add(Entry);
			}
		}
		Entries.Append(KeptEntries);

		bool bChanged = !SameEntries(Entries, PreviousEntries)
			|| !SameAliases(Plan.ScriptAliases, PreviousScriptAliases)
			|| !SameAliases(Plan.CharacterAliases, PreviousCharacterAliases)
			|| !PreviousProjectId.Equals(Build.ProjectId, ESearchCase::CaseSensitive)
			|| !PreviousExport.Equals(Build.Modified, ESearchCase::CaseSensitive)
			|| PreviousVersion != 1;
		Project.OwnedEntries = MoveTemp(Entries);
		Project.ScriptAliases = Plan.ScriptAliases;
		Project.CharacterAliases = Plan.CharacterAliases;
		Project.SyncedProjectId = Build.ProjectId;
		Project.LastReconciledExport = Build.Modified;
		Project.RecordVersion = 1;
		// The previous project's assets stay where they are, and this project never offers them as its leftovers
		if (Plan.bSwitchedProject)
		{
			for (const FStoryFlowOwnedEntry& Entry : PreviousEntries)
			{
				if (!Entry.Object.IsEmpty())
				{
					Project.IgnoredLeftovers.AddUnique(Entry.Object);
				}
			}
		}
		DropStaleIgnoredLeftovers(Project);
		bChanged |= !(Project.IgnoredLeftovers == IgnoredBefore);
		if (bChanged)
		{
			// Dirty, so a save that fails here leaves it for the next save to write
			Project.MarkPackageDirty();
		}
		return bChanged;
	}

	void LogReport() const
	{
		using namespace StoryFlowReconcilePrivate;

		if (bOlderEditor)
		{
			// Once a session, the note in place of the reason, which says the same
			if (!Report.bReasonAlreadyShown)
			{
				bOlderEditorNoteLogged = true;
				UE_LOG(LogStoryFlow, Display, TEXT("StoryFlow: This build comes from an older StoryFlow Editor, so Live Sync only adds and updates assets. A newer StoryFlow Editor enables cleanup: Live Sync then also moves and removes assets when files are moved or deleted."));
			}
		}
		else if (!Report.NotReconciledReason.IsEmpty())
		{
			UE_LOG(LogStoryFlow, Display, TEXT("StoryFlow: Nothing was moved or removed. %s"), *Report.NotReconciledReason);
		}
		// A data-only sync holds media as asked, while a file missing from the build is for the user to fix
		if (!Report.MediaHeld.IsEmpty())
		{
			if (Build.bDataOnly)
			{
				UE_LOG(LogStoryFlow, Display, TEXT("StoryFlow: %s"), *Report.MediaHeld);
			}
			else
			{
				UE_LOG(LogStoryFlow, Warning, TEXT("StoryFlow: %s"), *Report.MediaHeld);
			}
		}
		for (const TArray<FString>* Lines : { &Report.Moved, &Report.Removed, &Report.Released, &Report.Aliased })
		{
			for (const FString& Line : *Lines)
			{
				UE_LOG(LogStoryFlow, Display, TEXT("StoryFlow: %s"), *Line);
			}
		}
		for (const FString& Line : Report.Kept)
		{
			UE_LOG(LogStoryFlow, Warning, TEXT("StoryFlow: %s"), *Line);
		}
		if (Report.Leftovers > 0)
		{
			UE_LOG(LogStoryFlow, Display, TEXT("StoryFlow: %s"), *LeftoversNote(Report.Leftovers));
		}
	}
};

FStoryFlowReconcile::FStoryFlowReconcile(UStoryFlowProjectAsset& Project, const FString& BuildDirectory, const FString& ContentPath)
	: Impl(MakeUnique<FImpl>(Project, BuildDirectory, ContentPath))
{
}

FStoryFlowReconcile::~FStoryFlowReconcile() = default;

void FStoryFlowReconcile::BeforeImport(TFunction<bool()> SaveProject)
{
	FImpl& Sync = *Impl;
	Sync.SaveProject = MoveTemp(SaveProject);
	Sync.PreviousEntries = Sync.Project.OwnedEntries;
	Sync.PreviousScriptAliases = Sync.Project.ScriptAliases;
	Sync.PreviousCharacterAliases = Sync.Project.CharacterAliases;
	Sync.PreviousProjectId = Sync.Project.SyncedProjectId;
	Sync.PreviousExport = Sync.Project.LastReconciledExport;
	Sync.PreviousVersion = Sync.Project.RecordVersion;

	// Every UEditorAssetLibrary call fails during Play In Editor, and what a game is running must not move under it
	if (GEditor && GEditor->PlayWorld)
	{
		Sync.NotReconciled(TEXT("Play In Editor is running. Sync again once it has stopped."));
		return;
	}
	FString Error;
	if (!StoryFlowReadBuildInfo(Sync.BuildDirectory, Sync.Build, Error))
	{
		Sync.NotReconciled(Error);
		return;
	}
	// A build whose export left out a source it could not read may lack what that source holds, which it would delete
	if (Sync.Build.SkippedSources.Num() > 0)
	{
		Sync.NotReconciled(Sync.SkippedSourcesSentence());
		return;
	}

	// Where an entry's asset is depends on every asset being known
	StoryFlowReconcilePrivate::WaitForAssetRegistry();
	Sync.BuildMediaHashes = Sync.HashBuildMedia();
	Sync.Plan = StoryFlowPlanReconcile(Sync.Project, Sync.Build, [&Sync](const FStoryFlowOwnedEntry& Entry) { return Sync.Locate(Entry); }, Sync.BuildMediaHashes);
	if (!Sync.Plan.Skip.IsEmpty())
	{
		Sync.bOlderEditor = Sync.Plan.Skip == StoryFlowReconcileSkip::NoManifest && !Sync.Build.bHasContents;
		Sync.NotReconciled(Sync.SkipSentence(Sync.Plan.Skip));
		Sync.Report.bReasonAlreadyShown = Sync.bOlderEditor && StoryFlowReconcilePrivate::bOlderEditorNoteLogged;
		return;
	}
	FString Unread;
	if (!Sync.ReadEveryListedScript(Unread))
	{
		Sync.NotReconciled(FString::Printf(TEXT("The build is incomplete: %s is missing or can't be read. Sync again once StoryFlow Editor has finished exporting."), *Unread));
		return;
	}

	Sync.bWritesRecord = true;
	Sync.CollectBuildPackages();
	if (Sync.Plan.bSwitchedProject)
	{
		Sync.NotReconciled(TEXT("This output folder switched to another StoryFlow Editor project. Use a separate output folder for each project."));
		return;
	}
	Sync.MoveBeforeImport();
}

bool FStoryFlowReconcile::AfterImport()
{
	FImpl& Sync = *Impl;
	bool bChanged = false;
	if (Sync.bWritesRecord)
	{
		Sync.CollectItems();
		if (!Sync.Plan.bSwitchedProject)
		{
			if (Sync.Plan.bMediaHeld)
			{
				Sync.Report.MediaHeld = Sync.MediaHeldReason();
			}
			Sync.ScriptMoveLines();
			for (const FStoryFlowOwnedEntry& Entry : Sync.Plan.Removals)
			{
				FAssetData Asset;
				if (Sync.FindAsset(Entry, Asset))
				{
					Sync.AddCandidate(Entry, Asset, Sync.GoneWhy(Entry));
				}
			}
			Sync.Remove();
			// Each folder that held an asset this sync moved or removed
			StoryFlowReconcilePrivate::PruneFolders(Sync.TouchedFolders, Sync.ContentPath);
			Sync.ReleaseLines();
		}
		bChanged = Sync.WriteRecord();
		Sync.AliasLines();
		if (!Sync.Plan.bSwitchedProject)
		{
			// Once the record lists what this sync keeps
			Sync.Report.Leftovers = StoryFlowFindLeftovers(Sync.ContentPath, Sync.Project).Num();
		}
	}
	Sync.LogReport();
	return bChanged;
}

const FStoryFlowReconcileReport& FStoryFlowReconcile::GetReport() const
{
	return Impl->Report;
}

const TMap<FName, FString>& FStoryFlowReconcile::GetRefusedImportPaths() const
{
	return Impl->RefusedImportPaths;
}

const FString* FStoryFlowReconcile::RefusalOf(EStoryFlowOwnedKind Kind, const FString& SourcePath) const
{
	return Impl->RefusedImportItems.Find(StoryFlowReconcilePrivate::EntryKey(Kind, SourcePath));
}

FString FStoryFlowReconcileReport::Summary() const
{
	if (!NotReconciledReason.IsEmpty())
	{
		return bReasonAlreadyShown ? FString() : FString::Printf(TEXT("Nothing moved or removed. %s"), *NotReconciledReason);
	}
	TArray<FString> Parts;
	if (Moved.Num() > 0)
	{
		Parts.Add(FString::Printf(TEXT("moved %d"), Moved.Num()));
	}
	if (Removed.Num() > 0)
	{
		Parts.Add(FString::Printf(TEXT("removed %d"), Removed.Num()));
	}
	if (Kept.Num() > 0)
	{
		Parts.Add(FString::Printf(TEXT("kept %d"), Kept.Num()));
	}
	if (Released.Num() > 0)
	{
		Parts.Add(FString::Printf(TEXT("released %d"), Released.Num()));
	}
	FString Line = TEXT("Nothing to move or remove.");
	if (Parts.Num() > 0)
	{
		Line = StoryFlowReconcilePrivate::JoinNames(Parts);
		Line[0] = FChar::ToUpper(Line[0]);
		Line += (Kept.Num() + Released.Num() > 0 ? TEXT(". See the Output Log for details.") : TEXT("."));
	}
	if (!MediaHeld.IsEmpty())
	{
		Line += TEXT(" ") + MediaHeld;
	}
	if (Leftovers > 0)
	{
		Line += TEXT(" ") + StoryFlowReconcilePrivate::LeftoversNote(Leftovers);
	}
	return Line;
}

void StoryFlowResetOlderEditorNote()
{
	StoryFlowReconcilePrivate::bOlderEditorNoteLogged = false;
}

void StoryFlowSetAssetRegistryLoadingForTests(const TOptional<bool>& bLoading)
{
	StoryFlowReconcilePrivate::RegistryLoadingForTests = bLoading;
}
