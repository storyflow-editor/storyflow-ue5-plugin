// Copyright 2026 StoryFlow. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/StoryFlowComponent.h"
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

#endif // WITH_DEV_AUTOMATION_TESTS
