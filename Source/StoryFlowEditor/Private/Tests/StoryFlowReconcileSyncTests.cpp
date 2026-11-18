// Copyright 2026 StoryFlow. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Import/StoryFlowImporter.h"
#include "Import/StoryFlowReconcile.h"
#include "Data/StoryFlowCharacterAsset.h"
#include "Data/StoryFlowProjectAsset.h"
#include "Data/StoryFlowScriptAsset.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "Dom/JsonObject.h"
#include "EditorAssetLibrary.h"
#include "Engine/Texture2D.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "IAssetTools.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

/**
 * Live Sync following moves and deletes, end to end. Each test writes fixture builds by hand under Saved/Temp, in the
 * shape StoryFlow Editor exports, and imports them one after another into /Game/StoryFlowReconcileTests/StoryFlow as a
 * sync does. The user's own assets live beside it in /Game/StoryFlowReconcileTests/User.
 *
 * Run via: Session Frontend > Automation > "StoryFlow.Reconcile", or
 *   UnrealEditor-Cmd.exe StoryFlow.uproject -ExecCmds="Automation RunTests StoryFlow.Reconcile.Sync" -TestExit="Automation Test Queue Empty" -unattended -nullrhi
 */

namespace StoryFlowReconcileSyncTestHelpers
{
	const TCHAR* const TestRoot = TEXT("/Game/StoryFlowReconcileTests");
	/** The sync's output folder. */
	const TCHAR* const ContentRoot = TEXT("/Game/StoryFlowReconcileTests/StoryFlow");
	/** Where the user keeps assets of their own. */
	const TCHAR* const UserRoot = TEXT("/Game/StoryFlowReconcileTests/User");

	const TCHAR* const ProjectA = TEXT("6f1c2a4e-8b3d-4c5e-9f70-1a2b3c4d5e6f");
	const TCHAR* const ProjectB = TEXT("0b9e8d7c-6a5f-4e3d-8c2b-1a0f9e8d7c6b");

	/** Export times, oldest first. */
	const TCHAR* const FirstExport = TEXT("2026-11-17T09:00:00.000Z");
	const TCHAR* const SecondExport = TEXT("2026-11-18T10:30:00.000Z");
	const TCHAR* const ThirdExport = TEXT("2026-11-19T11:45:00.000Z");

	const TCHAR* const IdA = TEXT("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
	const TCHAR* const IdB = TEXT("bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb");
	const TCHAR* const IdC = TEXT("cccccccccccccccccccccccccccccccc");

	const TCHAR* const Hero = TEXT("da_hero0001");
	const TCHAR* const Villain = TEXT("da_villain02");
	const TCHAR* const NewVillain = TEXT("da_newvil003");
	const TCHAR* const NewHero = TEXT("da_newhero04");

	FString FixtureDir()
	{
		return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Temp/StoryFlowReconcileSyncFixture"));
	}

	FString BuildDir()
	{
		return FPaths::Combine(FixtureDir(), TEXT("build"));
	}

	/** A package under the output folder, as "Data/scripts/main". */
	FString Under(const FString& Relative)
	{
		return FString(ContentRoot) / Relative;
	}

	FString ObjectPathOf(const FString& PackageName)
	{
		return PackageName + TEXT(".") + FPackageName::GetShortName(PackageName);
	}

	FString DiskFolder(const FString& PackagePath)
	{
		return FPaths::ConvertRelativePathToFull(FPackageName::LongPackageNameToFilename(PackagePath + TEXT("/")));
	}

	FString PackageFile(const FString& PackageName)
	{
		return FPaths::ConvertRelativePathToFull(FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension()));
	}

	/** A 2x2 24-bit BMP of one grey. */
	bool WriteBmp(const FString& Path, uint8 Shade)
	{
		TArray<uint8> Bytes = {
			'B', 'M', 70, 0, 0, 0, 0, 0, 0, 0, 54, 0, 0, 0,              // file header: 70 bytes, pixels from byte 54
			40, 0, 0, 0, 2, 0, 0, 0, 2, 0, 0, 0, 1, 0, 24, 0,            // info header: 2x2, one plane, 24 bits a pixel
			0, 0, 0, 0, 16, 0, 0, 0, 0x13, 0x0B, 0, 0, 0x13, 0x0B, 0, 0, // uncompressed, 16 bytes of pixels, 72 dpi
			0, 0, 0, 0, 0, 0, 0, 0 };                                    // no palette
		for (int32 Row = 0; Row < 2; ++Row)
		{
			for (int32 Byte = 0; Byte < 6; ++Byte)
			{
				Bytes.Add(Shade);
			}
			Bytes.AddZeroed(2); // each row padded to 8 bytes
		}
		return FFileHelper::SaveArrayToFile(Bytes, *Path);
	}

	bool WriteJson(const TSharedRef<FJsonObject>& Json, const FString& File)
	{
		FString Text;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text);
		return FJsonSerializer::Serialize(Json, Writer) && FFileHelper::SaveStringToFile(Text, *File);
	}

	/**
	 * A build as StoryFlow Editor exports it, every listed file written unless the test names it missing, broken or not
	 * copied. Each media path is an image the global variables use.
	 */
	struct FBuild
	{
		FString ProjectId = ProjectA;
		FString Modified = FirstExport;
		/** False writes no projectId and no contents: a build from an older StoryFlow Editor. */
		bool bManifest = true;
		bool bDataOnly = false;
		/** Build path, script id. */
		TArray<TPair<FString, FString>> Scripts;
		/** Character id, record key. */
		TArray<TPair<FString, FString>> Characters;
		/** A character's name, by id, when not its id. */
		TMap<FString, FString> Names;
		TArray<FString> Media;
		TMap<FString, uint8> Shades;
		TSet<FString> MissingScripts;
		TSet<FString> BrokenScripts;

		FBuild& Script(const FString& Path, const FString& Id)
		{
			Scripts.Emplace(Path, Id);
			return *this;
		}

		FBuild& Character(const FString& Id, const FString& Key)
		{
			Characters.Emplace(Id, Key);
			return *this;
		}

		FBuild& Named(const FString& Id, const FString& Name)
		{
			Names.Add(Id, Name);
			return *this;
		}

		/** An image the build uses, its file a grey of Shade: two images of one shade have the same content. */
		FBuild& Image(const FString& Path, uint8 Shade = 100)
		{
			Media.Add(Path);
			Shades.Add(Path, Shade);
			return *this;
		}

		FBuild& At(const FString& InModified)
		{
			Modified = InModified;
			return *this;
		}

		bool Write() const
		{
			const FString Dir = BuildDir();
			IFileManager::Get().DeleteDirectory(*Dir, /*RequireExists*/ false, /*Tree*/ true);
			IFileManager::Get().MakeDirectory(*Dir, /*Tree*/ true);

			const TSharedRef<FJsonObject> Project = MakeShared<FJsonObject>();
			Project->SetStringField(TEXT("version"), TEXT("1.8.3"));
			Project->SetStringField(TEXT("apiVersion"), TEXT("1.0"));
			const TSharedRef<FJsonObject> Metadata = MakeShared<FJsonObject>();
			Metadata->SetStringField(TEXT("title"), TEXT("Reconcile Fixture"));
			Metadata->SetStringField(TEXT("created"), FirstExport);
			Metadata->SetStringField(TEXT("modified"), Modified);
			Project->SetObjectField(TEXT("metadata"), Metadata);
			if (Scripts.Num() > 0)
			{
				Project->SetStringField(TEXT("startupScript"), Scripts[0].Key);
			}
			if (bManifest)
			{
				Project->SetStringField(TEXT("projectId"), ProjectId);
				Project->SetBoolField(TEXT("dataOnly"), bDataOnly);
				TArray<TSharedPtr<FJsonValue>> ScriptList;
				for (const TPair<FString, FString>& Script : Scripts)
				{
					const TSharedRef<FJsonObject> Listed = MakeShared<FJsonObject>();
					Listed->SetStringField(TEXT("path"), Script.Key);
					Listed->SetStringField(TEXT("id"), Script.Value);
					ScriptList.Add(MakeShared<FJsonValueObject>(Listed));
				}
				TArray<TSharedPtr<FJsonValue>> MediaList;
				for (const FString& Path : Media)
				{
					MediaList.Add(MakeShared<FJsonValueString>(Path));
				}
				const TSharedRef<FJsonObject> Contents = MakeShared<FJsonObject>();
				Contents->SetArrayField(TEXT("scripts"), ScriptList);
				Contents->SetArrayField(TEXT("media"), MediaList);
				Project->SetObjectField(TEXT("contents"), Contents);
			}
			if (!WriteJson(Project, FPaths::Combine(Dir, TEXT("project.json"))))
			{
				return false;
			}

			for (const TPair<FString, FString>& Script : Scripts)
			{
				if (MissingScripts.Contains(Script.Key))
				{
					continue;
				}
				const FString Text = BrokenScripts.Contains(Script.Key)
					? FString(TEXT("{ \"id\": "))
					: FString::Printf(TEXT(R"JSON({%s"startNode":"0","nodes":{"0":{"type":"start","id":"0"}}})JSON"),
						bManifest ? *FString::Printf(TEXT("\"id\":\"%s\","), *Script.Value) : TEXT(""));
				if (!FFileHelper::SaveStringToFile(Text, *FPaths::Combine(Dir, Script.Key)))
				{
					return false;
				}
			}

			const TSharedRef<FJsonObject> Records = MakeShared<FJsonObject>();
			const TSharedRef<FJsonObject> IndexEntries = MakeShared<FJsonObject>();
			for (const TPair<FString, FString>& Character : Characters)
			{
				const TSharedRef<FJsonObject> Record = MakeShared<FJsonObject>();
				const FString* Name = Names.Find(Character.Key);
				Record->SetStringField(TEXT("name"), Name ? *Name : Character.Key);
				Records->SetObjectField(Character.Value, Record);
				IndexEntries->SetStringField(Character.Key, Character.Value);
			}
			const TSharedRef<FJsonObject> CharactersJson = MakeShared<FJsonObject>();
			CharactersJson->SetObjectField(TEXT("characters"), Records);
			const TSharedRef<FJsonObject> Index = MakeShared<FJsonObject>();
			Index->SetStringField(TEXT("schemaVersion"), TEXT("1"));
			Index->SetObjectField(TEXT("characters"), IndexEntries);

			const TSharedRef<FJsonObject> Registry = MakeShared<FJsonObject>();
			for (const FString& Path : Media)
			{
				const FString Id = TEXT("asset_") + Path.Replace(TEXT("/"), TEXT("_")).Replace(TEXT("."), TEXT("_"));
				const TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
				Entry->SetStringField(TEXT("id"), Id);
				Entry->SetStringField(TEXT("type"), TEXT("image"));
				Entry->SetStringField(TEXT("path"), Path);
				Registry->SetObjectField(Id, Entry);
				// A data-only export copies no media
				if (!bDataOnly && !WriteBmp(FPaths::Combine(Dir, Path), Shades.FindRef(Path)))
				{
					return false;
				}
			}
			const TSharedRef<FJsonObject> Globals = MakeShared<FJsonObject>();
			Globals->SetObjectField(TEXT("variables"), MakeShared<FJsonObject>());
			Globals->SetObjectField(TEXT("assets"), Registry);

			return WriteJson(CharactersJson, FPaths::Combine(Dir, TEXT("characters.json")))
				&& WriteJson(Index, FPaths::Combine(Dir, TEXT("character-index.json")))
				&& WriteJson(Globals, FPaths::Combine(Dir, TEXT("global-variables.json")));
		}
	};

	/** Write Build and sync it into the output folder, as Live Sync does. */
	UStoryFlowProjectAsset* Sync(FAutomationTestBase& Test, const FBuild& Build, FStoryFlowReconcileReport& OutReport)
	{
		OutReport = FStoryFlowReconcileReport();
		if (!Test.TestTrue(TEXT("the fixture build is written"), Build.Write()))
		{
			return nullptr;
		}
		return UStoryFlowImporter::ImportProject(BuildDir(), ContentRoot, OutReport);
	}

	/** Set or clear read-only on every .uasset under the test root. */
	void SetReadOnlyUnderTestRoot(bool bReadOnly)
	{
		TArray<FString> Files;
		IFileManager::Get().FindFilesRecursive(Files, *DiskFolder(TestRoot), TEXT("*.uasset"), true, false);
		for (const FString& File : Files)
		{
			FPlatformFileManager::Get().GetPlatformFile().SetReadOnly(*File, bReadOnly);
		}
	}

	void CleanUp()
	{
		// A file left read-only would make the delete ask about it
		SetReadOnlyUnderTestRoot(false);
		UEditorAssetLibrary::DeleteDirectory(TestRoot);
		IFileManager::Get().DeleteDirectory(*DiskFolder(TestRoot), /*RequireExists*/ false, /*Tree*/ true);
		IFileManager::Get().DeleteDirectory(*FixtureDir(), /*RequireExists*/ false, /*Tree*/ true);
	}

	TArray<FAssetData> AssetsAt(const FString& PackageName)
	{
		TArray<FAssetData> Assets;
		IAssetRegistry::GetChecked().GetAssetsByPackageName(FName(*PackageName), Assets);
		return Assets;
	}

	/** True when an asset, not a redirector, is at PackageName. */
	bool HasAssetAt(const FString& PackageName)
	{
		return AssetsAt(PackageName).ContainsByPredicate([](const FAssetData& Asset) { return !Asset.IsRedirector(); });
	}

	/** True when anything is at PackageName: an asset, a redirector or a file. */
	bool HasAnythingAt(const FString& PackageName)
	{
		return AssetsAt(PackageName).Num() > 0 || FPaths::FileExists(PackageFile(PackageName));
	}

	template <typename T>
	T* AssetAt(const FString& PackageName)
	{
		for (const FAssetData& Asset : AssetsAt(PackageName))
		{
			if (!Asset.IsRedirector())
			{
				return Cast<T>(Asset.GetAsset());
			}
		}
		return nullptr;
	}

	bool FolderExists(const FString& PackagePath)
	{
		return IAssetRegistry::GetChecked().PathExists(PackagePath) || IFileManager::Get().DirectoryExists(*DiskFolder(PackagePath));
	}

	const FStoryFlowOwnedEntry* FindEntry(const UStoryFlowProjectAsset* Project, const FString& Identity, bool bPending = false)
	{
		return Project->OwnedEntries.FindByPredicate([&Identity, bPending](const FStoryFlowOwnedEntry& Entry)
		{
			return Entry.Identity == Identity && Entry.bPending == bPending;
		});
	}

	int32 CountEntries(const UStoryFlowProjectAsset* Project, const FString& Identity)
	{
		return Project->OwnedEntries.FilterByPredicate([&Identity](const FStoryFlowOwnedEntry& Entry) { return Entry.Identity == Identity; }).Num();
	}

	bool RecordsObject(const UStoryFlowProjectAsset* Project, const FString& ObjectPath)
	{
		return Project->OwnedEntries.ContainsByPredicate([&ObjectPath](const FStoryFlowOwnedEntry& Entry) { return Entry.Object.Equals(ObjectPath, ESearchCase::IgnoreCase); });
	}

	bool AnyLineContains(const TArray<FString>& Lines, const FString& Text)
	{
		return Lines.ContainsByPredicate([&Text](const FString& Line) { return Line.Contains(Text); });
	}

	bool Save(UObject* Asset)
	{
		UPackage* Package = Asset->GetOutermost();
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		SaveArgs.Error = GWarn;
		return UPackage::SavePackage(Package, Asset, *PackageFile(Package->GetName()), SaveArgs);
	}

	/** Read Asset's file again, so the asset registry knows what it uses now. */
	void Rescan(const UObject* Asset)
	{
		IAssetRegistry::GetChecked().ScanFilesSynchronous({ PackageFile(Asset->GetOutermost()->GetName()) }, /*bForceRescan*/ true);
	}

	/** An asset of the user's own, saved, that holds Character (a project asset of their own naming it). */
	UStoryFlowProjectAsset* SaveUserAssetHolding(UObject* Held, const TCHAR* Name = TEXT("UserProject"))
	{
		UStoryFlowProjectAsset* User = NewObject<UStoryFlowProjectAsset>(CreatePackage(*(FString(UserRoot) / Name)), Name, RF_Public | RF_Standalone);
		if (UStoryFlowCharacterAsset* Character = Cast<UStoryFlowCharacterAsset>(Held))
		{
			User->Characters.Add(TEXT("held"), Character);
		}
		else
		{
			User->ResolvedAssets.Add(TEXT("held"), TSoftObjectPtr<UObject>(Held));
		}
		FAssetRegistryModule::AssetCreated(User);
		if (!Save(User))
		{
			return nullptr;
		}
		Rescan(User);
		return User;
	}

	/** Move Asset to NewPackageName as the user would in the Content Browser. */
	bool MoveByHand(UObject* Asset, const FString& NewPackageName)
	{
		IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
		AssetTools.RenameAssets({ FAssetRenameData(Asset, FPackageName::GetLongPackagePath(NewPackageName), FPackageName::GetShortName(NewPackageName)) });
		return Asset->GetOutermost()->GetName() == NewPackageName;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileSyncMoveScriptTest,
	"StoryFlow.Reconcile.Sync.MoveScript",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileSyncMoveScriptTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcileSyncTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	FStoryFlowReconcileReport Report;
	FBuild First;
	First.Script(TEXT("scripts/main.json"), IdA).Script(TEXT("scripts/intro.json"), IdB).Script(TEXT("prologue/opening.json"), IdC);
	UStoryFlowProjectAsset* Project = Sync(*this, First, Report);
	if (!TestNotNull(TEXT("the first sync imports the project"), Project))
	{
		return false;
	}
	const FStoryFlowOwnedEntry* Recorded = FindEntry(Project, IdB);
	TestTrue(TEXT("the first sync records intro with its asset"), Recorded && Recorded->Object == ObjectPathOf(Under(TEXT("Data/scripts/intro"))));
	TestEqual(TEXT("the first sync records every script"), Project->OwnedEntries.Num(), 3);
	TestEqual(TEXT("the first sync adopts the project"), Project->SyncedProjectId, FString(ProjectA));
	TestEqual(TEXT("the record version"), Project->RecordVersion, 1);

	// intro moves to act1, and opening leaves prologue, which empties it
	FBuild Second;
	Second.Script(TEXT("scripts/main.json"), IdA).Script(TEXT("act1/intro.json"), IdB).Script(TEXT("act2/opening.json"), IdC).At(SecondExport);
	Project = Sync(*this, Second, Report);
	if (!TestNotNull(TEXT("the second sync imports the project"), Project))
	{
		return false;
	}

	TestFalse(TEXT("intro's old asset is gone, with no redirector"), HasAnythingAt(Under(TEXT("Data/scripts/intro"))));
	TestTrue(TEXT("intro is at its new path"), HasAssetAt(Under(TEXT("Data/act1/intro"))));
	TestTrue(TEXT("the project lists intro at its new path only"), Project->Scripts.Contains(TEXT("act1/intro")) && !Project->Scripts.Contains(TEXT("scripts/intro")));
	TestEqual(TEXT("intro's old path leads to its new one"), Project->ScriptAliases.FindRef(TEXT("scripts/intro")), FString(TEXT("act1/intro")));
	TestEqual(TEXT("opening's old path leads to its new one"), Project->ScriptAliases.FindRef(TEXT("prologue/opening")), FString(TEXT("act2/opening")));
	Recorded = FindEntry(Project, IdB);
	if (TestNotNull(TEXT("intro is recorded"), Recorded))
	{
		TestEqual(TEXT("at its new path"), Recorded->SourcePath, FString(TEXT("act1/intro")));
		TestEqual(TEXT("with its new asset"), Recorded->Object, ObjectPathOf(Under(TEXT("Data/act1/intro"))));
	}
	TestEqual(TEXT("one entry for each script"), Project->OwnedEntries.Num(), 3);
	TestEqual(TEXT("the record moves on to this export"), Project->LastReconciledExport, FString(SecondExport));

	TestEqual(TEXT("two moves"), Report.Moved.Num(), 2);
	TestTrue(TEXT("the move names intro's old and new asset"),
		AnyLineContains(Report.Moved, Under(TEXT("Data/scripts/intro"))) && AnyLineContains(Report.Moved, Under(TEXT("Data/act1/intro"))));
	TestEqual(TEXT("an old asset goes with its move, not as a removal"), Report.Removed.Num(), 0);
	TestEqual(TEXT("nothing kept"), Report.Kept.Num(), 0);
	TestEqual(TEXT("two aliases"), Report.Aliased.Num(), 2);
	TestTrue(TEXT("reconciled"), Report.NotReconciledReason.IsEmpty());
	TestTrue(TEXT("the summary counts the moves"), Report.Summary().Contains(TEXT("Moved 2")));

	TestFalse(TEXT("the folder the move emptied is pruned"), FolderExists(Under(TEXT("Data/prologue"))));
	TestTrue(TEXT("the folder main is still in stays"), FolderExists(Under(TEXT("Data/scripts"))));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileSyncDeleteScriptTest,
	"StoryFlow.Reconcile.Sync.DeleteScript",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileSyncDeleteScriptTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcileSyncTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	FStoryFlowReconcileReport Report;
	FBuild First;
	First.Script(TEXT("scripts/main.json"), IdA).Script(TEXT("scripts/side.json"), IdB);
	UStoryFlowProjectAsset* Project = Sync(*this, First, Report);
	if (!TestNotNull(TEXT("the first sync imports the project"), Project))
	{
		return false;
	}
	// By the next sync the asset registry has read the project's file and knows it uses side, as it would in a session
	Rescan(Project);

	FBuild Second;
	Second.Script(TEXT("scripts/main.json"), IdA).At(SecondExport);
	Project = Sync(*this, Second, Report);
	if (!TestNotNull(TEXT("the second sync imports the project"), Project))
	{
		return false;
	}
	TestFalse(TEXT("the deleted script's asset is removed"), HasAnythingAt(Under(TEXT("Data/scripts/side"))));
	TestTrue(TEXT("the other script stays"), HasAssetAt(Under(TEXT("Data/scripts/main"))));
	TestFalse(TEXT("the project no longer lists it"), Project->Scripts.Contains(TEXT("scripts/side")));
	if (TestEqual(TEXT("one removal"), Report.Removed.Num(), 1))
	{
		TestTrue(TEXT("naming its asset"), Report.Removed[0].Contains(Under(TEXT("Data/scripts/side"))));
	}
	TestEqual(TEXT("nothing kept"), Report.Kept.Num(), 0);
	TestNull(TEXT("the record forgets it"), FindEntry(Project, IdB));
	TestEqual(TEXT("the record keeps main"), Project->OwnedEntries.Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileSyncMoveCharacterTest,
	"StoryFlow.Reconcile.Sync.MoveCharacter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileSyncMoveCharacterTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcileSyncTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	FStoryFlowReconcileReport Report;
	FBuild First;
	First.Script(TEXT("scripts/main.json"), IdA).Character(Hero, TEXT("characters\\hero.sfc"));
	UStoryFlowProjectAsset* Project = Sync(*this, First, Report);
	const TWeakObjectPtr<UStoryFlowCharacterAsset> HeroAsset = Project ? Project->Characters.FindRef(TEXT("characters\\hero.sfc")) : nullptr;
	if (!TestTrue(TEXT("the first sync imports the hero"), HeroAsset.IsValid()))
	{
		return false;
	}
	UStoryFlowProjectAsset* User = SaveUserAssetHolding(HeroAsset.Get());
	if (!TestNotNull(TEXT("an asset of the user's holds the hero"), User))
	{
		return false;
	}

	FBuild Second;
	Second.Script(TEXT("scripts/main.json"), IdA).Character(Hero, TEXT("characters\\heroes\\hero.sfc")).At(SecondExport);
	Project = Sync(*this, Second, Report);
	if (!TestNotNull(TEXT("the second sync imports the project"), Project) || !TestTrue(TEXT("the hero's asset still exists"), HeroAsset.IsValid()))
	{
		return false;
	}

	const FString NewPackage = Under(TEXT("Characters/characters_heroes_hero"));
	TestEqual(TEXT("the same character asset moved to the new path"), HeroAsset->GetOutermost()->GetName(), NewPackage);
	TestTrue(TEXT("the project's hero is that asset"), Project->Characters.FindRef(TEXT("characters\\heroes\\hero.sfc")) == HeroAsset.Get());
	TestEqual(TEXT("the import rewrote its character path"), HeroAsset->CharacterPath, FString(TEXT("characters\\heroes\\hero.sfc")));
	TestTrue(TEXT("the user's asset still resolves to it"), User->Characters.FindRef(TEXT("held")) == HeroAsset.Get());
	Rescan(User);
	TArray<FName> Dependencies;
	IAssetRegistry::GetChecked().GetDependencies(User->GetOutermost()->GetFName(), Dependencies);
	TestTrue(TEXT("the user's asset on disk names the new path"), Dependencies.Contains(FName(*NewPackage)));
	TestFalse(TEXT("nothing is left at the old path"), HasAnythingAt(Under(TEXT("Characters/characters_hero"))));
	TestEqual(TEXT("the old record key leads to the new one"), Project->CharacterAliases.FindRef(TEXT("characters\\hero.sfc")), FString(TEXT("characters\\heroes\\hero.sfc")));

	const FStoryFlowOwnedEntry* Recorded = FindEntry(Project, Hero);
	if (TestNotNull(TEXT("the hero is recorded"), Recorded))
	{
		TestEqual(TEXT("at its new key"), Recorded->SourcePath, FString(TEXT("characters\\heroes\\hero.sfc")));
		TestEqual(TEXT("with the moved asset"), Recorded->Object, ObjectPathOf(NewPackage));
	}
	TestEqual(TEXT("one entry for the hero"), CountEntries(Project, Hero), 1);
	if (TestEqual(TEXT("one move"), Report.Moved.Num(), 1))
	{
		TestTrue(TEXT("naming the old and the new asset"),
			Report.Moved[0].Contains(Under(TEXT("Characters/characters_hero"))) && Report.Moved[0].Contains(NewPackage));
	}
	TestEqual(TEXT("nothing removed"), Report.Removed.Num(), 0);
	TestEqual(TEXT("nothing kept"), Report.Kept.Num(), 0);
	TestEqual(TEXT("one alias"), Report.Aliased.Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileSyncMoveMediaTest,
	"StoryFlow.Reconcile.Sync.MoveMedia",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileSyncMoveMediaTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcileSyncTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	FStoryFlowReconcileReport Report;
	FBuild First;
	First.Script(TEXT("scripts/main.json"), IdA).Image(TEXT("images/old.bmp"), 150);
	if (!TestNotNull(TEXT("the first sync imports the project"), Sync(*this, First, Report)))
	{
		return false;
	}
	const TWeakObjectPtr<UTexture2D> Texture = AssetAt<UTexture2D>(Under(TEXT("Textures/images_old")));
	if (!TestTrue(TEXT("the image is imported"), Texture.IsValid()))
	{
		return false;
	}
	UStoryFlowProjectAsset* User = SaveUserAssetHolding(Texture.Get());
	if (!TestNotNull(TEXT("an asset of the user's holds the image"), User))
	{
		return false;
	}

	// Renamed in StoryFlow Editor: the same content at a new path
	FBuild Second;
	Second.Script(TEXT("scripts/main.json"), IdA).Image(TEXT("images/new.bmp"), 150).At(SecondExport);
	UStoryFlowProjectAsset* Project = Sync(*this, Second, Report);
	if (!TestNotNull(TEXT("the second sync imports the project"), Project) || !TestTrue(TEXT("the texture still exists"), Texture.IsValid()))
	{
		return false;
	}
	const FString NewPackage = Under(TEXT("Textures/images_new"));
	TestEqual(TEXT("the same texture moved to the new path"), Texture->GetOutermost()->GetName(), NewPackage);
	TestTrue(TEXT("the user's asset still finds it"), User->ResolvedAssets.FindRef(TEXT("held")).Get() == Texture.Get());
	TestFalse(TEXT("nothing is left at the old path"), HasAnythingAt(Under(TEXT("Textures/images_old"))));
	const FStoryFlowOwnedEntry* Recorded = FindEntry(Project, TEXT("images/new.bmp"));
	TestTrue(TEXT("the record follows the image to its new path"), Recorded && Recorded->Object == ObjectPathOf(NewPackage));
	TestNull(TEXT("and forgets the old path"), FindEntry(Project, TEXT("images/old.bmp")));
	TestEqual(TEXT("one move"), Report.Moved.Num(), 1);
	TestEqual(TEXT("nothing removed"), Report.Removed.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileSyncKeepUsedTest,
	"StoryFlow.Reconcile.Sync.KeepUsed",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileSyncKeepUsedTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcileSyncTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	FStoryFlowReconcileReport Report;
	FBuild First;
	First.Script(TEXT("scripts/main.json"), IdA).Character(Hero, TEXT("characters\\hero.sfc")).Character(Villain, TEXT("characters\\villain.sfc"));
	UStoryFlowProjectAsset* Project = Sync(*this, First, Report);
	UStoryFlowCharacterAsset* VillainAsset = Project ? Project->Characters.FindRef(TEXT("characters\\villain.sfc")) : nullptr;
	if (!TestNotNull(TEXT("the first sync imports the villain"), VillainAsset))
	{
		return false;
	}
	UStoryFlowProjectAsset* User = SaveUserAssetHolding(VillainAsset);
	if (!TestNotNull(TEXT("an asset of the user's holds the villain"), User))
	{
		return false;
	}

	// The villain is deleted in StoryFlow Editor while the user's asset still holds it: it stays, pending, listed.
	const FString VillainPackage = Under(TEXT("Characters/characters_villain"));
	FBuild Second;
	Second.Script(TEXT("scripts/main.json"), IdA).Character(Hero, TEXT("characters\\hero.sfc")).At(SecondExport);
	Project = Sync(*this, Second, Report);
	if (!TestNotNull(TEXT("the second sync imports the project"), Project))
	{
		return false;
	}
	TestTrue(TEXT("the used villain stays"), HasAssetAt(VillainPackage));
	const FStoryFlowOwnedEntry* Pending = FindEntry(Project, Villain, /*bPending*/ true);
	if (TestNotNull(TEXT("the record keeps it, pending"), Pending))
	{
		TestEqual(TEXT("at its asset"), Pending->Object, ObjectPathOf(VillainPackage));
	}
	if (TestEqual(TEXT("one kept"), Report.Kept.Num(), 1))
	{
		TestTrue(TEXT("naming the asset"), Report.Kept[0].Contains(VillainPackage));
		TestTrue(TEXT("and what uses it"), Report.Kept[0].Contains(User->GetOutermost()->GetName()));
	}
	TestEqual(TEXT("nothing removed"), Report.Removed.Num(), 0);
	TestTrue(TEXT("the summary counts it"), Report.Summary().Contains(TEXT("kept 1")));

	// Once nothing uses it, the next sync removes it
	User->Characters.Empty();
	if (!TestTrue(TEXT("the user's asset lets go of it"), Save(User)))
	{
		return false;
	}
	Rescan(User);
	FBuild Third = Second;
	Project = Sync(*this, Third.At(ThirdExport), Report);
	if (!TestNotNull(TEXT("the third sync imports the project"), Project))
	{
		return false;
	}
	TestFalse(TEXT("the villain is removed now"), HasAnythingAt(VillainPackage));
	TestEqual(TEXT("one removal"), Report.Removed.Num(), 1);
	TestEqual(TEXT("the record forgets it"), CountEntries(Project, Villain), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileSyncPathReusedTest,
	"StoryFlow.Reconcile.Sync.PathReused",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileSyncPathReusedTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcileSyncTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	FStoryFlowReconcileReport Report;
	FBuild First;
	First.Script(TEXT("scripts/main.json"), IdA).Character(Villain, TEXT("characters\\villain.sfc"));
	UStoryFlowProjectAsset* Project = Sync(*this, First, Report);
	const TWeakObjectPtr<UStoryFlowCharacterAsset> OldVillain = Project ? Project->Characters.FindRef(TEXT("characters\\villain.sfc")) : nullptr;
	if (!TestTrue(TEXT("the first sync imports the villain"), OldVillain.IsValid()))
	{
		return false;
	}
	UStoryFlowProjectAsset* User = SaveUserAssetHolding(OldVillain.Get());
	if (!TestNotNull(TEXT("an asset of the user's holds the villain"), User))
	{
		return false;
	}

	// The villain is deleted and another character made at its path. The new one gets an asset of its own; the old one,
	// still used, is moved aside with what uses it.
	const FString PathPackage = Under(TEXT("Characters/characters_villain"));
	FBuild Second;
	Second.Script(TEXT("scripts/main.json"), IdA).Character(NewVillain, TEXT("characters\\villain.sfc")).At(SecondExport);
	Project = Sync(*this, Second, Report);
	if (!TestNotNull(TEXT("the second sync imports the project"), Project) || !TestTrue(TEXT("the old villain still exists"), OldVillain.IsValid()))
	{
		return false;
	}
	const FString AsidePackage = OldVillain->GetOutermost()->GetName();
	TestNotEqual(TEXT("the old villain left the path"), AsidePackage, PathPackage);
	TestTrue(TEXT("and stays in the Characters folder"), AsidePackage.StartsWith(Under(TEXT("Characters/"))));
	UStoryFlowCharacterAsset* Newcomer = Project->Characters.FindRef(TEXT("characters\\villain.sfc"));
	TestTrue(TEXT("the new character has an asset of its own"), Newcomer && Newcomer != OldVillain.Get());
	TestEqual(TEXT("at the path"), Newcomer ? Newcomer->GetOutermost()->GetName() : FString(), PathPackage);
	TestTrue(TEXT("the user's asset still holds the old villain"), User->Characters.FindRef(TEXT("held")) == OldVillain.Get());
	const FStoryFlowOwnedEntry* Pending = FindEntry(Project, Villain, /*bPending*/ true);
	TestTrue(TEXT("the old villain is kept pending where it went"), Pending && Pending->Object == ObjectPathOf(AsidePackage));
	TestTrue(TEXT("the kept line names it and what uses it"),
		Report.Kept.Num() == 1 && Report.Kept[0].Contains(AsidePackage) && Report.Kept[0].Contains(User->GetOutermost()->GetName()));
	// The move aside rewrote the user's asset, and the registry has read it again: it knows the use from the file
	TestFalse(TEXT("the use is known from the user's file, not only from memory"), Report.Kept.Num() == 1 && Report.Kept[0].Contains(TEXT("in memory")));

	// Once nothing uses it, the next sync removes it from where it went
	User->Characters.Empty();
	if (!TestTrue(TEXT("the user's asset lets go of it"), Save(User)))
	{
		return false;
	}
	Rescan(User);
	FBuild Third = Second;
	Project = Sync(*this, Third.At(ThirdExport), Report);
	if (!TestNotNull(TEXT("the third sync imports the project"), Project))
	{
		return false;
	}
	TestFalse(TEXT("the old villain is removed"), HasAnythingAt(AsidePackage));
	TestTrue(TEXT("the new one stays"), HasAssetAt(PathPackage));
	TestEqual(TEXT("one removal"), Report.Removed.Num(), 1);
	TestEqual(TEXT("the record forgets the old villain"), CountEntries(Project, Villain), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileSyncPathReusedUnmovableTest,
	"StoryFlow.Reconcile.Sync.PathReusedUnmovable",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileSyncPathReusedUnmovableTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcileSyncTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	FStoryFlowReconcileReport Report;
	FBuild First;
	First.Script(TEXT("scripts/main.json"), IdA).Script(TEXT("scripts/side.json"), IdB)
		.Character(Hero, TEXT("characters\\hero.sfc")).Character(Villain, TEXT("characters\\villain.sfc"));
	UStoryFlowProjectAsset* Project = Sync(*this, First, Report);
	const TWeakObjectPtr<UStoryFlowCharacterAsset> OldVillain = Project ? Project->Characters.FindRef(TEXT("characters\\villain.sfc")) : nullptr;
	if (!TestTrue(TEXT("the first sync imports the villain"), OldVillain.IsValid()))
	{
		return false;
	}
	UStoryFlowProjectAsset* User = SaveUserAssetHolding(OldVillain.Get());
	if (!TestNotNull(TEXT("an asset of the user's holds the villain"), User))
	{
		return false;
	}
	const FString UserPackage = User->GetOutermost()->GetName();

	// The villain is deleted and another character made at its path, but the villain's file is read-only with revision
	// control off, so moving it aside would ask. It stays, and the new character is not imported over it this sync. That
	// is an error for characters, so the hero, deleted too, is not removed, while a script deleted in the same sync goes.
	const FString PathPackage = Under(TEXT("Characters/characters_villain"));
	FPlatformFileManager::Get().GetPlatformFile().SetReadOnly(*PackageFile(PathPackage), true);
	AddExpectedError(FString::Printf(TEXT("Could not import to %s: .*read-only\\. %s still uses it\\. Move or delete that asset by hand, then sync again\\."), *PathPackage, *UserPackage),
		EAutomationExpectedErrorFlags::Contains, 1);
	FBuild Second;
	Second.Script(TEXT("scripts/main.json"), IdA).Character(NewVillain, TEXT("characters\\villain.sfc")).At(SecondExport);
	Project = Sync(*this, Second, Report);
	if (!TestNotNull(TEXT("the second sync imports the project"), Project) || !TestTrue(TEXT("the old villain still exists"), OldVillain.IsValid()))
	{
		return false;
	}
	TestEqual(TEXT("the old villain stays at its path"), OldVillain->GetOutermost()->GetName(), PathPackage);
	TestEqual(TEXT("still the villain, not written over"), OldVillain->Name, FString(Villain));
	TestTrue(TEXT("the new character is not imported"), Project->Characters.FindRef(TEXT("characters\\villain.sfc")) == nullptr);
	TestTrue(TEXT("the user's asset still holds the old villain"), User->Characters.FindRef(TEXT("held")) == OldVillain.Get());
	const FStoryFlowOwnedEntry* Pending = FindEntry(Project, Villain, /*bPending*/ true);
	TestTrue(TEXT("the old villain is kept pending at its path"), Pending && Pending->Object == ObjectPathOf(PathPackage));
	TestEqual(TEXT("the new character is not recorded"), CountEntries(Project, NewVillain), 0);
	const FString* KeptVillain = Report.Kept.FindByPredicate([&PathPackage](const FString& Line) { return Line.Contains(PathPackage); });
	TestTrue(TEXT("listed as kept, saying why and naming what uses it"),
		KeptVillain && KeptVillain->Contains(TEXT("could not move it aside")) && KeptVillain->Contains(TEXT("read-only")) && KeptVillain->Contains(UserPackage));
	TestTrue(TEXT("no character is removed: the deleted hero stays"), HasAssetAt(Under(TEXT("Characters/characters_hero"))));
	TestTrue(TEXT("kept because of the characters' error"), AnyLineContains(Report.Kept, TEXT("errors importing characters")));
	TestNotNull(TEXT("and pending"), FindEntry(Project, Hero, /*bPending*/ true));
	TestFalse(TEXT("the deleted script is removed all the same"), HasAnythingAt(Under(TEXT("Data/scripts/side"))));
	TestEqual(TEXT("one removal"), Report.Removed.Num(), 1);

	// With the file writable again, the next sync moves the old villain aside and imports the new character
	FPlatformFileManager::Get().GetPlatformFile().SetReadOnly(*PackageFile(PathPackage), false);
	FBuild Third = Second;
	Project = Sync(*this, Third.At(ThirdExport), Report);
	if (!TestNotNull(TEXT("the third sync imports the project"), Project) || !TestTrue(TEXT("the old villain still exists"), OldVillain.IsValid()))
	{
		return false;
	}
	TestNotEqual(TEXT("the old villain is moved aside now"), OldVillain->GetOutermost()->GetName(), PathPackage);
	UStoryFlowCharacterAsset* Newcomer = Project->Characters.FindRef(TEXT("characters\\villain.sfc"));
	TestTrue(TEXT("the new character has an asset of its own at the path"),
		Newcomer && Newcomer != OldVillain.Get() && Newcomer->GetOutermost()->GetName() == PathPackage);
	TestNotNull(TEXT("and is recorded"), FindEntry(Project, NewVillain));
	TestFalse(TEXT("the hero is removed now"), HasAnythingAt(Under(TEXT("Characters/characters_hero"))));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileSyncRefusedMoveUnmovableTest,
	"StoryFlow.Reconcile.Sync.RefusedMoveUnmovable",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileSyncRefusedMoveUnmovableTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcileSyncTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	FStoryFlowReconcileReport Report;
	FBuild First;
	First.Script(TEXT("scripts/main.json"), IdA).Script(TEXT("scripts/side.json"), IdB)
		.Character(Hero, TEXT("characters\\hero.sfc")).Character(Villain, TEXT("characters\\villain.sfc"));
	UStoryFlowProjectAsset* Project = Sync(*this, First, Report);
	const TWeakObjectPtr<UStoryFlowCharacterAsset> OldHero = Project ? Project->Characters.FindRef(TEXT("characters\\hero.sfc")) : nullptr;
	if (!TestTrue(TEXT("the first sync imports the hero"), OldHero.IsValid()))
	{
		return false;
	}

	// The hero moves, but its file is read-only, so its asset can't follow or be moved aside, and a new character is made
	// at the hero's old path. The hero gets a new asset; the new character is not imported over the old one this sync,
	// and no character is removed, the deleted villain included. A script deleted in the same sync still goes.
	const FString OldPath = Under(TEXT("Characters/characters_hero"));
	FPlatformFileManager::Get().GetPlatformFile().SetReadOnly(*PackageFile(OldPath), true);
	AddExpectedError(FString::Printf(TEXT("Could not import to %s: .*read-only\\. Move or delete that asset by hand, then sync again\\."), *OldPath),
		EAutomationExpectedErrorFlags::Contains, 1);
	FBuild Second;
	Second.Script(TEXT("scripts/main.json"), IdA)
		.Character(Hero, TEXT("characters\\heroes\\hero.sfc")).Character(NewHero, TEXT("characters\\hero.sfc")).At(SecondExport);
	Project = Sync(*this, Second, Report);
	if (!TestNotNull(TEXT("the second sync imports the project"), Project) || !TestTrue(TEXT("the hero's old asset still exists"), OldHero.IsValid()))
	{
		return false;
	}
	TestEqual(TEXT("the old asset stays at its path"), OldHero->GetOutermost()->GetName(), OldPath);
	TestEqual(TEXT("still the hero, not written over"), OldHero->Name, FString(Hero));
	TestTrue(TEXT("the new character is not imported"), Project->Characters.FindRef(TEXT("characters\\hero.sfc")) == nullptr);
	TestEqual(TEXT("nor recorded"), CountEntries(Project, NewHero), 0);
	UStoryFlowCharacterAsset* MovedHero = Project->Characters.FindRef(TEXT("characters\\heroes\\hero.sfc"));
	TestTrue(TEXT("the hero has a new asset at its new path"), MovedHero && MovedHero != OldHero.Get()
		&& MovedHero->GetOutermost()->GetName() == Under(TEXT("Characters/characters_heroes_hero")));
	const FStoryFlowOwnedEntry* Pending = FindEntry(Project, Hero, /*bPending*/ true);
	TestTrue(TEXT("the old asset is kept pending at its path"), Pending && Pending->Object == ObjectPathOf(OldPath));
	const FString* KeptLine = Report.Kept.FindByPredicate([&OldPath](const FString& Line) { return Line.Contains(OldPath); });
	TestTrue(TEXT("listed as kept, saying why"), KeptLine && KeptLine->Contains(TEXT("could not move it there or aside")) && KeptLine->Contains(TEXT("read-only")));
	TestTrue(TEXT("no character is removed: the deleted villain stays"), HasAssetAt(Under(TEXT("Characters/characters_villain"))));
	TestTrue(TEXT("kept because of the characters' error"), AnyLineContains(Report.Kept, TEXT("errors importing characters")));
	TestFalse(TEXT("the deleted script is removed all the same"), HasAnythingAt(Under(TEXT("Data/scripts/side"))));
	TestEqual(TEXT("one removal"), Report.Removed.Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileSyncBlockedMoveAsideTest,
	"StoryFlow.Reconcile.Sync.BlockedMoveAside",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileSyncBlockedMoveAsideTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcileSyncTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	FStoryFlowReconcileReport Report;
	FBuild First;
	First.Script(TEXT("scripts/main.json"), IdA).Character(Hero, TEXT("characters\\hero.sfc"));
	UStoryFlowProjectAsset* Project = Sync(*this, First, Report);
	const TWeakObjectPtr<UStoryFlowCharacterAsset> OldHero = Project ? Project->Characters.FindRef(TEXT("characters\\hero.sfc")) : nullptr;
	if (!TestTrue(TEXT("the first sync imports the hero"), OldHero.IsValid()))
	{
		return false;
	}
	UStoryFlowProjectAsset* User = SaveUserAssetHolding(OldHero.Get());
	if (!TestNotNull(TEXT("an asset of the user's holds the hero"), User))
	{
		return false;
	}

	// A character asset of the user's own already sits where the hero's next path goes, and a new character is made at
	// the hero's old path. The hero's old asset, which can be moved, is moved aside, and the new character gets an asset
	// of its own, never the hero's.
	const FString OldPath = Under(TEXT("Characters/characters_hero"));
	const FString Destination = Under(TEXT("Characters/characters_heroes_hero"));
	const TWeakObjectPtr<UStoryFlowCharacterAsset> Occupant = NewObject<UStoryFlowCharacterAsset>(CreatePackage(*Destination), TEXT("characters_heroes_hero"), RF_Public | RF_Standalone);
	FAssetRegistryModule::AssetCreated(Occupant.Get());
	if (!TestTrue(TEXT("the user's asset is saved"), Save(Occupant.Get())))
	{
		return false;
	}
	FBuild Second;
	Second.Script(TEXT("scripts/main.json"), IdA)
		.Character(Hero, TEXT("characters\\heroes\\hero.sfc")).Character(NewHero, TEXT("characters\\hero.sfc")).At(SecondExport);
	Project = Sync(*this, Second, Report);
	if (!TestNotNull(TEXT("the second sync imports the project"), Project) || !TestTrue(TEXT("the hero's old asset still exists"), OldHero.IsValid()))
	{
		return false;
	}
	const FString AsidePackage = OldHero->GetOutermost()->GetName();
	TestNotEqual(TEXT("the old asset left the path"), AsidePackage, OldPath);
	TestTrue(TEXT("and stays in the Characters folder"), AsidePackage.StartsWith(Under(TEXT("Characters/"))));
	TestEqual(TEXT("still the hero"), OldHero->Name, FString(Hero));
	UStoryFlowCharacterAsset* Newcomer = Project->Characters.FindRef(TEXT("characters\\hero.sfc"));
	TestTrue(TEXT("the new character has an asset of its own at the old path"),
		Newcomer && Newcomer != OldHero.Get() && Newcomer->GetOutermost()->GetName() == OldPath && Newcomer->Name == NewHero);
	TestTrue(TEXT("the hero is made at its path, in the asset there"), Project->Characters.FindRef(TEXT("characters\\heroes\\hero.sfc")) == Occupant.Get());
	TestTrue(TEXT("the user's asset still holds the old one"), User->Characters.FindRef(TEXT("held")) == OldHero.Get());
	const FStoryFlowOwnedEntry* Pending = FindEntry(Project, Hero, /*bPending*/ true);
	TestTrue(TEXT("the old asset is kept pending where it went"), Pending && Pending->Object == ObjectPathOf(AsidePackage));
	TestTrue(TEXT("listed as kept with what uses it"), AnyLineContains(Report.Kept, AsidePackage) && AnyLineContains(Report.Kept, User->GetOutermost()->GetName()));
	TestNotNull(TEXT("the new character is recorded"), FindEntry(Project, NewHero));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileSyncSwapOneSideRefusedTest,
	"StoryFlow.Reconcile.Sync.SwapOneSideRefused",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileSyncSwapOneSideRefusedTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcileSyncTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	FStoryFlowReconcileReport Report;
	FBuild First;
	First.Script(TEXT("scripts/main.json"), IdA).Character(Hero, TEXT("characters\\a.sfc")).Character(Villain, TEXT("characters\\b.sfc"));
	UStoryFlowProjectAsset* Project = Sync(*this, First, Report);
	const TWeakObjectPtr<UStoryFlowCharacterAsset> HeroAsset = Project ? Project->Characters.FindRef(TEXT("characters\\a.sfc")) : nullptr;
	const TWeakObjectPtr<UStoryFlowCharacterAsset> VillainAsset = Project ? Project->Characters.FindRef(TEXT("characters\\b.sfc")) : nullptr;
	if (!TestTrue(TEXT("the first sync imports both"), HeroAsset.IsValid() && VillainAsset.IsValid()))
	{
		return false;
	}

	// The two swap paths, but the hero's file is read-only: its asset stays at a, so the villain is not imported over it,
	// while the villain's asset is moved aside and the hero gets a new one at b
	const FString PathA = Under(TEXT("Characters/characters_a"));
	const FString PathB = Under(TEXT("Characters/characters_b"));
	FPlatformFileManager::Get().GetPlatformFile().SetReadOnly(*PackageFile(PathA), true);
	AddExpectedError(FString::Printf(TEXT("Could not import to %s: .*read-only\\. Move or delete that asset by hand, then sync again\\."), *PathA),
		EAutomationExpectedErrorFlags::Contains, 1);
	FBuild Second;
	Second.Script(TEXT("scripts/main.json"), IdA).Character(Hero, TEXT("characters\\b.sfc")).Character(Villain, TEXT("characters\\a.sfc")).At(SecondExport);
	Project = Sync(*this, Second, Report);
	if (!TestNotNull(TEXT("the second sync imports the project"), Project)
		|| !TestTrue(TEXT("both old assets still exist"), HeroAsset.IsValid() && VillainAsset.IsValid()))
	{
		return false;
	}
	TestTrue(TEXT("the hero's asset stays at a, not written over"), HeroAsset->GetOutermost()->GetName() == PathA && HeroAsset->Name == Hero);
	TestTrue(TEXT("the villain's asset is moved aside, not written over"), VillainAsset->GetOutermost()->GetName() != PathB && VillainAsset->Name == Villain);
	TestTrue(TEXT("the villain is not imported"), Project->Characters.FindRef(TEXT("characters\\a.sfc")) == nullptr);
	UStoryFlowCharacterAsset* NewHeroAsset = Project->Characters.FindRef(TEXT("characters\\b.sfc"));
	TestTrue(TEXT("the hero has a new asset at b"), NewHeroAsset && NewHeroAsset != HeroAsset.Get() && NewHeroAsset != VillainAsset.Get()
		&& NewHeroAsset->GetOutermost()->GetName() == PathB);
	TestNotNull(TEXT("the hero's old asset is pending"), FindEntry(Project, Hero, /*bPending*/ true));
	TestNotNull(TEXT("and so is the villain's"), FindEntry(Project, Villain, /*bPending*/ true));
	TestEqual(TEXT("nothing removed"), Report.Removed.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileSyncSwapTest,
	"StoryFlow.Reconcile.Sync.Swap",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileSyncSwapTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcileSyncTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	FStoryFlowReconcileReport Report;
	FBuild First;
	First.Script(TEXT("scripts/main.json"), IdA).Script(TEXT("scripts/x.json"), IdB).Script(TEXT("scripts/y.json"), IdC)
		.Character(Hero, TEXT("characters\\a.sfc")).Character(Villain, TEXT("characters\\b.sfc"));
	UStoryFlowProjectAsset* Project = Sync(*this, First, Report);
	if (!TestNotNull(TEXT("the first sync imports the project"), Project))
	{
		return false;
	}
	const TWeakObjectPtr<UStoryFlowCharacterAsset> HeroAsset = Project->Characters.FindRef(TEXT("characters\\a.sfc"));
	const TWeakObjectPtr<UStoryFlowCharacterAsset> VillainAsset = Project->Characters.FindRef(TEXT("characters\\b.sfc"));
	if (!TestTrue(TEXT("every item is imported"), Project->Scripts.FindRef(TEXT("scripts/x")) && Project->Scripts.FindRef(TEXT("scripts/y"))
		&& HeroAsset.IsValid() && VillainAsset.IsValid()))
	{
		return false;
	}
	UStoryFlowProjectAsset* User = SaveUserAssetHolding(HeroAsset.Get());
	if (!TestNotNull(TEXT("an asset of the user's holds the hero"), User))
	{
		return false;
	}

	// x and y swap paths, and so do the hero and the villain
	FBuild Second;
	Second.Script(TEXT("scripts/main.json"), IdA).Script(TEXT("scripts/y.json"), IdB).Script(TEXT("scripts/x.json"), IdC)
		.Character(Hero, TEXT("characters\\b.sfc")).Character(Villain, TEXT("characters\\a.sfc")).At(SecondExport);
	Project = Sync(*this, Second, Report);
	if (!TestNotNull(TEXT("the second sync imports the project"), Project)
		|| !TestTrue(TEXT("both character assets still exist"), HeroAsset.IsValid() && VillainAsset.IsValid()))
	{
		return false;
	}

	// Scripts are never renamed: each takes the other's old asset at its path, and nothing is removed
	TestTrue(TEXT("both script assets stay"), HasAssetAt(Under(TEXT("Data/scripts/x"))) && HasAssetAt(Under(TEXT("Data/scripts/y"))));
	const FStoryFlowOwnedEntry* ScriptB = FindEntry(Project, IdB);
	const FStoryFlowOwnedEntry* ScriptC = FindEntry(Project, IdC);
	TestTrue(TEXT("x's script is recorded at y's asset"), ScriptB && ScriptB->Object == ObjectPathOf(Under(TEXT("Data/scripts/y"))));
	TestTrue(TEXT("y's script is recorded at x's asset"), ScriptC && ScriptC->Object == ObjectPathOf(Under(TEXT("Data/scripts/x"))));

	// Characters move, through a temporary name, so what holds them follows
	TestEqual(TEXT("the hero's asset moved to b"), HeroAsset->GetOutermost()->GetName(), Under(TEXT("Characters/characters_b")));
	TestEqual(TEXT("the villain's asset moved to a"), VillainAsset->GetOutermost()->GetName(), Under(TEXT("Characters/characters_a")));
	TestTrue(TEXT("the project's b is the hero's asset"), Project->Characters.FindRef(TEXT("characters\\b.sfc")) == HeroAsset.Get());
	TestTrue(TEXT("the user's asset still holds the hero"), User->Characters.FindRef(TEXT("held")) == HeroAsset.Get());
	TArray<FAssetData> InCharacters;
	IAssetRegistry::GetChecked().GetAssetsByPath(FName(*Under(TEXT("Characters"))), InCharacters);
	TestEqual(TEXT("no temporary asset is left"), InCharacters.Num(), 2);

	TestEqual(TEXT("nothing removed"), Report.Removed.Num(), 0);
	TestEqual(TEXT("nothing kept"), Report.Kept.Num(), 0);
	TestEqual(TEXT("four moves"), Report.Moved.Num(), 4);
	TestEqual(TEXT("both script aliases"), Project->ScriptAliases.Num(), 2);
	TestEqual(TEXT("both character aliases"), Project->CharacterAliases.Num(), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileSyncProjectSwitchTest,
	"StoryFlow.Reconcile.Sync.ProjectSwitch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileSyncProjectSwitchTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcileSyncTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	FStoryFlowReconcileReport Report;
	FBuild First;
	First.Script(TEXT("scripts/main.json"), IdA).Script(TEXT("scripts/side.json"), IdB);
	if (!TestNotNull(TEXT("project A syncs"), Sync(*this, First, Report)))
	{
		return false;
	}

	// Another project syncs into the same folder: nothing of the first is removed
	FBuild Second;
	Second.ProjectId = ProjectB;
	Second.Script(TEXT("scripts/other.json"), IdC).At(SecondExport);
	UStoryFlowProjectAsset* Project = Sync(*this, Second, Report);
	if (!TestNotNull(TEXT("project B syncs"), Project))
	{
		return false;
	}
	TestTrue(TEXT("project A's scripts stay"), HasAssetAt(Under(TEXT("Data/scripts/main"))) && HasAssetAt(Under(TEXT("Data/scripts/side"))));
	TestTrue(TEXT("the report says the folder switched projects"), Report.NotReconciledReason.Contains(TEXT("switched to another StoryFlow Editor project")));
	TestTrue(TEXT("and suggests a folder for each project"), Report.NotReconciledReason.Contains(TEXT("separate output folder")));
	TestEqual(TEXT("nothing removed"), Report.Removed.Num(), 0);
	TestEqual(TEXT("nothing moved"), Report.Moved.Num(), 0);
	TestEqual(TEXT("the folder now belongs to project B"), Project->SyncedProjectId, FString(ProjectB));
	TestEqual(TEXT("the record lists project B only"), Project->OwnedEntries.Num(), 1);
	const FStoryFlowOwnedEntry* Other = FindEntry(Project, IdC);
	TestTrue(TEXT("with its asset"), Other && Other->Object == ObjectPathOf(Under(TEXT("Data/scripts/other"))));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileSyncOlderBuildTest,
	"StoryFlow.Reconcile.Sync.OlderBuild",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileSyncOlderBuildTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcileSyncTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	FStoryFlowReconcileReport Report;
	FBuild Newer;
	Newer.Script(TEXT("scripts/main.json"), IdA).Script(TEXT("scripts/side.json"), IdB).At(SecondExport);
	if (!TestNotNull(TEXT("the newer build syncs"), Sync(*this, Newer, Report)))
	{
		return false;
	}

	FBuild Older;
	Older.Script(TEXT("scripts/main.json"), IdA).At(FirstExport);
	UStoryFlowProjectAsset* Project = Sync(*this, Older, Report);
	if (!TestNotNull(TEXT("the older build still imports"), Project))
	{
		return false;
	}
	TestTrue(TEXT("nothing the older build lacks is removed"), HasAssetAt(Under(TEXT("Data/scripts/side"))));
	TestTrue(TEXT("the report says the build is older"), Report.NotReconciledReason.Contains(TEXT("older than the last one synced")));
	TestEqual(TEXT("nothing removed"), Report.Removed.Num(), 0);
	TestEqual(TEXT("the record is untouched"), Project->OwnedEntries.Num(), 2);
	TestEqual(TEXT("and still dated from the newer build"), Project->LastReconciledExport, FString(SecondExport));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileSyncDataOnlyTest,
	"StoryFlow.Reconcile.Sync.DataOnly",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileSyncDataOnlyTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcileSyncTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	FStoryFlowReconcileReport Report;
	FBuild Full;
	Full.Script(TEXT("scripts/main.json"), IdA).Script(TEXT("scripts/side.json"), IdB)
		.Image(TEXT("images/hero.bmp"), 60).Image(TEXT("images/old.bmp"), 90);
	if (!TestNotNull(TEXT("the full sync imports the project"), Sync(*this, Full, Report)))
	{
		return false;
	}
	if (!TestTrue(TEXT("both images are imported"), HasAssetAt(Under(TEXT("Textures/images_hero"))) && HasAssetAt(Under(TEXT("Textures/images_old")))))
	{
		return false;
	}

	// A data-only sync copies no media, and here no longer lists old.bmp: media are left alone, scripts still reconcile
	FBuild DataOnly;
	DataOnly.bDataOnly = true;
	DataOnly.Script(TEXT("scripts/main.json"), IdA).Image(TEXT("images/hero.bmp"), 60).At(SecondExport);
	UStoryFlowProjectAsset* Project = Sync(*this, DataOnly, Report);
	if (!TestNotNull(TEXT("the data-only sync imports the project"), Project))
	{
		return false;
	}
	TestTrue(TEXT("an image the build no longer lists stays"), HasAssetAt(Under(TEXT("Textures/images_old"))));
	TestTrue(TEXT("the listed image stays"), HasAssetAt(Under(TEXT("Textures/images_hero"))));
	TestFalse(TEXT("the deleted script is still removed"), HasAnythingAt(Under(TEXT("Data/scripts/side"))));
	if (TestEqual(TEXT("one removal"), Report.Removed.Num(), 1))
	{
		TestTrue(TEXT("the script's"), Report.Removed[0].Contains(Under(TEXT("Data/scripts/side"))));
	}
	TestNotNull(TEXT("the record keeps the image it no longer lists"), FindEntry(Project, TEXT("images/old.bmp")));
	TestNotNull(TEXT("and the listed one"), FindEntry(Project, TEXT("images/hero.bmp")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileSyncTornBuildTest,
	"StoryFlow.Reconcile.Sync.TornBuild",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileSyncTornBuildTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcileSyncTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	FStoryFlowReconcileReport Report;
	FBuild First;
	First.Script(TEXT("scripts/main.json"), IdA).Script(TEXT("scripts/side.json"), IdB).Character(Hero, TEXT("characters\\hero.sfc"));
	if (!TestNotNull(TEXT("the first sync imports the project"), Sync(*this, First, Report)))
	{
		return false;
	}

	// Lists side.json but the file is missing, then there but not JSON: either way nothing is removed, the hero included
	for (const bool bBroken : { false, true })
	{
		const TCHAR* What = bBroken ? TEXT("a listed script that is not JSON") : TEXT("a listed script missing");
		FBuild Torn;
		Torn.Script(TEXT("scripts/main.json"), IdA).Script(TEXT("scripts/side.json"), IdB).At(SecondExport);
		(bBroken ? Torn.BrokenScripts : Torn.MissingScripts).Add(TEXT("scripts/side.json"));
		UStoryFlowProjectAsset* Project = Sync(*this, Torn, Report);
		if (!TestNotNull(FString::Printf(TEXT("%s: the build still imports"), What), Project))
		{
			return false;
		}
		TestTrue(FString::Printf(TEXT("%s: main is imported"), What), Project->Scripts.Contains(TEXT("scripts/main")));
		TestTrue(FString::Printf(TEXT("%s: side's asset stays"), What), HasAssetAt(Under(TEXT("Data/scripts/side"))));
		TestTrue(FString::Printf(TEXT("%s: the hero the build lacks stays"), What), HasAssetAt(Under(TEXT("Characters/characters_hero"))));
		TestTrue(FString::Printf(TEXT("%s: the reason names the file"), What), Report.NotReconciledReason.Contains(TEXT("scripts/side.json")));
		TestEqual(FString::Printf(TEXT("%s: nothing removed"), What), Report.Removed.Num(), 0);
		TestEqual(FString::Printf(TEXT("%s: the record is untouched"), What), Project->OwnedEntries.Num(), 3);
		TestEqual(FString::Printf(TEXT("%s: and still dated from the first build"), What), Project->LastReconciledExport, FString(FirstExport));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileSyncHandDeletedTest,
	"StoryFlow.Reconcile.Sync.HandDeleted",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileSyncHandDeletedTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcileSyncTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	FStoryFlowReconcileReport Report;
	FBuild First;
	First.Script(TEXT("scripts/main.json"), IdA).Character(Hero, TEXT("characters\\hero.sfc")).Character(Villain, TEXT("characters\\villain.sfc"));
	if (!TestNotNull(TEXT("the first sync imports the project"), Sync(*this, First, Report)))
	{
		return false;
	}

	// The user deletes two owned assets by hand: the villain, then deleted in StoryFlow Editor too, and main, still there
	if (!TestTrue(TEXT("the villain's asset is deleted by hand"), UEditorAssetLibrary::DeleteAsset(Under(TEXT("Characters/characters_villain"))))
		|| !TestTrue(TEXT("main's asset is deleted by hand"), UEditorAssetLibrary::DeleteAsset(Under(TEXT("Data/scripts/main")))))
	{
		return false;
	}

	FBuild Second;
	Second.Script(TEXT("scripts/main.json"), IdA).Character(Hero, TEXT("characters\\hero.sfc")).At(SecondExport);
	UStoryFlowProjectAsset* Project = Sync(*this, Second, Report);
	if (!TestNotNull(TEXT("the second sync imports the project"), Project))
	{
		return false;
	}
	TestEqual(TEXT("nothing removed"), Report.Removed.Num(), 0);
	TestEqual(TEXT("nothing kept"), Report.Kept.Num(), 0);
	TestEqual(TEXT("nothing released"), Report.Released.Num(), 0);
	TestEqual(TEXT("the record drops the villain quietly"), CountEntries(Project, Villain), 0);
	TestTrue(TEXT("main is made again"), HasAssetAt(Under(TEXT("Data/scripts/main"))));
	const FStoryFlowOwnedEntry* Main = FindEntry(Project, IdA);
	TestTrue(TEXT("and recorded with its new asset"), Main && Main->Object == ObjectPathOf(Under(TEXT("Data/scripts/main"))));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileSyncImportErrorsTest,
	"StoryFlow.Reconcile.Sync.ImportErrors",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileSyncImportErrorsTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcileSyncTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	FStoryFlowReconcileReport Report;
	FBuild First;
	First.Script(TEXT("scripts/main.json"), IdA).Script(TEXT("scripts/side.json"), IdB)
		.Character(Hero, TEXT("characters\\hero.sfc")).Character(Villain, TEXT("characters\\villain.sfc"));
	if (!TestNotNull(TEXT("the first sync imports the project"), Sync(*this, First, Report)))
	{
		return false;
	}

	// The hero changes but its file is read-only, so saving it logs an error: this sync removes no character, the deleted
	// villain included, while a script deleted in the same sync still goes.
	FPlatformFileManager::Get().GetPlatformFile().SetReadOnly(*PackageFile(Under(TEXT("Characters/characters_hero"))), true);
	// The engine's own lines for a save over a read-only file, then the importer's
	AddExpectedError(TEXT("it is read only"), EAutomationExpectedErrorFlags::Contains, 0);
	AddExpectedError(TEXT("Error saving"), EAutomationExpectedErrorFlags::Contains, 0);
	AddExpectedError(TEXT("Clear the read-only flag"), EAutomationExpectedErrorFlags::Contains, 1);
	FBuild Second;
	Second.Script(TEXT("scripts/main.json"), IdA).Character(Hero, TEXT("characters\\hero.sfc")).Named(Hero, TEXT("Hero the Brave")).At(SecondExport);
	UStoryFlowProjectAsset* Project = Sync(*this, Second, Report);
	if (!TestNotNull(TEXT("the second sync imports the project"), Project))
	{
		return false;
	}
	TestTrue(TEXT("the villain stays"), HasAssetAt(Under(TEXT("Characters/characters_villain"))));
	TestTrue(TEXT("listed as kept because of the characters' errors"),
		Report.Kept.Num() == 1 && Report.Kept[0].Contains(Under(TEXT("Characters/characters_villain"))) && Report.Kept[0].Contains(TEXT("errors importing characters")));
	TestNotNull(TEXT("and pending"), FindEntry(Project, Villain, /*bPending*/ true));
	TestFalse(TEXT("the deleted script is removed all the same"), HasAnythingAt(Under(TEXT("Data/scripts/side"))));
	if (TestEqual(TEXT("one removal"), Report.Removed.Num(), 1))
	{
		TestTrue(TEXT("the script's"), Report.Removed[0].Contains(Under(TEXT("Data/scripts/side"))));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileSyncNeverLipsyncTest,
	"StoryFlow.Reconcile.Sync.NeverLipsync",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileSyncNeverLipsyncTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcileSyncTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	FStoryFlowReconcileReport Report;
	FBuild First;
	First.Script(TEXT("scripts/main.json"), IdA).Character(Hero, TEXT("characters\\hero.sfc")).Character(Villain, TEXT("characters\\villain.sfc"));
	UStoryFlowProjectAsset* Project = Sync(*this, First, Report);
	UStoryFlowCharacterAsset* VillainAsset = Project ? Project->Characters.FindRef(TEXT("characters\\villain.sfc")) : nullptr;
	if (!TestNotNull(TEXT("the first sync imports the villain"), VillainAsset))
	{
		return false;
	}

	// The record names an asset in the Lipsync folder, as a hand edit could, and the user moves the villain there
	const FString GhostPackage = Under(TEXT("Lipsync/LS_Ghost"));
	UStoryFlowCharacterAsset* Ghost = NewObject<UStoryFlowCharacterAsset>(CreatePackage(*GhostPackage), TEXT("LS_Ghost"), RF_Public | RF_Standalone);
	FAssetRegistryModule::AssetCreated(Ghost);
	FStoryFlowOwnedEntry& GhostEntry = Project->OwnedEntries.AddDefaulted_GetRef();
	GhostEntry.Kind = EStoryFlowOwnedKind::Character;
	GhostEntry.Identity = TEXT("da_ghost0001");
	GhostEntry.SourcePath = TEXT("characters\\ghost.sfc");
	GhostEntry.Object = ObjectPathOf(GhostPackage);
	const FString MovedVillainPackage = Under(TEXT("Lipsync/villain_lipsync"));
	if (!TestTrue(TEXT("the ghost is saved"), Save(Ghost))
		|| !TestTrue(TEXT("the user moves the villain into the Lipsync folder"), MoveByHand(VillainAsset, MovedVillainPackage)))
	{
		return false;
	}

	// Neither is in the next build
	FBuild Second;
	Second.Script(TEXT("scripts/main.json"), IdA).Character(Hero, TEXT("characters\\hero.sfc")).At(SecondExport);
	Project = Sync(*this, Second, Report);
	if (!TestNotNull(TEXT("the second sync imports the project"), Project))
	{
		return false;
	}
	TestTrue(TEXT("the ghost stays"), HasAssetAt(GhostPackage));
	TestTrue(TEXT("the moved villain stays"), HasAssetAt(MovedVillainPackage));
	TestFalse(TEXT("nothing in the Lipsync folder is removed"), AnyLineContains(Report.Removed, Under(TEXT("Lipsync"))));
	TestTrue(TEXT("the ghost is released, never touched again"), AnyLineContains(Report.Released, GhostPackage));
	TestEqual(TEXT("the record forgets the ghost"), CountEntries(Project, TEXT("da_ghost0001")), 0);
	TestEqual(TEXT("and the villain"), CountEntries(Project, Villain), 0);
	TestTrue(TEXT("the Lipsync folder stays"), FolderExists(Under(TEXT("Lipsync"))));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileSyncNeverSingleScriptImportTest,
	"StoryFlow.Reconcile.Sync.NeverSingleScriptImport",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileSyncNeverSingleScriptImportTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcileSyncTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	// A script imported on its own, into the folder the project's scripts go to
	const FString LooseFile = FPaths::Combine(FixtureDir(), TEXT("loose.json"));
	if (!TestTrue(TEXT("the loose script is written"), FFileHelper::SaveStringToFile(TEXT(R"JSON({"startNode":"0","nodes":{"0":{"type":"start","id":"0"}}})JSON"), *LooseFile))
		|| !TestNotNull(TEXT("the loose script is imported on its own"), UStoryFlowImporter::ImportScript(LooseFile, Under(TEXT("Data")))))
	{
		return false;
	}

	FStoryFlowReconcileReport Report;
	FBuild First;
	First.Script(TEXT("scripts/main.json"), IdA).Script(TEXT("scripts/side.json"), IdB);
	if (!TestNotNull(TEXT("the first sync imports the project"), Sync(*this, First, Report)))
	{
		return false;
	}
	FBuild Second;
	Second.Script(TEXT("scripts/main.json"), IdA).At(SecondExport);
	UStoryFlowProjectAsset* Project = Sync(*this, Second, Report);
	if (!TestNotNull(TEXT("the second sync imports the project"), Project))
	{
		return false;
	}
	TestFalse(TEXT("the deleted script is removed"), HasAnythingAt(Under(TEXT("Data/scripts/side"))));
	TestTrue(TEXT("the loose script stays"), HasAssetAt(Under(TEXT("Data/loose"))));
	TestFalse(TEXT("the record never lists it"), RecordsObject(Project, ObjectPathOf(Under(TEXT("Data/loose")))));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileSyncSharedFlattenedNameTest,
	"StoryFlow.Reconcile.Sync.SharedFlattenedName",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileSyncSharedFlattenedNameTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcileSyncTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	// images/bg.bmp and images_bg.bmp both flatten to Textures/images_bg
	FStoryFlowReconcileReport Report;
	FBuild First;
	First.Script(TEXT("scripts/main.json"), IdA).Image(TEXT("images/bg.bmp"), 40).Image(TEXT("images_bg.bmp"), 40);
	UStoryFlowProjectAsset* Project = Sync(*this, First, Report);
	const FString Shared = Under(TEXT("Textures/images_bg"));
	if (!TestNotNull(TEXT("the first sync imports the project"), Project) || !TestTrue(TEXT("the shared texture is imported"), HasAssetAt(Shared)))
	{
		return false;
	}

	// One of the two is deleted: the other still maps to the texture, so it stays
	FBuild Second;
	Second.Script(TEXT("scripts/main.json"), IdA).Image(TEXT("images_bg.bmp"), 40).At(SecondExport);
	Project = Sync(*this, Second, Report);
	if (!TestNotNull(TEXT("the second sync imports the project"), Project))
	{
		return false;
	}
	TestTrue(TEXT("the texture a current file maps to stays"), HasAssetAt(Shared));
	TestEqual(TEXT("nothing removed"), Report.Removed.Num(), 0);
	TestEqual(TEXT("nothing kept"), Report.Kept.Num(), 0);
	TestNull(TEXT("the record drops the deleted file"), FindEntry(Project, TEXT("images/bg.bmp")));
	const FStoryFlowOwnedEntry* Kept = FindEntry(Project, TEXT("images_bg.bmp"));
	TestTrue(TEXT("and keeps the current one at the texture"), Kept && Kept->Object == ObjectPathOf(Shared));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileSyncBlockedMoveTest,
	"StoryFlow.Reconcile.Sync.BlockedMove",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileSyncBlockedMoveTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcileSyncTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	FStoryFlowReconcileReport Report;
	FBuild First;
	First.Script(TEXT("scripts/main.json"), IdA).Character(Hero, TEXT("characters\\hero.sfc"));
	UStoryFlowProjectAsset* Project = Sync(*this, First, Report);
	if (!TestTrue(TEXT("the first sync imports the hero"), Project && Project->Characters.FindRef(TEXT("characters\\hero.sfc"))))
	{
		return false;
	}

	// A character asset of the user's own already sits where the hero's next path goes
	const FString Destination = Under(TEXT("Characters/characters_heroes_hero"));
	const TWeakObjectPtr<UStoryFlowCharacterAsset> Occupant = NewObject<UStoryFlowCharacterAsset>(CreatePackage(*Destination), TEXT("characters_heroes_hero"), RF_Public | RF_Standalone);
	Occupant->Name = TEXT("Mine");
	FAssetRegistryModule::AssetCreated(Occupant.Get());
	if (!TestTrue(TEXT("the user's asset is saved"), Save(Occupant.Get())))
	{
		return false;
	}

	FBuild Second;
	Second.Script(TEXT("scripts/main.json"), IdA).Character(Hero, TEXT("characters\\heroes\\hero.sfc")).At(SecondExport);
	Project = Sync(*this, Second, Report);
	if (!TestNotNull(TEXT("the second sync imports the project"), Project) || !TestTrue(TEXT("the user's asset still exists"), Occupant.IsValid()))
	{
		return false;
	}
	TestEqual(TEXT("nothing moved onto the occupied path"), Report.Moved.Num(), 0);
	TestTrue(TEXT("the hero is made at its path, in the asset there"), Project->Characters.FindRef(TEXT("characters\\heroes\\hero.sfc")) == Occupant.Get());
	TestEqual(TEXT("which now holds the hero"), Occupant->Name, FString(Hero));
	TestFalse(TEXT("the old asset, used by nothing, is removed"), HasAnythingAt(Under(TEXT("Characters/characters_hero"))));
	TestEqual(TEXT("one removal"), Report.Removed.Num(), 1);
	const FStoryFlowOwnedEntry* Recorded = FindEntry(Project, Hero);
	TestTrue(TEXT("the record holds the hero at its path"), Recorded && Recorded->Object == ObjectPathOf(Destination));
	TestEqual(TEXT("one entry for the hero"), CountEntries(Project, Hero), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileSyncNeverPromptTest,
	"StoryFlow.Reconcile.Sync.NeverPrompt",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileSyncNeverPromptTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcileSyncTestHelpers;
	CleanUp();
	UStoryFlowProjectAsset* Defaults = GetMutableDefault<UStoryFlowProjectAsset>();
	ON_SCOPE_EXIT
	{
		Defaults->ResolvedAssets.Remove(TEXT("reconcile test"));
		CleanUp();
	};

	FStoryFlowReconcileReport Report;
	FBuild First;
	First.Script(TEXT("scripts/main.json"), IdA).Character(Hero, TEXT("characters\\hero.sfc")).Character(Villain, TEXT("characters\\villain.sfc"));
	UStoryFlowProjectAsset* Project = Sync(*this, First, Report);
	const TWeakObjectPtr<UStoryFlowCharacterAsset> HeroAsset = Project ? Project->Characters.FindRef(TEXT("characters\\hero.sfc")) : nullptr;
	if (!TestTrue(TEXT("the first sync imports the hero"), HeroAsset.IsValid()))
	{
		return false;
	}

	// With revision control off the editor asks before deleting a read-only file: the villain, deleted, stays instead
	const FString VillainPackage = Under(TEXT("Characters/characters_villain"));
	FPlatformFileManager::Get().GetPlatformFile().SetReadOnly(*PackageFile(VillainPackage), true);
	FBuild Second;
	Second.Script(TEXT("scripts/main.json"), IdA).Character(Hero, TEXT("characters\\hero.sfc")).At(SecondExport);
	Project = Sync(*this, Second, Report);
	if (!TestNotNull(TEXT("the second sync imports the project"), Project))
	{
		return false;
	}
	TestTrue(TEXT("the read-only villain stays"), HasAssetAt(VillainPackage));
	TestTrue(TEXT("listed as kept because its file is read-only"),
		Report.Kept.Num() == 1 && Report.Kept[0].Contains(VillainPackage) && Report.Kept[0].Contains(TEXT("read-only")));
	TestNotNull(TEXT("and pending"), FindEntry(Project, Villain, /*bPending*/ true));

	// The editor asks before moving an asset a C++ class's defaults refer to: the hero, moved, stays where it is
	const FString HeroPackage = Under(TEXT("Characters/characters_hero"));
	Defaults->ResolvedAssets.Add(TEXT("reconcile test"), TSoftObjectPtr<UObject>(HeroAsset.Get()));
	FBuild Third;
	Third.Script(TEXT("scripts/main.json"), IdA).Character(Hero, TEXT("characters\\heroes\\hero.sfc")).At(ThirdExport);
	Project = Sync(*this, Third, Report);
	if (!TestNotNull(TEXT("the third sync imports the project"), Project) || !TestTrue(TEXT("the hero's old asset still exists"), HeroAsset.IsValid()))
	{
		return false;
	}
	TestEqual(TEXT("the hero's asset is not moved"), HeroAsset->GetOutermost()->GetName(), HeroPackage);
	TestEqual(TEXT("nothing moved"), Report.Moved.Num(), 0);
	TestTrue(TEXT("the hero gets an asset at its new path"), HasAssetAt(Under(TEXT("Characters/characters_heroes_hero"))));
	TestTrue(TEXT("the old one is listed as kept, naming the class"),
		AnyLineContains(Report.Kept, HeroPackage) && AnyLineContains(Report.Kept, TEXT("StoryFlowProjectAsset")));
	const FStoryFlowOwnedEntry* KeptCopy = FindEntry(Project, Hero, /*bPending*/ true);
	TestTrue(TEXT("pending at its asset"), KeptCopy && KeptCopy->Object == ObjectPathOf(HeroPackage));
	const FStoryFlowOwnedEntry* Live = FindEntry(Project, Hero);
	TestTrue(TEXT("the hero is recorded at its new asset"), Live && Live->Object == ObjectPathOf(Under(TEXT("Characters/characters_heroes_hero"))));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileSyncOldEditorBuildTest,
	"StoryFlow.Reconcile.Sync.OldEditorBuild",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileSyncOldEditorBuildTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcileSyncTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};
	StoryFlowResetOlderEditorNote();
	AddExpectedMessage(TEXT("A newer StoryFlow Editor enables cleanup"), ELogVerbosity::Display, EAutomationExpectedMessageFlags::Contains, 1);

	FStoryFlowReconcileReport Report;
	FBuild First;
	First.Script(TEXT("scripts/main.json"), IdA).Script(TEXT("scripts/side.json"), IdB);
	if (!TestNotNull(TEXT("a build that lists its contents syncs"), Sync(*this, First, Report)))
	{
		return false;
	}

	// Two syncs from an older StoryFlow Editor without side: nothing changes, and the note comes once
	FBuild Older;
	Older.bManifest = false;
	Older.Script(TEXT("scripts/main.json"), IdA).At(SecondExport);
	UStoryFlowProjectAsset* Project = nullptr;
	for (int32 Attempt = 0; Attempt < 2; ++Attempt)
	{
		Project = Sync(*this, Older, Report);
		if (!TestNotNull(TEXT("the older build imports"), Project))
		{
			return false;
		}
	}
	TestTrue(TEXT("side stays"), HasAssetAt(Under(TEXT("Data/scripts/side"))));
	TestTrue(TEXT("the reason says a newer StoryFlow Editor build is needed"), Report.NotReconciledReason.Contains(TEXT("newer StoryFlow Editor")));
	TestEqual(TEXT("nothing removed"), Report.Removed.Num(), 0);
	TestEqual(TEXT("the record is untouched"), Project->OwnedEntries.Num(), 2);
	TestEqual(TEXT("still project A's"), Project->SyncedProjectId, FString(ProjectA));
	TestEqual(TEXT("still dated from the first build"), Project->LastReconciledExport, FString(FirstExport));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
