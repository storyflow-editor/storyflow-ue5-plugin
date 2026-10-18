// Copyright 2026 StoryFlow. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/StoryFlowComponent.h"
#include "Data/StoryFlowCharacterAsset.h"
#include "Data/StoryFlowHandles.h"
#include "Data/StoryFlowProjectAsset.h"
#include "Data/StoryFlowSaveGame.h"
#include "Data/StoryFlowScriptAsset.h"
#include "Evaluation/StoryFlowExecutionContext.h"
#include "Evaluation/StoryFlowEvaluator.h"
#include "Kismet/GameplayStatics.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "StoryFlowCharacterIndexFixture.h"
#include "StoryFlowScopedWorld.h"
#include "Subsystems/StoryFlowSubsystem.h"
#include "UObject/GCObjectScopeGuard.h"
#include "UObject/Package.h"

/**
 * Character variables whose names differ only in case ("Mood" and "mood"): the editor keeps them apart,
 * since its names are unique case-sensitively, and matches a variable by id first, then by exact name
 * (runtime-media.js findCharacterVariable). They must survive import, lookups and a save as two variables.
 *
 * The comparisons go through TestEqual's TCHAR* overload: every FString overload ignores case.
 *
 * Run via: Session Frontend > Automation > "StoryFlow.Characters.VariableCase", or
 *   UnrealEditor-Cmd.exe StoryFlow.uproject -ExecCmds="Automation RunTests StoryFlow.Characters.VariableCase" -TestExit="Automation Test Queue Empty" -unattended -nullrhi
 */
namespace StoryFlowCharacterVariableCaseTests
{
	using namespace StoryFlowCharacterIndexTestHelpers;
	using StoryFlowTestWorld::FScopedWorld;

	/** The hero carries a string pair and an array pair that differ only in case, each with its own value. */
	const TCHAR* CaseCharactersJson = TEXT(R"JSON({"characters":{
		"chars\\hero.sfc":{"name":"Hero","variables":{
			"var_mood_up":{"name":"Mood","type":"string","value":"upper"},
			"var_mood_low":{"name":"mood","type":"string","value":"lower"},
			"var_tags_up":{"name":"Tags","type":"string","isArray":true,"value":["a","b"]},
			"var_tags_low":{"name":"tags","type":"string","isArray":true,"value":["c"]}}},
		"chars\\villain.sfc":{"name":"Villain"}}})JSON");

	/** The hero carries custom variables named name and image, which the builtins Name and Image do not claim. */
	const TCHAR* BuiltinCaseCharactersJson = TEXT(R"JSON({"characters":{
		"chars\\hero.sfc":{"name":"Hero","image":"","variables":{
			"var_nick":{"name":"name","type":"string","value":"nickname"},
			"var_pic":{"name":"image","type":"string","value":"sketch"}}},
		"chars\\villain.sfc":{"name":"Villain"}}})JSON");

	const TCHAR* SlotName = TEXT("StoryFlowCharacterVariableCaseSlotTest");

	/** The key a variable named exactly Name is stored under, or "<none>". */
	FString KeyOf(const TMap<FString, FStoryFlowVariable>& Variables, const TCHAR* Name)
	{
		for (const TPair<FString, FStoryFlowVariable>& Pair : Variables)
		{
			if (Pair.Value.Name.Equals(Name, ESearchCase::CaseSensitive))
			{
				return Pair.Key;
			}
		}
		return TEXT("<none>");
	}

	/** A getCharacterVar node bound to the hero by id. */
	FStoryFlowNode MakeHeroGetter(const FString& Id, const TCHAR* VariableName, const TCHAR* VariableType, bool bIsArray = false)
	{
		FStoryFlowNode N = MakeNode(Id, EStoryFlowNodeType::GetCharacterVar, TEXT("getCharacterVar"));
		N.Data.CharacterId = HeroId;
		N.Data.VariableName = VariableName;
		N.Data.VariableType = VariableType;
		N.Data.bIsArray = bIsArray;
		return N;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowCharacterVariableCaseImportTest,
	"StoryFlow.Characters.VariableCase.ImportKeepsBothVariables",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowCharacterVariableCaseImportTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowCharacterVariableCaseTests;

	UStoryFlowProjectAsset* Project = ImportFixture(*this, TwoCharacterIndex, CaseCharactersJson);
	if (!Project)
	{
		return false;
	}
	FGCObjectScopeGuard ProjectGuard(Project);

	UStoryFlowCharacterAsset* Hero = Project->Characters.FindRef(HeroKey);
	if (!TestNotNull(TEXT("the hero imports"), Hero))
	{
		CleanUp();
		return false;
	}
	TestEqual(TEXT("the hero keeps all four variables"), Hero->Variables.Num(), 4);
	// Keyed by name as before, so Blueprint and saves see the same map; a name that differs only in case
	// from one already stored is keyed by its id, as a TMap cannot hold both names
	TestEqual(TEXT("Mood is keyed by its name"), *KeyOf(Hero->Variables, TEXT("Mood")), TEXT("Mood"));
	TestEqual(TEXT("mood is keyed by its id"), *KeyOf(Hero->Variables, TEXT("mood")), TEXT("var_mood_low"));
	TestEqual(TEXT("tags is keyed by its id"), *KeyOf(Hero->Variables, TEXT("tags")), TEXT("var_tags_low"));

	CleanUp();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowCharacterVariableCaseLookupTest,
	"StoryFlow.Characters.VariableCase.LookupsMatchIdThenExactName",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowCharacterVariableCaseLookupTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowCharacterVariableCaseTests;

	FScopedWorld W;
	if (!TestTrue(TEXT("world initializes"), W.Init()))
	{
		return false;
	}
	UStoryFlowProjectAsset* Project = ImportFixture(*this, TwoCharacterIndex, CaseCharactersJson);
	if (!Project)
	{
		return false;
	}
	FGCObjectScopeGuard ProjectGuard(Project);
	W.Subsystem->SetProject(Project);

	// Blueprint lane
	TestEqual(TEXT("Mood reads Mood"), *W.Component->GetCharacterVariableById(HeroId, TEXT("Mood")).GetString(), TEXT("upper"));
	TestEqual(TEXT("mood reads mood"), *W.Component->GetCharacterVariableById(HeroId, TEXT("mood")).GetString(), TEXT("lower"));
	TestEqual(TEXT("mood's id reads mood"), *W.Component->GetCharacterVariableById(HeroId, TEXT("var_mood_low")).GetString(), TEXT("lower"));
	AddExpectedError(TEXT("Variable 'MOOD' not found on character"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("MOOD names neither variable"), W.Component->GetCharacterVariableById(HeroId, TEXT("MOOD")).IsValid());
	TestEqual(TEXT("the names come back as authored"), *FString::Join(W.Component->GetCharacterVariableNames(HeroKey), TEXT(",")), TEXT("Mood,mood,Tags,tags"));

	FStoryFlowVariant Changed;
	Changed.SetString(TEXT("changed"));
	W.Component->SetCharacterVariableById(HeroId, TEXT("mood"), Changed);
	TestEqual(TEXT("a write to mood lands on mood"), *W.Component->GetCharacterVariableById(HeroId, TEXT("mood")).GetString(), TEXT("changed"));
	TestEqual(TEXT("and leaves Mood alone"), *W.Component->GetCharacterVariableById(HeroId, TEXT("Mood")).GetString(), TEXT("upper"));

	// Node lane: Get Character Variable for each spelling, the array one pulled through a consumer's input
	UStoryFlowScriptAsset* Script = NewObject<UStoryFlowScriptAsset>(GetTransientPackage());
	FGCObjectScopeGuard ScriptGuard(Script);
	Script->StartNode = TEXT("0");
	Script->Nodes.Add(TEXT("0"), MakeNode(TEXT("0"), EStoryFlowNodeType::Start, TEXT("start")));
	Script->Nodes.Add(TEXT("GU"), MakeHeroGetter(TEXT("GU"), TEXT("Mood"), TEXT("string")));
	Script->Nodes.Add(TEXT("GL"), MakeHeroGetter(TEXT("GL"), TEXT("mood"), TEXT("string")));
	Script->Nodes.Add(TEXT("GA"), MakeHeroGetter(TEXT("GA"), TEXT("tags"), TEXT("string"), /*bIsArray*/ true));
	Script->Nodes.Add(TEXT("CA"), MakeNode(TEXT("CA"), EStoryFlowNodeType::SetBool, TEXT("setBool")));
	Script->Connections.Add(MakeEdge(TEXT("GA"), TEXT("CA"),
		StoryFlowHandles::Source(TEXT("GA"), TEXT("string-array-")), StoryFlowHandles::Target(TEXT("CA"), TEXT("string-array-"))));
	Script->BuildConnectionIndices();

	FStoryFlowExecutionContext Context;
	Context.CurrentScript = Script;
	Context.ExternalCharacters = &W.Subsystem->GetRuntimeCharacters();
	Context.CharacterIdToPath = &W.Subsystem->GetCharacterIdToPath();
	FStoryFlowEvaluator Evaluator(&Context);
	TestEqual(TEXT("Get Character Variable Mood reads Mood"), *Evaluator.EvaluateStringFromNode(Context.GetNode(TEXT("GU")), TEXT(""), TEXT("")), TEXT("upper"));
	TestEqual(TEXT("Get Character Variable mood reads mood"), *Evaluator.EvaluateStringFromNode(Context.GetNode(TEXT("GL")), TEXT(""), TEXT("")), TEXT("changed"));
	const TArray<FStoryFlowVariant> Tags = Evaluator.EvaluateStringArrayInput(Context.GetNode(TEXT("CA")), TEXT("string-array-"));
	if (TestEqual(TEXT("Get Character Variable tags reads tags, not Tags"), Tags.Num(), 1))
	{
		TestEqual(TEXT("tags holds its own element"), *Tags[0].GetString(), TEXT("c"));
	}

	// Node lane write: Set Character Variable mood
	UStoryFlowScriptAsset* Writer = NewObject<UStoryFlowScriptAsset>(GetTransientPackage());
	FGCObjectScopeGuard WriterGuard(Writer);
	Writer->StartNode = TEXT("0");
	Writer->Nodes.Add(TEXT("0"), MakeNode(TEXT("0"), EStoryFlowNodeType::Start, TEXT("start")));
	{
		FStoryFlowNode Set = MakeCharSetter(TEXT("S"), HeroId, TEXT(""), TEXT("mood"), TEXT("string"));
		Set.Data.Value.SetString(TEXT("set by node"));
		Writer->Nodes.Add(Set.Id, Set);
	}
	Writer->Nodes.Add(TEXT("End"), MakeNode(TEXT("End"), EStoryFlowNodeType::End, TEXT("end")));
	Writer->Connections.Add(MakeEdge(TEXT("0"), TEXT("S"), StoryFlowHandles::Source(TEXT("0")), StoryFlowHandles::Target(TEXT("S"), TEXT("0"))));
	Writer->Connections.Add(MakeEdge(TEXT("S"), TEXT("End"), StoryFlowHandles::Source(TEXT("S"), StoryFlowHandles::Out_Flow), StoryFlowHandles::Target(TEXT("End"), TEXT(""))));
	Writer->BuildConnectionIndices();
	Project->Scripts.Add(TEXT("casewriter"), Writer);
	W.Component->StartDialogueWithScript(TEXT("casewriter"));
	TestEqual(TEXT("Set Character Variable mood lands on mood"), *W.Component->GetCharacterVariableById(HeroId, TEXT("mood")).GetString(), TEXT("set by node"));
	TestEqual(TEXT("and leaves Mood alone"), *W.Component->GetCharacterVariableById(HeroId, TEXT("Mood")).GetString(), TEXT("upper"));

	CleanUp();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowCharacterVariableCaseSaveTest,
	"StoryFlow.Characters.VariableCase.SaveKeepsBothVariables",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowCharacterVariableCaseSaveTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowCharacterVariableCaseTests;

	FScopedWorld W;
	if (!TestTrue(TEXT("world initializes"), W.Init()))
	{
		return false;
	}
	UStoryFlowProjectAsset* Project = ImportFixture(*this, TwoCharacterIndex, CaseCharactersJson);
	if (!Project)
	{
		return false;
	}
	FGCObjectScopeGuard ProjectGuard(Project);
	W.Subsystem->SetProject(Project);

	FStoryFlowVariant Saved;
	Saved.SetString(TEXT("saved"));
	W.Component->SetCharacterVariableById(HeroId, TEXT("mood"), Saved);
	if (!TestTrue(TEXT("SaveToSlot succeeds"), W.Subsystem->SaveToSlot(SlotName, 0)))
	{
		UGameplayStatics::DeleteGameInSlot(SlotName, 0);
		CleanUp();
		return false;
	}

	// The slot holds both variables: one keyed by its name, the other by its id
	if (UStoryFlowSaveGame* Slot = Cast<UStoryFlowSaveGame>(UGameplayStatics::LoadGameFromSlot(SlotName, 0)))
	{
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Slot->SaveDataJson);
		const TSharedPtr<FJsonObject>* Characters = nullptr;
		const TSharedPtr<FJsonObject>* HeroRecord = nullptr;
		const TSharedPtr<FJsonObject>* HeroVariables = nullptr;
		if (TestTrue(TEXT("the slot parses"), FJsonSerializer::Deserialize(Reader, Root) && Root.IsValid())
			&& TestTrue(TEXT("the slot has characters"), Root->TryGetObjectField(TEXT("characters"), Characters))
			&& TestTrue(TEXT("the slot has the hero"), (*Characters)->TryGetObjectField(FString(HeroKey), HeroRecord))
			&& TestTrue(TEXT("the hero has variables"), (*HeroRecord)->TryGetObjectField(TEXT("variables"), HeroVariables)))
		{
			TestEqual(TEXT("the slot holds all four variables"), (*HeroVariables)->Values.Num(), 4);
			TestTrue(TEXT("mood is saved under its id"), (*HeroVariables)->HasField(TEXT("var_mood_low")));
		}
	}
	else
	{
		AddError(TEXT("the slot reads back as a StoryFlow save"));
	}

	FStoryFlowVariant AfterSave;
	AfterSave.SetString(TEXT("after save"));
	W.Component->SetCharacterVariableById(HeroId, TEXT("mood"), AfterSave);
	if (TestTrue(TEXT("LoadFromSlot succeeds"), W.Subsystem->LoadFromSlot(SlotName, 0)))
	{
		TestEqual(TEXT("mood comes back as saved"), *W.Component->GetCharacterVariableById(HeroId, TEXT("mood")).GetString(), TEXT("saved"));
		TestEqual(TEXT("Mood comes back untouched"), *W.Component->GetCharacterVariableById(HeroId, TEXT("Mood")).GetString(), TEXT("upper"));
	}

	UGameplayStatics::DeleteGameInSlot(SlotName, 0);
	CleanUp();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowCharacterBuiltinCaseTest,
	"StoryFlow.Characters.VariableCase.OnlyExactNameAndImageAreBuiltins",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowCharacterBuiltinCaseTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowCharacterVariableCaseTests;

	FScopedWorld W;
	if (!TestTrue(TEXT("world initializes"), W.Init()))
	{
		return false;
	}
	UStoryFlowProjectAsset* Project = ImportFixture(*this, TwoCharacterIndex, BuiltinCaseCharactersJson);
	if (!Project)
	{
		return false;
	}
	FGCObjectScopeGuard ProjectGuard(Project);
	W.Subsystem->SetProject(Project);

	// The editor's Get and Set Character Variable take exactly Name and Image (or cf_name and cf_image) as
	// the builtins, so name and image are the hero's own variables
	UStoryFlowScriptAsset* Script = NewObject<UStoryFlowScriptAsset>(GetTransientPackage());
	FGCObjectScopeGuard ScriptGuard(Script);
	Script->StartNode = TEXT("0");
	Script->Nodes.Add(TEXT("0"), MakeNode(TEXT("0"), EStoryFlowNodeType::Start, TEXT("start")));
	Script->Nodes.Add(TEXT("GN"), MakeHeroGetter(TEXT("GN"), TEXT("name"), TEXT("string")));
	Script->Nodes.Add(TEXT("GB"), MakeHeroGetter(TEXT("GB"), TEXT("Name"), TEXT("string")));
	Script->Nodes.Add(TEXT("GI"), MakeHeroGetter(TEXT("GI"), TEXT("image"), TEXT("string")));
	Script->BuildConnectionIndices();
	{
		FStoryFlowExecutionContext Context;
		Context.CurrentScript = Script;
		Context.ExternalCharacters = &W.Subsystem->GetRuntimeCharacters();
		Context.CharacterIdToPath = &W.Subsystem->GetCharacterIdToPath();
		FStoryFlowEvaluator Evaluator(&Context);
		TestEqual(TEXT("Get Character Variable name reads the variable name"), *Evaluator.EvaluateStringFromNode(Context.GetNode(TEXT("GN")), TEXT(""), TEXT("")), TEXT("nickname"));
		TestEqual(TEXT("Get Character Variable Name reads the builtin Name"), *Evaluator.EvaluateStringFromNode(Context.GetNode(TEXT("GB")), TEXT(""), TEXT("")), TEXT("Hero"));
		TestEqual(TEXT("Get Character Variable image reads the variable image"), *Evaluator.EvaluateStringFromNode(Context.GetNode(TEXT("GI")), TEXT(""), TEXT("")), TEXT("sketch"));

		// Text interpolation is where the editor lowercases before comparing, so {Character.name} stays the builtin
		Context.CurrentDialogueState.Character.CharacterPath = HeroKey;
		TestEqual(TEXT("{Character.name} is still the builtin Name"), *Context.InterpolateVariables(TEXT("{Character.name}")), TEXT("Hero"));
	}

	// Set Character Variable name and image write the hero's own variables
	UStoryFlowScriptAsset* Writer = NewObject<UStoryFlowScriptAsset>(GetTransientPackage());
	FGCObjectScopeGuard WriterGuard(Writer);
	Writer->StartNode = TEXT("0");
	Writer->Nodes.Add(TEXT("0"), MakeNode(TEXT("0"), EStoryFlowNodeType::Start, TEXT("start")));
	{
		FStoryFlowNode SetName = MakeCharSetter(TEXT("SN"), HeroId, TEXT(""), TEXT("name"), TEXT("string"));
		SetName.Data.Value.SetString(TEXT("new nickname"));
		Writer->Nodes.Add(SetName.Id, SetName);
		FStoryFlowNode SetImage = MakeCharSetter(TEXT("SI"), HeroId, TEXT(""), TEXT("image"), TEXT("string"));
		SetImage.Data.Value.SetString(TEXT("new sketch"));
		Writer->Nodes.Add(SetImage.Id, SetImage);
	}
	Writer->Nodes.Add(TEXT("End"), MakeNode(TEXT("End"), EStoryFlowNodeType::End, TEXT("end")));
	Writer->Connections.Add(MakeEdge(TEXT("0"), TEXT("SN"), StoryFlowHandles::Source(TEXT("0")), StoryFlowHandles::Target(TEXT("SN"), TEXT("0"))));
	Writer->Connections.Add(MakeEdge(TEXT("SN"), TEXT("SI"), StoryFlowHandles::Source(TEXT("SN"), StoryFlowHandles::Out_Flow), StoryFlowHandles::Target(TEXT("SI"), TEXT("0"))));
	Writer->Connections.Add(MakeEdge(TEXT("SI"), TEXT("End"), StoryFlowHandles::Source(TEXT("SI"), StoryFlowHandles::Out_Flow), StoryFlowHandles::Target(TEXT("End"), TEXT(""))));
	Writer->BuildConnectionIndices();
	Project->Scripts.Add(TEXT("builtinwriter"), Writer);
	W.Component->StartDialogueWithScript(TEXT("builtinwriter"));

	const FStoryFlowCharacterDef* Hero = W.Subsystem->GetRuntimeCharacters().Find(HeroKey);
	if (TestNotNull(TEXT("the hero is loaded"), Hero))
	{
		TestEqual(TEXT("Set Character Variable name wrote the variable name"), *Hero->FindVariable(TEXT("name"))->Value.GetString(), TEXT("new nickname"));
		TestEqual(TEXT("and left the builtin Name alone"), *Hero->Name, TEXT("Hero"));
		TestEqual(TEXT("Set Character Variable image wrote the variable image"), *Hero->FindVariable(TEXT("image"))->Value.GetString(), TEXT("new sketch"));
		TestEqual(TEXT("and left the builtin Image alone"), *Hero->Image, TEXT(""));
	}

	// The Blueprint lane takes the same rule
	TestEqual(TEXT("GetCharacterVariableById name reads the variable name"), *W.Component->GetCharacterVariableById(HeroId, TEXT("name")).GetString(), TEXT("new nickname"));
	TestEqual(TEXT("GetCharacterVariableById Name reads the builtin Name"), *W.Component->GetCharacterVariableById(HeroId, TEXT("Name")).GetString(), TEXT("Hero"));
	TestEqual(TEXT("GetCharacterVariableById cf_name reads the builtin Name"), *W.Component->GetCharacterVariableById(HeroId, TEXT("cf_name")).GetString(), TEXT("Hero"));

	CleanUp();
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
