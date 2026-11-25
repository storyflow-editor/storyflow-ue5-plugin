// Copyright 2026 StoryFlow. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Data/StoryFlowCharacterAsset.h"
#include "Data/StoryFlowProjectAsset.h"
#include "Data/StoryFlowScriptAsset.h"
#include "Import/StoryFlowImporter.h"
#include "Import/StoryFlowReconcile.h"
#include "SourceControl/StoryFlowSourceControlUtils.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "EditorAssetLibrary.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/ObjectVersion.h"
#include "UObject/Package.h"

/**
 * Tests the importer's revision-control contract via the test seam in
 * StoryFlowSourceControl: EnsureWritable runs before every save attempt and
 * a refusal skips the save (import continues), MarkForAdd runs after a save
 * that created a new file and never for overwrites or skipped saves. And,
 * against a stand-in provider, a missing file open for delete is reverted and
 * checked out before the write instead of being written as a new file. A
 * sync's moves and removals ask CanMove and CanDelete first, and keep what
 * they refuse.
 *
 * Run via: Session Frontend > Automation > "StoryFlow.SourceControl", or
 *   UnrealEditor-Cmd.exe StoryFlow.uproject -ExecCmds="Automation RunTests StoryFlow.SourceControl" -TestExit="Automation Test Queue Empty" -unattended -nullrhi
 */

namespace StoryFlowSourceControlTestHelpers
{
	const TCHAR* TestRoot = TEXT("/Game/StoryFlowSourceControlTests");

	TSharedPtr<FJsonObject> ParseJson(const FString& Json)
	{
		TSharedPtr<FJsonObject> JsonObject;
		TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		FJsonSerializer::Deserialize(Reader, JsonObject);
		return JsonObject;
	}

	TSharedPtr<FJsonObject> ScriptV1()
	{
		return ParseJson(TEXT(R"JSON({"startNode":"0","nodes":{"0":{"type":"start","id":"0"}}})JSON"));
	}

	TSharedPtr<FJsonObject> ScriptV2()
	{
		return ParseJson(TEXT(R"JSON({"startNode":"0","nodes":{"0":{"type":"start","id":"0"},"1":{"type":"end","id":"1"}}})JSON"));
	}

	/** Installs overrides and restores the real behavior when leaving scope. */
	struct FScopedOverrides
	{
		explicit FScopedOverrides(const StoryFlowSourceControl::FTestOverrides& Overrides)
		{
			StoryFlowSourceControl::SetTestOverrides(Overrides);
		}
		~FScopedOverrides()
		{
			StoryFlowSourceControl::SetTestOverrides(TOptional<StoryFlowSourceControl::FTestOverrides>());
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowSourceControlSeamContractTest,
	"StoryFlow.SourceControl.SeamContract",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowSourceControlSeamContractTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowSourceControlTestHelpers;

	// Clean slate (a crashed prior run leaves assets behind)
	UEditorAssetLibrary::DeleteDirectory(TestRoot);

	int32 EnsureWritableCalls = 0;
	TArray<FString> MarkedForAdd;

	StoryFlowSourceControl::FTestOverrides Overrides;
	Overrides.EnsureWritable = [&EnsureWritableCalls](const FString&, FString&) { ++EnsureWritableCalls; return true; };
	Overrides.MarkForAdd = [&MarkedForAdd](const FString& Filename, FString&) { MarkedForAdd.Add(Filename); return true; };
	FScopedOverrides Scope(Overrides);

	// Fresh asset: EnsureWritable consulted, new file marked for add
	UStoryFlowScriptAsset* First = UStoryFlowImporter::ImportScriptFromJson(ScriptV1(), TEXT("sc/contract"), TestRoot);
	if (!TestNotNull(TEXT("initial import succeeds"), First))
	{
		return false;
	}
	TestEqual(TEXT("fresh save consults EnsureWritable once"), EnsureWritableCalls, 1);
	if (TestEqual(TEXT("fresh save marks the new file for add once"), MarkedForAdd.Num(), 1))
	{
		TestTrue(TEXT("marked file is the script's .uasset"), MarkedForAdd[0].EndsWith(TEXT("contract.uasset")));
	}

	// Unchanged re-import: save skipped, seam untouched
	UStoryFlowImporter::ImportScriptFromJson(ScriptV1(), TEXT("sc/contract"), TestRoot);
	TestEqual(TEXT("skipped save does not consult EnsureWritable"), EnsureWritableCalls, 1);
	TestEqual(TEXT("skipped save does not mark for add"), MarkedForAdd.Num(), 1);

	// Changed re-import over an existing file: checkout consulted, no new add
	UStoryFlowImporter::ImportScriptFromJson(ScriptV2(), TEXT("sc/contract"), TestRoot);
	TestEqual(TEXT("overwrite consults EnsureWritable again"), EnsureWritableCalls, 2);
	TestEqual(TEXT("overwrite of an existing file is not marked for add"), MarkedForAdd.Num(), 1);

	UEditorAssetLibrary::DeleteDirectory(TestRoot);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowSourceControlCheckoutFailureTest,
	"StoryFlow.SourceControl.CheckoutFailureSkipsSave",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowSourceControlCheckoutFailureTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowSourceControlTestHelpers;

	// Clean slate
	UEditorAssetLibrary::DeleteDirectory(TestRoot);

	// One scope covering every import below, so none of them can reach the real
	// provider on a machine with revision control enabled (that would check out
	// or p4-add these throwaway test assets). The refusal is toggled through
	// bRefuseCheckout rather than by installing a second FScopedOverrides:
	// nesting would not work, because leaving the inner scope restores an unset
	// optional and so wipes the outer one.
	bool bRefuseCheckout = false;
	int32 MarkForAddCalls = 0;

	StoryFlowSourceControl::FTestOverrides Overrides;
	Overrides.EnsureWritable = [&bRefuseCheckout](const FString&, FString& OutError)
	{
		if (bRefuseCheckout)
		{
			OutError = TEXT("checked out by TestUser");
			return false;
		}
		return true;
	};
	Overrides.MarkForAdd = [&MarkForAddCalls](const FString&, FString&) { ++MarkForAddCalls; return true; };
	FScopedOverrides Scope(Overrides);

	// Import normally first so the file exists on disk
	UStoryFlowScriptAsset* First = UStoryFlowImporter::ImportScriptFromJson(ScriptV1(), TEXT("sc/lockedfile"), TestRoot);
	if (!TestNotNull(TEXT("initial import succeeds"), First))
	{
		return false;
	}
	TestEqual(TEXT("creating the file marks it for add once"), MarkForAddCalls, 1);

	FString PackageFileName;
	if (!TestTrue(TEXT("package maps to a filename"),
		FPackageName::TryConvertLongPackageNameToFilename(First->GetOutermost()->GetName(), PackageFileName, FPackageName::GetAssetPackageExtension())))
	{
		return false;
	}
	// Read the baseline explicitly, so a byte comparison below cannot pass by
	// comparing two empty arrays from failed reads.
	TArray<uint8> BytesBefore;
	if (!TestTrue(TEXT("saved package reads back from disk"), FFileHelper::LoadFileToArray(BytesBefore, *PackageFileName)))
	{
		return false;
	}
	if (!TestTrue(TEXT("saved package is not empty"), BytesBefore.Num() > 0))
	{
		return false;
	}

	// A refused checkout must be reported once, skip the write and keep going
	AddExpectedError(TEXT("checked out by TestUser"), EAutomationExpectedErrorFlags::Contains, 1);
	bRefuseCheckout = true;
	UStoryFlowScriptAsset* Refused = UStoryFlowImporter::ImportScriptFromJson(ScriptV2(), TEXT("sc/lockedfile"), TestRoot);
	TestNotNull(TEXT("import survives a refused checkout"), Refused);
	TArray<uint8> BytesAfter;
	TestTrue(TEXT("package still reads back after a refused checkout"), FFileHelper::LoadFileToArray(BytesAfter, *PackageFileName));
	TestTrue(TEXT("refused checkout leaves the file untouched"), BytesBefore == BytesAfter);
	TestEqual(TEXT("refused checkout does not mark for add"), MarkForAddCalls, 1);

	// With the refusal gone, the same source must save (failed save cleared the hash)
	bRefuseCheckout = false;
	UStoryFlowScriptAsset* Retried = UStoryFlowImporter::ImportScriptFromJson(ScriptV2(), TEXT("sc/lockedfile"), TestRoot);
	TestNotNull(TEXT("retry import succeeds"), Retried);
	TArray<uint8> BytesRetried;
	TestTrue(TEXT("package reads back after the retry"), FFileHelper::LoadFileToArray(BytesRetried, *PackageFileName));
	TestTrue(TEXT("retry actually rewrote the file"), BytesBefore != BytesRetried);
	TestEqual(TEXT("rewriting an existing file does not mark for add"), MarkForAddCalls, 1);

	UEditorAssetLibrary::DeleteDirectory(TestRoot);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowSourceControlPendingDeleteTest,
	"StoryFlow.SourceControl.PendingDeleteRevertedBeforeSave",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowSourceControlPendingDeleteTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowSourceControlTestHelpers;

	// Clean slate
	UEditorAssetLibrary::DeleteDirectory(TestRoot);

	// The real EnsureWritable against a stand-in provider. The file at sc/recreated is in the depot, open for delete and
	// gone locally, as an import leaves it after removing a redirector there under revision control (p4 delete takes
	// the local copy). Reverting puts the depot's copy back, as p4 revert does. Any other file is new to the depot.
	//
	// Like a real provider, the stand-in knows a file only by its full path. Given the relative one the save starts
	// from, USourceControlHelpers qualifies a missing file against the engine's folder, where no provider has it, so
	// the pending delete would go unseen.
	const FString RecreatedFile = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("StoryFlowSourceControlTests/sc/recreated.uasset"));
	const FString FreshFile = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("StoryFlowSourceControlTests/sc/fresh.uasset"));
	const FString DepotCopy = TEXT("the depot's copy");
	bool bOpenForDelete = true;
	bool bCheckedOut = false;
	TArray<FString> Operations;
	TArray<FString> MarkedForAdd;
	TSet<FString> PathsGiven;

	// What the file holds when an operation runs
	auto Holding = [&DepotCopy](const FString& Filename) -> FString
	{
		TArray<uint8> Bytes;
		if (!FPaths::FileExists(Filename) || !FFileHelper::LoadFileToArray(Bytes, *Filename))
		{
			return TEXT("nothing");
		}
		uint32 Tag = 0;
		FMemory::Memcpy(&Tag, Bytes.GetData(), FMath::Min(Bytes.Num(), 4));
		if (Tag == PACKAGE_FILE_TAG)
		{
			return TEXT("a package");
		}
		FString Text;
		FFileHelper::LoadFileToString(Text, *Filename);
		return Text == DepotCopy ? TEXT("the depot's copy") : TEXT("something else");
	};

	StoryFlowSourceControl::FTestOverrides Overrides;
	Overrides.QueryFileState = [&](const FString& Filename)
	{
		PathsGiven.Add(Filename);
		FSourceControlState State;
		State.bIsValid = true;
		if (Filename == RecreatedFile)
		{
			State.bIsSourceControlled = true;
			State.bIsDeleted = bOpenForDelete;
			State.bIsCheckedOut = bCheckedOut;
			State.bCanCheckOut = !bOpenForDelete && !bCheckedOut;
		}
		return State;
	};
	Overrides.RevertFile = [&](const FString& Filename)
	{
		PathsGiven.Add(Filename);
		Operations.Add(TEXT("revert over ") + Holding(Filename));
		bOpenForDelete = false;
		return FFileHelper::SaveStringToFile(DepotCopy, *Filename);
	};
	Overrides.CheckOutFile = [&](const FString& Filename)
	{
		PathsGiven.Add(Filename);
		Operations.Add(TEXT("check out over ") + Holding(Filename));
		bCheckedOut = true;
		return true;
	};
	Overrides.MarkForAdd = [&MarkedForAdd](const FString& Filename, FString&) { MarkedForAdd.Add(Filename); return true; };
	FScopedOverrides Scope(Overrides);

	// The script is written where the removed redirector was: its pending delete is reverted and the file checked out
	// before the write, so the changelist holds an edit of the file and no delete, and it is not marked for add.
	UStoryFlowScriptAsset* Recreated = UStoryFlowImporter::ImportScriptFromJson(ScriptV1(), TEXT("sc/recreated"), TestRoot);
	if (!TestNotNull(TEXT("the script is imported"), Recreated))
	{
		return false;
	}
	if (TestEqual(TEXT("two provider operations"), Operations.Num(), 2))
	{
		TestEqual(TEXT("first the pending delete is reverted, while the file is gone"), Operations[0], FString(TEXT("revert over nothing")));
		TestEqual(TEXT("then the copy it put back is checked out, before the write"), Operations[1], FString(TEXT("check out over the depot's copy")));
	}
	TestEqual(TEXT("then the script is written over it"), Holding(RecreatedFile), FString(TEXT("a package")));
	TestFalse(TEXT("the recreated file is not marked for add"),
		MarkedForAdd.ContainsByPredicate([](const FString& Filename) { return Filename.EndsWith(TEXT("recreated.uasset")); }));

	// A new file the depot does not know is neither reverted nor checked out, and is marked for add as before.
	TestNotNull(TEXT("a new script is imported"), UStoryFlowImporter::ImportScriptFromJson(ScriptV1(), TEXT("sc/fresh"), TestRoot));
	TestEqual(TEXT("no provider operation for a new file"), Operations.Num(), 2);
	if (TestEqual(TEXT("one file is marked for add"), MarkedForAdd.Num(), 1))
	{
		TestEqual(TEXT("the new script's file, by its full path"), MarkedForAdd[0], FreshFile);
	}

	// Every path the provider was given is a full one: the recreated file's and the new file's, nothing else.
	TestTrue(TEXT("the provider is given the recreated file's full path"), PathsGiven.Contains(RecreatedFile));
	TestTrue(TEXT("the provider is given the new file's full path"), PathsGiven.Contains(FreshFile));
	TestEqual(TEXT("the provider is given no other path"), PathsGiven.Num(), 2);

	UEditorAssetLibrary::DeleteDirectory(TestRoot);
	return true;
}

namespace StoryFlowSourceControlTestHelpers
{
	/** Files written for the move and delete checks, which look at a file only when it is on disk. */
	FString ChecksDir()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Temp/StoryFlowMoveDeleteChecks"));
	}

	/**
	 * A build that lists its contents, with the hero at HeroKey and the villain when asked for, into ProjectId's sync
	 * folder in /Game/StoryFlowSourceControlTests/StoryFlow.
	 */
	bool WriteCharacterBuild(const FString& BuildDir, const TCHAR* Modified, const TCHAR* HeroKey, bool bWithVillain)
	{
		const FString HeroJsonKey = FString(HeroKey).Replace(TEXT("\\"), TEXT("\\\\"));
		const FString Project = FString::Printf(TEXT(R"JSON({"version":"1.8.3","apiVersion":"1.0","metadata":{"modified":"%s"},"startupScript":"main.json","projectId":"6f1c2a4e-8b3d-4c5e-9f70-1a2b3c4d5e6f","dataOnly":false,"contents":{"scripts":[{"path":"main.json","id":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"}],"media":[]}})JSON"), Modified);
		const FString Characters = FString::Printf(TEXT(R"JSON({"characters":{"%s":{"name":"Hero"}%s}})JSON"), *HeroJsonKey,
			bWithVillain ? TEXT(R"JSON(,"characters\\villain.sfc":{"name":"Villain"})JSON") : TEXT(""));
		const FString Index = FString::Printf(TEXT(R"JSON({"schemaVersion":"1","characters":{"da_hero0001":"%s"%s}})JSON"), *HeroJsonKey,
			bWithVillain ? TEXT(R"JSON(,"da_villain02":"characters\\villain.sfc")JSON") : TEXT(""));
		IFileManager::Get().DeleteDirectory(*BuildDir, /*RequireExists*/ false, /*Tree*/ true);
		return FFileHelper::SaveStringToFile(Project, *FPaths::Combine(BuildDir, TEXT("project.json")))
			&& FFileHelper::SaveStringToFile(TEXT(R"JSON({"id":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa","startNode":"0","nodes":{"0":{"type":"start","id":"0"}}})JSON"), *FPaths::Combine(BuildDir, TEXT("main.json")))
			&& FFileHelper::SaveStringToFile(Characters, *FPaths::Combine(BuildDir, TEXT("characters.json")))
			&& FFileHelper::SaveStringToFile(Index, *FPaths::Combine(BuildDir, TEXT("character-index.json")))
			&& FFileHelper::SaveStringToFile(TEXT(R"JSON({"dataAssets":{}})JSON"), *FPaths::Combine(BuildDir, TEXT("data-assets.json")));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowSourceControlMoveAndDeleteChecksTest,
	"StoryFlow.SourceControl.MoveAndDeleteChecks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowSourceControlMoveAndDeleteChecksTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowSourceControlTestHelpers;

	const FString Dir = ChecksDir();
	const FString Theirs = Dir / TEXT("theirs.uasset");
	const FString Stale = Dir / TEXT("stale.uasset");
	const FString Mine = Dir / TEXT("mine.uasset");
	const FString Added = Dir / TEXT("added.uasset");
	const FString Untracked = Dir / TEXT("untracked.uasset");
	const FString ReadOnly = Dir / TEXT("readonly.uasset");
	IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
	ON_SCOPE_EXIT
	{
		PlatformFile.SetReadOnly(*ReadOnly, false);
		IFileManager::Get().DeleteDirectory(*Dir, /*RequireExists*/ false, /*Tree*/ true);
	};
	for (const FString& File : { Theirs, Stale, Mine, Added, Untracked, ReadOnly })
	{
		if (!TestTrue(TEXT("a checked file is written"), FFileHelper::SaveStringToFile(TEXT("package"), *File)))
		{
			return false;
		}
	}
	PlatformFile.SetReadOnly(*ReadOnly, true);
	FString Reason;

	// With revision control off, only a read-only file stops anything: the editor would ask whether to delete it, and
	// a move refuses to make it writable, its own or that of a file that refers to it.
	if (!USourceControlHelpers::IsEnabled())
	{
		TestTrue(TEXT("off: a writable file can be deleted"), StoryFlowSourceControl::CanDelete(Mine, Reason));
		TestFalse(TEXT("off: a read-only file can't be deleted without asking"), StoryFlowSourceControl::CanDelete(ReadOnly, Reason));
		TestTrue(TEXT("off: the reason says it is read-only"), Reason.Contains(TEXT("read-only")));
		TestTrue(TEXT("off: a writable asset with writable referencers can move"), StoryFlowSourceControl::CanMove(Mine, { Untracked }, Reason));
		TestFalse(TEXT("off: a read-only asset can't move"), StoryFlowSourceControl::CanMove(ReadOnly, {}, Reason));
		TestFalse(TEXT("off: an asset whose referencer is read-only can't move"), StoryFlowSourceControl::CanMove(Mine, { ReadOnly }, Reason));
		TestTrue(TEXT("off: the reason names the read-only file"), Reason.Contains(TEXT("readonly.uasset")));
		TestTrue(TEXT("off: a file not on disk has nothing to check"), StoryFlowSourceControl::CanDelete(Dir / TEXT("gone.uasset"), Reason));
	}

	// Against a stand-in provider: a teammate's checkout and an out of date file stop both, and the provider is given
	// every file by its full path.
	TSet<FString> PathsGiven;
	StoryFlowSourceControl::FTestOverrides Overrides;
	Overrides.QueryFileState = [&](const FString& Filename)
	{
		PathsGiven.Add(Filename);
		FSourceControlState State;
		State.bIsValid = true;
		State.bIsCurrent = Filename != Stale;
		State.bIsSourceControlled = Filename != Untracked;
		State.bIsAdded = Filename == Added;
		State.bIsCheckedOut = Filename == Mine;
		State.bIsCheckedOutOther = Filename == Theirs;
		State.CheckedOutOther = Filename == Theirs ? TEXT("TestUser") : TEXT("");
		return State;
	};
	FScopedOverrides Scope(Overrides);

	TestFalse(TEXT("a file a teammate has checked out can't be deleted"), StoryFlowSourceControl::CanDelete(Theirs, Reason));
	TestTrue(TEXT("the reason names who has it"), Reason.Contains(TEXT("checked out by TestUser")));
	TestFalse(TEXT("an out of date file can't be deleted"), StoryFlowSourceControl::CanDelete(Stale, Reason));
	TestTrue(TEXT("the reason says it is out of date"), Reason.Contains(TEXT("latest revision")));
	TestTrue(TEXT("a file checked out here can be deleted"), StoryFlowSourceControl::CanDelete(Mine, Reason));
	TestTrue(TEXT("a file only added can be deleted"), StoryFlowSourceControl::CanDelete(Added, Reason));
	TestTrue(TEXT("an untracked file can be deleted"), StoryFlowSourceControl::CanDelete(Untracked, Reason));
	TestFalse(TEXT("a file a teammate has checked out can't move"), StoryFlowSourceControl::CanMove(Theirs, {}, Reason));
	TestFalse(TEXT("an out of date file can't move"), StoryFlowSourceControl::CanMove(Stale, {}, Reason));
	TestTrue(TEXT("a submitted asset moves leaving a redirector, so a referencer checked out elsewhere doesn't stop it"),
		StoryFlowSourceControl::CanMove(Mine, { Theirs }, Reason));
	TestFalse(TEXT("an asset only added has its referencers rewritten, so one checked out elsewhere stops it"),
		StoryFlowSourceControl::CanMove(Added, { Theirs }, Reason));

	const FString RelativeMine = FPaths::ProjectSavedDir() / TEXT("Temp/StoryFlowMoveDeleteChecks/mine.uasset");
	PathsGiven.Reset();
	StoryFlowSourceControl::CanDelete(RelativeMine, Reason);
	StoryFlowSourceControl::CanMove(RelativeMine, {}, Reason);
	TestTrue(TEXT("the provider is given the full path"), PathsGiven.Num() == 1 && PathsGiven.Contains(Mine));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowSourceControlRefusedMoveAndDeleteTest,
	"StoryFlow.SourceControl.RefusedMoveAndDeleteKeepTheAssets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowSourceControlRefusedMoveAndDeleteTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowSourceControlTestHelpers;

	const FString ContentRoot = FString(TestRoot) / TEXT("StoryFlow");
	const FString BuildDir = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Temp/StoryFlowSourceControlSyncFixture"));
	UEditorAssetLibrary::DeleteDirectory(TestRoot);
	ON_SCOPE_EXIT
	{
		UEditorAssetLibrary::DeleteDirectory(TestRoot);
		IFileManager::Get().DeleteDirectory(*BuildDir, /*RequireExists*/ false, /*Tree*/ true);
	};

	// Every save goes ahead, and revision control refuses each move and delete as a teammate's checkout would
	TArray<FString> AskedToMove;
	TArray<FString> AskedToDelete;
	StoryFlowSourceControl::FTestOverrides Overrides;
	Overrides.EnsureWritable = [](const FString&, FString&) { return true; };
	Overrides.MarkForAdd = [](const FString&, FString&) { return true; };
	Overrides.CanMove = [&AskedToMove](const FString& Filename, FString& OutReason)
	{
		AskedToMove.Add(Filename);
		OutReason = TEXT("its file is checked out by TestUser");
		return false;
	};
	Overrides.CanDelete = [&AskedToDelete](const FString& Filename, FString& OutReason)
	{
		AskedToDelete.Add(Filename);
		OutReason = TEXT("its file is checked out by TestUser");
		return false;
	};
	FScopedOverrides Scope(Overrides);

	FStoryFlowReconcileReport Report;
	if (!TestTrue(TEXT("the first build is written"), WriteCharacterBuild(BuildDir, TEXT("2026-11-17T09:00:00.000Z"), TEXT("characters\\hero.sfc"), true)))
	{
		return false;
	}
	UStoryFlowProjectAsset* Project = UStoryFlowImporter::ImportProject(BuildDir, ContentRoot, Report);
	const TWeakObjectPtr<UStoryFlowCharacterAsset> HeroAsset = Project ? Project->Characters.FindRef(TEXT("characters\\hero.sfc")) : nullptr;
	if (!TestTrue(TEXT("the first sync imports the hero"), HeroAsset.IsValid()))
	{
		return false;
	}
	const FString HeroPackage = HeroAsset->GetOutermost()->GetName();
	const FString VillainPackage = ContentRoot / TEXT("Characters/characters_villain");

	// The hero moves and the villain is deleted
	if (!TestTrue(TEXT("the second build is written"), WriteCharacterBuild(BuildDir, TEXT("2026-11-18T10:30:00.000Z"), TEXT("characters\\heroes\\hero.sfc"), false)))
	{
		return false;
	}
	Project = UStoryFlowImporter::ImportProject(BuildDir, ContentRoot, Report);
	if (!TestNotNull(TEXT("the second sync imports the project"), Project) || !TestTrue(TEXT("the hero's asset still exists"), HeroAsset.IsValid()))
	{
		return false;
	}
	TestTrue(TEXT("the move asked about the hero's file"), AskedToMove.ContainsByPredicate([](const FString& File) { return File.EndsWith(TEXT("characters_hero.uasset")); }));
	TestEqual(TEXT("the refused move leaves the hero's asset where it was"), HeroAsset->GetOutermost()->GetName(), HeroPackage);
	TestTrue(TEXT("the hero gets an asset at its new path"), UEditorAssetLibrary::DoesAssetExist(ContentRoot / TEXT("Characters/characters_heroes_hero")));
	TestTrue(TEXT("the removal asked about the villain's file"), AskedToDelete.ContainsByPredicate([](const FString& File) { return File.EndsWith(TEXT("characters_villain.uasset")); }));
	TestTrue(TEXT("the refused removal leaves the villain"), UEditorAssetLibrary::DoesAssetExist(VillainPackage));
	TestEqual(TEXT("both are kept"), Report.Kept.Num(), 2);
	TestTrue(TEXT("each saying why"), Report.Kept.Num() == 2 && Report.Kept[0].Contains(TEXT("checked out by TestUser")) && Report.Kept[1].Contains(TEXT("checked out by TestUser")));
	TestTrue(TEXT("the villain is pending"), Project->OwnedEntries.ContainsByPredicate([](const FStoryFlowOwnedEntry& Entry)
	{
		return Entry.Identity == TEXT("da_villain02") && Entry.bPending;
	}));
	TestTrue(TEXT("the hero's old asset is pending"), Project->OwnedEntries.ContainsByPredicate([&HeroPackage](const FStoryFlowOwnedEntry& Entry)
	{
		return Entry.Identity == TEXT("da_hero0001") && Entry.bPending && Entry.Object.StartsWith(HeroPackage + TEXT("."));
	}));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
