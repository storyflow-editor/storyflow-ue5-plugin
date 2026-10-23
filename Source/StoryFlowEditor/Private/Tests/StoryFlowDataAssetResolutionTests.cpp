// Copyright 2026 StoryFlow. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Data/StoryFlowDataAssetAsset.h"
#include "Data/StoryFlowDataAssetStore.h"
#include "Data/StoryFlowProjectAsset.h"
#include "Data/StoryFlowSaveGame.h"
#include "Data/StoryFlowScriptAsset.h"
#include "Import/StoryFlowImporter.h"
#include "StoryFlowEngineContractFixtures.h"
#include "StoryFlowRuntime.h"
#include "EditorAssetLibrary.h"
#include "HAL/FileManager.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/ObjectReader.h"
#include "Serialization/ObjectWriter.h"
#include "UObject/GCObjectScopeGuard.h"
#include "UObject/Package.h"

/**
 * The Data Asset (.sfd) store and chain resolver against the SHARED GOLDEN FIXTURES — the
 * cross-engine parity gate for contract §4 and §5.
 *
 * TestContent/engine-contract/data-assets-*.json are checked in VERBATIM from the editor repo
 * and were GENERATED from the HTML runtime (src/renderer/runtime/runtime-data-assets.js), the
 * normative implementation. Every engine's plugin consumes the same files, so a store that
 * drifts from the reference fails here rather than in someone's game.
 *
 * WHICH FIXTURES THIS FILE OWNS, and which it deliberately leaves alone:
 *  - data-assets-seed.json ............ read here (the seed family every test below builds on)
 *  - data-assets-resolution.json ...... read here (§4, empty overlay)
 *  - data-assets-writes.json .......... `writes` + `postWriteResolutions` read here (§5).
 *      Its `saveKey` member belongs to TASK U3, which adds the sparse `dataAssets` save key —
 *      the Writes test below deliberately stops at the post-write resolution table.
 *  - data-assets-degraded.json ........ belongs to TASK U2, which adds the accessor node arms
 *      and the §6 degraded ladder. Nothing here reads it, and that is not an oversight.
 *
 * The seed is loaded through the REAL IMPORTER, not a parser written for the test: import is
 * where the seed's shape (ordered map entry lists, typed overrides, skipped category rows)
 * turns into engine data, and a test that parsed the fixture itself would happily pass while
 * the importer mangled it.
 *
 * Run via: Session Frontend > Automation > "StoryFlow.DataAssets", or
 *   UnrealEditor-Cmd.exe StoryFlow.uproject -ExecCmds="Automation RunTests StoryFlow.DataAssets.Resolution" -TestExit="Automation Test Queue Empty" -unattended -nullrhi
 */

namespace StoryFlowDataAssetTestHelpers
{
	const TCHAR* TestRoot = TEXT("/Game/StoryFlowDataAssetTests");

	// The seed family's asset and variable ids, each annotated with where it lives on the chain,
	// live in StoryFlowEngineContractFixtures.h — shared with the node tests so the two files
	// cannot disagree about which hex string is which variable.
	using namespace StoryFlowEngineContract;

	FString FixtureBuildDir()
	{
		return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Temp/StoryFlowDataAssetFixture"));
	}

	/** The plugin-relative home of the shared cross-engine fixtures. */

	/** The smallest project.json ImportProject accepts, so a seed can ride a real import. */
	bool WriteMinimalProject(const FString& Dir)
	{
		return FFileHelper::SaveStringToFile(TEXT(R"JSON({"version":"1.0.0","apiVersion":"1","startupScript":"main"})JSON"),
			*FPaths::Combine(Dir, TEXT("project.json")));
	}

	/**
	 * Import a build folder holding the given data-assets.json body, and hand back the seed the
	 * subsystem would install (StoryFlowDataAssets::BuildSeed — the same call SetProject makes).
	 */
	UStoryFlowProjectAsset* ImportSeedJson(const FString& DataAssetsJson, StoryFlowDataAssets::FSeed& OutSeed)
	{
		const FString Dir = FixtureBuildDir();
		IFileManager::Get().MakeDirectory(*Dir, true);
		if (!WriteMinimalProject(Dir) || !FFileHelper::SaveStringToFile(DataAssetsJson, *FPaths::Combine(Dir, TEXT("data-assets.json"))))
		{
			return nullptr;
		}

		UStoryFlowProjectAsset* Project = UStoryFlowImporter::ImportProject(Dir, TestRoot);
		if (Project)
		{
			StoryFlowDataAssets::BuildSeed(Project->DataAssets, OutSeed);
		}
		return Project;
	}

	void CleanUp()
	{
		UEditorAssetLibrary::DeleteDirectory(TestRoot);
		IFileManager::Get().DeleteDirectory(*FixtureBuildDir(), false, true);
	}

	/**
	 * The preamble every fixture-driven test shares: read data-assets-seed.json off disk, clear
	 * any assets a previous run left behind (a stale one carries a matching hash and would be
	 * skipped, never re-parsed), and import it. False means the test cannot proceed; it has
	 * already reported why.
	 */
	bool LoadFixtureSeed(FAutomationTestBase& Test, StoryFlowDataAssets::FSeed& OutSeed)
	{
		const FString SeedPath = FixturePath(TEXT("data-assets-seed.json"));
		FString SeedJson;
		if (!Test.TestTrue(TEXT("data-assets-seed.json is readable"), !SeedPath.IsEmpty() && FFileHelper::LoadFileToString(SeedJson, *SeedPath)))
		{
			return false;
		}

		UEditorAssetLibrary::DeleteDirectory(TestRoot);

		if (!Test.TestNotNull(TEXT("the seed fixture imports"), ImportSeedJson(SeedJson, OutSeed)))
		{
			CleanUp();
			return false;
		}
		return true;
	}

	// The fixture comparison helpers VariantMatchesJson / AssertResolutionTable / IsStringFamily
	// moved to StoryFlowEngineContractFixtures.h when a THIRD suite (StoryFlow.DataAssets.Save)
	// started comparing against the same fixtures — reached here through the `using namespace
	// StoryFlowEngineContract` above, unqualified exactly as before.
}

// ============================================================================
// The golden resolution table (§4, empty overlay)
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDataAssetResolutionFixtureTest,
	"StoryFlow.DataAssets.Resolution.GoldenFixture",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowDataAssetResolutionFixtureTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowDataAssetTestHelpers;

	TSharedPtr<FJsonObject> ResolutionFixture = LoadFixture(TEXT("data-assets-resolution.json"));
	if (!TestTrue(TEXT("data-assets-resolution.json parses"), ResolutionFixture.IsValid()))
	{
		return false;
	}

	StoryFlowDataAssets::FSeed Seed;
	if (!LoadFixtureSeed(*this, Seed))
	{
		return false;
	}

	// Cardinality assertions against the fixture. If a fixture regen moves any of these, the
	// failure should read as "the fixture changed", not as "the importer broke".
	TestEqual(TEXT("data-assets-seed.json still carries 3 assets, all imported"), Seed.Num(), 3);
	if (const FStoryFlowDataAssetDef* Base = Seed.Find(BaseId))
	{
		TestEqual(TEXT("the seed fixture's base is still named CreatureBase"), Base->Name, TEXT("CreatureBase"));
		TestTrue(TEXT("the seed fixture's base is still a root (no parent)"), Base->Parent.IsEmpty());
		// The fixture's base declares 12 rows, one of them the category that must not survive
		TestEqual(TEXT("the seed fixture's base keeps 11 of its 12 rows, the category dropped"), Base->Variables.Num(), 11);
	}
	else
	{
		AddError(TEXT("the base asset is missing from the seed"));
	}
	if (const FStoryFlowDataAssetDef* Child = Seed.Find(ChildId))
	{
		TestEqual(TEXT("the seed fixture's child still points at the base"), Child->Parent, FString(BaseId));
		TestEqual(TEXT("the seed fixture's child still carries 3 overrides"), Child->Overrides.Num(), 3);
	}
	else
	{
		AddError(TEXT("the child asset is missing from the seed"));
	}

	// Every record is asserted against an EMPTY overlay: this fixture is pure file state
	const StoryFlowDataAssets::FOverlay EmptyOverlay;

	const TArray<TSharedPtr<FJsonValue>>* Resolutions = nullptr;
	if (!TestTrue(TEXT("the fixture carries a resolutions array"), ResolutionFixture->TryGetArrayField(TEXT("resolutions"), Resolutions)))
	{
		CleanUp();
		return false;
	}

	const int32 Compared = AssertResolutionTable(*this, Seed, EmptyOverlay, *Resolutions, TEXT("resolutions"));
	TestEqual(TEXT("every data-assets-resolution.json record was compared"), Compared, Resolutions->Num());
	TestTrue(TEXT("data-assets-resolution.json is not empty"), Resolutions->Num() > 0);

	CleanUp();
	return true;
}

// ============================================================================
// The golden write sequence (§5) and the resolution table it leaves behind
// ============================================================================

// WriteValueFromJson — the fixture-write -> variant helper — also lives in
// StoryFlowEngineContractFixtures.h now, shared with the save suite that replays the same writes.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDataAssetWritesFixtureTest,
	"StoryFlow.DataAssets.Resolution.Writes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowDataAssetWritesFixtureTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowDataAssetTestHelpers;

	TSharedPtr<FJsonObject> WritesFixture = LoadFixture(TEXT("data-assets-writes.json"));
	if (!TestTrue(TEXT("data-assets-writes.json parses"), WritesFixture.IsValid()))
	{
		return false;
	}

	StoryFlowDataAssets::FSeed Seed;
	if (!LoadFixtureSeed(*this, Seed))
	{
		return false;
	}

	StoryFlowDataAssets::FOverlay Overlay;

	// --- Replay the scripted writes in order ---
	const TArray<TSharedPtr<FJsonValue>>* Writes = nullptr;
	if (!TestTrue(TEXT("the fixture carries a writes array"), WritesFixture->TryGetArrayField(TEXT("writes"), Writes)))
	{
		CleanUp();
		return false;
	}

	int32 Replayed = 0;
	for (const TSharedPtr<FJsonValue>& WriteValue : *Writes)
	{
		const TSharedPtr<FJsonObject> Write = WriteValue->AsObject();
		if (!Write.IsValid())
		{
			AddError(TEXT("writes: a record is not an object"));
			continue;
		}

		const FString AssetId = Write->GetStringField(TEXT("assetId"));
		const FString VariableId = Write->GetStringField(TEXT("variableId"));
		const FString Expect = Write->GetStringField(TEXT("expect"));
		FString Note;
		Write->TryGetStringField(TEXT("note"), Note);

		const FStoryFlowVariant Value = WriteValueFromJson(Seed, AssetId, VariableId, Write->TryGetField(TEXT("value")));
		const bool bWritten = StoryFlowDataAssets::TrySet(Seed, Overlay, AssetId, VariableId, Value);

		TestTrue(FString::Printf(TEXT("write %d is %s -- %s"), Replayed, *Expect, *Note), bWritten == (Expect == TEXT("written")));
		++Replayed;
	}
	TestEqual(TEXT("every data-assets-writes.json write was replayed"), Replayed, Writes->Num());
	TestTrue(TEXT("data-assets-writes.json is not empty"), Writes->Num() > 0);

	// The refused write must not have reached the overlay at all — three assets were written to
	TestEqual(TEXT("only the assets the fixture writes to have overlay entries"), Overlay.Num(), 3);

	// --- Then the whole post-write resolution table ---
	const TArray<TSharedPtr<FJsonValue>>* PostWrite = nullptr;
	if (!TestTrue(TEXT("the fixture carries a postWriteResolutions array"), WritesFixture->TryGetArrayField(TEXT("postWriteResolutions"), PostWrite)))
	{
		CleanUp();
		return false;
	}

	const int32 Compared = AssertResolutionTable(*this, Seed, Overlay, *PostWrite, TEXT("postWriteResolutions"));
	TestEqual(TEXT("every data-assets-writes.json postWriteResolutions record was compared"), Compared, PostWrite->Num());
	TestTrue(TEXT("postWriteResolutions is not empty"), PostWrite->Num() > 0);

	// The fixture's `saveKey` is TASK U3's (the sparse dataAssets save key, contract §7) and is
	// deliberately not read here.

	CleanUp();
	return true;
}

// ============================================================================
// Store behaviour the fixtures cannot express: aliasing and reset
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDataAssetOverlayTest,
	"StoryFlow.DataAssets.Resolution.Overlay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowDataAssetOverlayTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowDataAssetTestHelpers;

	// Precedence and cascade are the WRITES FIXTURE's job (see the Writes test). What is left
	// here is what a value-table fixture structurally cannot say: that reads and writes COPY,
	// and that reset drops the overlay without touching the seed.
	StoryFlowDataAssets::FSeed Seed;
	if (!LoadFixtureSeed(*this, Seed))
	{
		return false;
	}

	StoryFlowDataAssets::FOverlay Overlay;

	// --- Write refusals (contract §5) ---
	TestFalse(TEXT("a write to an unknown asset is refused"),
		StoryFlowDataAssets::TrySet(Seed, Overlay, AbsentId, AliveId, FStoryFlowVariant::FromBool(false)));
	TestFalse(TEXT("a write to an undeclared id is refused"),
		StoryFlowDataAssets::TrySet(Seed, Overlay, BaseId, NowhereId, FStoryFlowVariant::FromBool(false)));
	TestFalse(TEXT("a write to a category row is refused"),
		StoryFlowDataAssets::TrySet(Seed, Overlay, BaseId, LoreId, FStoryFlowVariant::FromBool(false)));
	TestEqual(TEXT("no refused write touched the overlay"), Overlay.Num(), 0);

	// --- Copy on read: graph code must not reach the store through a read (§3) ---
	{
		FStoryFlowVariant Read = StoryFlowDataAssets::Resolve(Seed, Overlay, ChildId, TagsId);
		TestEqual(TEXT("the array resolves through the child's override"), Read.GetArray().Num(), 2);
		Read.GetArrayMutable().Empty();
		TestEqual(TEXT("mutating a read array leaves the seed alone"),
			StoryFlowDataAssets::Resolve(Seed, Overlay, ChildId, TagsId).GetArray().Num(), 2);

		FStoryFlowVariant ReadMap = StoryFlowDataAssets::Resolve(Seed, Overlay, BaseId, LootId);
		TestEqual(TEXT("the map resolves with its authored entries"), ReadMap.GetMap().Num(), 2);
		ReadMap.GetMapMutable().Empty();
		TestEqual(TEXT("mutating a read map leaves the seed alone"),
			StoryFlowDataAssets::Resolve(Seed, Overlay, BaseId, LootId).GetMap().Num(), 2);
	}

	// --- Deep copy on write: the caller's container must not alias the overlay (§5) ---
	{
		TArray<FStoryFlowMapEntry> Entries;
		FStoryFlowMapEntry Entry;
		Entry.Key.SetString(TEXT("bones"));
		Entry.Value.SetInt(3);
		Entries.Add(Entry);
		FStoryFlowVariant MapWrite;
		MapWrite.SetMap(Entries);
		TestTrue(TEXT("a map write through the base lands"), StoryFlowDataAssets::TrySet(Seed, Overlay, BaseId, LootId, MapWrite));
		MapWrite.GetMapMutable().Empty();
		// Gates the indexed read below — an unguarded [0] on a regressed empty result aborts
		// the suite instead of reporting the failure.
		if (TestEqual(TEXT("mutating the written map afterwards leaves the overlay alone"),
			StoryFlowDataAssets::Resolve(Seed, Overlay, BaseId, LootId).GetMap().Num(), 1))
		{
			// Map writes REPLACE the whole value, never merge
			TestEqual(TEXT("the map write replaced the whole value"),
				StoryFlowDataAssets::Resolve(Seed, Overlay, BaseId, LootId).GetMap()[0].Key.GetString(), TEXT("bones"));
		}
	}

	// --- Reset clears the overlay ONLY (§3) ---
	TestTrue(TEXT("a boolean write through the base lands"),
		StoryFlowDataAssets::TrySet(Seed, Overlay, BaseId, AliveId, FStoryFlowVariant::FromBool(false)));
	StoryFlowDataAssets::ResetOverlay(Overlay);
	TestEqual(TEXT("reset empties the overlay"), Overlay.Num(), 0);
	TestTrue(TEXT("the seed's own value is back after a reset"), StoryFlowDataAssets::Resolve(Seed, Overlay, BaseId, AliveId).GetBool(false));
	TestEqual(TEXT("and so is the seed's map, untouched by the write above"),
		StoryFlowDataAssets::Resolve(Seed, Overlay, BaseId, LootId).GetMap().Num(), 2);

	CleanUp();
	return true;
}

// ============================================================================
// DeclMatches — the §6.1 snapshot rule, mirrored from the editor/runtime parity table
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDataAssetDeclMatchesTest,
	"StoryFlow.DataAssets.Resolution.DeclMatches",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowDataAssetDeclMatchesTest::RunTest(const FString& Parameters)
{
	// Row for row, this is the editor repo's GOLDEN PAIR table in
	// src/__tests__/runtime/data-asset-nodes.test.ts ("editor/runtime parity:
	// dataAssetDeclMatches vs matchesSnapshot"), which runs one fixture list through the HTML
	// runtime's dataAssetDeclMatches AND the editor's matchesSnapshot and requires they agree.
	// This is the third copy of that rule, so it gets the same table: drift here is a binding
	// the editor paints broken that Unreal keeps resolving, or one painted healthy that
	// silently reads a type default.
	struct FCase
	{
		const TCHAR* Name;
		// The chain's declaration
		EStoryFlowVariableType DeclType;
		bool bDeclIsArray;
		EStoryFlowVariableType DeclKeyType;
		EStoryFlowVariableType DeclValueType;
		// The accessor node's spawn-time snapshot
		EStoryFlowVariableType SnapType;
		bool bSnapIsArray;
		EStoryFlowVariableType SnapKeyType;
		EStoryFlowVariableType SnapValueType;
		bool bAgree;
	};

	const EStoryFlowVariableType Str = EStoryFlowVariableType::String;
	const EStoryFlowVariableType Int = EStoryFlowVariableType::Integer;
	const EStoryFlowVariableType Map = EStoryFlowVariableType::Map;

	const FCase Cases[] = {
		{ TEXT("identical scalar"),                       Str, false, Str, Str,  Str, false, Str, Str,  true  },
		{ TEXT("type moved"),                             Int, false, Str, Str,  Str, false, Str, Str,  false },
		{ TEXT("identical array"),                        Str, true,  Str, Str,  Str, true,  Str, Str,  true  },
		{ TEXT("scalar binding over an array declaration"), Str, true,  Str, Str,  Str, false, Str, Str,  false },
		{ TEXT("array binding over a scalar declaration"), Str, false, Str, Str,  Str, true,  Str, Str,  false },
		// The JS row "isArray false vs absent are the same thing" is structural in C++: bIsArray
		// is a bool with no absent state, so an unset snapshot IS false. Kept as a row anyway so
		// the two tables line up one for one.
		{ TEXT("isArray false vs absent are the same thing"), Str, false, Str, Str,  Str, false, Str, Str,  true  },
		{ TEXT("identical map"),                          Map, false, Str, Int,  Map, false, Str, Int,  true  },
		{ TEXT("map value type moved"),                   Map, false, Str, Str,  Map, false, Str, Int,  false },
		{ TEXT("map key type moved"),                     Map, false, Int, Int,  Map, false, Str, Int,  false },
		// The K/V pair is baked into the MAP pin's handle id and means nothing off a scalar, so
		// it must not be compared for one. This is the row that catches a DeclMatches which
		// forgot to gate its K/V comparison on the map type.
		{ TEXT("K/V ignored off a non-map binding"),       Str, false, Int, Int,  Str, false, Str, Str,  true  },
	};

	for (const FCase& Case : Cases)
	{
		FStoryFlowVariable Declaration;
		Declaration.Id = TEXT("v");
		Declaration.Type = Case.DeclType;
		Declaration.bIsArray = Case.bDeclIsArray;
		Declaration.KeyType = Case.DeclKeyType;
		Declaration.ValueType = Case.DeclValueType;

		const bool bMatches = StoryFlowDataAssets::DeclMatches(Declaration, Case.SnapType, Case.bSnapIsArray, Case.SnapKeyType, Case.SnapValueType);
		TestTrue(FString::Printf(TEXT("declMatches: %s (expected %s)"), Case.Name, Case.bAgree ? TEXT("match") : TEXT("stale")),
			bMatches == Case.bAgree);
	}

	// The rows above are enum to enum, so the wire strings never enter. Unity and Godot carry
	// two more rows their string-fed tables can fail, and so can this one through the node-data
	// gate: an unknown wire type, and a CASE VARIANT of a known one. The nine tokens match
	// case-sensitively (contract §2.1, ruled 2026-08-24) — a case variant is an unknown type,
	// not a lenient spelling — and this is what would notice ParseVariableType going lenient
	// again (a TMap<FString, ...> lookup is case-insensitive and used to accept "Boolean").
	TestTrue(TEXT("wire table: the parse itself is case-sensitive"),
		ParseVariableType(TEXT("Integer")) == EStoryFlowVariableType::None);

	FStoryFlowVariable BoolDeclaration;
	BoolDeclaration.Id = TEXT("v");
	BoolDeclaration.Type = EStoryFlowVariableType::Boolean;

	FStoryFlowNodeData CaseVariantSnapshot;
	CaseVariantSnapshot.VariableType = TEXT("Boolean");
	TestFalse(TEXT("declMatches: a case variant of a known wire type is still unknown"),
		StoryFlowDataAssets::DeclMatchesNodeData(BoolDeclaration, CaseVariantSnapshot));

	FStoryFlowNodeData UnknownSnapshot;
	UnknownSnapshot.VariableType = TEXT("widget");
	TestFalse(TEXT("declMatches: an unknown wire type matches nothing"),
		StoryFlowDataAssets::DeclMatchesNodeData(BoolDeclaration, UnknownSnapshot));

	return true;
}

// ============================================================================
// Chain guards: cycles and the depth cap
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDataAssetChainGuardTest,
	"StoryFlow.DataAssets.Resolution.ChainGuards",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowDataAssetChainGuardTest::RunTest(const FString& Parameters)
{
	// Hand-built seeds: none of these chains is authorable in the editor, so no fixture carries
	// them, but contract §4.4 fixes what the resolver does with a malformed one.
	{
		// A -> B -> A, with BOTH levels declaring the same id at different values. The walk
		// must end silently, not spin.
		//
		// The values are what make the VISITED SET observable rather than merely
		// load-bearing. Root-most declaration wins (§4.3), which the walk implements as
		// "the last level visited that declares it". With the guard, A's walk is [A, B] and
		// answers B's 2. Without it, only the depth cap stops the walk, and it runs
		// [A, B, A, B, ...] for 65 levels — an ODD count, so it ends back on A and answers
		// A's 1 instead. Deleting the visited set therefore flips both assertions below,
		// which a same-value cycle fixture would have let through.
		StoryFlowDataAssets::FSeed Seed;
		FStoryFlowVariable DeclaredA;
		DeclaredA.Id = TEXT("v");
		DeclaredA.Type = EStoryFlowVariableType::Integer;
		DeclaredA.Value.SetInt(1);
		FStoryFlowVariable DeclaredB = DeclaredA;
		DeclaredB.Value.SetInt(2);

		FStoryFlowDataAssetDef A;
		A.Id = TEXT("A");
		A.Parent = TEXT("B");
		A.Variables.Add(DeclaredA);
		FStoryFlowDataAssetDef B;
		B.Id = TEXT("B");
		B.Parent = TEXT("A");
		B.Variables.Add(DeclaredB);
		Seed.Add(A.Id, A);
		Seed.Add(B.Id, B);

		const StoryFlowDataAssets::FOverlay Overlay;
		TestEqual(TEXT("a cyclic chain stops at the repeat, taking the far level's declaration"),
			StoryFlowDataAssets::Resolve(Seed, Overlay, TEXT("A"), TEXT("v")).GetInt(), 2);
		TestEqual(TEXT("the guard holds from the other end of the cycle too"),
			StoryFlowDataAssets::Resolve(Seed, Overlay, TEXT("B"), TEXT("v")).GetInt(), 1);
	}

	{
		// A 200-deep chain with the declaration at the ROOT: past the 65-level budget
		// (MaxChainDepth ancestors plus the starting level) the walk gives up and the read
		// answers "no value" rather than running forever.
		StoryFlowDataAssets::FSeed Seed;
		const int32 Depth = 200;
		for (int32 Index = 0; Index < Depth; ++Index)
		{
			FStoryFlowDataAssetDef Level;
			Level.Id = FString::Printf(TEXT("L%d"), Index);
			Level.Parent = (Index + 1 < Depth) ? FString::Printf(TEXT("L%d"), Index + 1) : FString();
			Seed.Add(Level.Id, Level);
		}
		FStoryFlowVariable Declared;
		Declared.Id = TEXT("v");
		Declared.Type = EStoryFlowVariableType::Integer;
		Declared.Value.SetInt(42);

		const StoryFlowDataAssets::FOverlay Overlay;

		// Exactly at the boundary: 64 ancestors above the start, so level 64 is the last visited
		Seed[FString::Printf(TEXT("L%d"), StoryFlowDataAssets::MaxChainDepth)].Variables.Add(Declared);
		FStoryFlowVariant AtBoundary;
		TestTrue(TEXT("the last admitted level still resolves"), StoryFlowDataAssets::TryResolve(Seed, Overlay, TEXT("L0"), TEXT("v"), AtBoundary));
		TestEqual(TEXT("the last admitted level's value comes through"), AtBoundary.GetInt(), 42);

		// One level past it: out of budget
		Seed[FString::Printf(TEXT("L%d"), StoryFlowDataAssets::MaxChainDepth)].Variables.Empty();
		Seed[FString::Printf(TEXT("L%d"), StoryFlowDataAssets::MaxChainDepth + 1)].Variables.Add(Declared);
		FStoryFlowVariant PastBoundary;
		TestFalse(TEXT("a declaration past the depth cap is unreachable"), StoryFlowDataAssets::TryResolve(Seed, Overlay, TEXT("L0"), TEXT("v"), PastBoundary));
	}

	return true;
}

// ============================================================================
// Name lookup: the root-most tiebreak when one NAME sits on two different ids
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDataAssetNameLookupTest,
	"StoryFlow.DataAssets.Resolution.NameLookup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowDataAssetNameLookupTest::RunTest(const FString& Parameters)
{
	// FindDeclarationByName is the BLUEPRINT surface's entry point — the one place a name is
	// turned into an id, after which everything (the resolver, the overlay, the save key) is keyed
	// by id. It carries the same root-most-wins tiebreak the id lookup does, and this is the only
	// test that can prove it: the seed fixture's re-declared `title` reuses the SAME id at both
	// levels, so nearest-wins and root-most-wins agree there whatever the walk does. Only one name
	// over two DIFFERENT ids tells them apart, which is a shape the editor does not author (it
	// keeps names unique per asset) and no fixture carries.
	//
	// It matters because a Blueprint WRITE goes through the same lookup: pick the leaf's id and
	// the write lands in the overlay under an id no read of that name will ever resolve, while
	// the value the author meant to change sits untouched under the ancestor's.
	StoryFlowDataAssets::FSeed Seed;

	FStoryFlowVariable AncestorDeclaration;
	AncestorDeclaration.Id = TEXT("v_ancestor");
	AncestorDeclaration.Name = TEXT("hp");
	AncestorDeclaration.Type = EStoryFlowVariableType::Integer;
	AncestorDeclaration.Value.SetInt(10);

	FStoryFlowVariable DescendantDeclaration;
	DescendantDeclaration.Id = TEXT("v_descendant");
	DescendantDeclaration.Name = TEXT("hp");
	DescendantDeclaration.Type = EStoryFlowVariableType::Integer;
	DescendantDeclaration.Value.SetInt(99);

	FStoryFlowDataAssetDef Root;
	Root.Id = TEXT("Root");
	Root.Variables.Add(AncestorDeclaration);
	FStoryFlowDataAssetDef Leaf;
	Leaf.Id = TEXT("Leaf");
	Leaf.Parent = Root.Id;
	Leaf.Variables.Add(DescendantDeclaration);
	Seed.Add(Root.Id, Root);
	Seed.Add(Leaf.Id, Leaf);

	const FStoryFlowVariable* FromLeaf = StoryFlowDataAssets::FindDeclarationByName(Seed, TEXT("Leaf"), TEXT("hp"));
	if (TestNotNull(TEXT("a name declared on the chain resolves to a declaration"), FromLeaf))
	{
		// THE TIEBREAK. Nearest-wins would answer v_descendant / 99 here.
		TestEqual(TEXT("a name on two levels resolves to the ROOT-most id"), FromLeaf->Id, TEXT("v_ancestor"));
		TestEqual(TEXT("and therefore to the root-most declaration's value"), FromLeaf->Value.GetInt(), 10);
	}

	// The shadowed declaration is not gone, only unreachable BY NAME — the tiebreak is about
	// names, and an id keeps addressing exactly what it always did.
	const FStoryFlowVariable* ById = StoryFlowDataAssets::FindDeclaration(Seed, TEXT("Leaf"), TEXT("v_descendant"));
	if (TestNotNull(TEXT("the shadowed declaration is still on the leaf"), ById))
	{
		TestEqual(TEXT("and the id lookup still reaches it"), ById->Value.GetInt(), 99);
	}

	// From the root only its own declaration is in reach, and it is the same one the leaf found
	const FStoryFlowVariable* FromRoot = StoryFlowDataAssets::FindDeclarationByName(Seed, TEXT("Root"), TEXT("hp"));
	if (TestNotNull(TEXT("the root resolves the name too"), FromRoot))
	{
		TestEqual(TEXT("to the declaration both levels agree on"), FromRoot->Id, TEXT("v_ancestor"));
	}

	TestNull(TEXT("a name no level of the chain declares resolves to nothing"),
		StoryFlowDataAssets::FindDeclarationByName(Seed, TEXT("Leaf"), TEXT("nope")));

	return true;
}

// ============================================================================
// Import round trip, the packed-blob save/load contract, and parent-driven skips
// ============================================================================

namespace StoryFlowDataAssetTestHelpers
{
	const TCHAR* RoundTripBaseId = TEXT("da_aa000000000000000000000000000001");
	const TCHAR* RoundTripChildId = TEXT("da_aa000000000000000000000000000002");

	/**
	 * The inline seed the round-trip test imports. The BASE_HP_TYPE token is the BASE's
	 * declaration of v_hp, which the CHILD only overrides — moving it is how the test proves a
	 * parent's type change dirties a child whose own JSON never moved.
	 *
	 * Token replacement rather than FString::Printf: this is a JSON fixture that will grow, and
	 * a future percent sign anywhere in it would silently corrupt a Printf-built string.
	 */
	FString RoundTripSeedJson(const TCHAR* BaseHpType)
	{
		const FString Template = TEXT(R"JSON(
		{ "dataAssets": {
			"da_aa000000000000000000000000000001": {
				"id": "da_aa000000000000000000000000000001",
				"name": "RoundTripBase",
				"parent": null,
				"variables": [
					{ "id": "v_hp", "name": "hp", "type": "BASE_HP_TYPE", "value": 10 },
					{ "id": "v_tags", "name": "tags", "type": "string", "isArray": true, "value": [ "mob", "melee" ] },
					{ "id": "v_loot", "name": "loot", "type": "map", "keyType": "string", "valueType": "integer",
					  "value": [ { "key": "gold", "value": 1 }, { "key": "gems", "value": 2 } ] },
					{ "id": "v_ranks", "name": "ranks", "type": "enum", "isArray": true,
					  "enumValues": [ "Grunt", "Elite", "Champion" ], "value": [ "Grunt", "Elite" ] },
					{ "id": "v_empty", "name": "empty", "type": "enum", "isArray": true,
					  "enumValues": [ "Grunt", "Elite" ], "value": [] },
					{ "id": "v_lore", "name": "lore", "type": "category" }
				],
				"overrides": {}
			},
			"da_aa000000000000000000000000000002": {
				"id": "da_aa000000000000000000000000000002",
				"name": "RoundTripChild",
				"parent": "da_aa000000000000000000000000000001",
				"variables": [],
				"overrides": {
					"v_hp": 25,
					"v_ranks": [ "Champion" ],
					"v_tags": [ "elite", "boss" ],
					"v_loot": [ { "key": "gems", "value": 9 }, { "key": "gold", "value": 8 } ]
				}
			}
		} }
		)JSON");
		return Template.Replace(TEXT("BASE_HP_TYPE"), BaseHpType, ESearchCase::CaseSensitive);
	}

	/**
	 * Push an asset through UE's own tagged-property archive and hand back a FRESH object that
	 * has been PostLoaded — the save/load boundary, without needing to unload a package.
	 *
	 * This is the only way to exercise the packed blobs. FStoryFlowVariant::ArrayValue and
	 * MapValue are NOT UPROPERTYs (UHT cannot do recursive struct arrays), so no array or map
	 * value reaches disk except through the SerializedArrayData blob PreSave packs it into and
	 * PostLoad unpacks it from. Re-importing proves nothing here: the unchanged path returns
	 * the same in-memory UObject and never reloads a package, so a broken pack/unpack pair
	 * stays invisible until the next editor launch, as silently emptied arrays and maps.
	 *
	 * The target starts with empty non-UPROPERTY containers by construction, so anything that
	 * comes back came back through the blob.
	 *
	 * The returned object is rooted in nothing — the CALLER must keep it alive across any
	 * assertion that could tick GC, with FGCObjectScopeGuard.
	 */
	UStoryFlowDataAssetAsset* SerializeAndPostLoad(UStoryFlowDataAssetAsset* Source)
	{
		TArray<uint8> Bytes;
		FObjectWriter(Source, Bytes, /*bIgnoreClassRef*/ false, /*bIgnoreArchetypeRef*/ false, /*bDoDelta*/ false);

		UStoryFlowDataAssetAsset* Reloaded = NewObject<UStoryFlowDataAssetAsset>(GetTransientPackage());
		FObjectReader(Reloaded, Bytes);
		Reloaded->PostLoad();
		return Reloaded;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDataAssetImportRoundTripTest,
	"StoryFlow.DataAssets.Resolution.ImportRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowDataAssetImportRoundTripTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowDataAssetTestHelpers;

	UEditorAssetLibrary::DeleteDirectory(TestRoot);

	StoryFlowDataAssets::FSeed Seed;
	UStoryFlowProjectAsset* Project = ImportSeedJson(RoundTripSeedJson(TEXT("integer")), Seed);
	if (!TestNotNull(TEXT("the inline seed imports"), Project))
	{
		CleanUp();
		return false;
	}

	TestEqual(TEXT("both data assets are on the project"), Project->DataAssets.Num(), 2);

	// The skip-list edit: data-assets.json must never be swept up as a script
	TestFalse(TEXT("data-assets.json was not imported as a script"), Project->Scripts.Contains(TEXT("data-assets")));

	UStoryFlowDataAssetAsset* const* BaseAsset = Project->DataAssets.Find(RoundTripBaseId);
	if (TestNotNull(TEXT("the base data asset exists"), BaseAsset ? *BaseAsset : nullptr))
	{
		TestEqual(TEXT("the base keeps its display name"), (*BaseAsset)->Name, TEXT("RoundTripBase"));
		TestTrue(TEXT("a null parent imports as a root"), (*BaseAsset)->Parent.IsEmpty());
		TestEqual(TEXT("the category row is skipped, the other five survive"), (*BaseAsset)->Variables.Num(), 5);
	}

	UStoryFlowDataAssetAsset* const* ChildAsset = Project->DataAssets.Find(RoundTripChildId);
	if (TestNotNull(TEXT("the child data asset exists"), ChildAsset ? *ChildAsset : nullptr))
	{
		TestEqual(TEXT("the child keeps its parent link"), (*ChildAsset)->Parent, FString(RoundTripBaseId));
		// The map override is typed against the ANCESTOR's declaration, which is the whole
		// reason import runs two passes — a one-pass import would leave it an untyped array
		if (const FStoryFlowVariant* LootOverride = (*ChildAsset)->Overrides.Find(TEXT("v_loot")))
		{
			TestTrue(TEXT("the inherited map override imported as a map"), LootOverride->IsMap());
		}
		else
		{
			AddError(TEXT("the child's map override is missing"));
		}
	}

	// Resolution through the imported assets, with entry order preserved
	const StoryFlowDataAssets::FOverlay Overlay;
	TestEqual(TEXT("the child sees its own hp override"), StoryFlowDataAssets::Resolve(Seed, Overlay, RoundTripChildId, TEXT("v_hp")).GetInt(), 25);
	TestEqual(TEXT("the base keeps its declared hp"), StoryFlowDataAssets::Resolve(Seed, Overlay, RoundTripBaseId, TEXT("v_hp")).GetInt(), 10);
	const FStoryFlowVariant ChildLoot = StoryFlowDataAssets::Resolve(Seed, Overlay, RoundTripChildId, TEXT("v_loot"));
	if (TestEqual(TEXT("the overridden map has both entries"), ChildLoot.GetMap().Num(), 2))
	{
		TestEqual(TEXT("the override's authored key order survives"), ChildLoot.GetMap()[0].Key.GetString(), TEXT("gems"));
		TestEqual(TEXT("the override's second key too"), ChildLoot.GetMap()[1].Key.GetString(), TEXT("gold"));
		TestEqual(TEXT("the override's values survive"), ChildLoot.GetMap()[0].Value.GetInt(), 9);
	}
	TestFalse(TEXT("the category row never resolves"), StoryFlowDataAssets::Resolve(Seed, Overlay, RoundTripBaseId, TEXT("v_lore")).IsValid());

	// ------------------------------------------------------------------
	// ENUM ARRAYS: one storage shape, whoever wrote the value
	// ------------------------------------------------------------------
	// Three writers can put an enum array into the store — the importer here, the Set node's
	// value pin, and a save load — and each used to type it differently (Enum, String, Enum).
	// Nothing observes the difference today, because every reader of the string family answers
	// GetString, which is exactly why it would go unnoticed until something started switching on
	// the element type. Asserting the shape here pins the importer's end of it.
	const FStoryFlowVariant BaseRanks = StoryFlowDataAssets::Resolve(Seed, Overlay, RoundTripBaseId, TEXT("v_ranks"));
	TestTrue(TEXT("a declared enum array is typed with its ELEMENT type, not left inferred"),
		BaseRanks.GetType() == EStoryFlowVariableType::Enum);
	if (TestEqual(TEXT("the declared enum array keeps its elements"), BaseRanks.GetArray().Num(), 2))
	{
		TestTrue(TEXT("and every element is typed Enum, not String"),
			BaseRanks.GetArray()[0].GetType() == EStoryFlowVariableType::Enum);
		TestEqual(TEXT("with its value intact"), BaseRanks.GetArray()[1].GetString(), TEXT("Elite"));
	}

	// The empty one is the case inference cannot answer at all: no element [0] to read a type off
	const FStoryFlowVariant BaseEmpty = StoryFlowDataAssets::Resolve(Seed, Overlay, RoundTripBaseId, TEXT("v_empty"));
	TestEqual(TEXT("an EMPTY declared array is still empty"), BaseEmpty.GetArray().Num(), 0);
	TestTrue(TEXT("and still carries its declared element type rather than None"),
		BaseEmpty.GetType() == EStoryFlowVariableType::Enum);

	// An override travels the same road and must land in the same shape
	const FStoryFlowVariant ChildRanks = StoryFlowDataAssets::Resolve(Seed, Overlay, RoundTripChildId, TEXT("v_ranks"));
	TestTrue(TEXT("an enum array OVERRIDE is typed Enum too"), ChildRanks.GetType() == EStoryFlowVariableType::Enum);
	if (TestEqual(TEXT("the override replaced the whole array"), ChildRanks.GetArray().Num(), 1))
	{
		TestTrue(TEXT("and its element is Enum-typed as well"),
			ChildRanks.GetArray()[0].GetType() == EStoryFlowVariableType::Enum);
		TestEqual(TEXT("with the override's value"), ChildRanks.GetArray()[0].GetString(), TEXT("Champion"));
	}

	// ...and the THIRD writer: a save round trip has to hand back the same shape. A session write
	// of an enum array is typed by the declaration on the way back in, so this is the load end of
	// the same agreement.
	{
		StoryFlowDataAssets::FOverlay WriteOverlay;
		TestTrue(TEXT("an enum array write lands"),
			StoryFlowDataAssets::TrySet(Seed, WriteOverlay, RoundTripChildId, TEXT("v_ranks"), ChildRanks));

		const TMap<FString, FStoryFlowVariable> NoGlobals;
		const TMap<FString, FStoryFlowCharacterDef> NoCharacters;
		const TSet<FString> NoOnceOnly;
		const FString SaveJson = StoryFlowSaveHelpers::SerializeSaveData(NoGlobals, NoCharacters, NoOnceOnly, Seed, WriteOverlay);

		TMap<FString, FStoryFlowVariable> LoadedGlobals;
		TMap<FString, FStoryFlowCharacterDef> LoadedCharacters;
		TSet<FString> LoadedOnceOnly;
		StoryFlowDataAssets::FOverlay LoadedOverlay;
		if (TestTrue(TEXT("the enum array save deserializes"),
			StoryFlowSaveHelpers::DeserializeSaveData(SaveJson, LoadedGlobals, LoadedCharacters, LoadedOnceOnly, Seed, LoadedOverlay)))
		{
			const FStoryFlowVariant Reloaded = StoryFlowDataAssets::Resolve(Seed, LoadedOverlay, RoundTripChildId, TEXT("v_ranks"));
			TestTrue(TEXT("a loaded enum array is typed Enum"), Reloaded.GetType() == EStoryFlowVariableType::Enum);
			if (TestEqual(TEXT("a loaded enum array keeps its elements"), Reloaded.GetArray().Num(), 1))
			{
				TestTrue(TEXT("and its elements are Enum-typed, the same shape the importer produced"),
					Reloaded.GetArray()[0].GetType() == EStoryFlowVariableType::Enum);
			}
		}
	}

	// ------------------------------------------------------------------
	// The packed blobs survive a real save and load
	// ------------------------------------------------------------------
	// The import above already SAVED both assets, which ran the real PreSave -> pack. What
	// follows is the load half: serialize, then PostLoad -> unpack. Deleting either the pack
	// or the unpack of EITHER blob empties the containers below.
	if (ChildAsset && *ChildAsset)
	{
		// The OVERRIDE blob (PackVariantsForSerialization / UnpackVariantsFromSerialization)
		UStoryFlowDataAssetAsset* Reloaded = SerializeAndPostLoad(*ChildAsset);
		FGCObjectScopeGuard ReloadedGuard(Reloaded);

		TestEqual(TEXT("the reloaded child keeps its override keys"), Reloaded->Overrides.Num(), 4);

		if (const FStoryFlowVariant* Loot = Reloaded->Overrides.Find(TEXT("v_loot")))
		{
			TestTrue(TEXT("the reloaded map override is still a map"), Loot->IsMap());
			if (TestEqual(TEXT("the map override's entries survive save and load"), Loot->GetMap().Num(), 2))
			{
				TestEqual(TEXT("the map override's key order survives save and load"), Loot->GetMap()[0].Key.GetString(), TEXT("gems"));
				TestEqual(TEXT("the map override's values survive save and load"), Loot->GetMap()[0].Value.GetInt(), 9);
			}
		}
		else
		{
			AddError(TEXT("the reloaded child lost its map override entirely"));
		}

		if (const FStoryFlowVariant* Tags = Reloaded->Overrides.Find(TEXT("v_tags")))
		{
			if (TestEqual(TEXT("the array override's elements survive save and load"), Tags->GetArray().Num(), 2))
			{
				TestEqual(TEXT("the array override's order survives save and load"), Tags->GetArray()[0].GetString(), TEXT("elite"));
			}
		}
		else
		{
			AddError(TEXT("the reloaded child lost its array override entirely"));
		}

		// A scalar override needs no blob at all — it rides its own UPROPERTYs. Asserted so a
		// failure above reads as "the blob broke", not "serialization broke".
		if (const FStoryFlowVariant* Hp = Reloaded->Overrides.Find(TEXT("v_hp")))
		{
			TestEqual(TEXT("a scalar override survives without needing the blob"), Hp->GetInt(), 25);
		}
	}

	if (BaseAsset && *BaseAsset)
	{
		// The DECLARATION blob (the new TArray overload of Pack/UnpackVariablesForSerialization)
		UStoryFlowDataAssetAsset* Reloaded = SerializeAndPostLoad(*BaseAsset);
		FGCObjectScopeGuard ReloadedGuard(Reloaded);

		if (TestEqual(TEXT("the reloaded base keeps its declarations in order"), Reloaded->Variables.Num(), 5))
		{
			TestEqual(TEXT("declaration order survives save and load"), Reloaded->Variables[2].Id, TEXT("v_loot"));
			if (TestEqual(TEXT("the declared map's entries survive save and load"), Reloaded->Variables[2].Value.GetMap().Num(), 2))
			{
				TestEqual(TEXT("the declared map's key order survives save and load"), Reloaded->Variables[2].Value.GetMap()[0].Key.GetString(), TEXT("gold"));
			}
			TestEqual(TEXT("the declared array's elements survive save and load"), Reloaded->Variables[1].Value.GetArray().Num(), 2);
		}
	}

	// ------------------------------------------------------------------
	// Skip-unchanged, and the parent-declaration dependency it has to honour
	// ------------------------------------------------------------------
	UStoryFlowProjectAsset* Reimported = UStoryFlowImporter::ImportProject(FixtureBuildDir(), TestRoot);
	if (TestNotNull(TEXT("the unchanged re-import succeeds"), Reimported))
	{
		TestEqual(TEXT("the unchanged re-import still keys both assets"), Reimported->DataAssets.Num(), 2);
		for (const auto& AssetPair : Reimported->DataAssets)
		{
			if (AssetPair.Value)
			{
				TestFalse(FString::Printf(TEXT("'%s' is left clean by the unchanged re-import"), *AssetPair.Key),
					AssetPair.Value->GetOutermost()->IsDirty());
				// A skip must not short-circuit past the payload
				TestEqual(FString::Printf(TEXT("'%s' keeps its id through the skip"), *AssetPair.Key),
					AssetPair.Value->AssetId, AssetPair.Key);
			}
		}
	}

	// Now move ONLY the base's declaration of v_hp, integer -> float. The child's JSON is
	// byte-identical, but its v_hp override is parsed against that declaration, so a skip
	// keyed on the child's own JSON alone would leave a stale Integer override behind. The
	// skip hash folds in the resolved ancestor declarations precisely to prevent that.
	StoryFlowDataAssets::FSeed RetypedSeed;
	UStoryFlowProjectAsset* Retyped = ImportSeedJson(RoundTripSeedJson(TEXT("float")), RetypedSeed);
	if (TestNotNull(TEXT("the re-typed seed imports"), Retyped))
	{
		UStoryFlowDataAssetAsset* const* RetypedChild = Retyped->DataAssets.Find(RoundTripChildId);
		if (TestNotNull(TEXT("the child survives the parent's type change"), RetypedChild ? *RetypedChild : nullptr))
		{
			if (const FStoryFlowVariant* Hp = (*RetypedChild)->Overrides.Find(TEXT("v_hp")))
			{
				// Integer here means the child was skipped as unchanged and kept a stale parse
				TestTrue(TEXT("the child re-imported after its parent's declaration changed type"),
					Hp->GetType() == EStoryFlowVariableType::Float);
				TestNearlyEqual(TEXT("and its override re-parsed against the new declaration"), Hp->GetFloat(), 25.0f, 1.e-4f);
			}
			else
			{
				AddError(TEXT("the re-typed child lost its hp override"));
			}
		}
		TestNearlyEqual(TEXT("the re-typed chain resolves as a float"),
			StoryFlowDataAssets::Resolve(RetypedSeed, Overlay, RoundTripChildId, TEXT("v_hp")).GetFloat(), 25.0f, 1.e-4f);
	}

	CleanUp();
	return true;
}

// ============================================================================
// A malformed override the seed cannot express
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDataAssetMalformedOverrideTest,
	"StoryFlow.DataAssets.Resolution.MalformedOverride",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowDataAssetMalformedOverrideTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowDataAssetTestHelpers;

	// A map-declared variable overridden with a bare number. The collector never emits this, so
	// it can only arrive from a legacy or hand-edited export — but trusting the seed cannot mean
	// storing a value that is not one. The override must be DROPPED, leaving the declared
	// default to resolve, because the alternative (an unset variant in the overrides table)
	// would make TryResolve answer true with nothing usable in it, and reach the accessor arms
	// as a silent type default.
	const TCHAR* SeedJson = TEXT(R"JSON(
	{ "dataAssets": {
		"da_bb000000000000000000000000000001": {
			"id": "da_bb000000000000000000000000000001",
			"name": "MalformedBase",
			"parent": null,
			"variables": [
				{ "id": "v_loot", "name": "loot", "type": "map", "keyType": "string", "valueType": "integer",
				  "value": [ { "key": "gold", "value": 1 } ] }
			],
			"overrides": {}
		},
		"da_bb000000000000000000000000000002": {
			"id": "da_bb000000000000000000000000000002",
			"name": "MalformedChild",
			"parent": "da_bb000000000000000000000000000001",
			"variables": [],
			"overrides": { "v_loot": 5 }
		}
	} }
	)JSON");

	UEditorAssetLibrary::DeleteDirectory(TestRoot);

	StoryFlowDataAssets::FSeed Seed;
	UStoryFlowProjectAsset* Project = ImportSeedJson(SeedJson, Seed);
	if (!TestNotNull(TEXT("the malformed seed still imports"), Project))
	{
		CleanUp();
		return false;
	}

	const FString ChildAssetId = TEXT("da_bb000000000000000000000000000002");
	if (UStoryFlowDataAssetAsset* const* Child = Project->DataAssets.Find(ChildAssetId))
	{
		TestFalse(TEXT("the unusable map override is not stored at all"), (*Child)->Overrides.Contains(TEXT("v_loot")));
		TestEqual(TEXT("and nothing else was stored in its place"), (*Child)->Overrides.Num(), 0);
	}
	else
	{
		AddError(TEXT("the malformed child asset is missing"));
	}

	// Resolution falls through to the base's declared default, intact
	const StoryFlowDataAssets::FOverlay Overlay;
	FStoryFlowVariant Resolved;
	if (TestTrue(TEXT("the variable still resolves through the chain"),
		StoryFlowDataAssets::TryResolve(Seed, Overlay, ChildAssetId, TEXT("v_loot"), Resolved)))
	{
		TestTrue(TEXT("a successful resolve always yields a usable value"), Resolved.IsValid());
		TestTrue(TEXT("and it is the declared map, not an unset variant"), Resolved.IsMap());
		// The count assertion GATES the indexed read: when this regresses the variant is empty,
		// and an unguarded [0] would abort the whole suite instead of reporting the failure.
		if (TestEqual(TEXT("the declared default's entries come through"), Resolved.GetMap().Num(), 1))
		{
			TestEqual(TEXT("the declared default's key comes through"), Resolved.GetMap()[0].Key.GetString(), TEXT("gold"));
		}
	}

	CleanUp();
	return true;
}

namespace StoryFlowDataAssetTestHelpers
{
	FString OverrideLocalizationJson(const FString& VersionField, bool bTranslate = true)
	{
		const FString Json = TEXT(R"JSON({VERSION_FIELD "dataAssets": {
			"base": {"id":"base","variables":[
				{"id":"title","name":"Title","type":"string","localizable":TRANSLATE,"value":"title.value"},
				{"id":"tags","name":"Tags","type":"string","isArray":true,"localizable":TRANSLATE,"value":["tags.value.0"]},
				{"id":"labels","name":"Labels","type":"map","keyType":"string","valueType":"string","localizable":TRANSLATE,"value":[{"key":" a.b ","value":"labels.value. a.b "}]}
			],"overrides":{}},
			"child":{"id":"child","parent":"base","variables":[],"overrides":{
				"title":"data.child.title.value","tags":["data.child.tags.value.0"],
				"labels":[{"key":" a.b ","value":"data.child.labels.value. a.b "}]
			}},
			"leaf":{"id":"leaf","parent":"child","variables":[],"overrides":{}}
		},"strings":{"en":{
			"title.value":"Base title","tags.value.0":"Base tag","labels.value. a.b ":"Base label",
			"data.child.title.value":"Child title","data.child.tags.value.0":"Child tag","data.child.labels.value. a.b ":"Child label"
		},"fr":{
			"title.value":"Titre de base","tags.value.0":"Tag de base","labels.value. a.b ":"Libelle de base",
			"data.child.title.value":"Titre enfant","data.child.tags.value.0":"Tag enfant","data.child.labels.value. a.b ":"Libelle enfant"
		}}})JSON");
		return Json.Replace(TEXT("VERSION_FIELD"), *VersionField).Replace(TEXT("TRANSLATE"), bTranslate ? TEXT("true") : TEXT("false"));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDataAssetOverrideLocalizationTest,
	"StoryFlow.DataAssets.Localization.VersionedOverrides", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowDataAssetOverrideLocalizationTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowDataAssetTestHelpers;
	CleanUp();
	StoryFlowDataAssets::FSeed Seed;
	UStoryFlowProjectAsset* Project = ImportSeedJson(OverrideLocalizationJson(TEXT("\"localizationVersion\":2,")), Seed);
	if (!TestNotNull(TEXT("versioned seed imports"), Project)) { CleanUp(); return false; }
	StoryFlowDataAssets::FOverlay Overlay;
	const StoryFlowDataAssets::FStoreRef Store{&Seed, &Overlay};
	FStoryFlowVariant Value;
	StoryFlowDataAssets::TryRead(Store, Project, TEXT("fr"), TEXT("base"), TEXT("title"), Value);
	TestEqual(TEXT("declaration keys retain their existing translations"), Value.GetString(), FString(TEXT("Titre de base")));
	for (const FString& Asset : {FString(TEXT("child")), FString(TEXT("leaf"))})
	{
		StoryFlowDataAssets::TryRead(Store, Project, TEXT("fr"), Asset, TEXT("title"), Value);
		TestEqual(TEXT("nearest authored scalar override translates for its descendants"), Value.GetString(), FString(TEXT("Titre enfant")));
		StoryFlowDataAssets::TryRead(Store, Project, TEXT("fr"), Asset, TEXT("tags"), Value);
		if (TestEqual(TEXT("override array shape survives"), Value.GetArray().Num(), 1))
			TestEqual(TEXT("override array element translates"), Value.GetArray()[0].GetString(), FString(TEXT("Tag enfant")));
		StoryFlowDataAssets::TryRead(Store, Project, TEXT("fr"), Asset, TEXT("labels"), Value);
		if (TestEqual(TEXT("override map shape survives"), Value.GetMap().Num(), 1))
		{
			TestEqual(TEXT("opaque map key remains literal"), Value.GetMap()[0].Key.GetString(), FString(TEXT(" a.b ")));
			TestEqual(TEXT("override map value translates"), Value.GetMap()[0].Value.GetString(), FString(TEXT("Libelle enfant")));
		}
	}
	StoryFlowDataAssets::TryRead(Store, Project, TEXT("en"), TEXT("leaf"), TEXT("title"), Value);
	TestEqual(TEXT("the next read observes the language change"), Value.GetString(), FString(TEXT("Child title")));
	TestEqual(TEXT("read-time translation never mutates the seed"), StoryFlowDataAssets::Resolve(Seed, Overlay, TEXT("child"), TEXT("title")).GetString(), FString(TEXT("data.child.title.value")));
	CleanUp();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDataAssetLocalizationOptOutTest,
	"StoryFlow.DataAssets.Localization.OptOutAndSerializedMetadata", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowDataAssetLocalizationOptOutTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowDataAssetTestHelpers;
	CleanUp();
	StoryFlowDataAssets::FSeed Seed;
	UStoryFlowProjectAsset* Project = ImportSeedJson(OverrideLocalizationJson(TEXT("\"localizationVersion\":2,"), false), Seed);
	if (!TestNotNull(TEXT("opt-out seed imports"), Project)) { CleanUp(); return false; }
	FGCObjectScopeGuard ProjectGuard(Project);
	// Both project metadata and declaration settings must survive UObject serialization.
	TArray<uint8> Bytes;
	FObjectWriter(Project, Bytes, false, false, false);
	UStoryFlowProjectAsset* Reloaded = NewObject<UStoryFlowProjectAsset>();
	FGCObjectScopeGuard ReloadedGuard(Reloaded);
	FObjectReader(Reloaded, Bytes);
	Reloaded->PostLoad();
	for (auto& Pair : Reloaded->DataAssets) Pair.Value = SerializeAndPostLoad(Pair.Value);
	StoryFlowDataAssets::BuildSeed(Reloaded->DataAssets, Seed);
	StoryFlowDataAssets::FOverlay Overlay;
	const StoryFlowDataAssets::FStoreRef Store{&Seed, &Overlay};
	FStoryFlowVariant Value;
	for (const FString& Asset : {FString(TEXT("base")), FString(TEXT("leaf"))})
	{
		const FString Prefix = Asset == TEXT("base") ? TEXT("") : TEXT("data.child.");
		StoryFlowDataAssets::TryRead(Store, Reloaded, TEXT("fr"), Asset, TEXT("title"), Value);
		TestEqual(TEXT("opted-out scalar remains literal even when it equals a known key"), Value.GetString(), Prefix + TEXT("title.value"));
		StoryFlowDataAssets::TryRead(Store, Reloaded, TEXT("fr"), Asset, TEXT("tags"), Value);
		if (TestEqual(TEXT("opt-out array survives serialization"), Value.GetArray().Num(), 1))
			TestEqual(TEXT("opted-out array values remain literal"), Value.GetArray()[0].GetString(), Prefix + TEXT("tags.value.0"));
		StoryFlowDataAssets::TryRead(Store, Reloaded, TEXT("fr"), Asset, TEXT("labels"), Value);
		if (TestEqual(TEXT("opt-out map survives serialization"), Value.GetMap().Num(), 1))
			TestEqual(TEXT("opted-out map values remain literal"), Value.GetMap()[0].Value.GetString(), Prefix + TEXT("labels.value. a.b "));
	}
	// Reimporting the setting must replace it rather than retain a cached false flag.
	Project = ImportSeedJson(OverrideLocalizationJson(TEXT("\"localizationVersion\":2,")), Seed);
	if (TestNotNull(TEXT("translation-enabled reimport succeeds"), Project))
	{
		StoryFlowDataAssets::TryRead(Store, Project, TEXT("fr"), TEXT("leaf"), TEXT("title"), Value);
		TestEqual(TEXT("reimport replaces the declaration's opt-out"), Value.GetString(), FString(TEXT("Titre enfant")));
		Bytes.Empty();
		FObjectWriter(Project, Bytes, false, false, false);
		FObjectReader(Reloaded, Bytes);
		Reloaded->PostLoad();
		for (auto& Pair : Reloaded->DataAssets) Pair.Value = SerializeAndPostLoad(Pair.Value);
		StoryFlowDataAssets::BuildSeed(Reloaded->DataAssets, Seed);
		StoryFlowDataAssets::TryRead(Store, Reloaded, TEXT("fr"), TEXT("leaf"), TEXT("title"), Value);
		TestEqual(TEXT("versioned override translation survives serialized reload"), Value.GetString(), FString(TEXT("Titre enfant")));
	}
	CleanUp();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDataAssetLocalizationCompatibilityTest,
	"StoryFlow.DataAssets.Localization.LegacyReimportAndSessionWrites", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowDataAssetLocalizationCompatibilityTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowDataAssetTestHelpers;
	CleanUp();
	StoryFlowDataAssets::FSeed Seed;
	StoryFlowDataAssets::FOverlay Overlay;
	const StoryFlowDataAssets::FStoreRef Store{&Seed, &Overlay};
	FStoryFlowVariant Value;
	UStoryFlowProjectAsset* Project = nullptr;
	for (const FString& Version : {FString(TEXT("")), FString(TEXT("\"localizationVersion\":1,")),
		FString(TEXT("\"localizationVersion\":2,")), FString(TEXT("\"localizationVersion\":2,")),
		FString(TEXT("\"localizationVersion\":\"2\",")), FString(TEXT("\"localizationVersion\":3,")),
		FString(TEXT("\"localizationVersion\":2.5,")), FString(TEXT("\"localizationVersion\":null,")), FString(TEXT(""))})
	{
		Project = ImportSeedJson(OverrideLocalizationJson(Version).Replace(TEXT("\"localizable\":true,"), TEXT("")), Seed);
		if (!TestNotNull(TEXT("version-only reimport succeeds"), Project)) { CleanUp(); return false; }
		StoryFlowDataAssets::TryRead(Store, Project, TEXT("fr"), TEXT("base"), TEXT("title"), Value);
		TestEqual(TEXT("absent declaration setting defaults to translatable"), Value.GetString(), FString(TEXT("Titre de base")));
		StoryFlowDataAssets::TryRead(Store, Project, TEXT("fr"), TEXT("leaf"), TEXT("title"), Value);
		TestEqual(*FString::Printf(TEXT("only numeric v2 translates file overrides after reimport (%s)"), *Version), Value.GetString(), Version == TEXT("\"localizationVersion\":2,") ? FString(TEXT("Titre enfant")) : FString(TEXT("data.child.title.value")));
	}
	Project = ImportSeedJson(OverrideLocalizationJson(TEXT("\"localizationVersion\":2,")), Seed);
	if (!TestNotNull(TEXT("v2 session seed imports"), Project)) { CleanUp(); return false; }
	for (const FString& Variable : {FString(TEXT("title")), FString(TEXT("tags")), FString(TEXT("labels"))})
	{
		const FStoryFlowVariant Authored = StoryFlowDataAssets::Resolve(Seed, Overlay, TEXT("child"), Variable);
		TestTrue(TEXT("writing an authored-key-looking value succeeds"), StoryFlowDataAssets::TrySet(Seed, Overlay, TEXT("child"), Variable, Authored));
	}
	TMap<FString, FStoryFlowVariable> Globals;
	TMap<FString, FStoryFlowCharacterDef> Characters;
	TSet<FString> OnceOnly;
	const FString Saved = StoryFlowSaveHelpers::SerializeSaveData(Globals, Characters, OnceOnly, Seed, Overlay);
	Overlay.Empty();
	TestTrue(TEXT("session writes restore"), StoryFlowSaveHelpers::DeserializeSaveData(Saved, Globals, Characters, OnceOnly, Seed, Overlay));
	StoryFlowDataAssets::TryRead(Store, Project, TEXT("fr"), TEXT("leaf"), TEXT("title"), Value);
	TestEqual(TEXT("restored inherited session scalar stays literal"), Value.GetString(), FString(TEXT("data.child.title.value")));
	StoryFlowDataAssets::TryRead(Store, Project, TEXT("en"), TEXT("leaf"), TEXT("tags"), Value);
	if (TestEqual(TEXT("restored array survives"), Value.GetArray().Num(), 1))
		TestEqual(TEXT("restored array stays literal in another language"), Value.GetArray()[0].GetString(), FString(TEXT("data.child.tags.value.0")));
	StoryFlowDataAssets::TryRead(Store, Project, TEXT("fr"), TEXT("leaf"), TEXT("labels"), Value);
	if (TestEqual(TEXT("restored map survives"), Value.GetMap().Num(), 1))
		TestEqual(TEXT("restored map values stay literal"), Value.GetMap()[0].Value.GetString(), FString(TEXT("data.child.labels.value. a.b ")));
	StoryFlowDataAssets::ResetOverlay(Overlay);
	StoryFlowDataAssets::TryRead(Store, Project, TEXT("fr"), TEXT("leaf"), TEXT("title"), Value);
	TestEqual(TEXT("reset restores authored override localization"), Value.GetString(), FString(TEXT("Titre enfant")));
	CleanUp();
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
