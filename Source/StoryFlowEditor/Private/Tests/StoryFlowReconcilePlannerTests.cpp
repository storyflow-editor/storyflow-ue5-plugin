// Copyright 2026 StoryFlow. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Import/StoryFlowReconcilePlanner.h"
#include "Data/StoryFlowProjectAsset.h"
#include "UObject/Package.h"

/**
 * StoryFlowPlanReconcile: what a sync moves, vacates, removes, releases and aliases, planned from the ownership record
 * and the build. One test per case P1 to P23 of the planner table the Unity and Godot planners share, then one per skip
 * reason for its edges.
 *
 * The planner is pure. Each test writes a record on a transient project asset and a build info by hand, says where each
 * entry's asset is (Inside unless named) and reads the plan: no asset is made, moved or removed. Paths are in the form
 * the plan uses: a script's contents path without .json, a character's record key, a Data Asset's id, a media path.
 *
 * Run via: Session Frontend > Automation > "StoryFlow.Reconcile", or
 *   UnrealEditor-Cmd.exe StoryFlow.uproject -ExecCmds="Automation RunTests StoryFlow.Reconcile.Plan" -TestExit="Automation Test Queue Empty" -unattended -nullrhi
 */

namespace StoryFlowReconcilePlannerTestHelpers
{
	const TCHAR* const ProjectId = TEXT("6f1c2a4e-8b3d-4c5e-9f70-1a2b3c4d5e6f");
	const TCHAR* const OtherProjectId = TEXT("0b9e8d7c-6a5f-4e3d-8c2b-1a0f9e8d7c6b");

	/** The export the record last reconciled, and a later one, the export time of every build below unless set. */
	const TCHAR* const LastExport = TEXT("2026-11-17T09:00:00.000Z");
	const TCHAR* const NextExport = TEXT("2026-11-18T10:30:00.000Z");

	/** Script ids, named after the table's scripts a, b, c, d and e. */
	const TCHAR* const IdA = TEXT("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
	const TCHAR* const IdB = TEXT("bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb");
	const TCHAR* const IdC = TEXT("cccccccccccccccccccccccccccccccc");
	const TCHAR* const IdD = TEXT("dddddddddddddddddddddddddddddddd");
	const TCHAR* const IdE = TEXT("eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee");

	const TCHAR* const Hero = TEXT("da_hero0001");
	const TCHAR* const Sword = TEXT("da_sword0001");
	const TCHAR* const Blade = TEXT("da_blade0002");

	/** The asset a sync made for an item: a carried entry keeps it, a fresh one has none. */
	FString ObjectFor(const FString& Identity)
	{
		FString Name;
		for (const TCHAR Char : Identity)
		{
			Name.AppendChar(FChar::IsAlnum(Char) ? Char : TEXT('_'));
		}
		return FString::Printf(TEXT("/Game/StoryFlowPlanTests/%s.%s"), *Name, *Name);
	}

	FStoryFlowOwnedEntry Owned(EStoryFlowOwnedKind Kind, const FString& Identity, const FString& SourcePath, const FString& ContentHash = FString())
	{
		FStoryFlowOwnedEntry Entry;
		Entry.Kind = Kind;
		Entry.Identity = Identity;
		Entry.SourcePath = SourcePath;
		Entry.ContentHash = ContentHash;
		Entry.Object = ObjectFor(Identity);
		return Entry;
	}

	FStoryFlowOwnedEntry ScriptEntry(const FString& Id, const FString& Path)
	{
		return Owned(EStoryFlowOwnedKind::Script, Id, Path);
	}

	FStoryFlowOwnedEntry CharacterEntry(const FString& Id, const FString& Key)
	{
		return Owned(EStoryFlowOwnedKind::Character, Id, Key);
	}

	FStoryFlowOwnedEntry DataAssetEntry(const FString& Id)
	{
		return Owned(EStoryFlowOwnedKind::DataAsset, Id, Id);
	}

	FStoryFlowOwnedEntry MediaEntry(const FString& Path, const FString& Hash)
	{
		return Owned(EStoryFlowOwnedKind::Media, Path, Path, Hash);
	}

	FStoryFlowOwnedEntry Pending(FStoryFlowOwnedEntry Entry)
	{
		Entry.bPending = true;
		return Entry;
	}

	/** The entry naming another asset than its item's usual one: a second asset of the same item. */
	FStoryFlowOwnedEntry WithObject(FStoryFlowOwnedEntry Entry, const FString& Object)
	{
		Entry.Object = Object;
		return Entry;
	}

	/** A record of the project ProjectId, last reconciled from LastExport. */
	UStoryFlowProjectAsset* NewRecord(std::initializer_list<FStoryFlowOwnedEntry> Entries)
	{
		UStoryFlowProjectAsset* Record = NewObject<UStoryFlowProjectAsset>(GetTransientPackage());
		Record->SyncedProjectId = ProjectId;
		Record->LastReconciledExport = LastExport;
		Record->OwnedEntries = Entries;
		return Record;
	}

	/** A build of the project ProjectId exported at NextExport that lists its contents, and its media files' hashes. */
	struct FBuild
	{
		FStoryFlowBuildInfo Info;
		TMap<FString, FString> MediaHashes;

		FBuild()
		{
			Info.ProjectId = ProjectId;
			Info.Modified = NextExport;
			Info.bHasContents = true;
		}

		FBuild& Script(const FString& Path, const FString& Id)
		{
			FStoryFlowBuildScript Listed;
			Listed.Path = Path;
			Listed.Id = Id;
			Info.Scripts.Add(Listed);
			return *this;
		}

		FBuild& Character(const FString& Id, const FString& Key)
		{
			Info.CharacterIdToKey.Add(Id, Key);
			return *this;
		}

		FBuild& DataAsset(const FString& Id)
		{
			Info.DataAssetIds.Add(Id);
			return *this;
		}

		/** A listed media path, with the hash of its file, or none when the file is not in the build. */
		FBuild& Media(const FString& Path, const FString& Hash)
		{
			Info.Media.Add(Path);
			if (!Hash.IsEmpty())
			{
				MediaHashes.Add(Path, Hash);
			}
			return *this;
		}
	};

	/** An entry's asset as text, whichever type the entry keeps it in. */
	FString ObjectKey(const FSoftObjectPath& Object)
	{
		return Object.ToString();
	}

	FString ObjectKey(const FString& Object)
	{
		return Object;
	}

	/** Where each entry's asset is, by the asset: an entry whose asset is not named is Inside. */
	using FLocations = TMap<FString, EStoryFlowEntryLocation>;

	void Place(FLocations& Locations, const FStoryFlowOwnedEntry& Entry, EStoryFlowEntryLocation Location)
	{
		Locations.Add(ObjectKey(Entry.Object), Location);
	}

	FStoryFlowReconcilePlan PlanFor(const UStoryFlowProjectAsset& Record, const FBuild& Build, const FLocations& Locations = FLocations())
	{
		return StoryFlowPlanReconcile(Record, Build.Info, [&Locations](const FStoryFlowOwnedEntry& Entry)
		{
			const EStoryFlowEntryLocation* Location = Locations.Find(ObjectKey(Entry.Object));
			return Location ? *Location : EStoryFlowEntryLocation::Inside;
		}, Build.MediaHashes);
	}

	const FStoryFlowOwnedEntry* FindEntry(const TArray<FStoryFlowOwnedEntry>& Entries, const FString& Identity)
	{
		return Entries.FindByPredicate([&Identity](const FStoryFlowOwnedEntry& Entry) { return Entry.Identity == Identity; });
	}

	bool Lists(const TArray<FStoryFlowOwnedEntry>& Entries, const FString& Identity)
	{
		return FindEntry(Entries, Identity) != nullptr;
	}

	int32 CountEntries(const TArray<FStoryFlowOwnedEntry>& Entries, const FString& Identity)
	{
		return Entries.FilterByPredicate([&Identity](const FStoryFlowOwnedEntry& Entry) { return Entry.Identity == Identity; }).Num();
	}

	/** The plan's move of the entry with this identity, or null when it moves nothing of it. */
	const TPair<FStoryFlowOwnedEntry, FString>* FindMove(const FStoryFlowReconcilePlan& Plan, const FString& Identity)
	{
		return Plan.Moves.FindByPredicate([&Identity](const TPair<FStoryFlowOwnedEntry, FString>& Move) { return Move.Key.Identity == Identity; });
	}

	bool SameObject(const FStoryFlowOwnedEntry& Entry, const FStoryFlowOwnedEntry& Old)
	{
		return Entry.Object == Old.Object;
	}

	bool HasNoObject(const FStoryFlowOwnedEntry& Entry)
	{
		return Entry.Object == FStoryFlowOwnedEntry().Object;
	}

	/** The build reconciles: no skip, no project switch. */
	void TestReconciles(FAutomationTestBase& Test, const FString& What, const FStoryFlowReconcilePlan& Plan)
	{
		Test.TestEqual(What + TEXT(": the build reconciles"), Plan.Skip, TEXT(""));
		Test.TestFalse(What + TEXT(": the project is the record's"), Plan.bSwitchedProject);
	}

	/** The plan moves, vacates, removes and releases nothing. */
	void TestNothingDone(FAutomationTestBase& Test, const FString& What, const FStoryFlowReconcilePlan& Plan)
	{
		Test.TestEqual(What + TEXT(": nothing moves"), Plan.Moves.Num(), 0);
		Test.TestEqual(What + TEXT(": nothing is vacated"), Plan.Vacate.Num(), 0);
		Test.TestEqual(What + TEXT(": nothing is removed"), Plan.Removals.Num(), 0);
		Test.TestEqual(What + TEXT(": nothing is released"), Plan.Releases.Num(), 0);
	}

	/** The plan moves the entry with this identity from its old path to To. */
	void TestMove(FAutomationTestBase& Test, const FString& What, const FStoryFlowReconcilePlan& Plan, const FStoryFlowOwnedEntry& Old, const FString& To)
	{
		const TPair<FStoryFlowOwnedEntry, FString>* Move = FindMove(Plan, Old.Identity);
		if (Test.TestNotNull(What + TEXT(": it moves"), Move))
		{
			Test.TestEqual(What + TEXT(": it moves to its path now"), Move->Value, To);
			Test.TestEqual(What + TEXT(": the move names where it was"), Move->Key.SourcePath, Old.SourcePath);
			Test.TestTrue(What + TEXT(": the move names its asset"), SameObject(Move->Key, Old));
		}
	}

	/**
	 * The new record lists the item at Path, not pending: carried on with Old's asset when Old is given, else fresh,
	 * with no asset yet.
	 */
	void TestRecorded(FAutomationTestBase& Test, const FString& What, const FStoryFlowReconcilePlan& Plan, EStoryFlowOwnedKind Kind,
		const FString& Identity, const FString& Path, const FStoryFlowOwnedEntry* Old)
	{
		const FStoryFlowOwnedEntry* Entry = FindEntry(Plan.NewEntries, Identity);
		if (!Test.TestNotNull(What + TEXT(": the new record lists it"), Entry))
		{
			return;
		}
		Test.TestTrue(What + TEXT(": its kind"), Entry->Kind == Kind);
		Test.TestEqual(What + TEXT(": its path"), Entry->SourcePath, Path);
		Test.TestFalse(What + TEXT(": not pending"), Entry->bPending);
		if (Old)
		{
			Test.TestTrue(What + TEXT(": it keeps its asset"), SameObject(*Entry, *Old));
		}
		else
		{
			Test.TestTrue(What + TEXT(": a fresh entry, the import makes its asset"), HasNoObject(*Entry));
		}
	}

	/** A skipped plan: the reason, nothing planned, and the record's entries and aliases as they were. */
	void TestSkipped(FAutomationTestBase& Test, const FString& What, const FStoryFlowReconcilePlan& Plan, const UStoryFlowProjectAsset& Record, const TCHAR* Reason)
	{
		Test.TestEqual(What + TEXT(": the skip reason"), Plan.Skip, Reason);
		TestNothingDone(Test, What, Plan);
		Test.TestFalse(What + TEXT(": no project switch"), Plan.bSwitchedProject);
		if (Test.TestEqual(What + TEXT(": the record keeps every entry"), Plan.NewEntries.Num(), Record.OwnedEntries.Num()))
		{
			for (int32 Index = 0; Index < Record.OwnedEntries.Num(); ++Index)
			{
				const FStoryFlowOwnedEntry& Old = Record.OwnedEntries[Index];
				const FStoryFlowOwnedEntry& Kept = Plan.NewEntries[Index];
				Test.TestTrue(FString::Printf(TEXT("%s: %s stays as it was"), *What, *Old.Identity),
					Kept.Identity == Old.Identity && Kept.SourcePath == Old.SourcePath && Kept.bPending == Old.bPending && SameObject(Kept, Old));
			}
		}
		Test.TestTrue(What + TEXT(": the script aliases stay"), Plan.ScriptAliases.OrderIndependentCompareEqual(Record.ScriptAliases));
		Test.TestTrue(What + TEXT(": the character aliases stay"), Plan.CharacterAliases.OrderIndependentCompareEqual(Record.CharacterAliases));
	}
}

#define STORYFLOW_PLAN_TEST(Class, Name) \
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, Name, EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

// ============================================================================
// P1 to P23: the planner table
// ============================================================================

STORYFLOW_PLAN_TEST(FStoryFlowReconcilePlanP1Test, "StoryFlow.Reconcile.Plan.P1")

bool FStoryFlowReconcilePlanP1Test::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcilePlannerTestHelpers;

	// An empty record and a build with ids: the record adopts the build's project and lists every item.
	const UStoryFlowProjectAsset* Record = NewObject<UStoryFlowProjectAsset>(GetTransientPackage());
	FBuild Build;
	Build.Script(TEXT("scripts/main.json"), IdA).Script(TEXT("act1/intro.json"), IdB)
		.Character(Hero, TEXT("characters\\hero.sfc"))
		.DataAsset(Sword)
		.Media(TEXT("images/bg.png"), TEXT("hash-bg")).Media(TEXT("audio/intro/intro_01.mp3"), TEXT("hash-intro"));
	const FStoryFlowReconcilePlan Plan = PlanFor(*Record, Build);

	TestReconciles(*this, TEXT("adopting"), Plan);
	TestNothingDone(*this, TEXT("adopting"), Plan);
	TestEqual(TEXT("no script aliases"), Plan.ScriptAliases.Num(), 0);
	TestEqual(TEXT("no character aliases"), Plan.CharacterAliases.Num(), 0);
	TestFalse(TEXT("media are not held"), Plan.bMediaHeld);
	TestEqual(TEXT("the record lists every item"), Plan.NewEntries.Num(), 6);
	TestRecorded(*this, TEXT("the main script"), Plan, EStoryFlowOwnedKind::Script, IdA, TEXT("scripts/main"), nullptr);
	TestRecorded(*this, TEXT("the intro script"), Plan, EStoryFlowOwnedKind::Script, IdB, TEXT("act1/intro"), nullptr);
	TestRecorded(*this, TEXT("the hero"), Plan, EStoryFlowOwnedKind::Character, Hero, TEXT("characters\\hero.sfc"), nullptr);
	TestRecorded(*this, TEXT("the sword"), Plan, EStoryFlowOwnedKind::DataAsset, Sword, Sword, nullptr);
	TestRecorded(*this, TEXT("the background"), Plan, EStoryFlowOwnedKind::Media, TEXT("images/bg.png"), TEXT("images/bg.png"), nullptr);
	TestRecorded(*this, TEXT("the intro line"), Plan, EStoryFlowOwnedKind::Media, TEXT("audio/intro/intro_01.mp3"), TEXT("audio/intro/intro_01.mp3"), nullptr);
	if (const FStoryFlowOwnedEntry* Background = FindEntry(Plan.NewEntries, TEXT("images/bg.png")))
	{
		TestEqual(TEXT("the background's content hash"), Background->ContentHash, TEXT("hash-bg"));
	}
	return true;
}

STORYFLOW_PLAN_TEST(FStoryFlowReconcilePlanP2Test, "StoryFlow.Reconcile.Plan.P2")

bool FStoryFlowReconcilePlanP2Test::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcilePlannerTestHelpers;

	// Script a moved from scripts/x.json to act1/x.json.
	const FStoryFlowOwnedEntry A = ScriptEntry(IdA, TEXT("scripts/x"));
	const UStoryFlowProjectAsset* Record = NewRecord({ A });
	FBuild Build;
	Build.Script(TEXT("act1/x.json"), IdA);
	const FStoryFlowReconcilePlan Plan = PlanFor(*Record, Build);

	TestReconciles(*this, TEXT("a moved"), Plan);
	TestEqual(TEXT("one move"), Plan.Moves.Num(), 1);
	TestMove(*this, TEXT("a"), Plan, A, TEXT("act1/x"));
	TestEqual(TEXT("nothing vacated"), Plan.Vacate.Num(), 0);
	TestEqual(TEXT("nothing removed"), Plan.Removals.Num(), 0);
	TestEqual(TEXT("one script alias"), Plan.ScriptAliases.Num(), 1);
	TestEqual(TEXT("scripts/x leads to act1/x"), Plan.ScriptAliases.FindRef(TEXT("scripts/x")), TEXT("act1/x"));
	TestEqual(TEXT("the record lists a alone"), Plan.NewEntries.Num(), 1);
	TestRecorded(*this, TEXT("a"), Plan, EStoryFlowOwnedKind::Script, IdA, TEXT("act1/x"), &A);
	return true;
}

STORYFLOW_PLAN_TEST(FStoryFlowReconcilePlanP3Test, "StoryFlow.Reconcile.Plan.P3")

bool FStoryFlowReconcilePlanP3Test::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcilePlannerTestHelpers;

	// A folder of three scripts moved into act1.
	const FStoryFlowOwnedEntry A = ScriptEntry(IdA, TEXT("chapter1/a"));
	const FStoryFlowOwnedEntry B = ScriptEntry(IdB, TEXT("chapter1/b"));
	const FStoryFlowOwnedEntry C = ScriptEntry(IdC, TEXT("chapter1/c"));
	const UStoryFlowProjectAsset* Record = NewRecord({ A, B, C });
	FBuild Build;
	Build.Script(TEXT("act1/chapter1/a.json"), IdA).Script(TEXT("act1/chapter1/b.json"), IdB).Script(TEXT("act1/chapter1/c.json"), IdC);
	const FStoryFlowReconcilePlan Plan = PlanFor(*Record, Build);

	TestReconciles(*this, TEXT("a folder moved"), Plan);
	TestEqual(TEXT("three moves"), Plan.Moves.Num(), 3);
	TestMove(*this, TEXT("a"), Plan, A, TEXT("act1/chapter1/a"));
	TestMove(*this, TEXT("b"), Plan, B, TEXT("act1/chapter1/b"));
	TestMove(*this, TEXT("c"), Plan, C, TEXT("act1/chapter1/c"));
	TestEqual(TEXT("three script aliases"), Plan.ScriptAliases.Num(), 3);
	TestEqual(TEXT("chapter1/a leads to its path now"), Plan.ScriptAliases.FindRef(TEXT("chapter1/a")), TEXT("act1/chapter1/a"));
	TestEqual(TEXT("chapter1/b leads to its path now"), Plan.ScriptAliases.FindRef(TEXT("chapter1/b")), TEXT("act1/chapter1/b"));
	TestEqual(TEXT("chapter1/c leads to its path now"), Plan.ScriptAliases.FindRef(TEXT("chapter1/c")), TEXT("act1/chapter1/c"));
	TestEqual(TEXT("nothing removed"), Plan.Removals.Num(), 0);
	TestEqual(TEXT("the record lists the three scripts"), Plan.NewEntries.Num(), 3);
	return true;
}

STORYFLOW_PLAN_TEST(FStoryFlowReconcilePlanP4Test, "StoryFlow.Reconcile.Plan.P4")

bool FStoryFlowReconcilePlanP4Test::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcilePlannerTestHelpers;

	// Scripts a and b swap paths: two moves the act layer makes through temporary names, and two aliases.
	const FStoryFlowOwnedEntry A = ScriptEntry(IdA, TEXT("scripts/x"));
	const FStoryFlowOwnedEntry B = ScriptEntry(IdB, TEXT("scripts/y"));
	const UStoryFlowProjectAsset* Record = NewRecord({ A, B });
	FBuild Build;
	Build.Script(TEXT("scripts/x.json"), IdB).Script(TEXT("scripts/y.json"), IdA);
	const FStoryFlowReconcilePlan Plan = PlanFor(*Record, Build);

	TestReconciles(*this, TEXT("a swap"), Plan);
	TestEqual(TEXT("two moves"), Plan.Moves.Num(), 2);
	TestMove(*this, TEXT("a"), Plan, A, TEXT("scripts/y"));
	TestMove(*this, TEXT("b"), Plan, B, TEXT("scripts/x"));
	TestEqual(TEXT("nothing vacated: both items are still in the build"), Plan.Vacate.Num(), 0);
	TestEqual(TEXT("nothing removed"), Plan.Removals.Num(), 0);
	TestEqual(TEXT("two script aliases"), Plan.ScriptAliases.Num(), 2);
	TestEqual(TEXT("scripts/x leads to scripts/y"), Plan.ScriptAliases.FindRef(TEXT("scripts/x")), TEXT("scripts/y"));
	TestEqual(TEXT("scripts/y leads to scripts/x"), Plan.ScriptAliases.FindRef(TEXT("scripts/y")), TEXT("scripts/x"));
	TestRecorded(*this, TEXT("a"), Plan, EStoryFlowOwnedKind::Script, IdA, TEXT("scripts/y"), &A);
	TestRecorded(*this, TEXT("b"), Plan, EStoryFlowOwnedKind::Script, IdB, TEXT("scripts/x"), &B);

	// The next sync of the same build moves nothing, and the swap's aliases go: each old path was the other script's in
	// the build before, so neither ever leads anywhere a real script doesn't answer first.
	UStoryFlowProjectAsset* Next = NewRecord({});
	Next->OwnedEntries = Plan.NewEntries;
	Next->ScriptAliases = Plan.ScriptAliases;
	const FStoryFlowReconcilePlan Again = PlanFor(*Next, Build);
	TestNothingDone(*this, TEXT("the same build again"), Again);
	TestEqual(TEXT("the same build again drops the swap's aliases"), Again.ScriptAliases.Num(), 0);
	return true;
}

STORYFLOW_PLAN_TEST(FStoryFlowReconcilePlanP5Test, "StoryFlow.Reconcile.Plan.P5")

bool FStoryFlowReconcilePlanP5Test::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcilePlannerTestHelpers;

	// Script a deleted; b stays.
	const FStoryFlowOwnedEntry A = ScriptEntry(IdA, TEXT("scripts/x"));
	const FStoryFlowOwnedEntry B = ScriptEntry(IdB, TEXT("scripts/y"));
	const UStoryFlowProjectAsset* Record = NewRecord({ A, B });
	FBuild Build;
	Build.Script(TEXT("scripts/y.json"), IdB);
	const FStoryFlowReconcilePlan Plan = PlanFor(*Record, Build);

	TestReconciles(*this, TEXT("a deleted"), Plan);
	if (TestEqual(TEXT("one removal"), Plan.Removals.Num(), 1))
	{
		TestEqual(TEXT("a is removed"), Plan.Removals[0].Identity, IdA);
		TestTrue(TEXT("the removal names a's asset"), SameObject(Plan.Removals[0], A));
	}
	TestEqual(TEXT("nothing vacated"), Plan.Vacate.Num(), 0);
	TestEqual(TEXT("nothing moves"), Plan.Moves.Num(), 0);
	TestEqual(TEXT("no script aliases"), Plan.ScriptAliases.Num(), 0);
	TestEqual(TEXT("the record lists b alone"), Plan.NewEntries.Num(), 1);
	TestRecorded(*this, TEXT("b"), Plan, EStoryFlowOwnedKind::Script, IdB, TEXT("scripts/y"), &B);
	return true;
}

STORYFLOW_PLAN_TEST(FStoryFlowReconcilePlanP6Test, "StoryFlow.Reconcile.Plan.P6")

bool FStoryFlowReconcilePlanP6Test::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcilePlannerTestHelpers;

	// a deleted, and a new script c made at a's path: a's asset makes way, c is imported fresh.
	const FStoryFlowOwnedEntry A = ScriptEntry(IdA, TEXT("scripts/x"));
	const UStoryFlowProjectAsset* Record = NewRecord({ A });
	FBuild Build;
	Build.Script(TEXT("scripts/x.json"), IdC);
	const FStoryFlowReconcilePlan Plan = PlanFor(*Record, Build);

	TestReconciles(*this, TEXT("a path reused"), Plan);
	if (TestEqual(TEXT("one vacate"), Plan.Vacate.Num(), 1))
	{
		TestEqual(TEXT("a is vacated"), Plan.Vacate[0].Key.Identity, IdA);
		TestEqual(TEXT("a is vacated for its path"), Plan.Vacate[0].Value, TEXT("scripts/x"));
		TestTrue(TEXT("the vacate names a's asset"), SameObject(Plan.Vacate[0].Key, A));
	}
	TestEqual(TEXT("a is vacated, not removed after the import"), Plan.Removals.Num(), 0);
	TestEqual(TEXT("nothing moves"), Plan.Moves.Num(), 0);
	TestEqual(TEXT("the record lists c alone"), Plan.NewEntries.Num(), 1);
	TestRecorded(*this, TEXT("c"), Plan, EStoryFlowOwnedKind::Script, IdC, TEXT("scripts/x"), nullptr);

	// An asset moved elsewhere by hand no longer holds the path: removed after the import like any other, not vacated.
	FLocations Elsewhere;
	Place(Elsewhere, A, EStoryFlowEntryLocation::InsideElsewhere);
	const FStoryFlowReconcilePlan Moved = PlanFor(*Record, Build, Elsewhere);
	TestEqual(TEXT("a moved by hand: nothing vacated"), Moved.Vacate.Num(), 0);
	if (TestEqual(TEXT("a moved by hand: one removal"), Moved.Removals.Num(), 1))
	{
		TestEqual(TEXT("a moved by hand: a is removed"), Moved.Removals[0].Identity, IdA);
	}
	return true;
}

STORYFLOW_PLAN_TEST(FStoryFlowReconcilePlanP7Test, "StoryFlow.Reconcile.Plan.P7")

bool FStoryFlowReconcilePlanP7Test::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcilePlannerTestHelpers;

	// A script deleted and made again at the same path gets the same path-derived id: the import updates it in place.
	const FStoryFlowOwnedEntry A = ScriptEntry(IdA, TEXT("scripts/x"));
	const UStoryFlowProjectAsset* Record = NewRecord({ A });
	FBuild Build;
	Build.Script(TEXT("scripts/x.json"), IdA);
	const FStoryFlowReconcilePlan Plan = PlanFor(*Record, Build);

	TestReconciles(*this, TEXT("made again"), Plan);
	TestNothingDone(*this, TEXT("made again"), Plan);
	TestEqual(TEXT("no script aliases"), Plan.ScriptAliases.Num(), 0);
	TestEqual(TEXT("the record lists a alone"), Plan.NewEntries.Num(), 1);
	TestRecorded(*this, TEXT("a"), Plan, EStoryFlowOwnedKind::Script, IdA, TEXT("scripts/x"), &A);
	return true;
}

STORYFLOW_PLAN_TEST(FStoryFlowReconcilePlanP8Test, "StoryFlow.Reconcile.Plan.P8")

bool FStoryFlowReconcilePlanP8Test::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcilePlannerTestHelpers;

	// Character da_hero0001 moved: its asset moves and its old record key leads to the new one.
	const FStoryFlowOwnedEntry HeroEntry = CharacterEntry(Hero, TEXT("characters\\hero.sfc"));
	const UStoryFlowProjectAsset* Record = NewRecord({ HeroEntry });
	FBuild Build;
	Build.Character(Hero, TEXT("characters\\heroes\\hero.sfc"));
	const FStoryFlowReconcilePlan Plan = PlanFor(*Record, Build);

	TestReconciles(*this, TEXT("a character moved"), Plan);
	TestEqual(TEXT("one move"), Plan.Moves.Num(), 1);
	TestMove(*this, TEXT("the hero"), Plan, HeroEntry, TEXT("characters\\heroes\\hero.sfc"));
	TestEqual(TEXT("one character alias"), Plan.CharacterAliases.Num(), 1);
	TestEqual(TEXT("the old key leads to the new key"), Plan.CharacterAliases.FindRef(TEXT("characters\\hero.sfc")), TEXT("characters\\heroes\\hero.sfc"));
	TestEqual(TEXT("no script aliases"), Plan.ScriptAliases.Num(), 0);
	TestEqual(TEXT("nothing removed"), Plan.Removals.Num(), 0);
	TestRecorded(*this, TEXT("the hero"), Plan, EStoryFlowOwnedKind::Character, Hero, TEXT("characters\\heroes\\hero.sfc"), &HeroEntry);
	return true;
}

STORYFLOW_PLAN_TEST(FStoryFlowReconcilePlanP9Test, "StoryFlow.Reconcile.Plan.P9")

bool FStoryFlowReconcilePlanP9Test::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcilePlannerTestHelpers;

	// Data Asset da_blade0002 gone from data-assets.json; da_sword0001 stays.
	const FStoryFlowOwnedEntry SwordEntry = DataAssetEntry(Sword);
	const FStoryFlowOwnedEntry BladeEntry = DataAssetEntry(Blade);
	const UStoryFlowProjectAsset* Record = NewRecord({ SwordEntry, BladeEntry });
	FBuild Build;
	Build.DataAsset(Sword);
	const FStoryFlowReconcilePlan Plan = PlanFor(*Record, Build);

	TestReconciles(*this, TEXT("a Data Asset deleted"), Plan);
	if (TestEqual(TEXT("one removal"), Plan.Removals.Num(), 1))
	{
		TestEqual(TEXT("the blade is removed"), Plan.Removals[0].Identity, Blade);
	}
	TestEqual(TEXT("nothing moves"), Plan.Moves.Num(), 0);
	TestEqual(TEXT("nothing vacated"), Plan.Vacate.Num(), 0);
	TestEqual(TEXT("the record lists the sword alone"), Plan.NewEntries.Num(), 1);
	TestRecorded(*this, TEXT("the sword"), Plan, EStoryFlowOwnedKind::DataAsset, Sword, Sword, &SwordEntry);
	return true;
}

STORYFLOW_PLAN_TEST(FStoryFlowReconcilePlanP10Test, "StoryFlow.Reconcile.Plan.P10")

bool FStoryFlowReconcilePlanP10Test::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcilePlannerTestHelpers;

	// A media file renamed, its content hash unique on both sides: its asset moves. A file whose content changed at the
	// same path is the same item: it stays, and the record takes its new hash.
	const FStoryFlowOwnedEntry Old = MediaEntry(TEXT("images/old.png"), TEXT("hash-bg"));
	const FStoryFlowOwnedEntry Edited = MediaEntry(TEXT("images/edited.png"), TEXT("hash-before"));
	const UStoryFlowProjectAsset* Record = NewRecord({ Old, Edited });
	FBuild Build;
	Build.Media(TEXT("images/new.png"), TEXT("hash-bg")).Media(TEXT("images/edited.png"), TEXT("hash-after"));
	const FStoryFlowReconcilePlan Plan = PlanFor(*Record, Build);

	TestReconciles(*this, TEXT("a media file renamed"), Plan);
	TestFalse(TEXT("media are not held"), Plan.bMediaHeld);
	TestEqual(TEXT("one move"), Plan.Moves.Num(), 1);
	TestMove(*this, TEXT("the image"), Plan, Old, TEXT("images/new.png"));
	TestEqual(TEXT("nothing removed"), Plan.Removals.Num(), 0);
	TestEqual(TEXT("media get no script aliases"), Plan.ScriptAliases.Num(), 0);
	TestEqual(TEXT("media get no character aliases"), Plan.CharacterAliases.Num(), 0);
	TestEqual(TEXT("the record lists each image once"), Plan.NewEntries.Num(), 2);
	TestRecorded(*this, TEXT("the image"), Plan, EStoryFlowOwnedKind::Media, TEXT("images/new.png"), TEXT("images/new.png"), &Old);
	if (const FStoryFlowOwnedEntry* Image = FindEntry(Plan.NewEntries, TEXT("images/new.png")))
	{
		TestEqual(TEXT("the image keeps its content hash"), Image->ContentHash, TEXT("hash-bg"));
	}
	TestRecorded(*this, TEXT("the edited image"), Plan, EStoryFlowOwnedKind::Media, TEXT("images/edited.png"), TEXT("images/edited.png"), &Edited);
	if (const FStoryFlowOwnedEntry* Image = FindEntry(Plan.NewEntries, TEXT("images/edited.png")))
	{
		TestEqual(TEXT("the edited image takes its new content hash"), Image->ContentHash, TEXT("hash-after"));
	}
	return true;
}

STORYFLOW_PLAN_TEST(FStoryFlowReconcilePlanP11Test, "StoryFlow.Reconcile.Plan.P11")

bool FStoryFlowReconcilePlanP11Test::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcilePlannerTestHelpers;

	// Two media files of the build share the gone file's hash: no move, the old one is removed.
	{
		const FStoryFlowOwnedEntry Old = MediaEntry(TEXT("images/old.png"), TEXT("hash-same"));
		const UStoryFlowProjectAsset* Record = NewRecord({ Old });
		FBuild Build;
		Build.Media(TEXT("images/a.png"), TEXT("hash-same")).Media(TEXT("images/b.png"), TEXT("hash-same"));
		const FStoryFlowReconcilePlan Plan = PlanFor(*Record, Build);

		TestReconciles(*this, TEXT("two build files share a hash"), Plan);
		TestEqual(TEXT("two build files share a hash: nothing moves"), Plan.Moves.Num(), 0);
		if (TestEqual(TEXT("two build files share a hash: one removal"), Plan.Removals.Num(), 1))
		{
			TestEqual(TEXT("two build files share a hash: the old image is removed"), Plan.Removals[0].Identity, TEXT("images/old.png"));
		}
		TestEqual(TEXT("two build files share a hash: the record lists both new files"), Plan.NewEntries.Num(), 2);
		TestRecorded(*this, TEXT("images/a.png"), Plan, EStoryFlowOwnedKind::Media, TEXT("images/a.png"), TEXT("images/a.png"), nullptr);
		TestRecorded(*this, TEXT("images/b.png"), Plan, EStoryFlowOwnedKind::Media, TEXT("images/b.png"), TEXT("images/b.png"), nullptr);
	}

	// Two media entries of the record share the hash of the one new file: no move, both are removed.
	{
		const UStoryFlowProjectAsset* Record = NewRecord({ MediaEntry(TEXT("images/one.png"), TEXT("hash-twin")), MediaEntry(TEXT("images/two.png"), TEXT("hash-twin")) });
		FBuild Build;
		Build.Media(TEXT("images/three.png"), TEXT("hash-twin"));
		const FStoryFlowReconcilePlan Plan = PlanFor(*Record, Build);

		TestReconciles(*this, TEXT("two record entries share a hash"), Plan);
		TestEqual(TEXT("two record entries share a hash: nothing moves"), Plan.Moves.Num(), 0);
		TestEqual(TEXT("two record entries share a hash: both are removed"), Plan.Removals.Num(), 2);
		TestEqual(TEXT("two record entries share a hash: the record lists the new file"), Plan.NewEntries.Num(), 1);
		TestRecorded(*this, TEXT("images/three.png"), Plan, EStoryFlowOwnedKind::Media, TEXT("images/three.png"), TEXT("images/three.png"), nullptr);
	}
	return true;
}

STORYFLOW_PLAN_TEST(FStoryFlowReconcilePlanP12Test, "StoryFlow.Reconcile.Plan.P12")

bool FStoryFlowReconcilePlanP12Test::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcilePlannerTestHelpers;

	// A data-only sync holds media; scripts, characters and Data Assets still reconcile.
	const FStoryFlowOwnedEntry A = ScriptEntry(IdA, TEXT("scripts/x"));
	const FStoryFlowOwnedEntry Keep = MediaEntry(TEXT("images/keep.png"), TEXT("hash-keep"));
	const FStoryFlowOwnedEntry Gone = MediaEntry(TEXT("images/gone.png"), TEXT("hash-gone"));
	const UStoryFlowProjectAsset* Record = NewRecord({ A, CharacterEntry(Hero, TEXT("characters\\hero.sfc")), DataAssetEntry(Sword), Keep, Gone });
	FBuild Build;
	Build.Info.bDataOnly = true;
	Build.Script(TEXT("act1/x.json"), IdA).Media(TEXT("images/keep.png"), TEXT("")).Media(TEXT("images/renamed.png"), TEXT(""));
	const FStoryFlowReconcilePlan Plan = PlanFor(*Record, Build);

	TestReconciles(*this, TEXT("a data-only sync"), Plan);
	TestTrue(TEXT("media are held"), Plan.bMediaHeld);
	TestEqual(TEXT("the script alone moves"), Plan.Moves.Num(), 1);
	TestMove(*this, TEXT("a"), Plan, A, TEXT("act1/x"));
	TestEqual(TEXT("the script's alias"), Plan.ScriptAliases.FindRef(TEXT("scripts/x")), TEXT("act1/x"));
	TestEqual(TEXT("the character and the Data Asset are removed, no media"), Plan.Removals.Num(), 2);
	TestTrue(TEXT("the hero is removed"), Lists(Plan.Removals, Hero));
	TestTrue(TEXT("the sword is removed"), Lists(Plan.Removals, Sword));
	TestEqual(TEXT("the record lists the script and both images"), Plan.NewEntries.Num(), 3);
	TestRecorded(*this, TEXT("the image still listed"), Plan, EStoryFlowOwnedKind::Media, TEXT("images/keep.png"), TEXT("images/keep.png"), &Keep);
	TestRecorded(*this, TEXT("the image gone from the list, held"), Plan, EStoryFlowOwnedKind::Media, TEXT("images/gone.png"), TEXT("images/gone.png"), &Gone);
	if (const FStoryFlowOwnedEntry* Kept = FindEntry(Plan.NewEntries, TEXT("images/keep.png")))
	{
		TestEqual(TEXT("an image with no file in the build keeps its hash"), Kept->ContentHash, TEXT("hash-keep"));
	}
	TestFalse(TEXT("a media path with no file gets no entry"), Lists(Plan.NewEntries, TEXT("images/renamed.png")));
	return true;
}

STORYFLOW_PLAN_TEST(FStoryFlowReconcilePlanP13Test, "StoryFlow.Reconcile.Plan.P13")

bool FStoryFlowReconcilePlanP13Test::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcilePlannerTestHelpers;

	// A full sync whose build lacks a media file it lists holds media: no rename, no removal, no move back.
	const FStoryFlowOwnedEntry Old = MediaEntry(TEXT("images/old.png"), TEXT("hash-a"));
	const FStoryFlowOwnedEntry Gone = MediaEntry(TEXT("images/gone.png"), TEXT("hash-gone"));
	const FStoryFlowOwnedEntry Moved = MediaEntry(TEXT("images/moved.png"), TEXT("hash-moved"));
	const UStoryFlowProjectAsset* Record = NewRecord({ Old, Gone, Moved });
	FBuild Build;
	Build.Media(TEXT("images/a.png"), TEXT("hash-a")).Media(TEXT("images/missing.png"), TEXT("")).Media(TEXT("images/moved.png"), TEXT("hash-moved"));
	FLocations Locations;
	Place(Locations, Moved, EStoryFlowEntryLocation::InsideElsewhere);
	const FStoryFlowReconcilePlan Plan = PlanFor(*Record, Build, Locations);

	TestReconciles(*this, TEXT("a media file missing"), Plan);
	TestTrue(TEXT("media are held"), Plan.bMediaHeld);
	TestNothingDone(*this, TEXT("held media"), Plan);
	TestEqual(TEXT("the record lists the three held entries and the file in the build"), Plan.NewEntries.Num(), 4);
	TestRecorded(*this, TEXT("the image a rename would have moved"), Plan, EStoryFlowOwnedKind::Media, TEXT("images/old.png"), TEXT("images/old.png"), &Old);
	TestRecorded(*this, TEXT("the image a removal would have taken"), Plan, EStoryFlowOwnedKind::Media, TEXT("images/gone.png"), TEXT("images/gone.png"), &Gone);
	TestRecorded(*this, TEXT("the image moved by hand"), Plan, EStoryFlowOwnedKind::Media, TEXT("images/moved.png"), TEXT("images/moved.png"), &Moved);
	TestRecorded(*this, TEXT("the file in the build"), Plan, EStoryFlowOwnedKind::Media, TEXT("images/a.png"), TEXT("images/a.png"), nullptr);
	TestFalse(TEXT("the missing file gets no entry"), Lists(Plan.NewEntries, TEXT("images/missing.png")));
	return true;
}

STORYFLOW_PLAN_TEST(FStoryFlowReconcilePlanP14Test, "StoryFlow.Reconcile.Plan.P14")

bool FStoryFlowReconcilePlanP14Test::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcilePlannerTestHelpers;

	// Another project's build: the folder switches, the record forgets the old entries, nothing moves or goes. A script
	// both projects share by its path-derived id is forgotten too: its new entry is fresh.
	UStoryFlowProjectAsset* Record = NewRecord({ ScriptEntry(IdA, TEXT("scripts/x")), ScriptEntry(IdC, TEXT("scripts/old")), CharacterEntry(Hero, TEXT("characters\\hero.sfc")) });
	Record->SyncedProjectId = OtherProjectId;
	Record->ScriptAliases.Add(TEXT("scripts/older"), TEXT("scripts/old"));
	Record->CharacterAliases.Add(TEXT("characters\\old.sfc"), TEXT("characters\\hero.sfc"));
	FBuild Build;
	Build.Script(TEXT("scripts/x.json"), IdA).Script(TEXT("scripts/y.json"), IdB).Media(TEXT("images/bg.png"), TEXT("hash-bg"));
	const FStoryFlowReconcilePlan Plan = PlanFor(*Record, Build);

	TestEqual(TEXT("the build reconciles"), Plan.Skip, TEXT(""));
	TestTrue(TEXT("the folder switches projects"), Plan.bSwitchedProject);
	TestNothingDone(*this, TEXT("a project switch"), Plan);
	TestEqual(TEXT("the old project's script aliases are forgotten"), Plan.ScriptAliases.Num(), 0);
	TestEqual(TEXT("the old project's character aliases are forgotten"), Plan.CharacterAliases.Num(), 0);
	TestEqual(TEXT("the record lists the build's items alone"), Plan.NewEntries.Num(), 3);
	TestRecorded(*this, TEXT("the shared script"), Plan, EStoryFlowOwnedKind::Script, IdA, TEXT("scripts/x"), nullptr);
	TestRecorded(*this, TEXT("b"), Plan, EStoryFlowOwnedKind::Script, IdB, TEXT("scripts/y"), nullptr);
	TestRecorded(*this, TEXT("the background"), Plan, EStoryFlowOwnedKind::Media, TEXT("images/bg.png"), TEXT("images/bg.png"), nullptr);
	TestFalse(TEXT("the old project's script is forgotten"), Lists(Plan.NewEntries, IdC));
	TestFalse(TEXT("the old project's character is forgotten"), Lists(Plan.NewEntries, Hero));
	return true;
}

STORYFLOW_PLAN_TEST(FStoryFlowReconcilePlanP15Test, "StoryFlow.Reconcile.Plan.P15")

bool FStoryFlowReconcilePlanP15Test::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcilePlannerTestHelpers;

	// A build older than the last one reconciled: skipped, though it moves a and deletes b.
	UStoryFlowProjectAsset* Record = NewRecord({ ScriptEntry(IdA, TEXT("scripts/x")), ScriptEntry(IdB, TEXT("scripts/y")) });
	Record->ScriptAliases.Add(TEXT("scripts/old"), TEXT("scripts/x"));
	FBuild Build;
	Build.Info.Modified = TEXT("2026-11-17T08:59:59.999Z");
	Build.Script(TEXT("act1/x.json"), IdA);
	const FStoryFlowReconcilePlan Plan = PlanFor(*Record, Build);

	TestSkipped(*this, TEXT("an older build"), Plan, *Record, StoryFlowReconcileSkip::OlderBuild);
	TestEqual(TEXT("the reason is olderBuild"), Plan.Skip, TEXT("olderBuild"));
	return true;
}

STORYFLOW_PLAN_TEST(FStoryFlowReconcilePlanP16Test, "StoryFlow.Reconcile.Plan.P16")

bool FStoryFlowReconcilePlanP16Test::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcilePlannerTestHelpers;

	const UStoryFlowProjectAsset* Record = NewRecord({ ScriptEntry(IdA, TEXT("scripts/x")), MediaEntry(TEXT("images/bg.png"), TEXT("hash-bg")) });

	// No projectId: the project has none, so nothing tells this build's project from another's.
	FBuild NoProjectId;
	NoProjectId.Info.ProjectId.Reset();
	NoProjectId.Script(TEXT("act1/x.json"), IdA);
	const FStoryFlowReconcilePlan WithoutId = PlanFor(*Record, NoProjectId);
	TestSkipped(*this, TEXT("no project id"), WithoutId, *Record, StoryFlowReconcileSkip::NoManifest);
	TestEqual(TEXT("no project id: the reason is noManifest"), WithoutId.Skip, TEXT("noManifest"));

	// No contents: a build from an older StoryFlow Editor lists nothing, so every item would read as deleted.
	FBuild NoContents;
	NoContents.Info.bHasContents = false;
	const FStoryFlowReconcilePlan WithoutContents = PlanFor(*Record, NoContents);
	TestSkipped(*this, TEXT("no contents"), WithoutContents, *Record, StoryFlowReconcileSkip::NoManifest);
	TestEqual(TEXT("no contents: the reason is noManifest"), WithoutContents.Skip, TEXT("noManifest"));
	return true;
}

STORYFLOW_PLAN_TEST(FStoryFlowReconcilePlanP17Test, "StoryFlow.Reconcile.Plan.P17")

bool FStoryFlowReconcilePlanP17Test::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcilePlannerTestHelpers;

	// An entry an earlier sync kept pending, still not in the build: a removal again. One whose item came back is
	// carried on, no longer pending.
	const FStoryFlowOwnedEntry A = Pending(ScriptEntry(IdA, TEXT("scripts/x")));
	const FStoryFlowOwnedEntry B = Pending(ScriptEntry(IdB, TEXT("scripts/y")));
	const UStoryFlowProjectAsset* Record = NewRecord({ A, B });
	FBuild Build;
	Build.Script(TEXT("scripts/y.json"), IdB);
	const FStoryFlowReconcilePlan Plan = PlanFor(*Record, Build);

	TestReconciles(*this, TEXT("pending entries"), Plan);
	if (TestEqual(TEXT("one removal"), Plan.Removals.Num(), 1))
	{
		TestEqual(TEXT("the pending a is removed"), Plan.Removals[0].Identity, IdA);
	}
	TestEqual(TEXT("nothing moves"), Plan.Moves.Num(), 0);
	TestEqual(TEXT("the record lists b alone"), Plan.NewEntries.Num(), 1);
	TestRecorded(*this, TEXT("b, back in the build"), Plan, EStoryFlowOwnedKind::Script, IdB, TEXT("scripts/y"), &B);

	// A pending entry does not stand for the path it was kept at. e was deleted and kept pending, its asset moved aside
	// for d, which holds scripts/e now: the alias to scripts/e leads to d and stays, and e is removed.
	const FStoryFlowOwnedEntry KeptE = Pending(ScriptEntry(IdE, TEXT("scripts/e")));
	UStoryFlowProjectAsset* Kept = NewRecord({ KeptE, ScriptEntry(IdD, TEXT("scripts/e")) });
	Kept->ScriptAliases.Add(TEXT("scripts/old"), TEXT("scripts/e"));
	FBuild WithD;
	WithD.Script(TEXT("scripts/e.json"), IdD);
	FLocations Aside;
	Place(Aside, KeptE, EStoryFlowEntryLocation::InsideElsewhere);
	const FStoryFlowReconcilePlan KeptPlan = PlanFor(*Kept, WithD, Aside);
	TestEqual(TEXT("a kept entry at d's path: the alias to d stays"), KeptPlan.ScriptAliases.FindRef(TEXT("scripts/old")), TEXT("scripts/e"));
	TestTrue(TEXT("a kept entry at d's path: e is removed"), Lists(KeptPlan.Removals, IdE));
	return true;
}

STORYFLOW_PLAN_TEST(FStoryFlowReconcilePlanP18Test, "StoryFlow.Reconcile.Plan.P18")

bool FStoryFlowReconcilePlanP18Test::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcilePlannerTestHelpers;

	// Assets moved out of the output folder by hand are released: dropped from the record and left alone, whether or not
	// their item is still in the build. The import makes a fresh asset for an item still there.
	const FStoryFlowOwnedEntry A = ScriptEntry(IdA, TEXT("scripts/x"));
	const FStoryFlowOwnedEntry B = ScriptEntry(IdB, TEXT("scripts/y"));
	const FStoryFlowOwnedEntry HeroEntry = CharacterEntry(Hero, TEXT("characters\\hero.sfc"));
	const UStoryFlowProjectAsset* Record = NewRecord({ A, HeroEntry, B });
	FBuild Build;
	Build.Script(TEXT("scripts/x.json"), IdA).Script(TEXT("scripts/y.json"), IdB);
	FLocations Locations;
	Place(Locations, A, EStoryFlowEntryLocation::Outside);
	Place(Locations, HeroEntry, EStoryFlowEntryLocation::Outside);
	const FStoryFlowReconcilePlan Plan = PlanFor(*Record, Build, Locations);

	TestReconciles(*this, TEXT("assets moved out"), Plan);
	TestEqual(TEXT("two releases"), Plan.Releases.Num(), 2);
	TestTrue(TEXT("a is released"), Lists(Plan.Releases, IdA));
	TestTrue(TEXT("the hero is released, not removed"), Lists(Plan.Releases, Hero));
	TestEqual(TEXT("nothing removed"), Plan.Removals.Num(), 0);
	TestEqual(TEXT("nothing moves"), Plan.Moves.Num(), 0);
	TestEqual(TEXT("nothing vacated"), Plan.Vacate.Num(), 0);
	TestEqual(TEXT("the record lists a and b"), Plan.NewEntries.Num(), 2);
	TestRecorded(*this, TEXT("a, made fresh"), Plan, EStoryFlowOwnedKind::Script, IdA, TEXT("scripts/x"), nullptr);
	TestRecorded(*this, TEXT("b"), Plan, EStoryFlowOwnedKind::Script, IdB, TEXT("scripts/y"), &B);
	TestFalse(TEXT("the record drops the hero"), Lists(Plan.NewEntries, Hero));
	return true;
}

STORYFLOW_PLAN_TEST(FStoryFlowReconcilePlanP19Test, "StoryFlow.Reconcile.Plan.P19")

bool FStoryFlowReconcilePlanP19Test::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcilePlannerTestHelpers;

	// Assets moved elsewhere inside the output folder by hand move back to their paths: no alias, since no path changed.
	const FStoryFlowOwnedEntry A = ScriptEntry(IdA, TEXT("scripts/x"));
	const FStoryFlowOwnedEntry Background = MediaEntry(TEXT("images/bg.png"), TEXT("hash-bg"));
	const FStoryFlowOwnedEntry SwordEntry = DataAssetEntry(Sword);
	const UStoryFlowProjectAsset* Record = NewRecord({ A, Background, SwordEntry });
	FBuild Build;
	Build.Script(TEXT("scripts/x.json"), IdA).Media(TEXT("images/bg.png"), TEXT("hash-bg")).DataAsset(Sword);
	FLocations Locations;
	Place(Locations, A, EStoryFlowEntryLocation::InsideElsewhere);
	Place(Locations, Background, EStoryFlowEntryLocation::InsideElsewhere);
	Place(Locations, SwordEntry, EStoryFlowEntryLocation::InsideElsewhere);
	const FStoryFlowReconcilePlan Plan = PlanFor(*Record, Build, Locations);

	TestReconciles(*this, TEXT("assets moved inside"), Plan);
	TestEqual(TEXT("three moves back"), Plan.Moves.Num(), 3);
	TestMove(*this, TEXT("a"), Plan, A, TEXT("scripts/x"));
	TestMove(*this, TEXT("the background"), Plan, Background, TEXT("images/bg.png"));
	TestMove(*this, TEXT("the sword"), Plan, SwordEntry, Sword);
	TestEqual(TEXT("no script alias"), Plan.ScriptAliases.Num(), 0);
	TestEqual(TEXT("nothing removed"), Plan.Removals.Num(), 0);
	TestEqual(TEXT("nothing released"), Plan.Releases.Num(), 0);
	TestRecorded(*this, TEXT("a"), Plan, EStoryFlowOwnedKind::Script, IdA, TEXT("scripts/x"), &A);
	TestRecorded(*this, TEXT("the background"), Plan, EStoryFlowOwnedKind::Media, TEXT("images/bg.png"), TEXT("images/bg.png"), &Background);
	TestRecorded(*this, TEXT("the sword"), Plan, EStoryFlowOwnedKind::DataAsset, Sword, Sword, &SwordEntry);
	return true;
}

STORYFLOW_PLAN_TEST(FStoryFlowReconcilePlanP20Test, "StoryFlow.Reconcile.Plan.P20")

bool FStoryFlowReconcilePlanP20Test::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcilePlannerTestHelpers;

	// An alias A to B, then the item at B moves to C: A to C and B to C. For a script and for a character.
	UStoryFlowProjectAsset* Record = NewRecord({ ScriptEntry(IdA, TEXT("scripts/b")), CharacterEntry(Hero, TEXT("characters\\b.sfc")) });
	Record->ScriptAliases.Add(TEXT("scripts/a"), TEXT("scripts/b"));
	Record->CharacterAliases.Add(TEXT("characters\\a.sfc"), TEXT("characters\\b.sfc"));
	FBuild Build;
	Build.Script(TEXT("scripts/c.json"), IdA).Character(Hero, TEXT("characters\\c.sfc"));
	const FStoryFlowReconcilePlan Plan = PlanFor(*Record, Build);

	TestReconciles(*this, TEXT("a chain"), Plan);
	TestEqual(TEXT("both items move"), Plan.Moves.Num(), 2);
	TestEqual(TEXT("two script aliases"), Plan.ScriptAliases.Num(), 2);
	TestEqual(TEXT("scripts/a leads to scripts/c"), Plan.ScriptAliases.FindRef(TEXT("scripts/a")), TEXT("scripts/c"));
	TestEqual(TEXT("scripts/b leads to scripts/c"), Plan.ScriptAliases.FindRef(TEXT("scripts/b")), TEXT("scripts/c"));
	TestEqual(TEXT("two character aliases"), Plan.CharacterAliases.Num(), 2);
	TestEqual(TEXT("characters\\a.sfc leads to characters\\c.sfc"), Plan.CharacterAliases.FindRef(TEXT("characters\\a.sfc")), TEXT("characters\\c.sfc"));
	TestEqual(TEXT("characters\\b.sfc leads to characters\\c.sfc"), Plan.CharacterAliases.FindRef(TEXT("characters\\b.sfc")), TEXT("characters\\c.sfc"));
	return true;
}

STORYFLOW_PLAN_TEST(FStoryFlowReconcilePlanP21Test, "StoryFlow.Reconcile.Plan.P21")

bool FStoryFlowReconcilePlanP21Test::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcilePlannerTestHelpers;

	// An alias A to B, and a new script appears at A: the alias goes, a lookup of A finds the new script.
	{
		UStoryFlowProjectAsset* Record = NewRecord({ ScriptEntry(IdA, TEXT("scripts/b")) });
		Record->ScriptAliases.Add(TEXT("scripts/a"), TEXT("scripts/b"));
		FBuild Build;
		Build.Script(TEXT("scripts/b.json"), IdA).Script(TEXT("scripts/a.json"), IdC);
		const FStoryFlowReconcilePlan Plan = PlanFor(*Record, Build);

		TestReconciles(*this, TEXT("a new script at an alias's path"), Plan);
		TestNothingDone(*this, TEXT("a new script at an alias's path"), Plan);
		TestEqual(TEXT("the alias from scripts/a goes"), Plan.ScriptAliases.Num(), 0);
		TestRecorded(*this, TEXT("c"), Plan, EStoryFlowOwnedKind::Script, IdC, TEXT("scripts/a"), nullptr);
	}

	// The same when a script moves there from elsewhere: its own old path gets the only alias.
	{
		UStoryFlowProjectAsset* Record = NewRecord({ ScriptEntry(IdA, TEXT("scripts/b")), ScriptEntry(IdD, TEXT("scripts/d")) });
		Record->ScriptAliases.Add(TEXT("scripts/a"), TEXT("scripts/b"));
		FBuild Build;
		Build.Script(TEXT("scripts/b.json"), IdA).Script(TEXT("scripts/a.json"), IdD);
		const FStoryFlowReconcilePlan Plan = PlanFor(*Record, Build);

		TestReconciles(*this, TEXT("a script moved to an alias's path"), Plan);
		TestEqual(TEXT("a script moved to an alias's path: one alias"), Plan.ScriptAliases.Num(), 1);
		TestFalse(TEXT("a script moved to an alias's path: the alias from scripts/a goes"), Plan.ScriptAliases.Contains(TEXT("scripts/a")));
		TestEqual(TEXT("a script moved to an alias's path: scripts/d leads to scripts/a"), Plan.ScriptAliases.FindRef(TEXT("scripts/d")), TEXT("scripts/a"));
	}
	return true;
}

STORYFLOW_PLAN_TEST(FStoryFlowReconcilePlanP22Test, "StoryFlow.Reconcile.Plan.P22")

bool FStoryFlowReconcilePlanP22Test::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcilePlannerTestHelpers;

	// Aliases whose target is removed go: the script at scripts/b is deleted, the character at characters\b.sfc too, and
	// the script at scripts/e is deleted while a new one takes its path, which leads nowhere the alias meant.
	UStoryFlowProjectAsset* Record = NewRecord({ ScriptEntry(IdA, TEXT("scripts/b")), ScriptEntry(IdE, TEXT("scripts/e")), CharacterEntry(Hero, TEXT("characters\\b.sfc")) });
	Record->ScriptAliases.Add(TEXT("scripts/a"), TEXT("scripts/b"));
	Record->ScriptAliases.Add(TEXT("scripts/f"), TEXT("scripts/e"));
	Record->CharacterAliases.Add(TEXT("characters\\a.sfc"), TEXT("characters\\b.sfc"));
	FBuild Build;
	Build.Script(TEXT("scripts/e.json"), IdC);
	const FStoryFlowReconcilePlan Plan = PlanFor(*Record, Build);

	TestReconciles(*this, TEXT("alias targets removed"), Plan);
	TestEqual(TEXT("the script and the character are removed"), Plan.Removals.Num(), 2);
	TestTrue(TEXT("a is removed"), Lists(Plan.Removals, IdA));
	TestTrue(TEXT("the hero is removed"), Lists(Plan.Removals, Hero));
	if (TestEqual(TEXT("e makes way for c"), Plan.Vacate.Num(), 1))
	{
		TestEqual(TEXT("e is vacated"), Plan.Vacate[0].Key.Identity, IdE);
	}
	TestEqual(TEXT("every script alias goes"), Plan.ScriptAliases.Num(), 0);
	TestEqual(TEXT("the character alias goes"), Plan.CharacterAliases.Num(), 0);
	return true;
}

STORYFLOW_PLAN_TEST(FStoryFlowReconcilePlanP23Test, "StoryFlow.Reconcile.Plan.P23")

bool FStoryFlowReconcilePlanP23Test::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcilePlannerTestHelpers;

	// Assets deleted by hand: their entries are dropped and no removal is tried. An item still in the build gets a
	// fresh entry for the asset the import makes again.
	const FStoryFlowOwnedEntry A = ScriptEntry(IdA, TEXT("scripts/x"));
	const FStoryFlowOwnedEntry HeroEntry = CharacterEntry(Hero, TEXT("characters\\hero.sfc"));
	const FStoryFlowOwnedEntry Background = MediaEntry(TEXT("images/bg.png"), TEXT("hash-bg"));
	const UStoryFlowProjectAsset* Record = NewRecord({ A, HeroEntry, Background });
	FBuild Build;
	Build.Script(TEXT("scripts/x.json"), IdA);
	FLocations Locations;
	Place(Locations, A, EStoryFlowEntryLocation::Missing);
	Place(Locations, HeroEntry, EStoryFlowEntryLocation::Missing);
	Place(Locations, Background, EStoryFlowEntryLocation::Missing);
	const FStoryFlowReconcilePlan Plan = PlanFor(*Record, Build, Locations);

	TestReconciles(*this, TEXT("assets deleted by hand"), Plan);
	TestNothingDone(*this, TEXT("assets deleted by hand"), Plan);
	TestEqual(TEXT("the record lists a alone"), Plan.NewEntries.Num(), 1);
	TestRecorded(*this, TEXT("a, made fresh"), Plan, EStoryFlowOwnedKind::Script, IdA, TEXT("scripts/x"), nullptr);
	TestFalse(TEXT("the hero's entry is dropped"), Lists(Plan.NewEntries, Hero));
	TestFalse(TEXT("the background's entry is dropped"), Lists(Plan.NewEntries, TEXT("images/bg.png")));

	// A script deleted by hand that also moved in StoryFlow Editor: nothing to move, but its old path still leads to it.
	const FStoryFlowOwnedEntry B = ScriptEntry(IdB, TEXT("scripts/y"));
	const UStoryFlowProjectAsset* MovedRecord = NewRecord({ B });
	FBuild Moved;
	Moved.Script(TEXT("act1/y.json"), IdB);
	FLocations Deleted;
	Place(Deleted, B, EStoryFlowEntryLocation::Missing);
	const FStoryFlowReconcilePlan MovedPlan = PlanFor(*MovedRecord, Moved, Deleted);
	TestNothingDone(*this, TEXT("deleted by hand and moved"), MovedPlan);
	TestRecorded(*this, TEXT("deleted by hand and moved: b, made fresh"), MovedPlan, EStoryFlowOwnedKind::Script, IdB, TEXT("act1/y"), nullptr);
	TestEqual(TEXT("deleted by hand and moved: scripts/y leads to act1/y"), MovedPlan.ScriptAliases.FindRef(TEXT("scripts/y")), TEXT("act1/y"));
	return true;
}

STORYFLOW_PLAN_TEST(FStoryFlowReconcilePlanKeptCopyTest, "StoryFlow.Reconcile.Plan.KeptCopy")

bool FStoryFlowReconcilePlanKeptCopyTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcilePlannerTestHelpers;

	// A kept copy: an asset the caller kept, pending, for an item another entry carries. Here a moved script's old asset
	// whose delete was refused: a is live at act1/x, its old asset stays at scripts/x.
	const FStoryFlowOwnedEntry Live = ScriptEntry(IdA, TEXT("act1/x"));
	const FStoryFlowOwnedEntry Copy = Pending(WithObject(ScriptEntry(IdA, TEXT("scripts/x")), TEXT("/Game/StoryFlowPlanTests/a_old.a_old")));
	FBuild Build;
	Build.Script(TEXT("act1/x.json"), IdA);

	// Listed after the live entry or before it, the copy is a removal: never moved, never made not pending, never a
	// second entry for a.
	const UStoryFlowProjectAsset* CopyAfter = NewRecord({ Live, Copy });
	const UStoryFlowProjectAsset* CopyBefore = NewRecord({ Copy, Live });
	for (const UStoryFlowProjectAsset* Record : { CopyAfter, CopyBefore })
	{
		const FString What = Record == CopyAfter ? TEXT("the copy listed after") : TEXT("the copy listed before");
		const FStoryFlowReconcilePlan Plan = PlanFor(*Record, Build);
		TestReconciles(*this, What, Plan);
		TestEqual(What + TEXT(": nothing moves"), Plan.Moves.Num(), 0);
		TestEqual(What + TEXT(": nothing vacated"), Plan.Vacate.Num(), 0);
		if (TestEqual(What + TEXT(": one removal"), Plan.Removals.Num(), 1))
		{
			TestTrue(What + TEXT(": the copy is removed, still pending"), Plan.Removals[0].bPending && SameObject(Plan.Removals[0], Copy));
		}
		TestEqual(What + TEXT(": one entry for a"), CountEntries(Plan.NewEntries, IdA), 1);
		TestRecorded(*this, What + TEXT(": a"), Plan, EStoryFlowOwnedKind::Script, IdA, TEXT("act1/x"), &Live);
	}

	// a moves back to scripts/x, where its copy sits: the copy is vacated, so a's move finds the path clear.
	{
		FBuild Back;
		Back.Script(TEXT("scripts/x.json"), IdA);
		const FStoryFlowReconcilePlan Plan = PlanFor(*CopyAfter, Back);
		TestEqual(TEXT("moving back over the copy: one move"), Plan.Moves.Num(), 1);
		TestMove(*this, TEXT("moving back over the copy: a"), Plan, Live, TEXT("scripts/x"));
		if (TestEqual(TEXT("moving back over the copy: one vacate"), Plan.Vacate.Num(), 1))
		{
			TestTrue(TEXT("moving back over the copy: the copy is vacated"), SameObject(Plan.Vacate[0].Key, Copy));
			TestEqual(TEXT("moving back over the copy: from scripts/x"), Plan.Vacate[0].Value, TEXT("scripts/x"));
		}
		TestEqual(TEXT("moving back over the copy: nothing removed"), Plan.Removals.Num(), 0);
		TestEqual(TEXT("moving back over the copy: one entry for a"), CountEntries(Plan.NewEntries, IdA), 1);
		TestRecorded(*this, TEXT("moving back over the copy: a"), Plan, EStoryFlowOwnedKind::Script, IdA, TEXT("scripts/x"), &Live);
	}

	// Every kind: the character's copy at a key the build no longer has is a removal, the media file's copy at the path
	// its own item takes is vacated, and the media copy stays as it is while media are held.
	{
		const FStoryFlowOwnedEntry HeroLive = CharacterEntry(Hero, TEXT("characters\\heroes\\hero.sfc"));
		const FStoryFlowOwnedEntry HeroCopy = Pending(WithObject(CharacterEntry(Hero, TEXT("characters\\hero.sfc")), TEXT("/Game/StoryFlowPlanTests/hero_old.hero_old")));
		const FStoryFlowOwnedEntry ImageLive = MediaEntry(TEXT("images/bg.png"), TEXT("hash-bg"));
		const FStoryFlowOwnedEntry ImageCopy = Pending(WithObject(MediaEntry(TEXT("images/bg.png"), TEXT("hash-bg")), TEXT("/Game/StoryFlowPlanTests/bg_old.bg_old")));
		const UStoryFlowProjectAsset* Record = NewRecord({ HeroLive, HeroCopy, ImageLive, ImageCopy });

		FBuild Full;
		Full.Character(Hero, TEXT("characters\\heroes\\hero.sfc")).Media(TEXT("images/bg.png"), TEXT("hash-bg"));
		const FStoryFlowReconcilePlan Plan = PlanFor(*Record, Full);
		TestEqual(TEXT("a character's and a media file's copies: nothing moves"), Plan.Moves.Num(), 0);
		if (TestEqual(TEXT("a character's and a media file's copies: one removal"), Plan.Removals.Num(), 1))
		{
			TestTrue(TEXT("a character's and a media file's copies: the hero's copy is removed"), SameObject(Plan.Removals[0], HeroCopy));
		}
		if (TestEqual(TEXT("a character's and a media file's copies: one vacate"), Plan.Vacate.Num(), 1))
		{
			TestTrue(TEXT("a character's and a media file's copies: the image's copy is vacated"), SameObject(Plan.Vacate[0].Key, ImageCopy));
			TestEqual(TEXT("a character's and a media file's copies: from the image's path"), Plan.Vacate[0].Value, TEXT("images/bg.png"));
		}
		TestEqual(TEXT("a character's and a media file's copies: one entry for the hero"), CountEntries(Plan.NewEntries, Hero), 1);
		TestEqual(TEXT("a character's and a media file's copies: one entry for the image"), CountEntries(Plan.NewEntries, TEXT("images/bg.png")), 1);
		TestRecorded(*this, TEXT("a character's and a media file's copies: the hero"), Plan, EStoryFlowOwnedKind::Character, Hero, TEXT("characters\\heroes\\hero.sfc"), &HeroLive);
		TestRecorded(*this, TEXT("a character's and a media file's copies: the image"), Plan, EStoryFlowOwnedKind::Media, TEXT("images/bg.png"), TEXT("images/bg.png"), &ImageLive);

		FBuild DataOnly;
		DataOnly.Info.bDataOnly = true;
		DataOnly.Character(Hero, TEXT("characters\\heroes\\hero.sfc")).Media(TEXT("images/bg.png"), TEXT(""));
		const FStoryFlowReconcilePlan Held = PlanFor(*Record, DataOnly);
		if (TestEqual(TEXT("media held: the hero's copy alone is removed"), Held.Removals.Num(), 1))
		{
			TestTrue(TEXT("media held: the removal is the hero's copy"), SameObject(Held.Removals[0], HeroCopy));
		}
		TestTrue(TEXT("media held: the image's copy stays as it is"),
			Held.NewEntries.ContainsByPredicate([&ImageCopy](const FStoryFlowOwnedEntry& Entry) { return Entry.bPending && SameObject(Entry, ImageCopy); }));
	}
	return true;
}

STORYFLOW_PLAN_TEST(FStoryFlowReconcilePlanRestoredKeptCopiesTest, "StoryFlow.Reconcile.Plan.RestoredKeptCopies")

bool FStoryFlowReconcilePlanRestoredKeptCopiesTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcilePlannerTestHelpers;

	// a moved from scripts/x to act1/x and its old asset was kept when its delete was refused; then a was deleted while
	// in use and kept too. Every entry for a is pending, the old asset's listed first.
	const FStoryFlowOwnedEntry Old = Pending(WithObject(ScriptEntry(IdA, TEXT("scripts/x")), TEXT("/Game/StoryFlowPlanTests/a_old.a_old")));
	const FStoryFlowOwnedEntry Last = Pending(ScriptEntry(IdA, TEXT("act1/x")));
	const UStoryFlowProjectAsset* Record = NewRecord({ Old, Last });

	// Restored at act1/x: the entry already at a's path carries it, with no move and no vacate, though it is listed
	// second. The other is a removal.
	{
		FBuild AtItsPath;
		AtItsPath.Script(TEXT("act1/x.json"), IdA);
		const FStoryFlowReconcilePlan Plan = PlanFor(*Record, AtItsPath);
		TestReconciles(*this, TEXT("restored at an entry's path"), Plan);
		TestEqual(TEXT("restored at an entry's path: nothing moves"), Plan.Moves.Num(), 0);
		TestEqual(TEXT("restored at an entry's path: nothing vacated"), Plan.Vacate.Num(), 0);
		if (TestEqual(TEXT("restored at an entry's path: one removal"), Plan.Removals.Num(), 1))
		{
			TestTrue(TEXT("restored at an entry's path: the old asset is removed"), SameObject(Plan.Removals[0], Old));
		}
		TestEqual(TEXT("restored at an entry's path: one entry for a"), CountEntries(Plan.NewEntries, IdA), 1);
		TestRecorded(*this, TEXT("restored at an entry's path: a"), Plan, EStoryFlowOwnedKind::Script, IdA, TEXT("act1/x"), &Last);
	}

	// Restored at a path neither entry has: the first in record order carries a there, and the other is a removal.
	{
		FBuild AtANewPath;
		AtANewPath.Script(TEXT("act2/x.json"), IdA);
		const FStoryFlowReconcilePlan Plan = PlanFor(*Record, AtANewPath);
		TestReconciles(*this, TEXT("restored at a new path"), Plan);
		TestEqual(TEXT("restored at a new path: one move"), Plan.Moves.Num(), 1);
		TestMove(*this, TEXT("restored at a new path: the first entry"), Plan, Old, TEXT("act2/x"));
		TestEqual(TEXT("restored at a new path: nothing vacated"), Plan.Vacate.Num(), 0);
		if (TestEqual(TEXT("restored at a new path: one removal"), Plan.Removals.Num(), 1))
		{
			TestTrue(TEXT("restored at a new path: the other is removed"), SameObject(Plan.Removals[0], Last));
		}
		TestEqual(TEXT("restored at a new path: one entry for a"), CountEntries(Plan.NewEntries, IdA), 1);
		TestRecorded(*this, TEXT("restored at a new path: a"), Plan, EStoryFlowOwnedKind::Script, IdA, TEXT("act2/x"), &Old);
	}
	return true;
}

STORYFLOW_PLAN_TEST(FStoryFlowReconcilePlanCarrierInFolderTest, "StoryFlow.Reconcile.Plan.CarrierInFolder")

bool FStoryFlowReconcilePlanCarrierInFolderTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcilePlannerTestHelpers;

	// The entry that carries an item is chosen among those whose asset is still in the output folder.

	// The live image moved elsewhere in the folder by hand, its kept copy Inside at the image's path: the live entry
	// carries the image and moves back, and the copy is vacated so the move finds the path clear.
	{
		const FStoryFlowOwnedEntry ImageLive = MediaEntry(TEXT("images/bg.png"), TEXT("hash-bg"));
		const FStoryFlowOwnedEntry ImageCopy = Pending(WithObject(MediaEntry(TEXT("images/bg.png"), TEXT("hash-bg")), TEXT("/Game/StoryFlowPlanTests/bg_old.bg_old")));
		const UStoryFlowProjectAsset* Record = NewRecord({ ImageLive, ImageCopy });
		FBuild Build;
		Build.Media(TEXT("images/bg.png"), TEXT("hash-bg"));
		FLocations Locations;
		Place(Locations, ImageLive, EStoryFlowEntryLocation::InsideElsewhere);
		const FStoryFlowReconcilePlan Plan = PlanFor(*Record, Build, Locations);

		TestReconciles(*this, TEXT("the live image elsewhere"), Plan);
		TestEqual(TEXT("the live image elsewhere: one move"), Plan.Moves.Num(), 1);
		TestMove(*this, TEXT("the live image elsewhere: the live image"), Plan, ImageLive, TEXT("images/bg.png"));
		if (TestEqual(TEXT("the live image elsewhere: one vacate"), Plan.Vacate.Num(), 1))
		{
			TestTrue(TEXT("the live image elsewhere: the copy is vacated"), SameObject(Plan.Vacate[0].Key, ImageCopy));
			TestEqual(TEXT("the live image elsewhere: from the image's path"), Plan.Vacate[0].Value, TEXT("images/bg.png"));
		}
		TestEqual(TEXT("the live image elsewhere: nothing removed"), Plan.Removals.Num(), 0);
		TestEqual(TEXT("the live image elsewhere: one entry for the image"), CountEntries(Plan.NewEntries, TEXT("images/bg.png")), 1);
		TestRecorded(*this, TEXT("the live image elsewhere: the image"), Plan, EStoryFlowOwnedKind::Media, TEXT("images/bg.png"), TEXT("images/bg.png"), &ImageLive);
	}

	// a's live asset at act1/x, and the old asset kept at scripts/x when its delete was refused.
	const FStoryFlowOwnedEntry Live = ScriptEntry(IdA, TEXT("act1/x"));
	const FStoryFlowOwnedEntry Copy = Pending(WithObject(ScriptEntry(IdA, TEXT("scripts/x")), TEXT("/Game/StoryFlowPlanTests/a_old.a_old")));
	const UStoryFlowProjectAsset* Record = NewRecord({ Live, Copy });
	FBuild AtLivePath;
	AtLivePath.Script(TEXT("act1/x.json"), IdA);

	// The live asset deleted by hand and a moved back to scripts/x: the copy, Inside at that path, carries a with no
	// move, instead of being vacated beside a fresh asset.
	{
		FBuild Back;
		Back.Script(TEXT("scripts/x.json"), IdA);
		FLocations Locations;
		Place(Locations, Live, EStoryFlowEntryLocation::Missing);
		const FStoryFlowReconcilePlan Plan = PlanFor(*Record, Back, Locations);

		TestReconciles(*this, TEXT("the live asset deleted by hand"), Plan);
		TestNothingDone(*this, TEXT("the live asset deleted by hand"), Plan);
		TestEqual(TEXT("the live asset deleted by hand: one entry for a"), CountEntries(Plan.NewEntries, IdA), 1);
		TestRecorded(*this, TEXT("the live asset deleted by hand: a, on the copy"), Plan, EStoryFlowOwnedKind::Script, IdA, TEXT("scripts/x"), &Copy);
	}

	// The live asset moved out of the output folder by hand: it is released, and the copy carries a, moved to a's path.
	{
		FLocations Locations;
		Place(Locations, Live, EStoryFlowEntryLocation::Outside);
		const FStoryFlowReconcilePlan Plan = PlanFor(*Record, AtLivePath, Locations);

		TestReconciles(*this, TEXT("the live asset moved out"), Plan);
		if (TestEqual(TEXT("the live asset moved out: one release"), Plan.Releases.Num(), 1))
		{
			TestTrue(TEXT("the live asset moved out: the live asset is released"), SameObject(Plan.Releases[0], Live));
		}
		TestEqual(TEXT("the live asset moved out: one move"), Plan.Moves.Num(), 1);
		TestMove(*this, TEXT("the live asset moved out: the copy"), Plan, Copy, TEXT("act1/x"));
		TestEqual(TEXT("the live asset moved out: nothing vacated"), Plan.Vacate.Num(), 0);
		TestEqual(TEXT("the live asset moved out: nothing removed"), Plan.Removals.Num(), 0);
		TestEqual(TEXT("the live asset moved out: one entry for a"), CountEntries(Plan.NewEntries, IdA), 1);
		TestRecorded(*this, TEXT("the live asset moved out: a, on the copy"), Plan, EStoryFlowOwnedKind::Script, IdA, TEXT("act1/x"), &Copy);
	}

	// No asset of a left in the folder: as before, each entry is released or dropped, and a gets a fresh entry.
	{
		FLocations Locations;
		Place(Locations, Live, EStoryFlowEntryLocation::Outside);
		Place(Locations, Copy, EStoryFlowEntryLocation::Missing);
		const FStoryFlowReconcilePlan Plan = PlanFor(*Record, AtLivePath, Locations);

		TestReconciles(*this, TEXT("no asset left in the folder"), Plan);
		TestEqual(TEXT("no asset left in the folder: nothing moves"), Plan.Moves.Num(), 0);
		TestEqual(TEXT("no asset left in the folder: nothing vacated"), Plan.Vacate.Num(), 0);
		TestEqual(TEXT("no asset left in the folder: nothing removed"), Plan.Removals.Num(), 0);
		if (TestEqual(TEXT("no asset left in the folder: one release"), Plan.Releases.Num(), 1))
		{
			TestTrue(TEXT("no asset left in the folder: the live asset is released"), SameObject(Plan.Releases[0], Live));
		}
		TestEqual(TEXT("no asset left in the folder: one entry for a"), CountEntries(Plan.NewEntries, IdA), 1);
		TestRecorded(*this, TEXT("no asset left in the folder: a, made fresh"), Plan, EStoryFlowOwnedKind::Script, IdA, TEXT("act1/x"), nullptr);
	}

	// Each entry's location is asked once, though the carrier and the plan both use it.
	int32 Asked = 0;
	StoryFlowPlanReconcile(*Record, AtLivePath.Info, [&Asked](const FStoryFlowOwnedEntry&)
	{
		++Asked;
		return EStoryFlowEntryLocation::Inside;
	}, AtLivePath.MediaHashes);
	TestEqual(TEXT("each entry's location is asked once"), Asked, Record->OwnedEntries.Num());
	return true;
}

STORYFLOW_PLAN_TEST(FStoryFlowReconcilePlanRotationTest, "StoryFlow.Reconcile.Plan.Rotation")

bool FStoryFlowReconcilePlanRotationTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcilePlannerTestHelpers;

	// A rotation in one sync: intro is renamed intro_old and intro_new takes its name, and the same for two characters.
	// The sync that makes them keeps both aliases of each, intro's inert while a real script has intro.
	const FStoryFlowOwnedEntry A = ScriptEntry(IdA, TEXT("scripts/intro"));
	const FStoryFlowOwnedEntry B = ScriptEntry(IdB, TEXT("scripts/intro_new"));
	const FStoryFlowOwnedEntry HeroEntry = CharacterEntry(Hero, TEXT("characters\\hero.sfc"));
	const TCHAR* const Newcomer = TEXT("da_newcomer1");
	const FStoryFlowOwnedEntry NewcomerEntry = CharacterEntry(Newcomer, TEXT("characters\\hero_new.sfc"));
	const UStoryFlowProjectAsset* Record = NewRecord({ A, B, HeroEntry, NewcomerEntry });
	FBuild Rotated;
	Rotated.Script(TEXT("scripts/intro_old.json"), IdA).Script(TEXT("scripts/intro.json"), IdB)
		.Character(Hero, TEXT("characters\\hero_old.sfc")).Character(Newcomer, TEXT("characters\\hero.sfc"));
	const FStoryFlowReconcilePlan Plan = PlanFor(*Record, Rotated);

	TestReconciles(*this, TEXT("the rotation"), Plan);
	TestEqual(TEXT("the rotation: two script aliases"), Plan.ScriptAliases.Num(), 2);
	TestEqual(TEXT("the rotation: intro leads to intro_old"), Plan.ScriptAliases.FindRef(TEXT("scripts/intro")), TEXT("scripts/intro_old"));
	TestEqual(TEXT("the rotation: intro_new leads to intro"), Plan.ScriptAliases.FindRef(TEXT("scripts/intro_new")), TEXT("scripts/intro"));
	TestEqual(TEXT("the rotation: two character aliases"), Plan.CharacterAliases.Num(), 2);
	TestEqual(TEXT("the rotation: hero leads to hero_old"), Plan.CharacterAliases.FindRef(TEXT("characters\\hero.sfc")), TEXT("characters\\hero_old.sfc"));

	// Then the script and the character now at the old names are deleted. Those names were other items' in the build
	// before, so the aliases carried from them go: the old names find nothing, never the older items.
	UStoryFlowProjectAsset* Next = NewRecord({});
	Next->OwnedEntries = Plan.NewEntries;
	Next->ScriptAliases = Plan.ScriptAliases;
	Next->CharacterAliases = Plan.CharacterAliases;
	FBuild Deleted;
	Deleted.Script(TEXT("scripts/intro_old.json"), IdA).Character(Hero, TEXT("characters\\hero_old.sfc"));
	const FStoryFlowReconcilePlan After = PlanFor(*Next, Deleted);

	TestReconciles(*this, TEXT("the delete"), After);
	TestTrue(TEXT("the delete: the script at intro is removed"), Lists(After.Removals, IdB));
	TestTrue(TEXT("the delete: the character at hero is removed"), Lists(After.Removals, Newcomer));
	TestFalse(TEXT("the delete: intro leads nowhere"), After.ScriptAliases.Contains(TEXT("scripts/intro")));
	TestEqual(TEXT("the delete: no script aliases"), After.ScriptAliases.Num(), 0);
	TestFalse(TEXT("the delete: hero leads nowhere"), After.CharacterAliases.Contains(TEXT("characters\\hero.sfc")));
	TestEqual(TEXT("the delete: no character aliases"), After.CharacterAliases.Num(), 0);

	// Without the delete, the next sync drops the alias carried from a path another item held, and keeps the one from a
	// path nothing held
	const FStoryFlowReconcilePlan Unchanged = PlanFor(*Next, Rotated);
	TestNothingDone(*this, TEXT("the rotation again"), Unchanged);
	TestFalse(TEXT("the rotation again: intro's alias goes"), Unchanged.ScriptAliases.Contains(TEXT("scripts/intro")));
	TestEqual(TEXT("the rotation again: intro_new's stays"), Unchanged.ScriptAliases.FindRef(TEXT("scripts/intro_new")), TEXT("scripts/intro"));
	TestFalse(TEXT("the rotation again: hero's alias goes"), Unchanged.CharacterAliases.Contains(TEXT("characters\\hero.sfc")));
	TestEqual(TEXT("the rotation again: hero_new's stays"), Unchanged.CharacterAliases.FindRef(TEXT("characters\\hero_new.sfc")), TEXT("characters\\hero.sfc"));
	return true;
}

// ============================================================================
// Skip reasons: the edges of each, and the order they are checked in
// ============================================================================

STORYFLOW_PLAN_TEST(FStoryFlowReconcilePlanSkipNoManifestTest, "StoryFlow.Reconcile.Plan.Skip.NoManifest")

bool FStoryFlowReconcilePlanSkipNoManifestTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcilePlannerTestHelpers;

	const UStoryFlowProjectAsset* Record = NewRecord({ ScriptEntry(IdA, TEXT("scripts/x")) });

	// Checked first: a build with no project id that every later check would refuse too.
	FBuild Everything;
	Everything.Info.ProjectId.Reset();
	Everything.Info.Modified = TEXT("2026-01-01T00:00:00.000Z");
	Everything.Script(TEXT("../x.json"), TEXT("not-an-id"));
	TestSkipped(*this, TEXT("every reason at once"), PlanFor(*Record, Everything), *Record, StoryFlowReconcileSkip::NoManifest);

	// A project id and a contents list are all it takes.
	FBuild Manifest;
	Manifest.Script(TEXT("scripts/x.json"), IdA);
	const FStoryFlowReconcilePlan Plan = PlanFor(*Record, Manifest);
	TestReconciles(*this, TEXT("a project id and contents"), Plan);
	TestRecorded(*this, TEXT("a"), Plan, EStoryFlowOwnedKind::Script, IdA, TEXT("scripts/x"), &Record->OwnedEntries[0]);
	return true;
}

STORYFLOW_PLAN_TEST(FStoryFlowReconcilePlanSkipInvalidIdsTest, "StoryFlow.Reconcile.Plan.Skip.InvalidIds")

bool FStoryFlowReconcilePlanSkipInvalidIdsTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcilePlannerTestHelpers;

	// A script entry with a bad id would match no entry and read as a deleted script, so the whole build is refused.
	const UStoryFlowProjectAsset* Record = NewRecord({ ScriptEntry(IdA, TEXT("scripts/x")), ScriptEntry(IdB, TEXT("scripts/y")) });

	struct FBadId
	{
		const TCHAR* What;
		const TCHAR* Id;
	};
	const FBadId BadIds[] = {
		{ TEXT("no id"), TEXT("") },
		{ TEXT("an uppercase id"), TEXT("BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB") },
		{ TEXT("a 31-character id"), TEXT("bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb") },
		{ TEXT("a 33-character id"), TEXT("bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb") },
		{ TEXT("an id with a letter past f"), TEXT("gbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb") },
		{ TEXT("a dashed id"), TEXT("bbbbbbbb-bbbb-bbbb-bbbb-bbbbbbbbbbbb") },
	};
	for (const FBadId& Bad : BadIds)
	{
		FBuild Build;
		Build.Script(TEXT("scripts/x.json"), IdA).Script(TEXT("scripts/y.json"), Bad.Id);
		TestSkipped(*this, Bad.What, PlanFor(*Record, Build), *Record, StoryFlowReconcileSkip::InvalidIds);
	}

	// Two scripts sharing one id.
	FBuild Shared;
	Shared.Script(TEXT("scripts/x.json"), IdA).Script(TEXT("scripts/y.json"), IdA);
	TestSkipped(*this, TEXT("two scripts sharing an id"), PlanFor(*Record, Shared), *Record, StoryFlowReconcileSkip::InvalidIds);

	// Checked before the paths and the export time.
	FBuild Later;
	Later.Info.Modified = TEXT("2026-01-01T00:00:00.000Z");
	Later.Script(TEXT("../x.json"), TEXT("not-an-id"));
	TestSkipped(*this, TEXT("a bad id, a path outside and an older build"), PlanFor(*Record, Later), *Record, StoryFlowReconcileSkip::InvalidIds);

	// Valid, unique ids reconcile.
	FBuild Valid;
	Valid.Script(TEXT("scripts/x.json"), IdA).Script(TEXT("scripts/y.json"), IdB);
	TestReconciles(*this, TEXT("valid ids"), PlanFor(*Record, Valid));
	return true;
}

STORYFLOW_PLAN_TEST(FStoryFlowReconcilePlanSkipPathOutsideBuildTest, "StoryFlow.Reconcile.Plan.Skip.PathOutsideBuild")

bool FStoryFlowReconcilePlanSkipPathOutsideBuildTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcilePlannerTestHelpers;

	// A contents path outside the build is never read or hashed, so the whole build is refused.
	const UStoryFlowProjectAsset* Record = NewRecord({ ScriptEntry(IdA, TEXT("scripts/x")), MediaEntry(TEXT("images/bg.png"), TEXT("hash-bg")) });

	struct FOutside
	{
		const TCHAR* What;
		const TCHAR* ScriptPath;
		const TCHAR* MediaPath;
	};
	const FOutside Outside[] = {
		{ TEXT("a rooted script path"), TEXT("/scripts/x.json"), TEXT("images/bg.png") },
		{ TEXT("a rooted script path with a backslash"), TEXT("\\scripts\\x.json"), TEXT("images/bg.png") },
		{ TEXT("a script path on a drive"), TEXT("C:/scripts/x.json"), TEXT("images/bg.png") },
		{ TEXT("a script path on a share"), TEXT("\\\\server\\share\\x.json"), TEXT("images/bg.png") },
		{ TEXT("a script path climbing out"), TEXT("../x.json"), TEXT("images/bg.png") },
		{ TEXT("a script path climbing out with a backslash"), TEXT("..\\x.json"), TEXT("images/bg.png") },
		{ TEXT("a script path climbing out further down"), TEXT("scripts/../../x.json"), TEXT("images/bg.png") },
		{ TEXT("a rooted media path"), TEXT("scripts/x.json"), TEXT("/images/bg.png") },
		{ TEXT("a media path on a drive"), TEXT("scripts/x.json"), TEXT("D:\\images\\bg.png") },
		{ TEXT("a media path climbing out"), TEXT("scripts/x.json"), TEXT("../images/bg.png") },
		{ TEXT("a media path climbing out further down"), TEXT("scripts/x.json"), TEXT("images/./../../bg.png") },
	};
	for (const FOutside& Row : Outside)
	{
		FBuild Build;
		Build.Script(Row.ScriptPath, IdA).Media(Row.MediaPath, TEXT("hash-bg"));
		TestSkipped(*this, Row.What, PlanFor(*Record, Build), *Record, StoryFlowReconcileSkip::PathOutsideBuild);
	}

	// Checked before the export time.
	FBuild Older;
	Older.Info.Modified = TEXT("2026-01-01T00:00:00.000Z");
	Older.Script(TEXT("../x.json"), IdA);
	TestSkipped(*this, TEXT("a path outside and an older build"), PlanFor(*Record, Older), *Record, StoryFlowReconcileSkip::PathOutsideBuild);

	// ".." that stays inside the build reconciles.
	FBuild Inside;
	Inside.Script(TEXT("scripts/../x.json"), IdA).Media(TEXT("images/./more/../bg.png"), TEXT("hash-bg"));
	TestReconciles(*this, TEXT("paths that stay inside"), PlanFor(*Record, Inside));
	return true;
}

STORYFLOW_PLAN_TEST(FStoryFlowReconcilePlanSkipOlderBuildTest, "StoryFlow.Reconcile.Plan.Skip.OlderBuild")

bool FStoryFlowReconcilePlanSkipOlderBuildTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcilePlannerTestHelpers;

	UStoryFlowProjectAsset* Record = NewRecord({ ScriptEntry(IdA, TEXT("scripts/x")) });

	struct FExportTime
	{
		const TCHAR* What;
		const TCHAR* Modified;
		bool bOlder;
	};
	const FExportTime Times[] = {
		{ TEXT("a millisecond older"), TEXT("2026-11-17T08:59:59.999Z"), true },
		{ TEXT("a year older"), TEXT("2025-11-17T09:00:00.000Z"), true },
		{ TEXT("no export time"), TEXT(""), true },
		{ TEXT("the same export"), LastExport, false },
		{ TEXT("a millisecond newer"), TEXT("2026-11-17T09:00:00.001Z"), false },
	};
	for (const FExportTime& Time : Times)
	{
		FBuild Build;
		Build.Info.Modified = Time.Modified;
		Build.Script(TEXT("scripts/x.json"), IdA);
		const FStoryFlowReconcilePlan Plan = PlanFor(*Record, Build);
		if (Time.bOlder)
		{
			TestSkipped(*this, Time.What, Plan, *Record, StoryFlowReconcileSkip::OlderBuild);
		}
		else
		{
			TestReconciles(*this, Time.What, Plan);
		}
	}

	// Checked before the project: an older build of another project switches nothing.
	FBuild OtherProject;
	OtherProject.Info.ProjectId = OtherProjectId;
	OtherProject.Info.Modified = TEXT("2026-01-01T00:00:00.000Z");
	TestSkipped(*this, TEXT("an older build of another project"), PlanFor(*Record, OtherProject), *Record, StoryFlowReconcileSkip::OlderBuild);

	// A record never reconciled has no time to be older than.
	Record->LastReconciledExport.Reset();
	FBuild Early;
	Early.Info.Modified = TEXT("2020-01-01T00:00:00.000Z");
	Early.Script(TEXT("scripts/x.json"), IdA);
	TestReconciles(*this, TEXT("a record never reconciled"), PlanFor(*Record, Early));
	return true;
}

#undef STORYFLOW_PLAN_TEST

#endif // WITH_DEV_AUTOMATION_TESTS
