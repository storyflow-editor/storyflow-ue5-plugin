// Copyright 2026 StoryFlow. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Import/StoryFlowImporter.h"
#include "Import/StoryFlowLeftovers.h"
#include "Import/StoryFlowReconcile.h"
#include "Data/StoryFlowCharacterAsset.h"
#include "Data/StoryFlowProjectAsset.h"
#include "Data/StoryFlowScriptAsset.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "Dom/JsonObject.h"
#include "EditorAssetLibrary.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "IAssetTools.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/RedirectCollector.h"
#include "Misc/ScopeExit.h"
#include "Misc/SecureHash.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

/**
 * Clean Up Leftovers, for the assets syncs left in the output folder before the ownership record. Most tests sync two
 * builds from an older StoryFlow Editor, which list no contents, so their syncs move and remove nothing, as the plugin did
 * before: what moved, was renamed or was deleted in between leaves its old asset behind. Then a build from a newer
 * StoryFlow Editor syncs, and adopts the project. The others make what an older layout or another project left. The
 * builds are written by hand under Saved/Temp, in the shape StoryFlow Editor exports, and synced into
 * /Game/StoryFlowLeftoversTests/StoryFlow. The user's own assets live beside it in /Game/StoryFlowLeftoversTests/User.
 *
 * Run via: Session Frontend > Automation > "StoryFlow.Reconcile.Leftovers", or
 *   UnrealEditor-Cmd.exe StoryFlow.uproject -ExecCmds="Automation RunTests StoryFlow.Reconcile.Leftovers" -TestExit="Automation Test Queue Empty" -unattended -nullrhi
 */

namespace StoryFlowLeftoversTestHelpers
{
	const TCHAR* const TestRoot = TEXT("/Game/StoryFlowLeftoversTests");
	/** The sync's output folder. */
	const TCHAR* const ContentRoot = TEXT("/Game/StoryFlowLeftoversTests/StoryFlow");
	/** Where the user keeps assets of their own. */
	const TCHAR* const UserRoot = TEXT("/Game/StoryFlowLeftoversTests/User");

	const TCHAR* const ProjectId = TEXT("3c7d1e5a-9b2f-4d8e-a6c1-0f4b8e2d6a91");
	/** Another StoryFlow Editor project, synced into the same output folder. */
	const TCHAR* const OtherProjectId = TEXT("8e4b2c6d-1f3a-4b5c-9d7e-2a6f0c8b4e13");

	/** Export times, oldest first. */
	const TCHAR* const FirstExport = TEXT("2026-11-17T09:00:00.000Z");
	const TCHAR* const SecondExport = TEXT("2026-11-18T10:30:00.000Z");
	const TCHAR* const ThirdExport = TEXT("2026-11-19T11:45:00.000Z");
	const TCHAR* const FourthExport = TEXT("2026-11-20T08:15:00.000Z");
	const TCHAR* const FifthExport = TEXT("2026-11-21T14:20:00.000Z");

	const TCHAR* const MainId = TEXT("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
	const TCHAR* const IntroId = TEXT("bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb");
	const TCHAR* const SideId = TEXT("cccccccccccccccccccccccccccccccc");

	const TCHAR* const Hero = TEXT("da_hero0001");
	const TCHAR* const Villain = TEXT("da_villain02");
	const TCHAR* const Henchman = TEXT("da_hench0003");
	/** The villain's name, keyed on the villain. The henchman inherits it, so its name's key names the villain too. */
	const TCHAR* const VillainName = TEXT("da_villain02.cf_name");

	FString FixtureDir()
	{
		return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Temp/StoryFlowLeftoversFixture"));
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

	/** What the syncs of SyncWithLeftovers leave, by package: each old asset, and what is current. */
	const FString OldIntro = Under(TEXT("Data/scripts/intro"));
	const FString NewIntro = Under(TEXT("Data/act1/intro"));
	const FString Side = Under(TEXT("Data/old/side"));
	const FString Main = Under(TEXT("Data/scripts/main"));
	const FString OldHero = Under(TEXT("Characters/characters_hero"));
	const FString NewHero = Under(TEXT("Characters/characters_heroes_hero"));
	const FString OldHenchman = Under(TEXT("Characters/characters_henchman"));
	const FString NewHenchman = Under(TEXT("Characters/characters_henchmen_henchman"));
	const FString VillainPackage = Under(TEXT("Characters/characters_villain"));
	const FString OldTheme = Under(TEXT("Audio/audio_theme"));
	const FString NewTheme = Under(TEXT("Audio/audio_theme2"));

	FString PackageFile(const FString& PackageName)
	{
		return FPaths::ConvertRelativePathToFull(FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension()));
	}

	FString DiskFolder(const FString& PackagePath)
	{
		return FPaths::ConvertRelativePathToFull(FPackageName::LongPackageNameToFilename(PackagePath + TEXT("/")));
	}

	/** A tenth of a second of mono 16-bit silence at 22050 Hz, as a WAV. */
	bool WriteWav(const FString& Path)
	{
		const auto Little = [](TArray<uint8>& Bytes, uint32 Value, int32 Size)
		{
			for (int32 Byte = 0; Byte < Size; ++Byte)
			{
				Bytes.Add(static_cast<uint8>(Value >> (8 * Byte)));
			}
		};
		const uint32 DataBytes = 2205 * 2;
		TArray<uint8> Bytes;
		Bytes.Append(reinterpret_cast<const uint8*>("RIFF"), 4);
		Little(Bytes, 36 + DataBytes, 4);
		Bytes.Append(reinterpret_cast<const uint8*>("WAVEfmt "), 8);
		Little(Bytes, 16, 4);        // format chunk size
		Little(Bytes, 1, 2);         // PCM
		Little(Bytes, 1, 2);         // one channel
		Little(Bytes, 22050, 4);     // samples a second
		Little(Bytes, 22050 * 2, 4); // bytes a second
		Little(Bytes, 2, 2);         // bytes a sample
		Little(Bytes, 16, 2);        // bits a sample
		Bytes.Append(reinterpret_cast<const uint8*>("data"), 4);
		Little(Bytes, DataBytes, 4);
		Bytes.AddZeroed(DataBytes);
		return FFileHelper::SaveArrayToFile(Bytes, *Path);
	}

	bool WriteJson(const TSharedRef<FJsonObject>& Json, const FString& File)
	{
		FString Text;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text);
		return FJsonSerializer::Serialize(Json, Writer) && FFileHelper::SaveStringToFile(Text, *File);
	}

	/** The id an export gives a media file in an asset registry. */
	FString MediaId(const FString& Path)
	{
		return TEXT("asset_") + Path.Replace(TEXT("/"), TEXT("_")).Replace(TEXT("."), TEXT("_"));
	}

	/** A build as StoryFlow Editor exports it. The global variables use each sound. */
	struct FBuild
	{
		/** False: a build from a StoryFlow Editor older than the ownership record, with no project id and no contents. */
		bool bManifest = true;
		/** The project id the build names. */
		FString ExportingProject = ProjectId;
		FString Modified = FirstExport;
		/** Build path, id and the ids of the nodes besides the start node "0". */
		TArray<TTuple<FString, FString, TArray<FString>>> Scripts;
		/** Id, record key. */
		TArray<TPair<FString, FString>> Characters;
		/** A character's name key, by id, when it is not the character's own. */
		TMap<FString, FString> Names;
		TArray<FString> Sounds;

		FBuild& Script(const FString& Path, const FString& Id, const TArray<FString>& Nodes = {})
		{
			Scripts.Emplace(Path, Id, Nodes);
			return *this;
		}

		FBuild& Character(const FString& Id, const FString& Key)
		{
			Characters.Emplace(Id, Key);
			return *this;
		}

		FBuild& Named(const FString& Id, const FString& NameKey)
		{
			Names.Add(Id, NameKey);
			return *this;
		}

		FBuild& Sound(const FString& Path)
		{
			Sounds.Add(Path);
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
			Metadata->SetStringField(TEXT("title"), TEXT("Leftovers Fixture"));
			Metadata->SetStringField(TEXT("created"), FirstExport);
			Metadata->SetStringField(TEXT("modified"), Modified);
			Project->SetObjectField(TEXT("metadata"), Metadata);
			if (Scripts.Num() > 0)
			{
				Project->SetStringField(TEXT("startupScript"), Scripts[0].Get<0>());
			}
			if (bManifest)
			{
				Project->SetStringField(TEXT("projectId"), ExportingProject);
				Project->SetBoolField(TEXT("dataOnly"), false);
				TArray<TSharedPtr<FJsonValue>> ScriptList;
				for (const TTuple<FString, FString, TArray<FString>>& Script : Scripts)
				{
					const TSharedRef<FJsonObject> Listed = MakeShared<FJsonObject>();
					Listed->SetStringField(TEXT("path"), Script.Get<0>());
					Listed->SetStringField(TEXT("id"), Script.Get<1>());
					ScriptList.Add(MakeShared<FJsonValueObject>(Listed));
				}
				TArray<TSharedPtr<FJsonValue>> MediaList;
				for (const FString& Path : Sounds)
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

			for (const TTuple<FString, FString, TArray<FString>>& Script : Scripts)
			{
				const TSharedRef<FJsonObject> Nodes = MakeShared<FJsonObject>();
				const auto AddNode = [&Nodes](const FString& Id, const TCHAR* Type)
				{
					const TSharedRef<FJsonObject> Node = MakeShared<FJsonObject>();
					Node->SetStringField(TEXT("type"), Type);
					Node->SetStringField(TEXT("id"), Id);
					Nodes->SetObjectField(Id, Node);
				};
				AddNode(TEXT("0"), TEXT("start"));
				for (const FString& Id : Script.Get<2>())
				{
					AddNode(Id, TEXT("end"));
				}
				const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
				if (bManifest)
				{
					Json->SetStringField(TEXT("id"), Script.Get<1>());
				}
				Json->SetStringField(TEXT("startNode"), TEXT("0"));
				Json->SetObjectField(TEXT("nodes"), Nodes);
				if (!WriteJson(Json, FPaths::Combine(Dir, Script.Get<0>())))
				{
					return false;
				}
			}

			const TSharedRef<FJsonObject> Records = MakeShared<FJsonObject>();
			const TSharedRef<FJsonObject> IndexEntries = MakeShared<FJsonObject>();
			for (const TPair<FString, FString>& Character : Characters)
			{
				const TSharedRef<FJsonObject> Record = MakeShared<FJsonObject>();
				// StoryFlow Editor keys a character's name on the character that declares it
				const FString* NameKey = Names.Find(Character.Key);
				Record->SetStringField(TEXT("name"), NameKey ? *NameKey : Character.Key + TEXT(".cf_name"));
				Records->SetObjectField(Character.Value, Record);
				IndexEntries->SetStringField(Character.Key, Character.Value);
			}
			const TSharedRef<FJsonObject> CharactersJson = MakeShared<FJsonObject>();
			CharactersJson->SetObjectField(TEXT("characters"), Records);
			const TSharedRef<FJsonObject> Index = MakeShared<FJsonObject>();
			Index->SetStringField(TEXT("schemaVersion"), TEXT("1"));
			Index->SetObjectField(TEXT("characters"), IndexEntries);

			const TSharedRef<FJsonObject> Registry = MakeShared<FJsonObject>();
			for (const FString& Path : Sounds)
			{
				const FString Id = MediaId(Path);
				const TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
				Entry->SetStringField(TEXT("id"), Id);
				Entry->SetStringField(TEXT("type"), TEXT("audio"));
				Entry->SetStringField(TEXT("path"), Path);
				Registry->SetObjectField(Id, Entry);
				if (!WriteWav(FPaths::Combine(Dir, Path)))
				{
					return false;
				}
			}
			const TSharedRef<FJsonObject> Globals = MakeShared<FJsonObject>();
			Globals->SetObjectField(TEXT("variables"), MakeShared<FJsonObject>());
			Globals->SetObjectField(TEXT("assets"), Registry);
			const TSharedRef<FJsonObject> DataAssets = MakeShared<FJsonObject>();
			DataAssets->SetObjectField(TEXT("dataAssets"), MakeShared<FJsonObject>());

			return WriteJson(CharactersJson, FPaths::Combine(Dir, TEXT("characters.json")))
				&& WriteJson(Index, FPaths::Combine(Dir, TEXT("character-index.json")))
				&& WriteJson(DataAssets, FPaths::Combine(Dir, TEXT("data-assets.json")))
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

	bool FolderExists(const FString& PackagePath)
	{
		return IAssetRegistry::GetChecked().PathExists(PackagePath) || IFileManager::Get().DirectoryExists(*DiskFolder(PackagePath));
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

	TArray<FName> ReferencersOf(const FString& PackageName)
	{
		TArray<FName> Referencers;
		IAssetRegistry::GetChecked().GetReferencers(FName(*PackageName), Referencers);
		return Referencers;
	}

	/** An asset of the user's own, saved, that holds Held: a project asset of their own naming it. */
	UStoryFlowProjectAsset* SaveUserAssetHolding(UObject* Held, const TCHAR* Name)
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

	const FStoryFlowLeftover* FindLeftover(const TArray<FStoryFlowLeftover>& Leftovers, const FString& PackageName)
	{
		return Leftovers.FindByPredicate([&PackageName](const FStoryFlowLeftover& Leftover) { return Leftover.Asset.PackageName == FName(*PackageName); });
	}

	bool AnyLineContains(const TArray<FString>& Lines, const FString& Text)
	{
		return Lines.ContainsByPredicate([&Text](const FString& Line) { return Line.Contains(Text); });
	}

	/** The project as SyncWithLeftovers leaves it: the build of a newer StoryFlow Editor, export time still to set. */
	FBuild CurrentBuild()
	{
		FBuild Build;
		Build.Script(TEXT("scripts/main.json"), MainId, { TEXT("n_main") })
			.Script(TEXT("act1/intro.json"), IntroId, { TEXT("n_intro") })
			.Character(Hero, TEXT("characters\\heroes\\hero.sfc"))
			.Character(Villain, TEXT("characters\\villain.sfc"))
			.Character(Henchman, TEXT("characters\\henchmen\\henchman.sfc")).Named(Henchman, VillainName)
			.Sound(TEXT("audio/theme2.wav"));
		return Build;
	}

	/** The line Live Sync logs for 5 leftovers, naming the command. */
	const TCHAR* const FiveLeftoversNote = TEXT("5 assets in the output folder are tracked by no sync: earlier syncs left them or they were imported on their own. To review them, choose Clean Up Leftovers");

	/**
	 * Sync a project as a writer did before and after updating StoryFlow Editor: two builds from the older one, then one
	 * from the newer one, which adopts the project. Between the older two, intro moves to act1, side is deleted, the hero
	 * moves to heroes, the henchman to henchmen and the theme is renamed theme2, so each leaves its old asset behind.
	 * BetweenOlderSyncs runs on the project after the first sync, as the user works with it.
	 */
	UStoryFlowProjectAsset* SyncWithLeftovers(FAutomationTestBase& Test, FStoryFlowReconcileReport& OutReport, TFunction<bool(UStoryFlowProjectAsset&)> BetweenOlderSyncs = nullptr)
	{
		FBuild Older;
		Older.bManifest = false;
		Older.Script(TEXT("scripts/main.json"), MainId, { TEXT("n_main") })
			.Script(TEXT("scripts/intro.json"), IntroId, { TEXT("n_intro") })
			.Script(TEXT("old/side.json"), SideId)
			.Character(Hero, TEXT("characters\\hero.sfc"))
			.Character(Villain, TEXT("characters\\villain.sfc"))
			.Character(Henchman, TEXT("characters\\henchman.sfc")).Named(Henchman, VillainName)
			.Sound(TEXT("audio/theme.wav"));
		UStoryFlowProjectAsset* Project = Sync(Test, Older, OutReport);
		if (!Test.TestNotNull(TEXT("the first older build syncs"), Project))
		{
			return nullptr;
		}
		// The registry reads the project's file, which names every asset of this build, as it does during a session
		Rescan(Project);
		if (BetweenOlderSyncs && !BetweenOlderSyncs(*Project))
		{
			return nullptr;
		}

		FBuild Moved = CurrentBuild();
		Moved.bManifest = false;
		if (!Test.TestNotNull(TEXT("the second older build syncs"), Sync(Test, Moved.At(SecondExport), OutReport)))
		{
			return nullptr;
		}

		FBuild Newer = CurrentBuild();
		Project = Sync(Test, Newer.At(ThirdExport), OutReport);
		Test.TestNotNull(TEXT("the newer build syncs"), Project);
		return Project;
	}

	/** The object path of the leftover at PackageName in Leftovers, or empty. */
	FString LeftoverObject(const TArray<FStoryFlowLeftover>& Leftovers, const FString& PackageName)
	{
		const FStoryFlowLeftover* Leftover = FindLeftover(Leftovers, PackageName);
		return Leftover ? Leftover->Asset.GetSoftObjectPath().ToString() : FString();
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowLeftoversFindByClassAndPathTest,
	"StoryFlow.Reconcile.Leftovers.FindByClassAndPath",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowLeftoversFindByClassAndPathTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowLeftoversTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	FStoryFlowReconcileReport Report;
	UStoryFlowProjectAsset* Project = SyncWithLeftovers(*this, Report);
	UStoryFlowCharacterAsset* VillainAsset = Project ? Project->Characters.FindRef(TEXT("characters\\villain.sfc")) : nullptr;
	if (!TestNotNull(TEXT("the villain is imported"), VillainAsset) || !TestNotNull(TEXT("an asset of the user's holds the villain"), SaveUserAssetHolding(VillainAsset, TEXT("UserVillain"))))
	{
		return false;
	}

	// The villain is deleted while the user's asset holds it: the record keeps it pending, and the project's maps drop it
	AddExpectedMessage(FString::Printf(TEXT("Kept %s: it was deleted in StoryFlow Editor"), *VillainPackage), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	FBuild Fourth;
	Fourth.Script(TEXT("scripts/main.json"), MainId, { TEXT("n_main") })
		.Script(TEXT("act1/intro.json"), IntroId, { TEXT("n_intro") })
		.Character(Hero, TEXT("characters\\heroes\\hero.sfc"))
		.Character(Henchman, TEXT("characters\\henchmen\\henchman.sfc")).Named(Henchman, VillainName)
		.Sound(TEXT("audio/theme2.wav"))
		.At(FourthExport);
	Project = Sync(*this, Fourth, Report);
	if (!TestNotNull(TEXT("the villain's deletion syncs"), Project))
	{
		return false;
	}
	TestTrue(TEXT("the record keeps the villain, pending"), Project->OwnedEntries.ContainsByPredicate([](const FStoryFlowOwnedEntry& Entry) { return Entry.Identity == Villain && Entry.bPending; }));
	TestFalse(TEXT("and the project's maps no longer hold it"), Project->Characters.Contains(TEXT("characters\\villain.sfc")));

	// A StoryFlow Editor class in the Lipsync folder and in another folder under the output folder, where the user may
	// have put it or an earlier version of the import did
	UStoryFlowCharacterAsset* Ghost = NewObject<UStoryFlowCharacterAsset>(CreatePackage(*Under(TEXT("Lipsync/LS_Ghost"))), TEXT("LS_Ghost"), RF_Public | RF_Standalone);
	FAssetRegistryModule::AssetCreated(Ghost);
	UStoryFlowCharacterAsset* Mine = NewObject<UStoryFlowCharacterAsset>(CreatePackage(*Under(TEXT("Mine/MyHero"))), TEXT("MyHero"), RF_Public | RF_Standalone);
	FAssetRegistryModule::AssetCreated(Mine);
	// And a sound of the user's in the sync's own Audio folder, imported from a file outside any build folder
	const FString MineFile = FPaths::Combine(FixtureDir(), TEXT("elsewhere/mine.wav"));
	IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
	if (!TestTrue(TEXT("the ghost is saved"), Save(Ghost)) || !TestTrue(TEXT("the user's character is saved"), Save(Mine))
		|| !TestTrue(TEXT("the user's sound file is written"), WriteWav(MineFile))
		|| !TestEqual(TEXT("the user imports a sound into the Audio folder"), AssetTools.ImportAssets({ MineFile }, Under(TEXT("Audio")), nullptr, false).Num(), 1))
	{
		return false;
	}
	const FString MineSound = Under(TEXT("Audio/mine"));
	if (!TestTrue(TEXT("the user's sound is in the Audio folder"), HasAssetAt(MineSound)))
	{
		return false;
	}

	const TArray<FStoryFlowLeftover> Leftovers = StoryFlowFindLeftovers(ContentRoot, *Project);
	const TArray<TPair<FString, EStoryFlowOwnedKind>> Expected = {
		{ OldIntro, EStoryFlowOwnedKind::Script },
		{ Side, EStoryFlowOwnedKind::Script },
		{ OldHero, EStoryFlowOwnedKind::Character },
		{ OldHenchman, EStoryFlowOwnedKind::Character },
		{ OldTheme, EStoryFlowOwnedKind::Media },
		{ Under(TEXT("Mine/MyHero")), EStoryFlowOwnedKind::Character } };
	TestEqual(TEXT("one leftover for each old asset and the character elsewhere in the output folder"), Leftovers.Num(), Expected.Num());
	for (const TPair<FString, EStoryFlowOwnedKind>& Old : Expected)
	{
		const FStoryFlowLeftover* Leftover = FindLeftover(Leftovers, Old.Key);
		if (TestNotNull(*FString::Printf(TEXT("%s is a leftover"), *Old.Key), Leftover))
		{
			TestTrue(*FString::Printf(TEXT("%s is of its kind"), *Old.Key), Leftover->Kind == Old.Value);
			TestTrue(*FString::Printf(TEXT("%s is not paired yet"), *Old.Key), Leftover->PairedWith.IsEmpty());
		}
	}
	for (const FString& Current : { Main, NewIntro, NewHero, NewHenchman, NewTheme })
	{
		TestNull(*FString::Printf(TEXT("the current %s is not a leftover"), *Current), FindLeftover(Leftovers, Current));
	}
	TestNull(TEXT("SF_Project is not a leftover"), FindLeftover(Leftovers, Under(TEXT("SF_Project"))));
	TestNull(TEXT("the record's pending villain is not a leftover"), FindLeftover(Leftovers, VillainPackage));
	TestNull(TEXT("nothing in the Lipsync folder is a leftover"), FindLeftover(Leftovers, Under(TEXT("Lipsync/LS_Ghost"))));
	TestNull(TEXT("a sound the user imported from elsewhere is not a leftover"), FindLeftover(Leftovers, MineSound));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowLeftoversPairScriptTest,
	"StoryFlow.Reconcile.Leftovers.PairScript",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowLeftoversPairScriptTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowLeftoversTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	FStoryFlowReconcileReport Report;
	UStoryFlowProjectAsset* Project = SyncWithLeftovers(*this, Report);
	if (!Project)
	{
		return false;
	}
	// The registry has not read the project's file since the first sync, which named the old intro
	TestTrue(TEXT("the registry still counts the project as a user of the old intro"), ReferencersOf(OldIntro).Contains(Project->GetOutermost()->GetFName()));

	TArray<FStoryFlowLeftover> Leftovers = StoryFlowFindLeftovers(ContentRoot, *Project);
	StoryFlowPairLeftovers(Leftovers, *Project);
	const FStoryFlowLeftover* Intro = FindLeftover(Leftovers, OldIntro);
	if (TestNotNull(TEXT("the old intro is a leftover"), Intro))
	{
		TestEqual(TEXT("paired with the intro now, by the node id they share"), Intro->PairedWith, NewIntro);
		TestEqual(TEXT("nothing uses it: the project the last sync saved names it no longer"), Intro->UsedBy.Num(), 0);
	}
	const FStoryFlowLeftover* Deleted = FindLeftover(Leftovers, Side);
	if (TestNotNull(TEXT("the deleted side is a leftover"), Deleted))
	{
		TestTrue(TEXT("it shares only the start node's id with any script, so it has no pair"), Deleted->PairedWith.IsEmpty());
	}
	const FStoryFlowLeftover* Theme = FindLeftover(Leftovers, OldTheme);
	if (TestNotNull(TEXT("the old theme is a leftover"), Theme))
	{
		TestTrue(TEXT("media are not paired"), Theme->PairedWith.IsEmpty());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowLeftoversPairCharacterTest,
	"StoryFlow.Reconcile.Leftovers.PairCharacter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowLeftoversPairCharacterTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowLeftoversTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	FStoryFlowReconcileReport Report;
	UStoryFlowProjectAsset* Project = SyncWithLeftovers(*this, Report);
	if (!Project)
	{
		return false;
	}
	TArray<FStoryFlowLeftover> Leftovers = StoryFlowFindLeftovers(ContentRoot, *Project);
	StoryFlowPairLeftovers(Leftovers, *Project);
	const FStoryFlowLeftover* OldHeroLeftover = FindLeftover(Leftovers, OldHero);
	if (TestNotNull(TEXT("the old hero is a leftover"), OldHeroLeftover))
	{
		TestEqual(TEXT("paired with the hero now, by the da_ id its name names"), OldHeroLeftover->PairedWith, NewHero);
	}
	// Its name's key names the villain, whose name the henchman now inherits as well
	const FStoryFlowLeftover* OldHenchmanLeftover = FindLeftover(Leftovers, OldHenchman);
	if (TestNotNull(TEXT("the old henchman is a leftover"), OldHenchmanLeftover))
	{
		TestTrue(TEXT("an inherited name pairs it with nothing"), OldHenchmanLeftover->PairedWith.IsEmpty());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowLeftoversRemoveUnusedTest,
	"StoryFlow.Reconcile.Leftovers.RemoveUnused",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowLeftoversRemoveUnusedTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowLeftoversTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	FStoryFlowReconcileReport Report;
	UStoryFlowProjectAsset* Project = SyncWithLeftovers(*this, Report);
	if (!Project)
	{
		return false;
	}
	// Until the registry reads the project's file again, it takes the project for a user of side
	TestTrue(TEXT("the registry still counts the project as a user of side"), ReferencersOf(Side).Contains(Project->GetOutermost()->GetFName()));
	const int32 RecordedBefore = Project->OwnedEntries.Num();

	TArray<FStoryFlowLeftover> Leftovers = StoryFlowFindLeftovers(ContentRoot, *Project);
	StoryFlowPairLeftovers(Leftovers, *Project);
	TestEqual(TEXT("five leftovers"), Leftovers.Num(), 5);
	Report = StoryFlowCleanUpLeftovers(Leftovers);

	// A sound, as deleting a texture trips an engine ensure in a headless editor without a renderer (-nullrhi)
	for (const FString& Old : { OldIntro, Side, OldHero, OldHenchman, OldTheme })
	{
		TestFalse(*FString::Printf(TEXT("%s is removed"), *Old), HasAnythingAt(Old));
	}
	TestEqual(TEXT("five removals"), Report.Removed.Num(), 5);
	TestEqual(TEXT("nothing kept"), Report.Kept.Num(), 0);
	TestTrue(TEXT("each says nothing uses it"), Report.Removed.FilterByPredicate([](const FString& Line) { return Line.Contains(TEXT("nothing uses it")); }).Num() == 5);
	TestTrue(TEXT("naming the old intro, paired but unused"), AnyLineContains(Report.Removed, OldIntro));
	for (const FString& Current : { Main, NewIntro, NewHero, VillainPackage, NewHenchman, NewTheme })
	{
		TestTrue(*FString::Printf(TEXT("the current %s stays"), *Current), HasAssetAt(Current));
	}
	TestFalse(TEXT("the folder side emptied is pruned"), FolderExists(Under(TEXT("Data/old"))));
	TestTrue(TEXT("the folder main is in stays"), FolderExists(Under(TEXT("Data/scripts"))));
	TestEqual(TEXT("the record is untouched"), Project->OwnedEntries.Num(), RecordedBefore);
	TestEqual(TEXT("no leftover is left"), StoryFlowFindLeftovers(ContentRoot, *Project).Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowLeftoversConsolidateUsedTest,
	"StoryFlow.Reconcile.Leftovers.ConsolidateUsed",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowLeftoversConsolidateUsedTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowLeftoversTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	// Before the hero moves and the theme is renamed, assets of the user's hold the old ones
	TWeakObjectPtr<UStoryFlowProjectAsset> UserHero;
	TWeakObjectPtr<UStoryFlowProjectAsset> UserTheme;
	FStoryFlowReconcileReport Report;
	UStoryFlowProjectAsset* Project = SyncWithLeftovers(*this, Report, [this, &UserHero, &UserTheme](UStoryFlowProjectAsset& First)
	{
		UStoryFlowCharacterAsset* HeroAsset = First.Characters.FindRef(TEXT("characters\\hero.sfc"));
		UObject* ThemeAsset = First.ResolvedAssets.FindRef(MediaId(TEXT("audio/theme.wav"))).Get();
		UserHero = HeroAsset ? SaveUserAssetHolding(HeroAsset, TEXT("UserHero")) : nullptr;
		UserTheme = ThemeAsset ? SaveUserAssetHolding(ThemeAsset, TEXT("UserTheme")) : nullptr;
		return TestTrue(TEXT("assets of the user's hold the hero and the theme"), UserHero.IsValid() && UserTheme.IsValid());
	});
	if (!Project)
	{
		return false;
	}
	UStoryFlowCharacterAsset* CurrentHero = Project->Characters.FindRef(TEXT("characters\\heroes\\hero.sfc"));
	if (!TestNotNull(TEXT("the hero is at its new key"), CurrentHero))
	{
		return false;
	}
	const FString UserHeroPackage = UserHero->GetOutermost()->GetName();
	const FString UserThemePackage = UserTheme->GetOutermost()->GetName();

	TArray<FStoryFlowLeftover> Leftovers = StoryFlowFindLeftovers(ContentRoot, *Project);
	StoryFlowPairLeftovers(Leftovers, *Project);
	const FStoryFlowLeftover* OldHeroLeftover = FindLeftover(Leftovers, OldHero);
	if (!TestNotNull(TEXT("the old hero is a leftover"), OldHeroLeftover))
	{
		return false;
	}
	TestTrue(TEXT("the user's asset uses the old hero"), OldHeroLeftover->UsedBy.Contains(FName(*UserHeroPackage)));
	TestEqual(TEXT("its pair is the hero now"), OldHeroLeftover->PairedWith, NewHero);

	// The theme has no pair, so it stays while the user's asset holds it
	AddExpectedMessage(FString::Printf(TEXT("Kept %s: no sync tracks it, but %s still uses it"), *OldTheme, *UserThemePackage),
		ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	Report = StoryFlowCleanUpLeftovers(Leftovers);

	TestFalse(TEXT("the old hero is gone"), HasAssetAt(OldHero));
	if (TestTrue(TEXT("the user's asset is still there"), UserHero.IsValid()))
	{
		TestTrue(TEXT("and holds the hero now"), UserHero->Characters.FindRef(TEXT("held")) == CurrentHero);
	}
	TestTrue(TEXT("its file names the hero now, as the registry reads it"), ReferencersOf(NewHero).Contains(FName(*UserHeroPackage)));
	TestEqual(TEXT("a soft path to the old hero leads to the hero now"),
		GRedirectCollector.GetAssetPathRedirection(FSoftObjectPath(OldHero + TEXT(".") + FPackageName::GetShortName(OldHero))).ToString(), FSoftObjectPath(CurrentHero).ToString());
	TestTrue(TEXT("listed as removed, naming its pair"), AnyLineContains(Report.Removed, FString::Printf(TEXT("Removed %s: no sync tracks it, and what used it now uses %s."), *OldHero, *NewHero)));

	TestTrue(TEXT("the old theme stays"), HasAssetAt(OldTheme));
	TestTrue(TEXT("listed as kept, naming what uses it"), AnyLineContains(Report.Kept, UserThemePackage));
	TestEqual(TEXT("the theme is the one kept"), Report.Kept.Num(), 1);
	TestEqual(TEXT("the others are removed"), Report.Removed.Num(), 4);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowLeftoversKeepWhenReferencesCantMoveTest,
	"StoryFlow.Reconcile.Leftovers.KeepWhenReferencesCantMove",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowLeftoversKeepWhenReferencesCantMoveTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowLeftoversTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	TWeakObjectPtr<UStoryFlowProjectAsset> UserHero;
	FStoryFlowReconcileReport Report;
	UStoryFlowProjectAsset* Project = SyncWithLeftovers(*this, Report, [this, &UserHero](UStoryFlowProjectAsset& First)
	{
		UStoryFlowCharacterAsset* HeroAsset = First.Characters.FindRef(TEXT("characters\\hero.sfc"));
		UserHero = HeroAsset ? SaveUserAssetHolding(HeroAsset, TEXT("UserHero")) : nullptr;
		return TestTrue(TEXT("an asset of the user's holds the hero"), UserHero.IsValid());
	});
	if (!Project)
	{
		return false;
	}
	const FString UserHeroPackage = UserHero->GetOutermost()->GetName();
	TWeakObjectPtr<UStoryFlowCharacterAsset> OldHeroAsset = Cast<UStoryFlowCharacterAsset>(UserHero->Characters.FindRef(TEXT("held")));

	// With revision control off, saving a read-only file would fail, and the editor would ask about it
	FPlatformFileManager::Get().GetPlatformFile().SetReadOnly(*PackageFile(UserHeroPackage), true);
	TArray<FStoryFlowLeftover> Leftovers = StoryFlowFindLeftovers(ContentRoot, *Project);
	StoryFlowPairLeftovers(Leftovers, *Project);
	const FStoryFlowLeftover* OldHeroLeftover = FindLeftover(Leftovers, OldHero);
	if (!TestNotNull(TEXT("the old hero is a leftover"), OldHeroLeftover) || !TestEqual(TEXT("paired with the hero now"), OldHeroLeftover->PairedWith, NewHero))
	{
		return false;
	}
	AddExpectedMessage(FString::Printf(TEXT("Kept %s: no sync tracks it, but %s still uses it, and its references can't move to %s because"), *OldHero, *UserHeroPackage, *NewHero),
		ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	Report = StoryFlowCleanUpLeftovers({ *OldHeroLeftover });

	TestTrue(TEXT("the old hero stays"), HasAssetAt(OldHero));
	if (TestTrue(TEXT("the user's asset is still there"), UserHero.IsValid()))
	{
		TestTrue(TEXT("and still holds the old hero"), OldHeroAsset.IsValid() && UserHero->Characters.FindRef(TEXT("held")) == OldHeroAsset.Get());
	}
	if (TestEqual(TEXT("one kept"), Report.Kept.Num(), 1))
	{
		TestTrue(TEXT("saying the user's file is read-only"), Report.Kept[0].Contains(TEXT("read-only")));
	}
	TestEqual(TEXT("nothing removed"), Report.Removed.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowLeftoversSyncCountsThemTest,
	"StoryFlow.Reconcile.Leftovers.SyncCountsThem",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowLeftoversSyncCountsThemTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowLeftoversTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	// Only the sync of the newer build reconciles, so only it counts them and names the command, once
	AddExpectedMessage(FiveLeftoversNote, ELogVerbosity::Display, EAutomationExpectedMessageFlags::Contains, 1);
	FStoryFlowReconcileReport Report;
	UStoryFlowProjectAsset* Project = SyncWithLeftovers(*this, Report);
	if (!Project)
	{
		return false;
	}
	TestTrue(TEXT("the sync reconciled"), Report.NotReconciledReason.IsEmpty());
	TestEqual(TEXT("it counts the leftovers"), Report.Leftovers, 5);
	TestTrue(TEXT("its summary names the command and where it is"),
		Report.Summary().Contains(TEXT("5 assets in the output folder are tracked by no sync: earlier syncs left them or they were imported on their own. To review them, choose Clean Up Leftovers... in the menu beside the Sync or Connect button on the toolbar.")));

	TArray<FStoryFlowLeftover> Leftovers = StoryFlowFindLeftovers(ContentRoot, *Project);
	StoryFlowPairLeftovers(Leftovers, *Project);
	TestEqual(TEXT("all five are cleaned up"), StoryFlowCleanUpLeftovers(Leftovers).Removed.Num(), 5);

	FBuild Again = CurrentBuild();
	if (!TestNotNull(TEXT("the next sync imports the project"), Sync(*this, Again.At(FourthExport), Report)))
	{
		return false;
	}
	TestEqual(TEXT("the next sync counts none"), Report.Leftovers, 0);
	TestFalse(TEXT("and its summary says nothing of them"), Report.Summary().Contains(TEXT("Clean Up Leftovers")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowLeftoversFindUnderOldLayoutTest,
	"StoryFlow.Reconcile.Leftovers.FindUnderOldLayout",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowLeftoversFindUnderOldLayoutTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowLeftoversTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	FStoryFlowReconcileReport Report;
	FBuild Current;
	Current.Script(TEXT("scripts/main.json"), MainId, { TEXT("n_main") });
	UStoryFlowProjectAsset* Project = Sync(*this, Current, Report);
	if (!TestNotNull(TEXT("the project syncs"), Project))
	{
		return false;
	}

	// Before 1.0.5 the import put scripts in Scripts and media in Media, a medium named after its path in the build with
	// its hyphens dropped: audio/old-tune.wav became Media/audio_oldtune
	const FString OldScriptFile = FPaths::Combine(FixtureDir(), TEXT("old/intro.json"));
	const FString OldSoundFile = FPaths::Combine(BuildDir(), TEXT("audio/old-tune.wav"));
	if (!TestTrue(TEXT("the old script is written"), FFileHelper::SaveStringToFile(TEXT(R"JSON({"startNode":"0","nodes":{"0":{"type":"start","id":"0"}}})JSON"), *OldScriptFile))
		|| !TestNotNull(TEXT("a script is made in the old Scripts folder"), UStoryFlowImporter::ImportScript(OldScriptFile, Under(TEXT("Scripts"))))
		|| !TestTrue(TEXT("the old sound is written in the build"), WriteWav(OldSoundFile)))
	{
		return false;
	}
	IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
	const TArray<UObject*> Imported = AssetTools.ImportAssets({ OldSoundFile }, Under(TEXT("Media")), nullptr, false);
	const FString OldSound = Under(TEXT("Media/audio_oldtune"));
	if (!TestEqual(TEXT("a sound is imported into the old Media folder"), Imported.Num(), 1)
		|| !TestTrue(TEXT("and named as that import named it"), UEditorAssetLibrary::RenameAsset(Imported[0]->GetOutermost()->GetName(), OldSound)))
	{
		return false;
	}

	// Another project synced into a folder inside this one, with a script of its own
	UStoryFlowProjectAsset* Inner = NewObject<UStoryFlowProjectAsset>(CreatePackage(*Under(TEXT("Chapter2/SF_Project"))), TEXT("SF_Project"), RF_Public | RF_Standalone);
	FAssetRegistryModule::AssetCreated(Inner);
	UStoryFlowScriptAsset* InnerScript = NewObject<UStoryFlowScriptAsset>(CreatePackage(*Under(TEXT("Chapter2/Data/inner"))), TEXT("inner"), RF_Public | RF_Standalone);
	FAssetRegistryModule::AssetCreated(InnerScript);
	if (!TestTrue(TEXT("the other project is saved"), Save(Inner)) || !TestTrue(TEXT("its script is saved"), Save(InnerScript)))
	{
		return false;
	}

	const TArray<FStoryFlowLeftover> Leftovers = StoryFlowFindLeftovers(ContentRoot, *Project);
	const FStoryFlowLeftover* OldScriptLeftover = FindLeftover(Leftovers, Under(TEXT("Scripts/intro")));
	if (TestNotNull(TEXT("a script in the old Scripts folder is a leftover"), OldScriptLeftover))
	{
		TestTrue(TEXT("found as a script"), OldScriptLeftover->Kind == EStoryFlowOwnedKind::Script);
	}
	const FStoryFlowLeftover* OldSoundLeftover = FindLeftover(Leftovers, OldSound);
	if (TestNotNull(TEXT("a sound in the old Media folder, named as the import named it then, is a leftover"), OldSoundLeftover))
	{
		TestTrue(TEXT("found as media"), OldSoundLeftover->Kind == EStoryFlowOwnedKind::Media);
	}
	TestNull(TEXT("the folder of another project inside the output folder holds no leftover"), FindLeftover(Leftovers, Under(TEXT("Chapter2/Data/inner"))));
	TestEqual(TEXT("nothing else"), Leftovers.Num(), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowLeftoversProjectSwitchTest,
	"StoryFlow.Reconcile.Leftovers.ProjectSwitch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowLeftoversProjectSwitchTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowLeftoversTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	const auto ObjectsOf = [](const UStoryFlowProjectAsset& Project)
	{
		TArray<FString> Objects;
		for (const FStoryFlowOwnedEntry& Entry : Project.OwnedEntries)
		{
			Objects.Add(Entry.Object);
		}
		return Objects;
	};

	FStoryFlowReconcileReport Report;
	FBuild A;
	A.Script(TEXT("a/one.json"), IntroId, { TEXT("n_one") }).Character(Hero, TEXT("characters\\a.sfc")).Sound(TEXT("audio/a.wav"));
	UStoryFlowProjectAsset* Project = Sync(*this, A, Report);
	if (!TestNotNull(TEXT("project A syncs"), Project))
	{
		return false;
	}
	const TArray<FString> ObjectsOfA = ObjectsOf(*Project);
	TestEqual(TEXT("project A records its three items"), ObjectsOfA.Num(), 3);

	// Project B syncs into the same folder: the record switches to B and forgets A's assets, which stay
	FBuild B;
	B.ExportingProject = OtherProjectId;
	B.Script(TEXT("b/two.json"), SideId, { TEXT("n_two") }).Character(Villain, TEXT("characters\\b.sfc")).Sound(TEXT("audio/b.wav"));
	Project = Sync(*this, B.At(SecondExport), Report);
	if (!TestNotNull(TEXT("project B syncs"), Project))
	{
		return false;
	}
	TestTrue(TEXT("the folder switched projects"), Report.NotReconciledReason.Contains(TEXT("switched")));
	for (const FString& Object : ObjectsOfA)
	{
		TestTrue(*FString::Printf(TEXT("A's %s stays"), *Object), HasAssetAt(FPackageName::ObjectPathToPackageName(Object)));
		TestTrue(*FString::Printf(TEXT("A's %s is left alone"), *Object), Project->IgnoredLeftovers.Contains(Object));
	}
	TestFalse(TEXT("the list is saved with the record"), Project->GetOutermost()->IsDirty());

	// B's next sync reconciles, and neither its count nor the command offers A's assets
	Project = Sync(*this, B.At(ThirdExport), Report);
	if (!TestNotNull(TEXT("project B syncs again"), Project))
	{
		return false;
	}
	TestTrue(TEXT("B's next sync reconciles"), Report.NotReconciledReason.IsEmpty());
	TestEqual(TEXT("it counts none of A's assets"), Report.Leftovers, 0);
	TestEqual(TEXT("and the command lists none"), StoryFlowFindLeftovers(ContentRoot, *Project).Num(), 0);

	// Back to A: the record owns A's assets again, so the list lets go of them, and B's are left alone instead
	const TArray<FString> ObjectsOfB = ObjectsOf(*Project);
	Project = Sync(*this, A.At(FourthExport), Report);
	if (!TestNotNull(TEXT("project A syncs again"), Project))
	{
		return false;
	}
	for (const FString& Object : ObjectsOfA)
	{
		TestFalse(*FString::Printf(TEXT("A's %s, owned again, is no longer left alone"), *Object), Project->IgnoredLeftovers.Contains(Object));
	}
	for (const FString& Object : ObjectsOfB)
	{
		TestTrue(*FString::Printf(TEXT("B's %s is left alone"), *Object), Project->IgnoredLeftovers.Contains(Object));
	}
	Project = Sync(*this, A.At(FifthExport), Report);
	if (TestNotNull(TEXT("project A syncs once more"), Project))
	{
		TestEqual(TEXT("A's next sync counts none of B's assets"), Report.Leftovers, 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowLeftoversUntickedStaysTest,
	"StoryFlow.Reconcile.Leftovers.UntickedStays",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowLeftoversUntickedStaysTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowLeftoversTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	FStoryFlowReconcileReport Report;
	UStoryFlowProjectAsset* Project = SyncWithLeftovers(*this, Report);
	if (!Project)
	{
		return false;
	}
	TArray<FStoryFlowLeftover> Ticked = StoryFlowFindLeftovers(ContentRoot, *Project);
	StoryFlowPairLeftovers(Ticked, *Project);
	const FString SideObject = LeftoverObject(Ticked, Side);
	if (!TestFalse(TEXT("side is a leftover"), SideObject.IsEmpty()))
	{
		return false;
	}

	// The user leaves side unticked and presses Remove, as the dialog then does
	const TArray<FStoryFlowLeftover> Unticked = Ticked.FilterByPredicate([](const FStoryFlowLeftover& Leftover) { return Leftover.Asset.PackageName == FName(*Side); });
	Ticked.RemoveAll([](const FStoryFlowLeftover& Leftover) { return Leftover.Asset.PackageName == FName(*Side); });
	Report = StoryFlowCleanUpLeftovers(Ticked);
	StoryFlowLeaveLeftoversAlone(*Project, Unticked);

	TestEqual(TEXT("the four ticked ones are removed"), Report.Removed.Num(), 4);
	TestFalse(TEXT("the unticked one is not among them"), AnyLineContains(Report.Removed, Side));
	TestTrue(TEXT("it stays"), HasAssetAt(Side));
	TestTrue(TEXT("SF_Project leaves it alone"), Project->IgnoredLeftovers.Contains(SideObject));
	TestFalse(TEXT("and is saved"), Project->GetOutermost()->IsDirty());

	// The next sync stops counting it, and the command no longer lists it
	FBuild Again = CurrentBuild();
	Project = Sync(*this, Again.At(FourthExport), Report);
	if (!TestNotNull(TEXT("the next sync imports the project"), Project))
	{
		return false;
	}
	TestEqual(TEXT("the next sync counts no leftover"), Report.Leftovers, 0);
	TestEqual(TEXT("the command lists none"), StoryFlowFindLeftovers(ContentRoot, *Project).Num(), 0);
	TestTrue(TEXT("side is still left alone"), Project->IgnoredLeftovers.Contains(SideObject));

	// Once the user deletes it, the next sync's list forgets it
	if (!TestTrue(TEXT("the user deletes side"), UEditorAssetLibrary::DeleteAsset(Side)))
	{
		return false;
	}
	Project = Sync(*this, Again.At(FifthExport), Report);
	if (TestNotNull(TEXT("the sync after imports the project"), Project))
	{
		TestFalse(TEXT("the list forgets what is gone"), Project->IgnoredLeftovers.Contains(SideObject));
		TestFalse(TEXT("and is saved with the record"), Project->GetOutermost()->IsDirty());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowLeftoversRemoveWhileRegistryLoadsTest,
	"StoryFlow.Reconcile.Leftovers.RemoveWhileRegistryLoads",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowLeftoversRemoveWhileRegistryLoadsTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowLeftoversTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		StoryFlowSetAssetRegistryLoadingForTests({});
		CleanUp();
	};

	// Project A, then project B into the same folder: B's record leaves A's assets alone
	FStoryFlowReconcileReport Report;
	FBuild A;
	A.Script(TEXT("a/one.json"), IntroId, { TEXT("n_one") }).Character(Hero, TEXT("characters\\a.sfc")).Sound(TEXT("audio/a.wav"));
	UStoryFlowProjectAsset* Project = Sync(*this, A, Report);
	if (!TestNotNull(TEXT("project A syncs"), Project))
	{
		return false;
	}
	TArray<FString> ObjectsOfA;
	for (const FStoryFlowOwnedEntry& Entry : Project->OwnedEntries)
	{
		ObjectsOfA.Add(Entry.Object);
	}
	FBuild B;
	B.ExportingProject = OtherProjectId;
	B.Script(TEXT("b/two.json"), SideId, { TEXT("n_two") }).Character(Villain, TEXT("characters\\b.sfc")).Sound(TEXT("audio/b.wav"));
	Project = Sync(*this, B.At(SecondExport), Report);
	if (!TestNotNull(TEXT("project B syncs"), Project)
		|| !TestTrue(TEXT("A's three assets are left alone"), ObjectsOfA.Num() == 3 && !ObjectsOfA.ContainsByPredicate([Project](const FString& Object) { return !Project->IgnoredLeftovers.Contains(Object); })))
	{
		return false;
	}
	// One more A left, whose asset the registry has not found yet, as just after the editor starts
	const FString Undiscovered = Under(TEXT("Data/a/later.later"));
	Project->IgnoredLeftovers.Add(Undiscovered);

	// A character the user keeps in the output folder, the one leftover, which the user leaves unticked
	UStoryFlowCharacterAsset* Mine = NewObject<UStoryFlowCharacterAsset>(CreatePackage(*Under(TEXT("Mine/MyHero"))), TEXT("MyHero"), RF_Public | RF_Standalone);
	FAssetRegistryModule::AssetCreated(Mine);
	if (!TestTrue(TEXT("the user's character is saved"), Save(Mine)))
	{
		return false;
	}
	const TArray<FStoryFlowLeftover> Unticked = StoryFlowFindLeftovers(ContentRoot, *Project);
	if (!TestTrue(TEXT("the user's character is the one leftover"), Unticked.Num() == 1 && FindLeftover(Unticked, Under(TEXT("Mine/MyHero")))))
	{
		return false;
	}

	// Remove is pressed while the registry still discovers assets
	StoryFlowSetAssetRegistryLoadingForTests(true);
	StoryFlowLeaveLeftoversAlone(*Project, Unticked);
	TestTrue(TEXT("the unticked character is left alone"), Project->IgnoredLeftovers.Contains(LeftoverObject(Unticked, Under(TEXT("Mine/MyHero")))));
	for (const FString& Object : ObjectsOfA)
	{
		TestTrue(*FString::Printf(TEXT("A's %s is still left alone"), *Object), Project->IgnoredLeftovers.Contains(Object));
	}
	TestTrue(TEXT("so is the one the registry has not found yet"), Project->IgnoredLeftovers.Contains(Undiscovered));
	TestFalse(TEXT("the list is saved"), Project->GetOutermost()->IsDirty());

	// Once the registry has found every asset, only what is really gone leaves the list
	StoryFlowSetAssetRegistryLoadingForTests(false);
	StoryFlowLeaveLeftoversAlone(*Project, {});
	TestFalse(TEXT("an asset still missing once the registry is done is gone"), Project->IgnoredLeftovers.Contains(Undiscovered));
	for (const FString& Object : ObjectsOfA)
	{
		TestTrue(*FString::Printf(TEXT("A's %s, still there, stays left alone"), *Object), Project->IgnoredLeftovers.Contains(Object));
	}
	TestFalse(TEXT("and the list is saved"), Project->GetOutermost()->IsDirty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowLeftoversKeepWhenUserUnsavedTest,
	"StoryFlow.Reconcile.Leftovers.KeepWhenUserUnsaved",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowLeftoversKeepWhenUserUnsavedTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowLeftoversTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	TWeakObjectPtr<UStoryFlowProjectAsset> UserHero;
	FStoryFlowReconcileReport Report;
	UStoryFlowProjectAsset* Project = SyncWithLeftovers(*this, Report, [this, &UserHero](UStoryFlowProjectAsset& First)
	{
		UStoryFlowCharacterAsset* HeroAsset = First.Characters.FindRef(TEXT("characters\\hero.sfc"));
		UserHero = HeroAsset ? SaveUserAssetHolding(HeroAsset, TEXT("UserHero")) : nullptr;
		return TestTrue(TEXT("an asset of the user's holds the hero"), UserHero.IsValid());
	});
	if (!Project)
	{
		return false;
	}
	const FString UserHeroPackage = UserHero->GetOutermost()->GetName();
	TWeakObjectPtr<UStoryFlowCharacterAsset> OldHeroAsset = Cast<UStoryFlowCharacterAsset>(UserHero->Characters.FindRef(TEXT("held")));

	// The user has an edit of that asset they have not saved
	UserHero->StartupScript = TEXT("an edit not saved yet");
	UserHero->MarkPackageDirty();
	const FMD5Hash UserFileBefore = FMD5Hash::HashFile(*PackageFile(UserHeroPackage));
	const FMD5Hash OldHeroFileBefore = FMD5Hash::HashFile(*PackageFile(OldHero));

	TArray<FStoryFlowLeftover> Leftovers = StoryFlowFindLeftovers(ContentRoot, *Project);
	StoryFlowPairLeftovers(Leftovers, *Project);
	const FStoryFlowLeftover* OldHeroLeftover = FindLeftover(Leftovers, OldHero);
	if (!TestNotNull(TEXT("the old hero is a leftover"), OldHeroLeftover) || !TestEqual(TEXT("paired with the hero now"), OldHeroLeftover->PairedWith, NewHero))
	{
		return false;
	}
	AddExpectedMessage(FString::Printf(TEXT("Kept %s: no sync tracks it, but %s still uses it, and %s has unsaved changes. Save or discard them, then run Clean Up Leftovers again"),
		*OldHero, *UserHeroPackage, *UserHeroPackage), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	Report = StoryFlowCleanUpLeftovers({ *OldHeroLeftover });

	TestTrue(TEXT("the old hero stays"), HasAssetAt(OldHero));
	if (TestTrue(TEXT("the user's asset is still there"), UserHero.IsValid()))
	{
		TestTrue(TEXT("and still holds the old hero"), OldHeroAsset.IsValid() && UserHero->Characters.FindRef(TEXT("held")) == OldHeroAsset.Get());
		TestTrue(TEXT("its edit is still unsaved"), UserHero->GetOutermost()->IsDirty());
	}
	TestTrue(TEXT("nothing saved the user's file"), FMD5Hash::HashFile(*PackageFile(UserHeroPackage)) == UserFileBefore);
	TestTrue(TEXT("nor the old hero's"), FMD5Hash::HashFile(*PackageFile(OldHero)) == OldHeroFileBefore);
	if (TestEqual(TEXT("one kept"), Report.Kept.Num(), 1))
	{
		TestTrue(TEXT("saying to save or discard the changes first"), Report.Kept[0].Contains(TEXT("Save or discard them, then run Clean Up Leftovers again")));
	}
	TestEqual(TEXT("nothing removed"), Report.Removed.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowLeftoversRemoveRechecksOwnershipTest,
	"StoryFlow.Reconcile.Leftovers.RemoveRechecksOwnership",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowLeftoversRemoveRechecksOwnershipTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowLeftoversTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	FStoryFlowReconcileReport Report;
	UStoryFlowProjectAsset* Project = SyncWithLeftovers(*this, Report);
	if (!Project)
	{
		return false;
	}
	TArray<FStoryFlowLeftover> Leftovers = StoryFlowFindLeftovers(ContentRoot, *Project);
	StoryFlowPairLeftovers(Leftovers, *Project);
	const FString SideObject = LeftoverObject(Leftovers, Side);
	if (!TestEqual(TEXT("five leftovers listed"), Leftovers.Num(), 5) || !TestFalse(TEXT("side is one"), SideObject.IsEmpty()))
	{
		return false;
	}

	// While the list is open, a sync takes side on again: the record owns it by the time Remove is pressed
	FStoryFlowOwnedEntry& Entry = Project->OwnedEntries.AddDefaulted_GetRef();
	Entry.Kind = EStoryFlowOwnedKind::Script;
	Entry.Identity = SideId;
	Entry.SourcePath = TEXT("old/side");
	Entry.Object = SideObject;
	Report = StoryFlowCleanUpLeftovers(Leftovers);

	TestTrue(TEXT("side, which a sync tracks now, stays"), HasAssetAt(Side));
	TestFalse(TEXT("and is not listed as removed"), AnyLineContains(Report.Removed, Side));
	TestTrue(TEXT("its line says a sync tracks it now"), AnyLineContains(Report.Kept, Side) && AnyLineContains(Report.Kept, TEXT("a sync tracks it now")));
	for (const FString& Old : { OldIntro, OldHero, OldHenchman, OldTheme })
	{
		TestFalse(*FString::Printf(TEXT("%s, still a leftover, is removed"), *Old), HasAnythingAt(Old));
	}
	TestEqual(TEXT("four removals"), Report.Removed.Num(), 4);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowLeftoversNoMediaAtContentRootTest,
	"StoryFlow.Reconcile.Leftovers.NoMediaAtContentRoot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowLeftoversNoMediaAtContentRootTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowLeftoversTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	FStoryFlowReconcileReport Report;
	FBuild Current;
	Current.Script(TEXT("scripts/main.json"), MainId, { TEXT("n_main") });
	UStoryFlowProjectAsset* Project = Sync(*this, Current, Report);
	if (!TestNotNull(TEXT("the project syncs"), Project))
	{
		return false;
	}

	// A sound imported from a StoryFlow Editor build folder into a folder of its own, outside any synced output folder
	const FString LooseFile = FPaths::Combine(FixtureDir(), TEXT("other/build/theme.wav"));
	const FString LooseFolder = FString(TestRoot) / TEXT("Loose");
	IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
	if (!TestTrue(TEXT("the sound file is written"), WriteWav(LooseFile))
		|| !TestEqual(TEXT("the sound is imported"), AssetTools.ImportAssets({ LooseFile }, LooseFolder, nullptr, false).Num(), 1))
	{
		return false;
	}
	const FString LooseSound = LooseFolder / TEXT("theme");

	// With a folder of its own as the output folder, the sound counts as one a sync imported
	TestNotNull(TEXT("in a folder of the project's own, it is a leftover"), FindLeftover(StoryFlowFindLeftovers(TestRoot, *Project), LooseSound));

	// With the output folder at the root of the content, any texture or sound from any build folder could be the user's
	// own art: none is offered
	const TArray<FStoryFlowLeftover> AtRoot = StoryFlowFindLeftovers(TEXT("/Game"), *Project);
	TestNull(TEXT("at /Game, it is not a leftover"), FindLeftover(AtRoot, LooseSound));
	TestFalse(TEXT("nor is any other texture or sound"), AtRoot.ContainsByPredicate([](const FStoryFlowLeftover& Leftover) { return Leftover.Kind == EStoryFlowOwnedKind::Media; }));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
