// Copyright 2026 StoryFlow. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Data/StoryFlowTypes.h"
#include "Data/StoryFlowScriptAsset.h"
#include "Evaluation/StoryFlowExecutionContext.h"
#include "Evaluation/StoryFlowEvaluator.h"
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

#endif // WITH_DEV_AUTOMATION_TESTS
