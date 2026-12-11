// Copyright 2026 StoryFlow. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Data/StoryFlowProjectAsset.h"
#include "Data/StoryFlowScriptAsset.h"
#include "Import/StoryFlowImporter.h"
#include "SourceControl/StoryFlowSourceControlUtils.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "Editor.h"
#include "EditorAssetLibrary.h"
#include "Engine/Texture2D.h"
#include "Factories/TextureFactory.h"
#include "HAL/FileManager.h"
#include "IAssetTools.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopeLock.h"
#include "Misc/SecureHash.h"
#include "ObjectTools.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/ObjectRedirector.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

/**
 * An import path something else already holds. A rename leaves a redirector at the old path when it must (always for
 * a file under revision control), and the importer used to create over it, or over an asset of another class, with an
 * editor Fatal ("Objects have the same fully qualified name but different paths"). A Fatal ends the editor, so a test
 * that reaches its checks after the import has already shown that nothing Fatal was logged.
 *
 * Now a redirector nothing references is removed and the import goes ahead. A redirector something still references
 * and an asset of another class stay as they are, and the item is skipped with an error that names the path.
 *
 * Redirectors are made the way a rename under revision control leaves them (RenameLeavingRedirector), then saved, so the
 * asset registry reads from disk what a real project holds.
 *
 * Run via: Session Frontend > Automation > "StoryFlow.Import", or
 *   UnrealEditor-Cmd.exe StoryFlow.uproject -ExecCmds="Automation RunTests StoryFlow.Import.RedirectorAtTarget" -TestExit="Automation Test Queue Empty" -unattended -nullrhi
 */

namespace StoryFlowImportTargetPathTestHelpers
{
	const TCHAR* TestRoot = TEXT("/Game/StoryFlowTargetPathTests");

	FString Under(const TCHAR* RelativePackageName)
	{
		return FString(TestRoot) / RelativePackageName;
	}

	FString FixtureDir()
	{
		return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Temp/StoryFlowTargetPathFixture"));
	}

	FString BuildDir()
	{
		return FPaths::Combine(FixtureDir(), TEXT("build"));
	}

	void CleanUp()
	{
		UEditorAssetLibrary::DeleteDirectory(TestRoot);
		IFileManager::Get().DeleteDirectory(*FixtureDir(), /*RequireExists*/ false, /*Tree*/ true);
	}

	TSharedPtr<FJsonObject> ScriptJson()
	{
		TSharedPtr<FJsonObject> JsonObject;
		FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(TEXT(R"JSON({"startNode":"0","nodes":{"0":{"type":"start","id":"0"}}})JSON")), JsonObject);
		return JsonObject;
	}

	/** A 2x2 24-bit BMP, black. */
	bool WriteBmp(const FString& Path)
	{
		TArray<uint8> Bytes = {
			'B', 'M', 70, 0, 0, 0, 0, 0, 0, 0, 54, 0, 0, 0,              // file header: 70 bytes, pixels from byte 54
			40, 0, 0, 0, 2, 0, 0, 0, 2, 0, 0, 0, 1, 0, 24, 0,            // info header: 2x2, one plane, 24 bits a pixel
			0, 0, 0, 0, 16, 0, 0, 0, 0x13, 0x0B, 0, 0, 0x13, 0x0B, 0, 0, // uncompressed, 16 bytes of pixels, 72 dpi
			0, 0, 0, 0, 0, 0, 0, 0 };                                    // no palette
		Bytes.AddZeroed(16); // two rows of two pixels, each row padded to 8 bytes
		return FFileHelper::SaveArrayToFile(Bytes, *Path);
	}

	/** A build whose global variables use one image, images/hero.bmp, which the import puts at Textures/images_hero. */
	bool WriteImageBuild()
	{
		const FString Dir = BuildDir();
		return FFileHelper::SaveStringToFile(TEXT(R"JSON({"version":"1.0","apiVersion":"1"})JSON"), *FPaths::Combine(Dir, TEXT("project.json")))
			&& FFileHelper::SaveStringToFile(TEXT(R"JSON({"variables":{},"assets":{"asset_image_1":{"id":"asset_image_1","type":"image","path":"images/hero.bmp"}}})JSON"),
				*FPaths::Combine(Dir, TEXT("global-variables.json")))
			&& WriteBmp(FPaths::Combine(Dir, TEXT("images/hero.bmp")));
	}

	/** Import a BMP named FileName into the folder PackagePath, as a user dropping it there would: a texture named after the file. */
	UTexture2D* ImportTexture(const FString& PackagePath, const TCHAR* FileName)
	{
		const FString Source = FPaths::Combine(FixtureDir(), FileName);
		if (!WriteBmp(Source))
		{
			return nullptr;
		}
		UTextureFactory* Factory = NewObject<UTextureFactory>();
		Factory->SuppressImportOverwriteDialog();
		IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
		const TArray<UObject*> Imported = AssetTools.ImportAssets({ Source }, PackagePath, Factory, /*bSyncToBrowser*/ false);
		return Imported.Num() == 1 ? Cast<UTexture2D>(Imported[0]) : nullptr;
	}

	bool SavePackageOf(UObject* Asset)
	{
		UPackage* Package = Asset->GetOutermost();
		const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		SaveArgs.Error = GWarn;
		return UPackage::SavePackage(Package, Asset, *Filename, SaveArgs);
	}

	/**
	 * Rename Asset to NewPackageName keeping a redirector at its old path, as a rename under revision control always
	 * does, and save both packages. These are the editor's own two steps (FAssetRenameManager::PerformAssetRename): the
	 * rename, then registering the old path's redirection, without fixing up anything that still names the old path.
	 * False if any step fails.
	 */
	bool RenameLeavingRedirector(UObject* Asset, const FString& NewPackageName)
	{
		const FString OldObjectPath = Asset->GetPathName();
		ObjectTools::FPackageGroupName Destination;
		Destination.PackageName = NewPackageName;
		Destination.ObjectName = FPackageName::GetShortName(NewPackageName);
		TSet<UPackage*> PackagesRefusedToFullyLoad;
		FText Error;
		if (!ObjectTools::RenameSingleObject(Asset, Destination, PackagesRefusedToFullyLoad, Error, nullptr, /*bLeaveRedirector*/ true))
		{
			return false;
		}
		TMap<FSoftObjectPath, FSoftObjectPath> Redirection;
		Redirection.Add(FSoftObjectPath(OldObjectPath), FSoftObjectPath(Asset->GetPathName()));
		FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get().RenameReferencingSoftObjectPaths({}, Redirection);
		UObjectRedirector* Redirector = FindObject<UObjectRedirector>(nullptr, *OldObjectPath);
		return Redirector && SavePackageOf(Asset) && SavePackageOf(Redirector);
	}

	/** What the asset registry holds at PackageName, loaded or on disk. */
	TArray<FAssetData> AssetsAt(const FString& PackageName)
	{
		TArray<FAssetData> Assets;
		IAssetRegistry::GetChecked().GetAssetsByPackageName(FName(*PackageName), Assets);
		return Assets;
	}

	bool IsRedirectorAt(const FString& PackageName)
	{
		const TArray<FAssetData> Assets = AssetsAt(PackageName);
		return Assets.Num() == 1 && Assets[0].IsRedirector();
	}

	/** True when the registry holds exactly one asset at PackageName and it is a Class, not a redirector. */
	bool IsOnlyAssetAt(const FString& PackageName, const UClass* Class)
	{
		const TArray<FAssetData> Assets = AssetsAt(PackageName);
		return Assets.Num() == 1 && !Assets[0].IsRedirector() && Assets[0].IsInstanceOf(Class);
	}

	FString FileHash(const FString& PackageName)
	{
		return LexToString(FMD5Hash::HashFile(*FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension())));
	}

	/**
	 * The message dialogs the editor opened while it lives. Every FMessageDialog::Open logs a line, shown or not: in an
	 * unattended run the dialog takes its default answer at once, where an editor in use would wait on it.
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

		FString Opened()
		{
			FScopeLock Lock(&Guard);
			return FString::Join(Lines, TEXT("|"));
		}

	private:
		FCriticalSection Guard;
		TArray<FString> Lines;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowImportRedirectorAtTargetTest,
	"StoryFlow.Import.RedirectorAtTarget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowImportRedirectorAtTargetTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowImportTargetPathTestHelpers;

	// Start from nothing, so a redirector a previous run left cannot pass for one made here.
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	const TSharedPtr<FJsonObject> Script = ScriptJson();
	if (!TestTrue(TEXT("the script JSON parses"), Script.IsValid()))
	{
		return false;
	}

	// A script renamed away leaves a redirector at its computed path, and nothing references it: the next import
	// removes it and creates the script there.
	const FString UnreferencedPath = Under(TEXT("unreferenced/subject"));
	UStoryFlowScriptAsset* RenamedAway = UStoryFlowImporter::ImportScriptFromJson(Script, TEXT("unreferenced/subject"), TestRoot);
	if (!TestNotNull(TEXT("the first script is imported"), RenamedAway)
		|| !TestTrue(TEXT("renaming it away leaves a redirector at its path"),
			RenameLeavingRedirector(RenamedAway, Under(TEXT("unreferenced/renamed"))) && IsRedirectorAt(UnreferencedPath)))
	{
		return false;
	}
	UStoryFlowScriptAsset* Imported = UStoryFlowImporter::ImportScriptFromJson(Script, TEXT("unreferenced/subject"), TestRoot);
	if (TestNotNull(TEXT("the script is imported where the redirector was"), Imported))
	{
		TestEqual(TEXT("at its computed path"), Imported->GetOutermost()->GetName(), UnreferencedPath);
		TestTrue(TEXT("as a new asset, not the one renamed away"), Imported != RenamedAway);
		TestTrue(TEXT("its .uasset is written"), FPackageName::DoesPackageExist(UnreferencedPath));
	}
	TestTrue(TEXT("the registry holds only the script at that path"), IsOnlyAssetAt(UnreferencedPath, UStoryFlowScriptAsset::StaticClass()));
	TestEqual(TEXT("the renamed script stays where it went"), RenamedAway->GetOutermost()->GetName(), Under(TEXT("unreferenced/renamed")));

	// A redirector something still references stays: deleting it would break that reference, and the engine's fix-up
	// stops on a dialog, which a sync never opens. The script is skipped with an error naming the path, and neither the
	// redirector nor what references it is touched.
	const FString ReferencedPath = Under(TEXT("referenced/subject"));
	const FString ReferencerPath = Under(TEXT("referenced/Referencer"));
	UStoryFlowScriptAsset* ReferencedScript = UStoryFlowImporter::ImportScriptFromJson(Script, TEXT("referenced/subject"), TestRoot);
	if (!TestNotNull(TEXT("the referenced script is imported"), ReferencedScript))
	{
		return false;
	}
	// Saved before the rename, so its file still names the old path, as a referencer the rename could not fix up does.
	UStoryFlowProjectAsset* Referencer = NewObject<UStoryFlowProjectAsset>(CreatePackage(*ReferencerPath), TEXT("Referencer"), RF_Public | RF_Standalone);
	Referencer->Scripts.Add(TEXT("referenced/subject"), ReferencedScript);
	FAssetRegistryModule::AssetCreated(Referencer);
	if (!TestTrue(TEXT("the referencer is saved"), SavePackageOf(Referencer))
		|| !TestTrue(TEXT("renaming the referenced script away leaves a redirector at its path"),
			RenameLeavingRedirector(ReferencedScript, Under(TEXT("referenced/renamed"))) && IsRedirectorAt(ReferencedPath)))
	{
		return false;
	}
	IAssetRegistry::GetChecked().ScanPathsSynchronous({ FString(TestRoot) }, /*bForceRescan*/ true);
	TArray<FName> Referencers;
	IAssetRegistry::GetChecked().GetReferencers(FName(*ReferencedPath), Referencers);
	if (!TestTrue(TEXT("the registry sees the referencer naming the redirector"), Referencers.Contains(FName(*ReferencerPath))))
	{
		return false;
	}
	const FString ReferencerBytes = FileHash(ReferencerPath);

	AddExpectedError(ReferencedPath, EAutomationExpectedErrorFlags::Contains, 1);
	TestNull(TEXT("the script is not imported over a redirector something references"),
		UStoryFlowImporter::ImportScriptFromJson(Script, TEXT("referenced/subject"), TestRoot));
	TestTrue(TEXT("the referenced redirector stays"), IsRedirectorAt(ReferencedPath));
	TestEqual(TEXT("the referencer's file is untouched"), FileHash(ReferencerPath), ReferencerBytes);
	TestTrue(TEXT("the referencer still holds the renamed script"), Referencer->Scripts.FindRef(TEXT("referenced/subject")) == ReferencedScript);

	// An image renamed away leaves a redirector at the image's computed path the same way: the next sync removes it
	// and imports the image there.
	const FString ImagePath = Under(TEXT("Textures/images_hero"));
	UTexture2D* RenamedImage = ImportTexture(Under(TEXT("Textures")), TEXT("images_hero.bmp"));
	if (!TestNotNull(TEXT("an image is imported at the image's computed path"), RenamedImage)
		|| !TestTrue(TEXT("renaming it away leaves a redirector there"),
			RenameLeavingRedirector(RenamedImage, Under(TEXT("Textures/renamed_hero"))) && IsRedirectorAt(ImagePath))
		|| !TestTrue(TEXT("the build is written"), WriteImageBuild()))
	{
		return false;
	}
	UStoryFlowProjectAsset* Project = UStoryFlowImporter::ImportProject(BuildDir(), TestRoot);
	UObject* Image = Project ? Project->ResolvedAssets.FindRef(TEXT("asset_image_1")).Get() : nullptr;
	if (TestTrue(TEXT("the image is imported where the redirector was"), Cast<UTexture2D>(Image) != nullptr))
	{
		TestEqual(TEXT("at its computed path"), Image->GetOutermost()->GetName(), ImagePath);
		TestTrue(TEXT("as a new texture, not the one renamed away"), Image != RenamedImage);
	}
	TestTrue(TEXT("the registry holds only the texture at that path"), IsOnlyAssetAt(ImagePath, UTexture2D::StaticClass()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowImportForeignAssetAtTargetTest,
	"StoryFlow.Import.ForeignAssetAtTarget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowImportForeignAssetAtTargetTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowImportTargetPathTestHelpers;

	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	const TSharedPtr<FJsonObject> Script = ScriptJson();
	if (!TestTrue(TEXT("the script JSON parses"), Script.IsValid()))
	{
		return false;
	}

	// A texture the user imported where a script's computed path falls: the script is refused with an error naming
	// the path, and the texture is neither created over nor written.
	const FString ScriptPath = Under(TEXT("foreign/subject"));
	UTexture2D* Texture = ImportTexture(Under(TEXT("foreign")), TEXT("subject.bmp"));
	if (!TestNotNull(TEXT("a texture is imported at the script's computed path"), Texture)
		|| !TestTrue(TEXT("and saved"), SavePackageOf(Texture)))
	{
		return false;
	}
	const FString TextureBytes = FileHash(ScriptPath);

	AddExpectedError(ScriptPath, EAutomationExpectedErrorFlags::Contains, 1);
	TestNull(TEXT("the script is not imported over the texture"),
		UStoryFlowImporter::ImportScriptFromJson(Script, TEXT("foreign/subject"), TestRoot));
	TestTrue(TEXT("the texture is still the asset at that path"), FindObject<UTexture2D>(nullptr, *(ScriptPath + TEXT(".subject"))) == Texture);
	TestTrue(TEXT("the registry holds only the texture there"), IsOnlyAssetAt(ScriptPath, UTexture2D::StaticClass()));
	TestFalse(TEXT("the texture's package is not dirtied"), Texture->GetOutermost()->IsDirty());
	TestEqual(TEXT("the texture's file is untouched"), FileHash(ScriptPath), TextureBytes);

	// The other way round: a script asset where an image's computed path falls. The image is left unresolved with an
	// error naming the path, and nothing is imported beside it.
	const FString ImagePath = Under(TEXT("Textures/images_hero"));
	UStoryFlowScriptAsset* Occupant = UStoryFlowImporter::ImportScriptFromJson(Script, TEXT("images_hero"), Under(TEXT("Textures")));
	if (!TestNotNull(TEXT("a script asset is imported at the image's computed path"), Occupant)
		|| !TestTrue(TEXT("the build is written"), WriteImageBuild()))
	{
		return false;
	}
	AddExpectedError(ImagePath, EAutomationExpectedErrorFlags::Contains, 1);
	UStoryFlowProjectAsset* Project = UStoryFlowImporter::ImportProject(BuildDir(), TestRoot);
	if (TestNotNull(TEXT("the project still imports"), Project))
	{
		TestFalse(TEXT("the image is left unresolved"), Project->ResolvedAssets.Contains(TEXT("asset_image_1")));
	}
	TestTrue(TEXT("the script asset is still at that path"), FindObject<UStoryFlowScriptAsset>(nullptr, *(ImagePath + TEXT(".images_hero"))) == Occupant);
	TestFalse(TEXT("nothing is imported under the image's file name either"), UEditorAssetLibrary::DoesAssetExist(Under(TEXT("Textures/hero"))));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowImportRedirectorAtTargetNeverAsksTest,
	"StoryFlow.Import.RedirectorAtTargetNeverAsks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowImportRedirectorAtTargetNeverAsksTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowImportTargetPathTestHelpers;

	CleanUp();
	FDelegateHandle Veto;
	ON_SCOPE_EXIT
	{
		FEditorDelegates::OnAssetsCanDelete.Remove(Veto);
		StoryFlowSourceControl::SetTestOverrides(TOptional<StoryFlowSourceControl::FTestOverrides>());
		CleanUp();
	};

	const TSharedPtr<FJsonObject> Script = ScriptJson();
	if (!TestTrue(TEXT("the script JSON parses"), Script.IsValid()))
	{
		return false;
	}

	// Two scripts renamed away, each leaving a redirector nothing references at its computed path
	const FString VetoedPath = Under(TEXT("vetoed/subject"));
	const FString CheckedOutPath = Under(TEXT("checkedout/subject"));
	for (const TCHAR* Folder : { TEXT("vetoed"), TEXT("checkedout") })
	{
		const FString Path = FString(Folder) / TEXT("subject");
		UStoryFlowScriptAsset* RenamedAway = UStoryFlowImporter::ImportScriptFromJson(Script, Path, TestRoot);
		if (!TestNotNull(*FString::Printf(TEXT("%s: the first script is imported"), Folder), RenamedAway)
			|| !TestTrue(*FString::Printf(TEXT("%s: renaming it away leaves a redirector at its path"), Folder),
				RenameLeavingRedirector(RenamedAway, Under(*(FString(Folder) / TEXT("renamed")))) && IsRedirectorAt(Under(*Path))))
		{
			return false;
		}
	}

	// The editor refuses to delete anything in the test folder right now, as revision control may from UE 5.5. The
	// editor's own delete would open a dialog to say so; the import never gets that far.
	Veto = FEditorDelegates::OnAssetsCanDelete.AddLambda([](const TArray<UObject*>& Objects, FCanDeleteAssetResult& Result)
	{
		for (const UObject* Object : Objects)
		{
			if (Object && Object->GetOutermost()->GetName().StartsWith(FString(TestRoot) + TEXT("/")))
			{
				Result.Set(false);
			}
		}
	});
	FDialogLines Dialogs;
	AddExpectedError(FString::Printf(TEXT("Could not import to %s: a redirector is at that path and could not be removed because the editor does not allow removing it right now"), *VetoedPath),
		EAutomationExpectedErrorFlags::Contains, 1);
	TestNull(TEXT("refused by the editor: the script is not imported"), UStoryFlowImporter::ImportScriptFromJson(Script, TEXT("vetoed/subject"), TestRoot));
	TestTrue(TEXT("refused by the editor: the redirector stays"), IsRedirectorAt(VetoedPath));
	TestEqual(TEXT("refused by the editor: no dialog opened"), Dialogs.Opened(), FString());
	FEditorDelegates::OnAssetsCanDelete.Remove(Veto);

	// Revision control: a teammate has the redirector's file checked out
	StoryFlowSourceControl::FTestOverrides Overrides;
	Overrides.CanDelete = [](const FString& Filename, FString& OutReason)
	{
		OutReason = TEXT("its file is checked out by TestUser");
		return false;
	};
	StoryFlowSourceControl::SetTestOverrides(Overrides);
	AddExpectedError(FString::Printf(TEXT("Could not import to %s: a redirector is at that path and could not be removed because its file is checked out by TestUser"), *CheckedOutPath),
		EAutomationExpectedErrorFlags::Contains, 1);
	TestNull(TEXT("checked out elsewhere: the script is not imported"), UStoryFlowImporter::ImportScriptFromJson(Script, TEXT("checkedout/subject"), TestRoot));
	TestTrue(TEXT("checked out elsewhere: the redirector stays"), IsRedirectorAt(CheckedOutPath));
	TestEqual(TEXT("checked out elsewhere: no dialog opened"), Dialogs.Opened(), FString());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
