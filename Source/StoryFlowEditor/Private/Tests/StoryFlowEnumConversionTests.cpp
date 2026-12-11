// Copyright 2026 StoryFlow. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Data/StoryFlowTypes.h"
#include "Data/StoryFlowScriptAsset.h"
#include "Data/StoryFlowHandles.h"
#include "Evaluation/StoryFlowExecutionContext.h"
#include "Evaluation/StoryFlowEvaluator.h"
#include "Import/StoryFlowImporter.h"
#include "EditorAssetLibrary.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/Package.h"

/**
 * Tests for the intToEnum / stringToEnum conversion nodes.
 *
 * Covers two bugs (mirrors the Godot plugin's tests/test_enum_conversions.gd):
 *   1. FStoryFlowNodeData had no EnumValues field and the importer never
 *      parsed "enumValues" from node data, so node-level enum value lists
 *      never survived import.
 *   2. Enum inputs are pulled through EvaluateStringFromNode(), which had no
 *      IntToEnum / StringToEnum cases, so the conversions always evaluated
 *      to "". Editor exports also carry no data on conversion nodes at all -
 *      the enum values must be resolved from the downstream node, matching
 *      the HTML runtime.
 *
 * And holds both to the HTML runtime's results: nothing wired into the
 * conversion gives "" rather than the list's first value, and String to Enum
 * matches its list exactly, so "rival" is not "Rival".
 *
 * Run via: Session Frontend > Automation > "StoryFlow.EnumConversions", or
 *   UnrealEditor-Cmd.exe StoryFlow.uproject -ExecCmds="Automation RunTests StoryFlow.EnumConversions" -TestExit="Automation Test Queue Empty" -unattended -nullrhi
 */

namespace StoryFlowEnumConversionTestHelpers
{
	const TCHAR* ConversionNodeId = TEXT("2");
	const TCHAR* SetEnumNodeId = TEXT("1");

	TArray<FString> AppleBananaCherry()
	{
		return { TEXT("apple"), TEXT("banana"), TEXT("cherry") };
	}

	/**
	 * Build a transient script asset with the minimal conversion graph:
	 * start(0) -> setEnum(1) -> end(3), with conversion node (2) wired into
	 * the setEnum's enum input. A typed Input reaches the conversion's own
	 * input through a getInt / getString (4), the only way the editor feeds
	 * one (its conversion nodes have no inline value); an untyped Input leaves
	 * that input unwired.
	 */
	UStoryFlowScriptAsset* BuildConversionScript(
		EStoryFlowNodeType ConversionType,
		const FString& ConversionTypeString,
		const FStoryFlowVariant& Input,
		const TArray<FString>& NodeEnumValues,
		const TArray<FString>& VariableEnumValues)
	{
		UStoryFlowScriptAsset* Script = NewObject<UStoryFlowScriptAsset>(GetTransientPackage());

		FStoryFlowNode StartNode;
		StartNode.Id = TEXT("0");
		StartNode.Type = EStoryFlowNodeType::Start;
		StartNode.TypeString = TEXT("start");
		Script->Nodes.Add(StartNode.Id, StartNode);

		FStoryFlowNode SetEnumNode;
		SetEnumNode.Id = SetEnumNodeId;
		SetEnumNode.Type = EStoryFlowNodeType::SetEnum;
		SetEnumNode.TypeString = TEXT("setEnum");
		SetEnumNode.Data.Variable = TEXT("var1");
		Script->Nodes.Add(SetEnumNode.Id, SetEnumNode);

		FStoryFlowNode ConversionNode;
		ConversionNode.Id = ConversionNodeId;
		ConversionNode.Type = ConversionType;
		ConversionNode.TypeString = ConversionTypeString;
		ConversionNode.Data.EnumValues = NodeEnumValues;
		Script->Nodes.Add(ConversionNode.Id, ConversionNode);

		FStoryFlowNode EndNode;
		EndNode.Id = TEXT("3");
		EndNode.Type = EStoryFlowNodeType::End;
		EndNode.TypeString = TEXT("end");
		Script->Nodes.Add(EndNode.Id, EndNode);

		FStoryFlowConnection FlowIn;
		FlowIn.Id = TEXT("c1");
		FlowIn.Source = TEXT("0");
		FlowIn.Target = SetEnumNodeId;
		FlowIn.SourceHandle = TEXT("source-0-");
		FlowIn.TargetHandle = TEXT("target-1-");
		Script->Connections.Add(FlowIn);

		FStoryFlowConnection EnumEdge;
		EnumEdge.Id = TEXT("c2");
		EnumEdge.Source = ConversionNodeId;
		EnumEdge.Target = SetEnumNodeId;
		EnumEdge.SourceHandle = TEXT("source-2-enum-2");
		EnumEdge.TargetHandle = TEXT("target-1-enum-1");
		Script->Connections.Add(EnumEdge);

		FStoryFlowConnection FlowOut;
		FlowOut.Id = TEXT("c3");
		FlowOut.Source = SetEnumNodeId;
		FlowOut.Target = TEXT("3");
		FlowOut.SourceHandle = TEXT("source-1-1");
		FlowOut.TargetHandle = TEXT("target-3-");
		Script->Connections.Add(FlowOut);

		FStoryFlowVariable Variable;
		Variable.Id = TEXT("var1");
		Variable.Name = TEXT("result");
		Variable.Type = EStoryFlowVariableType::Enum;
		Variable.Value.SetEnum(TEXT(""));
		Variable.EnumValues = VariableEnumValues;
		Script->Variables.Add(Variable.Id, Variable);

		if (Input.IsValid())
		{
			const bool bInteger = Input.GetType() == EStoryFlowVariableType::Integer;
			const FString Pin = bInteger ? TEXT("integer-") : TEXT("string-");

			FStoryFlowNode InputNode;
			InputNode.Id = TEXT("4");
			InputNode.Type = bInteger ? EStoryFlowNodeType::GetInt : EStoryFlowNodeType::GetString;
			InputNode.TypeString = bInteger ? TEXT("getInt") : TEXT("getString");
			InputNode.Data.Variable = TEXT("var2");
			Script->Nodes.Add(InputNode.Id, InputNode);

			FStoryFlowConnection InputEdge;
			InputEdge.Id = TEXT("c4");
			InputEdge.Source = InputNode.Id;
			InputEdge.Target = ConversionNodeId;
			InputEdge.SourceHandle = TEXT("source-4-") + Pin;
			InputEdge.TargetHandle = TEXT("target-2-") + Pin;
			Script->Connections.Add(InputEdge);

			FStoryFlowVariable InputVariable;
			InputVariable.Id = TEXT("var2");
			InputVariable.Name = TEXT("input");
			InputVariable.Type = Input.GetType();
			InputVariable.Value = Input;
			Script->Variables.Add(InputVariable.Id, InputVariable);
		}

		Script->BuildConnectionIndices();
		return Script;
	}

	/**
	 * Evaluate the setEnum node's enum input exactly as HandleSetEnum does.
	 * Pre-fix this returns "" because EvaluateStringFromNode has no
	 * IntToEnum/StringToEnum cases.
	 */
	FString EvaluateSetEnumInput(UStoryFlowScriptAsset* Script)
	{
		FStoryFlowExecutionContext Context;
		Context.CurrentScript = Script;
		Context.LocalVariables = Script->Variables;
		Context.RebuildLocalNameIndex();

		FStoryFlowEvaluator Evaluator(&Context);
		FStoryFlowNode* SetEnumNode = Context.GetNode(SetEnumNodeId);
		return SetEnumNode ? Evaluator.EvaluateEnumInput(SetEnumNode, StoryFlowHandles::In_Enum, TEXT("")) : TEXT("<setEnum node missing>");
	}
}

// ============================================================================
// Import
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowEnumConversionImportTest,
	"StoryFlow.EnumConversions.ImportPreservesEnumValues",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowEnumConversionImportTest::RunTest(const FString& Parameters)
{
	// Node fields are flat on the node object (the editor's exported format).
	const FString Json = TEXT(R"JSON(
	{
		"startNode": "0",
		"nodes": {
			"0": { "type": "start", "id": "0" },
			"1": { "type": "setEnum", "id": "1", "variable": "var1", "isGlobal": false, "enumValues": ["apple", "banana", "cherry"] },
			"2": { "type": "intToEnum", "id": "2", "value": 2, "enumValues": ["apple", "banana", "cherry"] },
			"3": { "type": "end", "id": "3" }
		},
		"connections": [
			{ "id": "c1", "source": "0", "target": "1", "sourceHandle": "source-0-", "targetHandle": "target-1-" },
			{ "id": "c2", "source": "2", "target": "1", "sourceHandle": "source-2-enum-2", "targetHandle": "target-1-enum-1" },
			{ "id": "c3", "source": "1", "target": "3", "sourceHandle": "source-1-1", "targetHandle": "target-3-" }
		],
		"variables": {
			"var1": { "name": "result", "type": "enum", "value": "", "enumValues": ["apple", "banana", "cherry"] }
		}
	}
	)JSON");

	TSharedPtr<FJsonObject> JsonObject;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
	if (!TestTrue(TEXT("Fixture JSON parses"), FJsonSerializer::Deserialize(Reader, JsonObject) && JsonObject.IsValid()))
	{
		return false;
	}

	UStoryFlowScriptAsset* Script = UStoryFlowImporter::ImportScriptFromJson(JsonObject, TEXT("enum_conv_import_test"), TEXT("/Game/StoryFlowTests"));
	if (!TestNotNull(TEXT("Script imported"), Script))
	{
		return false;
	}

	const FStoryFlowNode* ConversionNode = Script->Nodes.Find(TEXT("2"));
	const FStoryFlowNode* SetEnumNode = Script->Nodes.Find(TEXT("1"));
	if (TestNotNull(TEXT("intToEnum node imported"), ConversionNode))
	{
		TestEqual(TEXT("intToEnum node keeps enumValues"), ConversionNode->Data.EnumValues, StoryFlowEnumConversionTestHelpers::AppleBananaCherry());
	}
	if (TestNotNull(TEXT("setEnum node imported"), SetEnumNode))
	{
		TestEqual(TEXT("setEnum node keeps enumValues"), SetEnumNode->Data.EnumValues, StoryFlowEnumConversionTestHelpers::AppleBananaCherry());
	}

	// Remove the asset the importer saved into the project.
	UEditorAssetLibrary::DeleteDirectory(TEXT("/Game/StoryFlowTests"));

	return true;
}

// ============================================================================
// Evaluation
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowIntToEnumOwnValuesTest,
	"StoryFlow.EnumConversions.IntToEnumUsesOwnEnumValues",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowIntToEnumOwnValuesTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowEnumConversionTestHelpers;

	FStoryFlowVariant IndexValue;
	IndexValue.SetInt(2);
	UStoryFlowScriptAsset* Script = BuildConversionScript(
		EStoryFlowNodeType::IntToEnum, TEXT("intToEnum"), IndexValue,
		/*NodeEnumValues=*/AppleBananaCherry(), /*VariableEnumValues=*/{});

	TestEqual(TEXT("Index 2 converts via the node's own enumValues"), EvaluateSetEnumInput(Script), FString(TEXT("cherry")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowIntToEnumDownstreamVariableTest,
	"StoryFlow.EnumConversions.IntToEnumResolvesDownstreamVariable",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowIntToEnumDownstreamVariableTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowEnumConversionTestHelpers;

	// Editor exports write conversion nodes with no data - the values come
	// from the variable of the downstream setEnum node (HTML runtime parity).
	FStoryFlowVariant IndexValue;
	IndexValue.SetInt(1);
	UStoryFlowScriptAsset* Script = BuildConversionScript(
		EStoryFlowNodeType::IntToEnum, TEXT("intToEnum"), IndexValue,
		/*NodeEnumValues=*/{}, /*VariableEnumValues=*/AppleBananaCherry());

	TestEqual(TEXT("Index 1 converts via the downstream variable's enumValues"), EvaluateSetEnumInput(Script), FString(TEXT("banana")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowIntToEnumClampsIndexTest,
	"StoryFlow.EnumConversions.IntToEnumClampsIndex",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowIntToEnumClampsIndexTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowEnumConversionTestHelpers;

	FStoryFlowVariant IndexValue;
	IndexValue.SetInt(99);
	UStoryFlowScriptAsset* Script = BuildConversionScript(
		EStoryFlowNodeType::IntToEnum, TEXT("intToEnum"), IndexValue,
		/*NodeEnumValues=*/AppleBananaCherry(), /*VariableEnumValues=*/{});

	TestEqual(TEXT("Out-of-range index clamps to the last value"), EvaluateSetEnumInput(Script), FString(TEXT("cherry")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowStringToEnumMatchTest,
	"StoryFlow.EnumConversions.StringToEnumPassesMatchThrough",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowStringToEnumMatchTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowEnumConversionTestHelpers;

	FStoryFlowVariant StringValue;
	StringValue.SetString(TEXT("banana"));
	UStoryFlowScriptAsset* Script = BuildConversionScript(
		EStoryFlowNodeType::StringToEnum, TEXT("stringToEnum"), StringValue,
		/*NodeEnumValues=*/AppleBananaCherry(), /*VariableEnumValues=*/{});

	TestEqual(TEXT("Matching value passes through"), EvaluateSetEnumInput(Script), FString(TEXT("banana")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowStringToEnumNoMatchTest,
	"StoryFlow.EnumConversions.StringToEnumFallsBackToFirstValue",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowStringToEnumNoMatchTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowEnumConversionTestHelpers;

	FStoryFlowVariant StringValue;
	StringValue.SetString(TEXT("durian"));
	UStoryFlowScriptAsset* Script = BuildConversionScript(
		EStoryFlowNodeType::StringToEnum, TEXT("stringToEnum"), StringValue,
		/*NodeEnumValues=*/AppleBananaCherry(), /*VariableEnumValues=*/{});

	TestEqual(TEXT("Non-matching value falls back to the first value"), EvaluateSetEnumInput(Script), FString(TEXT("apple")));
	return true;
}

// The tests below compare through TestEqual's TCHAR* overload: every FString
// overload compares ignoring case, which would hide what they check.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowStringToEnumCaseTest,
	"StoryFlow.EnumConversions.StringToEnumMatchesCaseExactly",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowStringToEnumCaseTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowEnumConversionTestHelpers;

	// The HTML runtime matches with enumValues.includes, which is exact: a
	// string that differs from a value only in case is no match.
	const TArray<FString> FriendRival = { TEXT("Friend"), TEXT("Rival") };
	TestEqual(TEXT("rival is not Rival, so it falls back to the first value"),
		*EvaluateSetEnumInput(BuildConversionScript(EStoryFlowNodeType::StringToEnum, TEXT("stringToEnum"), FStoryFlowVariant::FromString(TEXT("rival")), {}, FriendRival)),
		TEXT("Friend"));
	TestEqual(TEXT("Rival matches exactly and passes through"),
		*EvaluateSetEnumInput(BuildConversionScript(EStoryFlowNodeType::StringToEnum, TEXT("stringToEnum"), FStoryFlowVariant::FromString(TEXT("Rival")), {}, FriendRival)),
		TEXT("Rival"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowEnumConversionUnwiredTest,
	"StoryFlow.EnumConversions.UnwiredConversionGivesEmptyValue",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowEnumConversionUnwiredTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowEnumConversionTestHelpers;

	// With nothing wired into the conversion the HTML runtime returns "" before
	// it looks for a list, so a list to convert into does not make it the first value.
	TestEqual(TEXT("an unwired Int to Enum gives the empty value"),
		*EvaluateSetEnumInput(BuildConversionScript(EStoryFlowNodeType::IntToEnum, TEXT("intToEnum"), FStoryFlowVariant(), {}, AppleBananaCherry())),
		TEXT(""));
	TestEqual(TEXT("an unwired String to Enum gives the empty value"),
		*EvaluateSetEnumInput(BuildConversionScript(EStoryFlowNodeType::StringToEnum, TEXT("stringToEnum"), FStoryFlowVariant(), {}, AppleBananaCherry())),
		TEXT(""));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowEnumConversionNoListTest,
	"StoryFlow.EnumConversions.ConversionWithNoListGivesEmptyValue",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowEnumConversionNoListTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowEnumConversionTestHelpers;

	// Wired, but neither the conversion nor the node it feeds carries a list.
	TestEqual(TEXT("a wired Int to Enum with no list gives the empty value"),
		*EvaluateSetEnumInput(BuildConversionScript(EStoryFlowNodeType::IntToEnum, TEXT("intToEnum"), FStoryFlowVariant::FromInt(1), {}, {})),
		TEXT(""));
	TestEqual(TEXT("a wired String to Enum with no list gives the empty value"),
		*EvaluateSetEnumInput(BuildConversionScript(EStoryFlowNodeType::StringToEnum, TEXT("stringToEnum"), FStoryFlowVariant::FromString(TEXT("banana")), {}, {})),
		TEXT(""));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowEnumConversionFirstWireTest,
	"StoryFlow.EnumConversions.ListComesFromTheFirstEnumWireOnly",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowEnumConversionFirstWireTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowEnumConversionTestHelpers;

	// Int to Enum (index 1) feeds the Set Enum, whose variable lists apple/banana/cherry, and one more node: a
	// switch listing Friend/Rival, or an Enum to String with no list. The editor takes the list from the first
	// enum wire in connection order (edges.find) and never looks at a second one
	const auto Build = [](bool bOtherHasList, bool bOtherFirst)
	{
		UStoryFlowScriptAsset* Script = BuildConversionScript(EStoryFlowNodeType::IntToEnum, TEXT("intToEnum"), FStoryFlowVariant::FromInt(1), {}, AppleBananaCherry());
		FStoryFlowNode Other;
		Other.Id = TEXT("5");
		Other.Type = bOtherHasList ? EStoryFlowNodeType::SwitchOnEnumValue : EStoryFlowNodeType::EnumToString;
		Other.TypeString = bOtherHasList ? TEXT("switchOnEnumValue") : TEXT("enumToString");
		if (bOtherHasList)
		{
			Other.Data.EnumValues = { TEXT("Friend"), TEXT("Rival") };
		}
		Script->Nodes.Add(Other.Id, Other);

		FStoryFlowConnection Wire;
		Wire.Id = TEXT("c5");
		Wire.Source = ConversionNodeId;
		Wire.Target = Other.Id;
		Wire.SourceHandle = TEXT("source-2-enum-");
		Wire.TargetHandle = bOtherHasList ? TEXT("target-5-enum-1") : TEXT("target-5-enum-");
		if (bOtherFirst)
		{
			Script->Connections.Insert(Wire, 0);
		}
		else
		{
			Script->Connections.Add(Wire);
		}
		Script->BuildConnectionIndices();
		return Script;
	};
	TestEqual(TEXT("a first wire to a node with a list gives that list's value"), *EvaluateSetEnumInput(Build(true, true)), TEXT("Rival"));
	TestEqual(TEXT("a first wire to a node with no list gives the empty value, not the second wire's list"), *EvaluateSetEnumInput(Build(false, true)), TEXT(""));
	TestEqual(TEXT("with the Set Enum's wire first, its variable's list is used"), *EvaluateSetEnumInput(Build(true, false)), TEXT("banana"));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
