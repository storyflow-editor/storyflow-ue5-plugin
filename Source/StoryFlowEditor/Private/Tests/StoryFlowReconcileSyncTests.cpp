// Copyright 2026 StoryFlow. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Import/StoryFlowImporter.h"
#include "Import/StoryFlowReconcile.h"
#include "Data/StoryFlowCharacterAsset.h"
#include "Data/StoryFlowProjectAsset.h"
#include "Data/StoryFlowScriptAsset.h"
#include "SourceControl/StoryFlowSourceControlUtils.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "CollectionManagerModule.h"
#include "Dom/JsonObject.h"
#include "EditorAssetLibrary.h"
#include "Engine/Texture2D.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "IAssetTools.h"
#include "ICollectionManager.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/RedirectCollector.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopeLock.h"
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
	const TCHAR* const FourthExport = TEXT("2026-11-20T08:15:00.000Z");

	const TCHAR* const IdA = TEXT("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
	const TCHAR* const IdB = TEXT("bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb");
	const TCHAR* const IdC = TEXT("cccccccccccccccccccccccccccccccc");

	const TCHAR* const Hero = TEXT("da_hero0001");
	const TCHAR* const Villain = TEXT("da_villain02");
	const TCHAR* const NewVillain = TEXT("da_newvil003");
	const TCHAR* const NewHero = TEXT("da_newhero04");
	const TCHAR* const Sidekick = TEXT("da_sidekick5");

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

	/**
	 * A tenth of a second of mono 16-bit sound at 22050 Hz, as a WAV, its samples the four bytes of Pattern over and over:
	 * sounds of different patterns have different content, so a sync never takes one for another renamed.
	 */
	bool WriteWav(const FString& Path, uint32 Pattern = 0)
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
		Little(Bytes, 16, 4);       // format chunk size
		Little(Bytes, 1, 2);        // PCM
		Little(Bytes, 1, 2);        // one channel
		Little(Bytes, 22050, 4);    // samples a second
		Little(Bytes, 22050 * 2, 4); // bytes a second
		Little(Bytes, 2, 2);        // bytes a sample
		Little(Bytes, 16, 2);       // bits a sample
		Bytes.Append(reinterpret_cast<const uint8*>("data"), 4);
		Little(Bytes, DataBytes, 4);
		for (uint32 Byte = 0; Byte < DataBytes; ++Byte)
		{
			Bytes.Add(static_cast<uint8>(Pattern >> (8 * (Byte % 4))));
		}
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
		/** A sound only a script uses, by the script's build path: listed in the build and the script, not the globals. */
		TMap<FString, FString> ScriptSounds;
		TSet<FString> MissingScripts;
		TSet<FString> BrokenScripts;
		/** Images listed and used whose file the build lacks, as when StoryFlow Editor can't find the file to copy. */
		TSet<FString> MissingMedia;
		/** The build's own files left out, as in a damaged build: "character-index.json", "data-assets.json". */
		TSet<FString> MissingSidecars;
		/** The sources the export could not read and left out, as project.json lists them. */
		TArray<FString> SkippedSources;

		FBuild& Script(const FString& Path, const FString& Id)
		{
			Scripts.Emplace(Path, Id);
			return *this;
		}

		FBuild& ScriptSound(const FString& ScriptPath, const FString& SoundPath)
		{
			ScriptSounds.Add(ScriptPath, SoundPath);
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
				for (const TPair<FString, FString>& Sound : ScriptSounds)
				{
					MediaList.Add(MakeShared<FJsonValueString>(Sound.Value));
				}
				const TSharedRef<FJsonObject> Contents = MakeShared<FJsonObject>();
				Contents->SetArrayField(TEXT("scripts"), ScriptList);
				Contents->SetArrayField(TEXT("media"), MediaList);
				Project->SetObjectField(TEXT("contents"), Contents);
				// Written only when the export skipped something, as StoryFlow Editor writes it
				if (SkippedSources.Num() > 0)
				{
					TArray<TSharedPtr<FJsonValue>> SkippedList;
					for (const FString& Source : SkippedSources)
					{
						SkippedList.Add(MakeShared<FJsonValueString>(Source));
					}
					Project->SetArrayField(TEXT("skippedSources"), SkippedList);
				}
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
				const FString* Sound = ScriptSounds.Find(Script.Key);
				const FString Assets = Sound
					? FString::Printf(TEXT(R"JSON(,"assets":{"%s":{"id":"%s","type":"audio","path":"%s"}})JSON"), *MediaId(*Sound), *MediaId(*Sound), **Sound)
					: FString();
				const FString Text = BrokenScripts.Contains(Script.Key)
					? FString(TEXT("{ \"id\": "))
					: FString::Printf(TEXT(R"JSON({%s"startNode":"0","nodes":{"0":{"type":"start","id":"0"}}%s})JSON"),
						bManifest ? *FString::Printf(TEXT("\"id\":\"%s\","), *Script.Value) : TEXT(""), *Assets);
				// Each sound's samples come from its path, so two sounds never share their content
				if (!FFileHelper::SaveStringToFile(Text, *FPaths::Combine(Dir, Script.Key))
					|| (Sound && !bDataOnly && !WriteWav(FPaths::Combine(Dir, *Sound), FCrc::StrCrc32(**Sound))))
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
				const FString Id = MediaId(Path);
				const TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
				Entry->SetStringField(TEXT("id"), Id);
				Entry->SetStringField(TEXT("type"), TEXT("image"));
				Entry->SetStringField(TEXT("path"), Path);
				Registry->SetObjectField(Id, Entry);
				// A data-only export copies no media
				if (!bDataOnly && !MissingMedia.Contains(Path) && !WriteBmp(FPaths::Combine(Dir, Path), Shades.FindRef(Path)))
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
				&& (MissingSidecars.Contains(TEXT("character-index.json")) || WriteJson(Index, FPaths::Combine(Dir, TEXT("character-index.json"))))
				&& (MissingSidecars.Contains(TEXT("data-assets.json")) || WriteJson(DataAssets, FPaths::Combine(Dir, TEXT("data-assets.json"))))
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

	/** True when a redirector alone is at PackageName. */
	bool IsRedirectorAt(const FString& PackageName)
	{
		const TArray<FAssetData> Assets = AssetsAt(PackageName);
		return Assets.Num() == 1 && Assets[0].IsRedirector();
	}

	TArray<FName> ReferencersOf(const FString& PackageName)
	{
		TArray<FName> Referencers;
		IAssetRegistry::GetChecked().GetReferencers(FName(*PackageName), Referencers);
		return Referencers;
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

	/** The LogStoryFlow lines logged while it lives. */
	class FStoryFlowLogLines : public FOutputDevice
	{
	public:
		FStoryFlowLogLines()
		{
			GLog->AddOutputDevice(this);
		}

		virtual ~FStoryFlowLogLines() override
		{
			GLog->RemoveOutputDevice(this);
		}

		/** Called on the thread that logs, so a line is here as soon as it is logged. */
		virtual bool CanBeUsedOnMultipleThreads() const override
		{
			return true;
		}

		virtual void Serialize(const TCHAR* Line, ELogVerbosity::Type Verbosity, const FName& Category) override
		{
			if (Category == TEXT("LogStoryFlow"))
			{
				FScopeLock Lock(&Guard);
				Lines.Add(Line);
			}
		}

		int32 Count(const FString& Text)
		{
			FScopeLock Lock(&Guard);
			return Lines.FilterByPredicate([&Text](const FString& Line) { return Line.Contains(Text); }).Num();
		}

	private:
		FCriticalSection Guard;
		TArray<FString> Lines;
	};

	/**
	 * The message dialogs the editor opened while it lives. Every FMessageDialog::Open logs a line, shown or not:
	 * in an unattended run the dialog takes its default answer at once, where an editor in use would wait on it.
	 */
	class FDialogLines : public FOutputDevice
	{
	public:
		FDialogLines()
		{
			GLog->AddOutputDevice(this);
		}

		virtual ~FDialogLines() override
		{
			GLog->RemoveOutputDevice(this);
		}

		virtual bool CanBeUsedOnMultipleThreads() const override
		{
			return true;
		}

		virtual void Serialize(const TCHAR* Line, ELogVerbosity::Type Verbosity, const FName& Category) override
		{
			if (FCString::Strstr(Line, TEXT("Message dialog closed")))
			{
				FScopeLock Lock(&Guard);
				Lines.Add(Line);
			}
		}

		TArray<FString> Opened()
		{
			FScopeLock Lock(&Guard);
			return Lines;
		}

	private:
		FCriticalSection Guard;
		TArray<FString> Lines;
	};

	/**
	 * A local collection holding assets while it lives. The editor's rename then leaves a redirector where each was
	 * (FAssetRenameManager::DetectReferencingCollections), as it does for an asset submitted under revision control,
	 * which the stand-in provider can't make it do: the rename asks the real one.
	 */
	struct FScopedCollection
	{
		const FName Name = TEXT("StoryFlowReconcileTests");

		explicit FScopedCollection(const TArray<const UObject*>& Assets)
		{
			// The project collection container replaces these calls from UE 5.6, which still has them
			PRAGMA_DISABLE_DEPRECATION_WARNINGS
			ICollectionManager& Collections = FCollectionManagerModule::GetModule().Get();
			Collections.DestroyCollection(Name, ECollectionShareType::CST_Local);
			Collections.CreateCollection(Name, ECollectionShareType::CST_Local, ECollectionStorageMode::Static);
			for (const UObject* Asset : Assets)
			{
				Collections.AddToCollection(Name, ECollectionShareType::CST_Local, FSoftObjectPath(Asset));
			}
			PRAGMA_ENABLE_DEPRECATION_WARNINGS
		}

		~FScopedCollection()
		{
			PRAGMA_DISABLE_DEPRECATION_WARNINGS
			FCollectionManagerModule::GetModule().Get().DestroyCollection(Name, ECollectionShareType::CST_Local);
			PRAGMA_ENABLE_DEPRECATION_WARNINGS
		}
	};

	/** True when two entries of different identities record one object: one item's asset holding another's. */
	bool AnyObjectSharedAcrossIdentities(const UStoryFlowProjectAsset* Project)
	{
		for (const FStoryFlowOwnedEntry& A : Project->OwnedEntries)
		{
			for (const FStoryFlowOwnedEntry& B : Project->OwnedEntries)
			{
				if (A.Identity != B.Identity && !A.Object.IsEmpty() && A.Object.Equals(B.Object, ESearchCase::IgnoreCase))
				{
					return true;
				}
			}
		}
		return false;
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileSyncMovedByHandSameSessionTest,
	"StoryFlow.Reconcile.Sync.MovedByHandSameSession",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileSyncMovedByHandSameSessionTest::RunTest(const FString& Parameters)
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

	// The user moves the hero by hand inside the output folder. It is in a collection, so the move leaves a redirector at
	// its path, loaded in this editor session. The next sync moves it back over that redirector.
	const FString HeroPackage = Under(TEXT("Characters/characters_hero"));
	const FScopedCollection Collection({ HeroAsset.Get() });
	if (!TestTrue(TEXT("the user moves the hero"), MoveByHand(HeroAsset.Get(), Under(TEXT("Characters/Mine/characters_hero"))))
		|| !TestTrue(TEXT("leaving a redirector loaded at its path"), FindPackage(nullptr, *HeroPackage) != nullptr
			&& AssetsAt(HeroPackage).ContainsByPredicate([](const FAssetData& Asset) { return Asset.IsRedirector(); })))
	{
		return false;
	}
	FBuild Second = First;
	Project = Sync(*this, Second.At(SecondExport), Report);
	if (!TestNotNull(TEXT("the second sync imports the project"), Project) || !TestTrue(TEXT("the hero's asset still exists"), HeroAsset.IsValid()))
	{
		return false;
	}
	TestEqual(TEXT("the same asset is back at its path"), HeroAsset->GetOutermost()->GetName(), HeroPackage);
	TestTrue(TEXT("the move is reported"), AnyLineContains(Report.Moved, HeroPackage));
	TestTrue(TEXT("and the hero imported into it"), Project->Characters.FindRef(TEXT("characters\\hero.sfc")) == HeroAsset.Get());
	TestEqual(TEXT("nothing kept"), Report.Kept.Num(), 0);
	const FStoryFlowOwnedEntry* Recorded = FindEntry(Project, Hero);
	TestTrue(TEXT("the record holds the hero at its path"), Recorded && Recorded->Object == ObjectPathOf(HeroPackage));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileSyncSwapWithSharedNameTest,
	"StoryFlow.Reconcile.Sync.SwapWithSharedName",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileSyncSwapWithSharedNameTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcileSyncTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	// The sidekick comes first, so its move is the first one the sync tries
	FStoryFlowReconcileReport Report;
	FBuild First;
	First.Script(TEXT("scripts/main.json"), IdA).Character(Sidekick, TEXT("characters\\c.sfc"))
		.Character(Hero, TEXT("characters\\a.sfc")).Character(Villain, TEXT("characters\\b.sfc"));
	UStoryFlowProjectAsset* Project = Sync(*this, First, Report);
	const TWeakObjectPtr<UStoryFlowCharacterAsset> SidekickAsset = Project ? Project->Characters.FindRef(TEXT("characters\\c.sfc")) : nullptr;
	const TWeakObjectPtr<UStoryFlowCharacterAsset> HeroAsset = Project ? Project->Characters.FindRef(TEXT("characters\\a.sfc")) : nullptr;
	const TWeakObjectPtr<UStoryFlowCharacterAsset> VillainAsset = Project ? Project->Characters.FindRef(TEXT("characters\\b.sfc")) : nullptr;
	if (!TestTrue(TEXT("the first sync imports all three"), SidekickAsset.IsValid() && HeroAsset.IsValid() && VillainAsset.IsValid()))
	{
		return false;
	}

	// The hero and the villain swap, and the sidekick is renamed characters_b.sfc, which flattens to the asset name of the
	// hero's new path. The sync ends, and no asset holds another character: of the two the build puts at that name, one
	// is not imported, with an error.
	AddExpectedError(TEXT("Rename one of them in StoryFlow Editor, then sync again"), EAutomationExpectedErrorFlags::Contains, 1);
	FBuild Second;
	Second.Script(TEXT("scripts/main.json"), IdA).Character(Sidekick, TEXT("characters_b.sfc"))
		.Character(Hero, TEXT("characters\\b.sfc")).Character(Villain, TEXT("characters\\a.sfc")).At(SecondExport);
	Project = Sync(*this, Second, Report);
	if (!TestNotNull(TEXT("the second sync ends and imports the project"), Project)
		|| !TestTrue(TEXT("every old asset still exists"), SidekickAsset.IsValid() && HeroAsset.IsValid() && VillainAsset.IsValid()))
	{
		return false;
	}
	TestEqual(TEXT("the sidekick's old asset holds the sidekick"), SidekickAsset->Name, FString(Sidekick));
	TestEqual(TEXT("the hero's holds the hero"), HeroAsset->Name, FString(Hero));
	TestEqual(TEXT("the villain's holds the villain"), VillainAsset->Name, FString(Villain));
	const TMap<FString, FString> IdByKey = { { TEXT("characters_b.sfc"), Sidekick }, { TEXT("characters\\b.sfc"), Hero }, { TEXT("characters\\a.sfc"), Villain } };
	for (const TPair<FString, UStoryFlowCharacterAsset*>& Pair : Project->Characters)
	{
		TestTrue(FString::Printf(TEXT("the asset of %s holds that character"), *Pair.Key), Pair.Value && Pair.Value->Name == IdByKey.FindRef(Pair.Key));
	}
	TestEqual(TEXT("one of the two at characters_b is not imported"), Project->Characters.Num(), 2);
	TestFalse(TEXT("no recorded asset holds two characters"), AnyObjectSharedAcrossIdentities(Project));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileSyncSwapLeavingRedirectorsTest,
	"StoryFlow.Reconcile.Sync.SwapLeavingRedirectors",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileSyncSwapLeavingRedirectorsTest::RunTest(const FString& Parameters)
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

	// Both are in a collection, so every move leaves a redirector, as moving a submitted asset does. The second half of
	// the swap goes where the first left one, which nothing but the project uses: the move takes its place.
	const FScopedCollection Collection({ HeroAsset.Get(), VillainAsset.Get() });
	FBuild Second;
	Second.Script(TEXT("scripts/main.json"), IdA).Character(Hero, TEXT("characters\\b.sfc")).Character(Villain, TEXT("characters\\a.sfc")).At(SecondExport);
	Project = Sync(*this, Second, Report);
	if (!TestNotNull(TEXT("the second sync imports the project"), Project) || !TestTrue(TEXT("both assets still exist"), HeroAsset.IsValid() && VillainAsset.IsValid()))
	{
		return false;
	}
	TestEqual(TEXT("the hero's asset moved to b"), HeroAsset->GetOutermost()->GetName(), Under(TEXT("Characters/characters_b")));
	TestEqual(TEXT("the villain's asset moved to a"), VillainAsset->GetOutermost()->GetName(), Under(TEXT("Characters/characters_a")));
	TestTrue(TEXT("the project's b is the hero's asset"), Project->Characters.FindRef(TEXT("characters\\b.sfc")) == HeroAsset.Get());
	TestTrue(TEXT("and its a the villain's"), Project->Characters.FindRef(TEXT("characters\\a.sfc")) == VillainAsset.Get());
	TestEqual(TEXT("two moves"), Report.Moved.Num(), 2);
	TestEqual(TEXT("nothing kept"), Report.Kept.Num(), 0);
	TestEqual(TEXT("nothing removed"), Report.Removed.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileSyncAsideLeavesRedirectorTest,
	"StoryFlow.Reconcile.Sync.AsideLeavesRedirector",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileSyncAsideLeavesRedirectorTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcileSyncTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		StoryFlowSourceControl::SetTestOverrides(TOptional<StoryFlowSourceControl::FTestOverrides>());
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

	// Revision control is on, through the stand-in provider: every file is submitted and current, and checking one out
	// works. The villain is in a collection, so moving it leaves a redirector, as moving a submitted asset does.
	StoryFlowSourceControl::FTestOverrides Overrides;
	Overrides.QueryFileState = [](const FString&)
	{
		FSourceControlState State;
		State.bIsValid = true;
		State.bIsSourceControlled = true;
		State.bIsCurrent = true;
		return State;
	};
	Overrides.CheckOutFile = [](const FString&) { return true; };
	StoryFlowSourceControl::SetTestOverrides(Overrides);
	const FScopedCollection Collection({ OldVillain.Get() });

	// The villain is deleted and another character made at its path. Moving the villain aside leaves a redirector where
	// the new character goes, and the new character is imported there in the same sync.
	const FString PathPackage = Under(TEXT("Characters/characters_villain"));
	FBuild Second;
	Second.Script(TEXT("scripts/main.json"), IdA).Character(NewVillain, TEXT("characters\\villain.sfc")).At(SecondExport);
	Project = Sync(*this, Second, Report);
	if (!TestNotNull(TEXT("the second sync imports the project"), Project) || !TestTrue(TEXT("the old villain still exists"), OldVillain.IsValid()))
	{
		return false;
	}
	const FString AsidePackage = OldVillain->GetOutermost()->GetName();
	TestNotEqual(TEXT("the old villain is moved aside"), AsidePackage, PathPackage);
	UStoryFlowCharacterAsset* Newcomer = Project->Characters.FindRef(TEXT("characters\\villain.sfc"));
	TestTrue(TEXT("the new character is imported at the path in the same sync"),
		Newcomer && Newcomer != OldVillain.Get() && Newcomer->GetOutermost()->GetName() == PathPackage && Newcomer->Name == NewVillain);
	TestTrue(TEXT("the user's asset still holds the old villain"), User->Characters.FindRef(TEXT("held")) == OldVillain.Get());
	const FStoryFlowOwnedEntry* Pending = FindEntry(Project, Villain, /*bPending*/ true);
	TestTrue(TEXT("the old villain is kept pending where it went"), Pending && Pending->Object == ObjectPathOf(AsidePackage));
	TestNotNull(TEXT("the new character is recorded"), FindEntry(Project, NewVillain));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileSyncRemoveScriptAndItsMediumTest,
	"StoryFlow.Reconcile.Sync.RemoveScriptAndItsMedium",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileSyncRemoveScriptAndItsMediumTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcileSyncTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	// A sound, as deleting a texture trips an engine ensure in a headless editor without a renderer (-nullrhi)
	FStoryFlowReconcileReport Report;
	FBuild First;
	First.Script(TEXT("scripts/main.json"), IdA).Script(TEXT("scripts/side.json"), IdB).ScriptSound(TEXT("scripts/side.json"), TEXT("sounds/side.wav"));
	if (!TestNotNull(TEXT("the first sync imports the project"), Sync(*this, First, Report)))
	{
		return false;
	}
	// The registry reads the new script's file, as it does between two syncs
	const FString ScriptPackage = Under(TEXT("Data/scripts/side"));
	const FString MediumPackage = Under(TEXT("Audio/sounds_side"));
	IAssetRegistry::GetChecked().ScanFilesSynchronous({ PackageFile(ScriptPackage) }, /*bForceRescan*/ true);
	TArray<FName> Referencers;
	IAssetRegistry::GetChecked().GetReferencers(FName(*MediumPackage), Referencers);
	if (!TestTrue(TEXT("only side uses its sound"), Referencers.Num() == 1 && Referencers[0] == FName(*ScriptPackage)))
	{
		return false;
	}

	// side and its sound are deleted together. The script goes first, and then nothing uses the sound, which goes in the
	// same sync.
	FBuild Second;
	Second.Script(TEXT("scripts/main.json"), IdA).At(SecondExport);
	UStoryFlowProjectAsset* Project = Sync(*this, Second, Report);
	if (!TestNotNull(TEXT("the second sync imports the project"), Project))
	{
		return false;
	}
	TestFalse(TEXT("the script is removed"), HasAnythingAt(ScriptPackage));
	TestFalse(TEXT("and its sound in the same sync"), HasAnythingAt(MediumPackage));
	TestEqual(TEXT("two removals"), Report.Removed.Num(), 2);
	TestEqual(TEXT("nothing kept"), Report.Kept.Num(), 0);
	TestEqual(TEXT("the record forgets the script"), CountEntries(Project, IdB), 0);
	TestEqual(TEXT("and the sound"), CountEntries(Project, TEXT("sounds/side.wav")), 0);

	// The script was deleted, but its sound's file may still be in the project: the sound goes because nothing uses it
	const FString* ScriptLine = Report.Removed.FindByPredicate([&ScriptPackage](const FString& Line) { return Line.Contains(ScriptPackage); });
	const FString* SoundLine = Report.Removed.FindByPredicate([&MediumPackage](const FString& Line) { return Line.Contains(MediumPackage); });
	TestTrue(TEXT("the script's line says it was deleted in StoryFlow Editor"), ScriptLine && ScriptLine->Contains(TEXT("it was deleted in StoryFlow Editor")));
	TestTrue(TEXT("the sound's line says nothing in StoryFlow Editor uses it any more"), SoundLine && SoundLine->Contains(TEXT("nothing in StoryFlow Editor uses it any more")));
	TestFalse(TEXT("and never that it was deleted"), SoundLine && SoundLine->Contains(TEXT("deleted")));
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
	FStoryFlowLogLines Log;
	UStoryFlowProjectAsset* Project = Sync(*this, Older, Report);
	if (!TestNotNull(TEXT("the older build still imports"), Project))
	{
		return false;
	}
	TestTrue(TEXT("nothing the older build lacks is removed"), HasAssetAt(Under(TEXT("Data/scripts/side"))));
	TestTrue(TEXT("the report says the build is older"), Report.NotReconciledReason.Contains(TEXT("older than the last one synced")));
	TestEqual(TEXT("the reason is logged once"), Log.Count(TEXT("older than the last one synced")), 1);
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
	// In the words the Unity and Godot plugins use
	TestEqual(TEXT("the report says media were neither moved nor removed, because the build holds none"), Report.MediaHeld,
		FString(TEXT("Media were neither moved nor removed: the build was exported with Data Only (Skip Assets), so it holds no media.")));
	TestTrue(TEXT("and so does the notification"), !Report.MediaHeld.IsEmpty() && Report.Summary().Contains(Report.MediaHeld));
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

	// Lists its contents but lacks one of the build's own files, which every such export writes: side and the hero are
	// deleted, and still nothing is removed, though the import reads the missing file as empty
	for (const TCHAR* Sidecar : { TEXT("character-index.json"), TEXT("data-assets.json") })
	{
		const FString What = FString::Printf(TEXT("a build without %s"), Sidecar);
		FBuild Torn;
		Torn.Script(TEXT("scripts/main.json"), IdA).At(SecondExport);
		Torn.MissingSidecars.Add(Sidecar);
		UStoryFlowProjectAsset* Project = Sync(*this, Torn, Report);
		if (!TestNotNull(What + TEXT(": the build still imports"), Project))
		{
			return false;
		}
		TestTrue(What + TEXT(": side's asset stays"), HasAssetAt(Under(TEXT("Data/scripts/side"))));
		TestTrue(What + TEXT(": the hero stays"), HasAssetAt(Under(TEXT("Characters/characters_hero"))));
		TestEqual(What + TEXT(": the reason names the missing file"), Report.NotReconciledReason,
			FString::Printf(TEXT("The build is incomplete: %s is missing. Export it again from StoryFlow Editor."), Sidecar));
		TestEqual(What + TEXT(": nothing removed"), Report.Removed.Num(), 0);
		TestEqual(What + TEXT(": the record is untouched"), Project->OwnedEntries.Num(), 3);
		TestEqual(What + TEXT(": and still dated from the first build"), Project->LastReconciledExport, FString(FirstExport));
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
	TestTrue(TEXT("naming the character the import could not save"), Report.Kept.Num() == 1 && Report.Kept[0].Contains(TEXT("characters\\hero.sfc")));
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

	// Two syncs from an older StoryFlow Editor without side: nothing changes, and the note comes once, in the log and in
	// the sync notification
	FBuild Older;
	Older.bManifest = false;
	Older.Script(TEXT("scripts/main.json"), IdA).At(SecondExport);
	UStoryFlowProjectAsset* Project = nullptr;
	FStoryFlowLogLines Log;
	FString FirstSummary;
	for (int32 Attempt = 0; Attempt < 2; ++Attempt)
	{
		Project = Sync(*this, Older, Report);
		if (!TestNotNull(TEXT("the older build imports"), Project))
		{
			return false;
		}
		if (Attempt == 0)
		{
			FirstSummary = Report.Summary();
		}
	}
	TestTrue(TEXT("side stays"), HasAssetAt(Under(TEXT("Data/scripts/side"))));
	TestTrue(TEXT("the reason says a newer StoryFlow Editor build is needed"), Report.NotReconciledReason.Contains(TEXT("newer StoryFlow Editor")));
	TestTrue(TEXT("the first sync's notification says why"), FirstSummary.Contains(TEXT("newer StoryFlow Editor")));
	TestTrue(TEXT("the next one says nothing of it again"), Report.Summary().IsEmpty());
	TestEqual(TEXT("no reason line repeats the note"), Log.Count(TEXT("Nothing was moved or removed")), 0);
	TestEqual(TEXT("nothing removed"), Report.Removed.Num(), 0);
	TestEqual(TEXT("the record is untouched"), Project->OwnedEntries.Num(), 2);
	TestEqual(TEXT("still project A's"), Project->SyncedProjectId, FString(ProjectA));
	TestEqual(TEXT("still dated from the first build"), Project->LastReconciledExport, FString(FirstExport));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileSyncScriptMediumAfterDataOnlyTest,
	"StoryFlow.Reconcile.Sync.ScriptMediumAfterDataOnly",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileSyncScriptMediumAfterDataOnlyTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcileSyncTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	// Sounds, as deleting a texture trips an engine ensure in a headless editor without a renderer (-nullrhi)
	FStoryFlowReconcileReport Report;
	FBuild First;
	First.Script(TEXT("scripts/main.json"), IdA).Script(TEXT("scripts/side.json"), IdB).ScriptSound(TEXT("scripts/side.json"), TEXT("sounds/side.wav"));
	if (!TestNotNull(TEXT("the first sync imports the project"), Sync(*this, First, Report)))
	{
		return false;
	}

	// A data-only sync adds talk, which plays a new sound: the build lists the sound but copies no file, so talk is
	// imported without it
	const FString TalkSound = Under(TEXT("Audio/sounds_talk"));
	FBuild DataOnly = First;
	DataOnly.bDataOnly = true;
	DataOnly.Script(TEXT("scripts/talk.json"), IdC).ScriptSound(TEXT("scripts/talk.json"), TEXT("sounds/talk.wav")).At(SecondExport);
	if (!TestNotNull(TEXT("the data-only sync imports the project"), Sync(*this, DataOnly, Report))
		|| !TestFalse(TEXT("the data-only sync has no sound to import"), HasAssetAt(TalkSound)))
	{
		return false;
	}

	// The next full sync copies the sound, while talk itself is unchanged, and side and its sound are deleted
	const FString SideSound = Under(TEXT("Audio/sounds_side"));
	FBuild Full;
	Full.Script(TEXT("scripts/main.json"), IdA).Script(TEXT("scripts/talk.json"), IdC).ScriptSound(TEXT("scripts/talk.json"), TEXT("sounds/talk.wav")).At(ThirdExport);
	UStoryFlowProjectAsset* Project = Sync(*this, Full, Report);
	if (!TestNotNull(TEXT("the full sync imports the project"), Project))
	{
		return false;
	}
	const UStoryFlowScriptAsset* Talk = Project->Scripts.FindRef(TEXT("scripts/talk"));
	TestTrue(TEXT("the unchanged script's sound is imported now"), HasAssetAt(TalkSound));
	TestTrue(TEXT("and the script resolves it"), Talk && Talk->ResolvedAssets.Contains(MediaId(TEXT("sounds/talk.wav"))));
	// Saved so, as a packaged game reads it: the script's file names the sound's package
	TArray<uint8> TalkFile;
	const FTCHARToUTF8 SoundName(*FString(TEXT("Audio/sounds_talk")));
	bool bFileNamesSound = false;
	if (FFileHelper::LoadFileToArray(TalkFile, *PackageFile(Under(TEXT("Data/scripts/talk")))))
	{
		for (int32 Index = 0; !bFileNamesSound && Index + SoundName.Length() <= TalkFile.Num(); ++Index)
		{
			bFileNamesSound = FMemory::Memcmp(TalkFile.GetData() + Index, SoundName.Get(), SoundName.Length()) == 0;
		}
	}
	TestTrue(TEXT("and the script's saved file names it"), bFileNamesSound);
	TestFalse(TEXT("so the media import is clean and the deleted script's sound goes"), HasAnythingAt(SideSound));
	TestFalse(TEXT("with the deleted script"), HasAnythingAt(Under(TEXT("Data/scripts/side"))));
	TestEqual(TEXT("nothing kept"), Report.Kept.Num(), 0);
	TestEqual(TEXT("two removals"), Report.Removed.Num(), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileSyncRemoveAfterMoveLeftRedirectorTest,
	"StoryFlow.Reconcile.Sync.RemoveAfterMoveLeftRedirector",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileSyncRemoveAfterMoveLeftRedirectorTest::RunTest(const FString& Parameters)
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
	const TWeakObjectPtr<UStoryFlowCharacterAsset> HeroAsset = Project ? Project->Characters.FindRef(TEXT("characters\\hero.sfc")) : nullptr;
	const TWeakObjectPtr<UStoryFlowCharacterAsset> VillainAsset = Project ? Project->Characters.FindRef(TEXT("characters\\villain.sfc")) : nullptr;
	if (!TestTrue(TEXT("the first sync imports both"), HeroAsset.IsValid() && VillainAsset.IsValid()))
	{
		return false;
	}

	// Both move, and each move leaves a redirector where it was, as moving a submitted asset under revision control does
	// (here a collection holding them makes the editor's rename leave one)
	const FString HeroWas = Under(TEXT("Characters/characters_hero"));
	const FString VillainWas = Under(TEXT("Characters/characters_villain"));
	const FString HeroNow = Under(TEXT("Characters/characters_heroes_hero"));
	const FString VillainNow = Under(TEXT("Characters/characters_villains_villain"));
	{
		const FScopedCollection Collection({ HeroAsset.Get(), VillainAsset.Get() });
		FBuild Second;
		Second.Script(TEXT("scripts/main.json"), IdA)
			.Character(Hero, TEXT("characters\\heroes\\hero.sfc")).Character(Villain, TEXT("characters\\villains\\villain.sfc")).At(SecondExport);
		Project = Sync(*this, Second, Report);
	}
	if (!TestNotNull(TEXT("the second sync imports the project"), Project)
		|| !TestTrue(TEXT("both assets moved"), HeroAsset.IsValid() && VillainAsset.IsValid()
			&& HeroAsset->GetOutermost()->GetName() == HeroNow && VillainAsset->GetOutermost()->GetName() == VillainNow)
		|| !TestTrue(TEXT("each move left a redirector where the asset was"), IsRedirectorAt(HeroWas) && IsRedirectorAt(VillainWas)))
	{
		return false;
	}

	// By the next sync the registry has read the redirectors' files: each uses the asset it leads to
	TArray<FString> RedirectorFiles;
	for (const FString& Package : { HeroWas, VillainWas })
	{
		if (FPaths::FileExists(PackageFile(Package)))
		{
			RedirectorFiles.Add(PackageFile(Package));
		}
	}
	IAssetRegistry::GetChecked().ScanFilesSynchronous(RedirectorFiles, /*bForceRescan*/ true);
	if (!TestTrue(TEXT("the registry counts the hero's redirector as a user of the hero"), ReferencersOf(HeroNow).Contains(FName(*HeroWas))))
	{
		return false;
	}

	// A file of the user's still names the villain's old path, as one a move under revision control leaves alone. On save
	// the editor would point it at the villain's new path, so it is saved while that redirection is unknown.
	const FSoftObjectPath VillainWasPath(ObjectPathOf(VillainWas));
	const FSoftObjectPath Redirection = GRedirectCollector.GetAssetPathRedirection(VillainWasPath);
	if (!Redirection.IsNull())
	{
		GRedirectCollector.RemoveAssetPathRedirection(VillainWasPath);
	}
	UStoryFlowProjectAsset* User = NewObject<UStoryFlowProjectAsset>(CreatePackage(*(FString(UserRoot) / TEXT("UserProject"))), TEXT("UserProject"), RF_Public | RF_Standalone);
	User->ResolvedAssets.Add(TEXT("held"), TSoftObjectPtr<UObject>(VillainWasPath));
	FAssetRegistryModule::AssetCreated(User);
	const bool bUserSaved = Save(User);
	if (!Redirection.IsNull())
	{
		GRedirectCollector.AddAssetPathRedirection(VillainWasPath, Redirection);
	}
	const FString UserPackage = User->GetOutermost()->GetName();
	if (!TestTrue(TEXT("the user's file is saved"), bUserSaved))
	{
		return false;
	}
	Rescan(User);
	if (!TestTrue(TEXT("the registry counts the user's file as a user of the villain's redirector"), ReferencersOf(VillainWas).Contains(FName(*UserPackage))))
	{
		return false;
	}

	// Both are deleted in StoryFlow Editor
	FDialogLines Dialogs;
	FBuild Third;
	Third.Script(TEXT("scripts/main.json"), IdA).At(ThirdExport);
	Project = Sync(*this, Third, Report);
	if (!TestNotNull(TEXT("the third sync imports the project"), Project))
	{
		return false;
	}
	TestFalse(TEXT("the hero is removed"), HasAnythingAt(HeroNow));
	TestFalse(TEXT("with the redirector its move left, which nothing else used"), HasAnythingAt(HeroWas));
	TestEqual(TEXT("the record forgets the hero"), CountEntries(Project, Hero), 0);
	TestTrue(TEXT("the villain stays"), HasAssetAt(VillainNow));
	TestTrue(TEXT("and so does its redirector, which the user's file still uses"), IsRedirectorAt(VillainWas));
	const FString* KeptVillain = Report.Kept.FindByPredicate([&VillainNow](const FString& Line) { return Line.Contains(VillainNow); });
	TestTrue(TEXT("the villain's kept line names the redirector and what uses it"),
		KeptVillain && KeptVillain->Contains(VillainWas) && KeptVillain->Contains(UserPackage));
	TestNotNull(TEXT("the villain is pending"), FindEntry(Project, Villain, /*bPending*/ true));
	TestEqual(TEXT("one removal"), Report.Removed.Num(), 1);
	TestEqual(TEXT("no dialog opened"), FString::Join(Dialogs.Opened(), TEXT("|")), FString());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileSyncRemoveAfterMovesLeftRedirectorChainTest,
	"StoryFlow.Reconcile.Sync.RemoveAfterMovesLeftRedirectorChain",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileSyncRemoveAfterMovesLeftRedirectorChainTest::RunTest(const FString& Parameters)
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
	const TWeakObjectPtr<UStoryFlowCharacterAsset> HeroAsset = Project ? Project->Characters.FindRef(TEXT("characters\\hero.sfc")) : nullptr;
	const TWeakObjectPtr<UStoryFlowCharacterAsset> VillainAsset = Project ? Project->Characters.FindRef(TEXT("characters\\villain.sfc")) : nullptr;
	if (!TestTrue(TEXT("the first sync imports both"), HeroAsset.IsValid() && VillainAsset.IsValid()))
	{
		return false;
	}

	// Both move twice, and each move leaves a redirector where it was, as moving a submitted asset under revision control
	// does (here a collection holding them makes the editor's rename leave one). Such a move loads nothing that refers to
	// the asset, so the first move's redirector still leads to where the second move took the asset from: a chain. Here the
	// registry has not read the first redirectors' files by the second move, so that move finds nothing to load either.
	const FString HeroFirst = Under(TEXT("Characters/characters_hero"));
	const FString VillainFirst = Under(TEXT("Characters/characters_villain"));
	const FString HeroSecond = Under(TEXT("Characters/characters_heroes_hero"));
	const FString VillainSecond = Under(TEXT("Characters/characters_villains_villain"));
	const FString HeroNow = Under(TEXT("Characters/characters_cast_hero"));
	const FString VillainNow = Under(TEXT("Characters/characters_cast_villain"));
	{
		const FScopedCollection Collection({ HeroAsset.Get(), VillainAsset.Get() });
		FBuild Second;
		Second.Script(TEXT("scripts/main.json"), IdA)
			.Character(Hero, TEXT("characters\\heroes\\hero.sfc")).Character(Villain, TEXT("characters\\villains\\villain.sfc")).At(SecondExport);
		Project = Sync(*this, Second, Report);
	}
	if (!TestNotNull(TEXT("the second sync imports the project"), Project)
		|| !TestTrue(TEXT("the first moves left a redirector where each asset was"), IsRedirectorAt(HeroFirst) && IsRedirectorAt(VillainFirst)))
	{
		return false;
	}
	{
		const FScopedCollection Collection({ HeroAsset.Get(), VillainAsset.Get() });
		FBuild Third;
		Third.Script(TEXT("scripts/main.json"), IdA)
			.Character(Hero, TEXT("characters\\cast\\hero.sfc")).Character(Villain, TEXT("characters\\cast\\villain.sfc")).At(ThirdExport);
		Project = Sync(*this, Third, Report);
	}
	if (!TestNotNull(TEXT("the third sync imports the project"), Project)
		|| !TestTrue(TEXT("both assets moved again"), HeroAsset.IsValid() && VillainAsset.IsValid()
			&& HeroAsset->GetOutermost()->GetName() == HeroNow && VillainAsset->GetOutermost()->GetName() == VillainNow)
		|| !TestTrue(TEXT("and the second moves left redirectors too"), IsRedirectorAt(HeroSecond) && IsRedirectorAt(VillainSecond)))
	{
		return false;
	}

	// By the next sync the registry has read the redirectors' files: each first one uses the second, which uses the asset
	TArray<FString> RedirectorFiles;
	for (const FString& Package : { HeroFirst, VillainFirst, HeroSecond, VillainSecond })
	{
		if (FPaths::FileExists(PackageFile(Package)))
		{
			RedirectorFiles.Add(PackageFile(Package));
		}
	}
	IAssetRegistry::GetChecked().ScanFilesSynchronous(RedirectorFiles, /*bForceRescan*/ true);
	if (!TestTrue(TEXT("the hero's first redirector leads to it through its second"),
			ReferencersOf(HeroSecond).Contains(FName(*HeroFirst)) && ReferencersOf(HeroNow).Contains(FName(*HeroSecond)) && !ReferencersOf(HeroNow).Contains(FName(*HeroFirst)))
		|| !TestTrue(TEXT("and so does the villain's"),
			ReferencersOf(VillainSecond).Contains(FName(*VillainFirst)) && ReferencersOf(VillainNow).Contains(FName(*VillainSecond)) && !ReferencersOf(VillainNow).Contains(FName(*VillainFirst))))
	{
		return false;
	}

	// A file of the user's still names the villain's first path, as one a move under revision control leaves alone. On
	// save the editor would point it at the villain's path now, so it is saved while that redirection is unknown.
	const FSoftObjectPath VillainFirstPath(ObjectPathOf(VillainFirst));
	const FSoftObjectPath Redirection = GRedirectCollector.GetAssetPathRedirection(VillainFirstPath);
	if (!Redirection.IsNull())
	{
		GRedirectCollector.RemoveAssetPathRedirection(VillainFirstPath);
	}
	UStoryFlowProjectAsset* User = NewObject<UStoryFlowProjectAsset>(CreatePackage(*(FString(UserRoot) / TEXT("UserProject"))), TEXT("UserProject"), RF_Public | RF_Standalone);
	User->ResolvedAssets.Add(TEXT("held"), TSoftObjectPtr<UObject>(VillainFirstPath));
	FAssetRegistryModule::AssetCreated(User);
	const bool bUserSaved = Save(User);
	if (!Redirection.IsNull())
	{
		GRedirectCollector.AddAssetPathRedirection(VillainFirstPath, Redirection);
	}
	const FString UserPackage = User->GetOutermost()->GetName();
	if (!TestTrue(TEXT("the user's file is saved"), bUserSaved))
	{
		return false;
	}
	Rescan(User);
	if (!TestTrue(TEXT("the registry counts the user's file as a user of the villain's first redirector"), ReferencersOf(VillainFirst).Contains(FName(*UserPackage))))
	{
		return false;
	}

	// Both are deleted in StoryFlow Editor
	FDialogLines Dialogs;
	FBuild Fourth;
	Fourth.Script(TEXT("scripts/main.json"), IdA).At(FourthExport);
	Project = Sync(*this, Fourth, Report);
	if (!TestNotNull(TEXT("the fourth sync imports the project"), Project))
	{
		return false;
	}
	TestFalse(TEXT("the hero is removed"), HasAnythingAt(HeroNow));
	TestFalse(TEXT("with the redirector its second move left"), HasAnythingAt(HeroSecond));
	TestFalse(TEXT("and the one its first move left, which led to it through that one"), HasAnythingAt(HeroFirst));
	TestEqual(TEXT("the record forgets the hero"), CountEntries(Project, Hero), 0);
	TestTrue(TEXT("the villain stays"), HasAssetAt(VillainNow));
	TestTrue(TEXT("and so do both its redirectors, the first of which the user's file still uses"), IsRedirectorAt(VillainSecond) && IsRedirectorAt(VillainFirst));
	const FString* KeptVillain = Report.Kept.FindByPredicate([&VillainNow](const FString& Line) { return Line.Contains(VillainNow); });
	TestEqual(TEXT("the villain's kept line names the user's file and the redirector that file uses"), KeptVillain ? *KeptVillain : FString(),
		FString::Printf(TEXT("Kept %s: it was deleted in StoryFlow Editor, but %s still uses the redirector at %s, which leads to it."), *VillainNow, *UserPackage, *VillainFirst));
	TestEqual(TEXT("nothing else is kept"), Report.Kept.Num(), 1);
	TestNotNull(TEXT("the villain is pending"), FindEntry(Project, Villain, /*bPending*/ true));
	TestEqual(TEXT("one removal"), Report.Removed.Num(), 1);
	TestEqual(TEXT("no dialog opened"), FString::Join(Dialogs.Opened(), TEXT("|")), FString());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileSyncMediaFileMissingTest,
	"StoryFlow.Reconcile.Sync.MediaFileMissing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileSyncMediaFileMissingTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcileSyncTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	FStoryFlowReconcileReport Report;
	FBuild First;
	First.Script(TEXT("scripts/main.json"), IdA).Script(TEXT("scripts/side.json"), IdB).ScriptSound(TEXT("scripts/side.json"), TEXT("sounds/side.wav"));
	if (!TestNotNull(TEXT("the first sync imports the project"), Sync(*this, First, Report)))
	{
		return false;
	}

	// side and its sound are deleted, while the build lists two images whose files StoryFlow Editor could not find
	const FString SideSound = Under(TEXT("Audio/sounds_side"));
	FBuild Second;
	Second.Script(TEXT("scripts/main.json"), IdA).Image(TEXT("images/gone.bmp")).Image(TEXT("images/lost.bmp")).At(SecondExport);
	Second.MissingMedia.Add(TEXT("images/gone.bmp"));
	Second.MissingMedia.Add(TEXT("images/lost.bmp"));
	UStoryFlowProjectAsset* Project = Sync(*this, Second, Report);
	if (!TestNotNull(TEXT("the second sync imports the project"), Project))
	{
		return false;
	}
	TestFalse(TEXT("the deleted script is removed"), HasAnythingAt(Under(TEXT("Data/scripts/side"))));
	TestTrue(TEXT("its sound stays: media are held"), HasAssetAt(SideSound));
	TestNotNull(TEXT("the record keeps the sound as it is"), FindEntry(Project, TEXT("sounds/side.wav")));
	// Naming the first file missing and how many more, with where to fix it, in the words the Unity and Godot plugins use
	TestEqual(TEXT("the report says media were neither moved nor removed, and why"), Report.MediaHeld,
		FString(TEXT("Media were neither moved nor removed: images/gone.bmp and 1 more media file are listed in the build but aren't in it, as happens when their files are missing from the StoryFlow Editor project. Fix those references in StoryFlow Editor, then sync again.")));
	TestTrue(TEXT("and so does the notification"), !Report.MediaHeld.IsEmpty() && Report.Summary().Contains(Report.MediaHeld));

	// One file still missing: still held, and named alone
	FBuild Third = Second;
	Third.MissingMedia.Remove(TEXT("images/gone.bmp"));
	Project = Sync(*this, Third.At(ThirdExport), Report);
	if (!TestNotNull(TEXT("the third sync imports the project"), Project))
	{
		return false;
	}
	TestTrue(TEXT("one missing: the sound stays"), HasAssetAt(SideSound));
	TestEqual(TEXT("one missing: named alone"), Report.MediaHeld,
		FString(TEXT("Media were neither moved nor removed: images/lost.bmp is listed in the build but isn't in it, as happens when its file is missing from the StoryFlow Editor project. Fix that reference in StoryFlow Editor, then sync again.")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileSyncSkippedSourcesTest,
	"StoryFlow.Reconcile.Sync.SkippedSources",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileSyncSkippedSourcesTest::RunTest(const FString& Parameters)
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

	// side and the hero are deleted, but the export could not read two of the project's files and left them out: the
	// build may lack what they hold, so nothing is moved or removed
	FBuild Second;
	Second.Script(TEXT("scripts/main.json"), IdA).At(SecondExport);
	Second.SkippedSources = { TEXT("characters/villain.sfc"), TEXT("global-variables.json") };
	UStoryFlowProjectAsset* Project = Sync(*this, Second, Report);
	if (!TestNotNull(TEXT("the build still imports"), Project))
	{
		return false;
	}
	TestTrue(TEXT("main is imported"), Project->Scripts.Contains(TEXT("scripts/main")));
	TestTrue(TEXT("side stays"), HasAssetAt(Under(TEXT("Data/scripts/side"))));
	TestTrue(TEXT("the hero stays"), HasAssetAt(Under(TEXT("Characters/characters_hero"))));
	TestEqual(TEXT("nothing removed"), Report.Removed.Num(), 0);
	// Naming the first file skipped and how many more, and saying to fix it in StoryFlow Editor and sync again, in the
	// words the Unity plugin uses
	TestEqual(TEXT("the reason names the first file skipped and how many more"), Report.NotReconciledReason,
		FString(TEXT("StoryFlow Editor could not read characters/villain.sfc and 1 more file when it exported this build. Fix them in StoryFlow Editor, then sync again.")));
	TestEqual(TEXT("the record is untouched"), Project->OwnedEntries.Num(), 3);
	TestEqual(TEXT("and still dated from the first build"), Project->LastReconciledExport, FString(FirstExport));

	// One file skipped: still nothing moved or removed, and the file named alone
	FBuild OneSkipped = Second;
	OneSkipped.SkippedSources = { TEXT("global-variables.json") };
	Project = Sync(*this, OneSkipped, Report);
	if (!TestNotNull(TEXT("one skipped: the build still imports"), Project))
	{
		return false;
	}
	TestTrue(TEXT("one skipped: side stays"), HasAssetAt(Under(TEXT("Data/scripts/side"))));
	TestEqual(TEXT("one skipped: named alone"), Report.NotReconciledReason,
		FString(TEXT("StoryFlow Editor could not read global-variables.json when it exported this build. Fix it in StoryFlow Editor, then sync again.")));
	TestEqual(TEXT("one skipped: the record is untouched"), Project->OwnedEntries.Num(), 3);

	// Once the export skips nothing, the next sync reconciles
	FBuild Third = Second;
	Third.SkippedSources.Reset();
	Project = Sync(*this, Third.At(ThirdExport), Report);
	if (!TestNotNull(TEXT("the third sync imports the project"), Project))
	{
		return false;
	}
	TestTrue(TEXT("the third sync reconciles"), Report.NotReconciledReason.IsEmpty());
	TestFalse(TEXT("side is removed then"), HasAnythingAt(Under(TEXT("Data/scripts/side"))));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileSyncScriptNamedLikeASidecarTest,
	"StoryFlow.Reconcile.Sync.ScriptNamedLikeASidecar",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileSyncScriptNamedLikeASidecarTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcileSyncTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	// A script in a folder, named like one of the build's own files at its root
	FStoryFlowReconcileReport Report;
	FBuild First;
	First.Script(TEXT("scripts/main.json"), IdA).Script(TEXT("act1/characters.json"), IdB).Script(TEXT("scripts/side.json"), IdC);
	UStoryFlowProjectAsset* Project = Sync(*this, First, Report);
	if (!TestNotNull(TEXT("the first sync imports the project"), Project))
	{
		return false;
	}
	TestTrue(TEXT("the script is imported"), Project->Scripts.Contains(TEXT("act1/characters")));
	const FStoryFlowOwnedEntry* Recorded = FindEntry(Project, IdB);
	TestTrue(TEXT("and recorded with its asset"), Recorded && Recorded->Object == ObjectPathOf(Under(TEXT("Data/act1/characters"))));

	// side is deleted: the import read and saved every listed script, so it goes
	FBuild Second;
	Second.Script(TEXT("scripts/main.json"), IdA).Script(TEXT("act1/characters.json"), IdB).At(SecondExport);
	Project = Sync(*this, Second, Report);
	if (!TestNotNull(TEXT("the second sync imports the project"), Project))
	{
		return false;
	}
	TestTrue(TEXT("the script is still imported"), Project->Scripts.Contains(TEXT("act1/characters")));
	TestTrue(TEXT("the sync reconciles"), Report.NotReconciledReason.IsEmpty());
	TestFalse(TEXT("the deleted script is removed"), HasAnythingAt(Under(TEXT("Data/scripts/side"))));
	TestEqual(TEXT("nothing kept"), Report.Kept.Num(), 0);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
