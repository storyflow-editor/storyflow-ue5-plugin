// Copyright 2026 StoryFlow. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/StoryFlowComponent.h"
#include "Data/StoryFlowDataAssetAsset.h"
#include "Data/StoryFlowProjectAsset.h"
#include "Data/StoryFlowTypes.h"
#include "Data/StoryFlowScriptAsset.h"
#include "Evaluation/StoryFlowExecutionContext.h"
#include "Evaluation/StoryFlowEvaluator.h"
#include "StoryFlowScopedWorld.h"
#include "Subsystems/StoryFlowSubsystem.h"
#include "UObject/GCObjectScopeGuard.h"
#include "UObject/Package.h"

/**
 * Places where FString's case-insensitive defaults made the plugin disagree with the editor's runtime,
 * which compares story values exactly (===, includes, plain object keys).
 *
 * The comparisons go through TestEqual's TCHAR* overload: every FString overload ignores case.
 *
 * Run via: Session Frontend > Automation > "StoryFlow.CaseSensitivity", or
 *   UnrealEditor-Cmd.exe StoryFlow.uproject -ExecCmds="Automation RunTests StoryFlow.CaseSensitivity" -TestExit="Automation Test Queue Empty" -unattended -nullrhi
 */
namespace StoryFlowCaseSensitivityTests
{
	/** Contains String over two inline strings, the shape the export writes when nothing is wired in. */
	bool ContainsString(const TCHAR* Haystack, const TCHAR* Needle)
	{
		UStoryFlowScriptAsset* Script = NewObject<UStoryFlowScriptAsset>(GetTransientPackage());
		FStoryFlowNode Node;
		Node.Id = TEXT("contains");
		Node.Type = EStoryFlowNodeType::ContainsString;
		Node.TypeString = TEXT("containsString");
		Node.Data.Value1.SetString(Haystack);
		Node.Data.Value2.SetString(Needle);
		Script->Nodes.Add(Node.Id, Node);
		Script->BuildConnectionIndices();

		FStoryFlowExecutionContext Context;
		Context.CurrentScript = Script;
		FStoryFlowEvaluator Evaluator(&Context);
		return Evaluator.EvaluateBooleanFromNode(Context.GetNode(TEXT("contains")), FString(), TEXT("source-contains-boolean-"));
	}

	FStoryFlowVariable StringVariable(const TCHAR* Id, const TCHAR* Name, const TCHAR* Value)
	{
		FStoryFlowVariable Variable;
		Variable.Id = Id;
		Variable.Name = Name;
		Variable.Type = EStoryFlowVariableType::String;
		Variable.Value.SetString(Value);
		return Variable;
	}

	FStoryFlowVariable IntVariable(const TCHAR* Id, const TCHAR* Name, int32 Value)
	{
		FStoryFlowVariable Variable;
		Variable.Id = Id;
		Variable.Name = Name;
		Variable.Type = EStoryFlowVariableType::Integer;
		Variable.Value.SetInt(Value);
		return Variable;
	}

	FStoryFlowNode MakeNode(const TCHAR* Id, EStoryFlowNodeType Type)
	{
		FStoryFlowNode Node;
		Node.Id = Id;
		Node.Type = Type;
		return Node;
	}

	/** "source-{From}-{Out}" into "target-{To}-{In}" */
	void Wire(UStoryFlowScriptAsset* Script, const FString& From, const FString& Out, const FString& To, const FString& In)
	{
		FStoryFlowConnection Edge;
		Edge.Id = From + TEXT(">") + To + TEXT("@") + In;
		Edge.Source = From;
		Edge.Target = To;
		Edge.SourceHandle = TEXT("source-") + From + TEXT("-") + Out;
		Edge.TargetHandle = TEXT("target-") + To + TEXT("-") + In;
		Script->Connections.Add(Edge);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowContainsStringCaseTest,
	"StoryFlow.CaseSensitivity.ContainsStringMatchesCase",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowContainsStringCaseTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowCaseSensitivityTests;

	// The editor's containsString is String.includes, which is exact
	TestTrue(TEXT("Hello World contains World"), ContainsString(TEXT("Hello World"), TEXT("World")));
	TestFalse(TEXT("Hello World does not contain world"), ContainsString(TEXT("Hello World"), TEXT("world")));
	TestFalse(TEXT("Hello World does not contain HELLO"), ContainsString(TEXT("Hello World"), TEXT("HELLO")));
	TestTrue(TEXT("any string contains the empty string, as includes('') is true"), ContainsString(TEXT("abc"), TEXT("")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowInterpolationCaseTest,
	"StoryFlow.CaseSensitivity.InterpolationMatchesExactNames",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowInterpolationCaseTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowCaseSensitivityTests;

	// The editor looks a {name} up as roots[v.name], which is exact
	FStoryFlowExecutionContext Context;
	Context.LocalVariables.Add(TEXT("var_mood_up"), StringVariable(TEXT("var_mood_up"), TEXT("Mood"), TEXT("glad")));
	Context.LocalVariables.Add(TEXT("var_mood_low"), StringVariable(TEXT("var_mood_low"), TEXT("mood"), TEXT("calm")));
	Context.LocalVariables.Add(TEXT("var_gold"), StringVariable(TEXT("var_gold"), TEXT("Gold"), TEXT("9")));
	TestEqual(TEXT("{Mood} reads Mood"), *Context.InterpolateVariables(TEXT("{Mood}")), TEXT("glad"));
	TestEqual(TEXT("{mood} reads mood"), *Context.InterpolateVariables(TEXT("{mood}")), TEXT("calm"));
	TestEqual(TEXT("{gold} names no variable and is left as written"), *Context.InterpolateVariables(TEXT("{gold}")), TEXT("{gold}"));

	// A speaker given only for presentation: its variables match exactly too, while its name, which the
	// editor lowercases before comparing, matches in any case
	Context.CurrentDialogueState.Character.Name = TEXT("Hero");
	Context.CurrentDialogueState.Character.Variables.Add(TEXT("Title"), FStoryFlowVariant::FromString(TEXT("the bold")));
	TestEqual(TEXT("{Character.Title} reads the speaker's Title"), *Context.InterpolateVariables(TEXT("{Character.Title}")), TEXT("the bold"));
	TestEqual(TEXT("{Character.title} names none of the speaker's variables"), *Context.InterpolateVariables(TEXT("{Character.title}")), TEXT("{Character.title}"));
	TestEqual(TEXT("{Character.NAME} still reads the speaker's name"), *Context.InterpolateVariables(TEXT("{Character.NAME}")), TEXT("Hero"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowRunScriptCaseTest,
	"StoryFlow.CaseSensitivity.RunScriptMatchesExactNames",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowRunScriptCaseTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowCaseSensitivityTests;

	StoryFlowTestWorld::FScopedWorld W;
	if (!TestTrue(TEXT("world initializes"), W.Init()))
	{
		return false;
	}

	// The callee has an input and output pair Score and score, and returns at once. The editor passes and
	// returns them by variable id; the export carries the names that join the run node's interface to the
	// callee's variables, so they must match exactly
	UStoryFlowProjectAsset* Project = NewObject<UStoryFlowProjectAsset>(GetTransientPackage());
	FGCObjectScopeGuard ProjectGuard(Project);
	for (const FStoryFlowVariable& Global : { IntVariable(TEXT("g_in10"), TEXT("In10"), 10), IntVariable(TEXT("g_in20"), TEXT("In20"), 20),
		IntVariable(TEXT("g_got_up"), TEXT("GotUpper"), -1), IntVariable(TEXT("g_got_low"), TEXT("GotLower"), -1) })
	{
		Project->GlobalVariables.Add(Global.Id, Global);
	}

	UStoryFlowScriptAsset* Callee = NewObject<UStoryFlowScriptAsset>(GetTransientPackage());
	FGCObjectScopeGuard CalleeGuard(Callee);
	Callee->ScriptPath = TEXT("callee");
	for (FStoryFlowVariable Variable : { IntVariable(TEXT("cs_up"), TEXT("Score"), 0), IntVariable(TEXT("cs_low"), TEXT("score"), 0) })
	{
		Variable.bIsInput = true;
		Variable.bIsOutput = true;
		Callee->Variables.Add(Variable.Id, Variable);
	}
	Callee->Nodes.Add(TEXT("0"), MakeNode(TEXT("0"), EStoryFlowNodeType::End));
	Callee->BuildConnectionIndices();

	// The caller: Run Script passing In10 to Score and In20 to score, then saving its Score and score outputs
	// into GotUpper and GotLower
	UStoryFlowScriptAsset* Caller = NewObject<UStoryFlowScriptAsset>(GetTransientPackage());
	FGCObjectScopeGuard CallerGuard(Caller);
	Caller->ScriptPath = TEXT("caller");
	{
		FStoryFlowNode Run = MakeNode(TEXT("0"), EStoryFlowNodeType::RunScript);
		Run.Data.Script = TEXT("callee");
		struct FInterfaceVariable { const TCHAR* Suffix; const TCHAR* Name; };
		for (const FInterfaceVariable& Variable : { FInterfaceVariable{ TEXT("up"), TEXT("Score") }, FInterfaceVariable{ TEXT("low"), TEXT("score") } })
		{
			FStoryFlowScriptInterfaceParam Param;
			Param.Id = FString(TEXT("p_")) + Variable.Suffix;
			Param.Name = Variable.Name;
			Param.Type = TEXT("integer");
			Run.Data.ScriptParameters.Add(Param);
			Param.Id = FString(TEXT("o_")) + Variable.Suffix;
			Run.Data.ScriptOutputs.Add(Param);
		}
		Caller->Nodes.Add(Run.Id, Run);
	}
	// Each node reads or writes a global and is wired to one port of the Run Script
	struct FPort { const TCHAR* Node; const TCHAR* Global; const TCHAR* Port; };
	for (const FPort& Get : { FPort{ TEXT("in10"), TEXT("g_in10"), TEXT("p_up") }, FPort{ TEXT("in20"), TEXT("g_in20"), TEXT("p_low") } })
	{
		FStoryFlowNode Node = MakeNode(Get.Node, EStoryFlowNodeType::GetInt);
		Node.Data.Variable = Get.Global;
		Node.Data.bIsGlobal = true;
		Caller->Nodes.Add(Node.Id, Node);
		Wire(Caller, Get.Node, TEXT("integer-"), TEXT("0"), FString(TEXT("integer-param-")) + Get.Port);
	}
	for (const FPort& Save : { FPort{ TEXT("save_up"), TEXT("g_got_up"), TEXT("o_up") }, FPort{ TEXT("save_low"), TEXT("g_got_low"), TEXT("o_low") } })
	{
		FStoryFlowNode Node = MakeNode(Save.Node, EStoryFlowNodeType::SetInt);
		Node.Data.Variable = Save.Global;
		Node.Data.bIsGlobal = true;
		Caller->Nodes.Add(Node.Id, Node);
		Wire(Caller, TEXT("0"), FString(TEXT("integer-out-")) + Save.Port, Save.Node, TEXT("integer-2"));
	}
	Caller->Nodes.Add(TEXT("end"), MakeNode(TEXT("end"), EStoryFlowNodeType::End));
	Wire(Caller, TEXT("0"), TEXT("output"), TEXT("save_up"), TEXT("0"));
	Wire(Caller, TEXT("save_up"), TEXT("1"), TEXT("save_low"), TEXT("0"));
	Wire(Caller, TEXT("save_low"), TEXT("1"), TEXT("end"), TEXT(""));
	Caller->BuildConnectionIndices();

	Project->Scripts.Add(TEXT("caller"), Caller);
	Project->Scripts.Add(TEXT("callee"), Callee);
	W.Subsystem->SetProject(Project);
	W.Component->StartDialogueWithScript(TEXT("caller"));

	TestEqual(TEXT("Score was passed 10 and returned it"), W.Subsystem->GetGlobalVariables()[TEXT("g_got_up")].Value.GetInt(), 10);
	TestEqual(TEXT("score was passed 20 and returned it"), W.Subsystem->GetGlobalVariables()[TEXT("g_got_low")].Value.GetInt(), 20);

	W.Subsystem->SetProject(nullptr);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDataAssetNameCaseTest,
	"StoryFlow.CaseSensitivity.DataAssetNamesMatchExactly",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowDataAssetNameCaseTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowCaseSensitivityTests;

	// The Stats asset declares HP and hp, two variables the editor keeps apart; it finds one by name with
	// decl.name === name and lists each name once by its exact spelling
	StoryFlowDataAssets::FSeed Seed;
	StoryFlowDataAssets::FOverlay Overlay;
	FStoryFlowDataAssetDef Stats;
	Stats.Id = TEXT("stats");
	Stats.Variables.Add(IntVariable(TEXT("hp_up"), TEXT("HP"), 10));
	Stats.Variables.Add(IntVariable(TEXT("hp_low"), TEXT("hp"), 20));
	Seed.Add(Stats.Id, Stats);

	const FStoryFlowVariable* Lower = StoryFlowDataAssets::FindDeclarationByName(Seed, TEXT("stats"), TEXT("hp"));
	if (TestNotNull(TEXT("hp is declared"), Lower))
	{
		TestEqual(TEXT("hp names the variable hp"), *Lower->Id, TEXT("hp_low"));
	}
	TestNull(TEXT("Hp names neither variable"), StoryFlowDataAssets::FindDeclarationByName(Seed, TEXT("stats"), TEXT("Hp")));
	TestEqual(TEXT("Get Variable Names lists both"), *FString::Join(StoryFlowDataAssets::VariableNames(Seed, TEXT("stats")), TEXT(",")), TEXT("HP,hp"));

	// {Asset.Field} in text
	UStoryFlowProjectAsset* Project = NewObject<UStoryFlowProjectAsset>(GetTransientPackage());
	FGCObjectScopeGuard ProjectGuard(Project);
	TMap<FString, FStoryFlowVariable> Globals;
	TMap<FString, FStoryFlowCharacterDef> Characters;
	FString Language = TEXT("en");
	FStoryFlowExecutionContext Context;
	Context.InitializeWithSubsystem(Project, nullptr, &Globals, &Characters, nullptr, { &Seed, &Overlay }, nullptr, &Language);
	FStoryFlowVariable Stat;
	Stat.Id = TEXT("var_stat");
	Stat.Name = TEXT("Stat");
	Stat.Type = EStoryFlowVariableType::DataAsset;
	Stat.Value.SetDataAsset(TEXT("stats"));
	Context.LocalVariables.Add(Stat.Id, Stat);
	TestEqual(TEXT("{Stat.HP} reads HP"), *Context.InterpolateVariables(TEXT("{Stat.HP}")), TEXT("10"));
	TestEqual(TEXT("{Stat.hp} reads hp"), *Context.InterpolateVariables(TEXT("{Stat.hp}")), TEXT("20"));
	TestEqual(TEXT("{Stat.Hp} names neither and is left as written"), *Context.InterpolateVariables(TEXT("{Stat.Hp}")), TEXT("{Stat.Hp}"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowBlueprintVariableNameCaseTest,
	"StoryFlow.CaseSensitivity.BlueprintVariableNamesPreferExactCase",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowBlueprintVariableNameCaseTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowCaseSensitivityTests;

	StoryFlowTestWorld::FScopedWorld W;
	if (!TestTrue(TEXT("world initializes"), W.Init()))
	{
		return false;
	}

	// Globals Score and score, two variables, and Gold; the script's locals Level and level. A name in the exact
	// case finds its own variable; a name with no exact match still finds one ignoring case, as game code
	// written against the old lookup expects
	UStoryFlowProjectAsset* Project = NewObject<UStoryFlowProjectAsset>(GetTransientPackage());
	FGCObjectScopeGuard ProjectGuard(Project);
	for (const FStoryFlowVariable& Global : { IntVariable(TEXT("g_score_up"), TEXT("Score"), 1), IntVariable(TEXT("g_score_low"), TEXT("score"), 2),
		IntVariable(TEXT("g_gold"), TEXT("Gold"), 9) })
	{
		Project->GlobalVariables.Add(Global.Id, Global);
	}
	UStoryFlowScriptAsset* Script = NewObject<UStoryFlowScriptAsset>(GetTransientPackage());
	FGCObjectScopeGuard ScriptGuard(Script);
	Script->ScriptPath = TEXT("wait");
	for (const FStoryFlowVariable& Local : { IntVariable(TEXT("l_level_up"), TEXT("Level"), 3), IntVariable(TEXT("l_level_low"), TEXT("level"), 4) })
	{
		Script->Variables.Add(Local.Id, Local);
	}
	Script->Nodes.Add(TEXT("0"), MakeNode(TEXT("0"), EStoryFlowNodeType::Start));
	{
		FStoryFlowNode Line = MakeNode(TEXT("line"), EStoryFlowNodeType::Dialogue);
		Line.Data.Text = TEXT("line");
		Script->Nodes.Add(Line.Id, Line);
	}
	Wire(Script, TEXT("0"), TEXT(""), TEXT("line"), TEXT("0"));
	Script->BuildConnectionIndices();
	Project->Scripts.Add(TEXT("wait"), Script);
	W.Subsystem->SetProject(Project);

	TestEqual(TEXT("outside a dialogue, Score reads Score"), W.Component->GetIntVariable(TEXT("Score"), true), 1);
	TestEqual(TEXT("outside a dialogue, score reads score"), W.Component->GetIntVariable(TEXT("score"), true), 2);
	TestEqual(TEXT("outside a dialogue, GOLD still finds Gold"), W.Component->GetIntVariable(TEXT("GOLD"), true), 9);

	W.Component->StartDialogueWithScript(TEXT("wait"));
	if (TestTrue(TEXT("the dialogue waits on its line"), W.Component->IsWaitingForInput()))
	{
		TestEqual(TEXT("in a dialogue, Score reads Score"), W.Component->GetIntVariable(TEXT("Score"), true), 1);
		TestEqual(TEXT("in a dialogue, score reads score"), W.Component->GetIntVariable(TEXT("score"), true), 2);
		TestEqual(TEXT("in a dialogue, GOLD still finds Gold"), W.Component->GetIntVariable(TEXT("GOLD"), true), 9);
		TestEqual(TEXT("in a dialogue, Level reads Level"), W.Component->GetIntVariable(TEXT("Level"), false), 3);
		TestEqual(TEXT("in a dialogue, level reads level"), W.Component->GetIntVariable(TEXT("level"), false), 4);

		W.Component->SetIntVariable(TEXT("score"), 5, true);
		TestEqual(TEXT("a write to score lands on score"), W.Component->GetIntVariable(TEXT("score"), true), 5);
		TestEqual(TEXT("and leaves Score alone"), W.Component->GetIntVariable(TEXT("Score"), true), 1);
	}
	W.Component->StopDialogue();
	W.Subsystem->SetProject(nullptr);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDataAssetAccessorNameCaseTest,
	"StoryFlow.CaseSensitivity.DataAssetAccessorsPreferExactCase",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowDataAssetAccessorNameCaseTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowCaseSensitivityTests;

	StoryFlowTestWorld::FScopedWorld W;
	if (!TestTrue(TEXT("world initializes"), W.Init()))
	{
		return false;
	}

	// Sword declares Damage, and Stats declares Score and score, two variables. The accessors that take a name
	// find the exact case first and, with no exact match, a name in another case, as game code written against
	// the old lookup expects. {Asset.Field} in text and Get Variable Names stay exact, as in the editor
	UStoryFlowProjectAsset* Project = NewObject<UStoryFlowProjectAsset>(GetTransientPackage());
	FGCObjectScopeGuard ProjectGuard(Project);
	UStoryFlowDataAssetAsset* Sword = NewObject<UStoryFlowDataAssetAsset>(GetTransientPackage());
	Sword->AssetId = TEXT("da_sword");
	Sword->Variables.Add(IntVariable(TEXT("sword_damage"), TEXT("Damage"), 12));
	Project->DataAssets.Add(Sword->AssetId, Sword);
	UStoryFlowDataAssetAsset* Stats = NewObject<UStoryFlowDataAssetAsset>(GetTransientPackage());
	Stats->AssetId = TEXT("da_stats");
	Stats->Variables.Add(IntVariable(TEXT("score_up"), TEXT("Score"), 1));
	Stats->Variables.Add(IntVariable(TEXT("score_low"), TEXT("score"), 2));
	Project->DataAssets.Add(Stats->AssetId, Stats);
	W.Subsystem->SetProject(Project);

	bool bFound = false;
	TestEqual(TEXT("damage finds Damage"), W.Subsystem->GetDataAssetIntVariable(Sword, TEXT("damage"), bFound), 12);
	TestTrue(TEXT("and reports it found"), bFound);
	TestEqual(TEXT("on the component too, DAMAGE finds Damage"), W.Component->GetDataAssetIntVariable(Sword, TEXT("DAMAGE"), bFound), 12);
	TestEqual(TEXT("Score reads Score"), W.Subsystem->GetDataAssetIntVariable(Stats, TEXT("Score"), bFound), 1);
	TestEqual(TEXT("score reads score"), W.Subsystem->GetDataAssetIntVariable(Stats, TEXT("score"), bFound), 2);
	TestEqual(TEXT("Get Variable Names lists both"), *FString::Join(W.Subsystem->GetDataAssetVariableNames(Stats), TEXT(",")), TEXT("Score,score"));

	// {Asset.Field} in text and the Get Variable Names node, over the same store
	FStoryFlowExecutionContext Context;
	Context.InitializeWithSubsystem(Project, nullptr, &W.Subsystem->GetGlobalVariables(), nullptr, nullptr, W.Subsystem->GetDataAssetStore());
	FStoryFlowVariable SwordRef;
	SwordRef.Id = TEXT("var_sword");
	SwordRef.Name = TEXT("Sword");
	SwordRef.Type = EStoryFlowVariableType::DataAsset;
	SwordRef.Value.SetDataAsset(Sword->AssetId);
	Context.LocalVariables.Add(SwordRef.Id, SwordRef);
	TestEqual(TEXT("{Sword.Damage} reads Damage"), *Context.InterpolateVariables(TEXT("{Sword.Damage}")), TEXT("12"));
	TestEqual(TEXT("{Sword.damage} names no variable and is left as written"), *Context.InterpolateVariables(TEXT("{Sword.damage}")), TEXT("{Sword.damage}"));
	TestEqual(TEXT("the Get Variable Names node lists both"), *FString::Join(Context.GetDataAssetVariableNames(Stats->AssetId), TEXT(",")), TEXT("Score,score"));

	TestTrue(TEXT("a write to DAMAGE lands"), W.Subsystem->SetDataAssetIntVariable(Sword, TEXT("DAMAGE"), 30));
	TestEqual(TEXT("on Damage"), W.Subsystem->GetDataAssetIntVariable(Sword, TEXT("Damage"), bFound), 30);
	W.Subsystem->SetDataAssetIntVariable(Stats, TEXT("score"), 5);
	TestEqual(TEXT("a write to score lands on score"), W.Subsystem->GetDataAssetIntVariable(Stats, TEXT("score"), bFound), 5);
	TestEqual(TEXT("and leaves Score alone"), W.Subsystem->GetDataAssetIntVariable(Stats, TEXT("Score"), bFound), 1);

	W.Subsystem->SetProject(nullptr);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
