// Copyright 2026 StoryFlow. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Data/StoryFlowTypes.h"
#include "Data/StoryFlowScriptAsset.h"
#include "Evaluation/StoryFlowExecutionContext.h"
#include "Evaluation/StoryFlowEvaluator.h"
#include "UObject/Package.h"

/**
 * Float to Int, held to the editor's runtime, which converts with Math.round: the nearest integer, an
 * exact half toward +infinity (2.5 -> 3, -2.5 -> -2), and 0 with nothing wired in.
 *
 * Run via: Session Frontend > Automation > "StoryFlow.FloatToInt", or
 *   UnrealEditor-Cmd.exe StoryFlow.uproject -ExecCmds="Automation RunTests StoryFlow.FloatToInt" -TestExit="Automation Test Queue Empty" -unattended -nullrhi
 */
namespace StoryFlowFloatToIntTests
{
	/** Get Float (x, holding Input) -> Float to Int, read as the integer it outputs. An untyped Input leaves the conversion unwired. */
	int32 FloatToInt(const FStoryFlowVariant& Input)
	{
		UStoryFlowScriptAsset* Script = NewObject<UStoryFlowScriptAsset>(GetTransientPackage());

		FStoryFlowNode Conversion;
		Conversion.Id = TEXT("conv");
		Conversion.Type = EStoryFlowNodeType::FloatToInt;
		Conversion.TypeString = TEXT("floatToInt");
		Script->Nodes.Add(Conversion.Id, Conversion);

		if (Input.IsValid())
		{
			FStoryFlowNode Get;
			Get.Id = TEXT("in");
			Get.Type = EStoryFlowNodeType::GetFloat;
			Get.TypeString = TEXT("getFloat");
			Get.Data.Variable = TEXT("var_x");
			Script->Nodes.Add(Get.Id, Get);

			FStoryFlowConnection Wire;
			Wire.Id = TEXT("c1");
			Wire.Source = Get.Id;
			Wire.Target = Conversion.Id;
			Wire.SourceHandle = TEXT("source-in-float-");
			Wire.TargetHandle = TEXT("target-conv-float-");
			Script->Connections.Add(Wire);

			FStoryFlowVariable X;
			X.Id = TEXT("var_x");
			X.Name = TEXT("x");
			X.Type = EStoryFlowVariableType::Float;
			X.Value = Input;
			Script->Variables.Add(X.Id, X);
		}
		Script->BuildConnectionIndices();

		FStoryFlowExecutionContext Context;
		Context.CurrentScript = Script;
		Context.LocalVariables = Script->Variables;
		Context.RebuildLocalNameIndex();

		FStoryFlowEvaluator Evaluator(&Context);
		return Evaluator.EvaluateIntegerFromNode(Context.GetNode(TEXT("conv")), FString(), TEXT("source-conv-integer-"));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowFloatToIntRoundTest,
	"StoryFlow.FloatToInt.RoundsLikeMathRound",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowFloatToIntRoundTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowFloatToIntTests;

	struct FCase
	{
		const TCHAR* What;
		float Input;
		int32 Expected;
	};
	const FCase Cases[] = {
		{ TEXT("2.5 goes up to 3"), 2.5f, 3 },
		{ TEXT("-2.5 goes up to -2"), -2.5f, -2 },
		{ TEXT("-0.5 goes up to 0"), -0.5f, 0 },
		{ TEXT("2.6 goes to 3"), 2.6f, 3 },
		{ TEXT("-2.6 goes to -3"), -2.6f, -3 },
		{ TEXT("2.4999 goes to 2"), 2.4999f, 2 },
		// floor(x + 0.5) in float gives 1 here: x + 0.5 rounds up to 1.0
		{ TEXT("the float just below a half goes to 0"), 0.49999997f, 0 },
	};
	for (const FCase& Case : Cases)
	{
		TestEqual(Case.What, FloatToInt(FStoryFlowVariant::FromFloat(Case.Input)), Case.Expected);
	}
	TestEqual(TEXT("nothing wired in gives 0"), FloatToInt(FStoryFlowVariant()), 0);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
