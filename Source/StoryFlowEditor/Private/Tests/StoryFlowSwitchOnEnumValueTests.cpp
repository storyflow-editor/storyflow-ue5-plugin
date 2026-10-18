// Copyright 2026 StoryFlow. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "StoryFlowScopedWorld.h"
#include "StoryFlowTagAccumulator.h"
#include "Data/StoryFlowProjectAsset.h"
#include "Data/StoryFlowScriptAsset.h"
#include "Import/StoryFlowImporter.h"
#include "EditorAssetLibrary.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

/**
 * Switch on Enum with a value pin (switchOnEnumValue), held to what the editor's own runtime does with it.
 *
 * The older Switch on Enum reads one enum variable by name and has no pin. This one takes its value on
 * the enum pin, so whatever the evaluator reads as an enum drives it: an enum variable, a character's
 * enum variable, Int to Enum or String to Enum, the last two mapping into the list the switch carries.
 * Only the output named exactly after the value is followed: with "Act1" and "Act10" the value Act1
 * never leaves through Act10. A value with no output of its own, the empty value of an unwired pin
 * among them, leaves through Default, the output with the empty suffix, or through nothing when
 * Default is not wired either.
 *
 * The scenarios mirror the editor's switch-on-enum-value runtime test. Scripts are written in the JSON
 * export's own shape and go through the real importer, and everything is read back through the
 * component's public surface. A For Each body ending on the switch is one of the loop tails in
 * StoryFlowLoopTests.cpp.
 *
 * Run via: Session Frontend > Automation > "StoryFlow.SwitchOnEnumValue", or
 *   UnrealEditor-Cmd.exe StoryFlow.uproject -ExecCmds="Automation RunTests StoryFlow.SwitchOnEnumValue" -TestExit="Automation Test Queue Empty" -unattended -nullrhi
 */
namespace StoryFlowSwitchOnEnumValueTests
{
	/** One script in the shape the editor's JSON export writes, assembled from text fragments. */
	struct FScript
	{
		TArray<FString> Nodes, Edges, Variables;

		FScript() { Node(TEXT("0"), TEXT("start")); }

		FScript& Node(const FString& Id, const FString& Type, const FString& Fields = FString())
		{
			Nodes.Add(FString::Printf(TEXT(R"("%s":{"type":"%s","id":"%s"%s%s})"), *Id, *Type, *Id, Fields.IsEmpty() ? TEXT("") : TEXT(","), *Fields));
			return *this;
		}

		/** "source-{From}-{Out}" into "target-{To}-{In}". In "0" is the exec input. */
		FScript& Edge(const FString& From, const FString& Out, const FString& To, const FString& In = TEXT("0"))
		{
			Edges.Add(FString::Printf(TEXT(R"({"id":"%s-%s-%s-%s","source":"%s","target":"%s","sourceHandle":"source-%s-%s","targetHandle":"target-%s-%s"})"),
				*From, *Out, *To, *In, *From, *To, *From, *Out, *To, *In));
			return *this;
		}

		FScript& Variable(const FString& Name, const FString& Type, const FString& Value, const FString& Fields = FString())
		{
			Variables.Add(FString::Printf(TEXT(R"("var_%s":{"id":"var_%s","name":"%s","type":"%s","value":%s%s%s})"),
				*Name, *Name, *Name, *Type, *Value, Fields.IsEmpty() ? TEXT("") : TEXT(","), *Fields));
			return *this;
		}

		/**
		 * Start -> Switch(sw) listing Values. The outputs of Wired, in that order, each lead to a line named
		 * after the value. Source, when given, is wired into the value pin.
		 */
		FScript& Switch(const TArray<FString>& Values, const TArray<FString>& Wired, const FString& Source = FString())
		{
			Node(TEXT("sw"), TEXT("switchOnEnumValue"), FString::Printf(TEXT(R"("enumValues":["%s"])"), *FString::Join(Values, TEXT("\",\""))))
				.Edge(TEXT("0"), TEXT(""), TEXT("sw"));
			for (const FString& Value : Wired)
			{
				Node(Value, TEXT("dialogue"), FString::Printf(TEXT(R"("text":"%s","choices":[])"), *Value)).Edge(TEXT("sw"), Value, Value);
			}
			if (!Source.IsEmpty())
			{
				Edge(Source, TEXT("enum-"), TEXT("sw"), TEXT("enum-1"));
			}
			return *this;
		}

		/** The switch's Default output, the empty suffix (source-sw-), leading to the line "default". */
		FScript& Default()
		{
			return Node(TEXT("default"), TEXT("dialogue"), TEXT(R"("text":"Default","choices":[])")).Edge(TEXT("sw"), TEXT(""), TEXT("default"));
		}

		FString Json() const
		{
			return FString::Printf(TEXT(R"({"startNode":"0","nodes":{%s},"connections":[%s],"variables":{%s},"flows":[],"strings":{"en":{}},"assets":{}})"),
				*FString::Join(Nodes, TEXT(",")), *FString::Join(Edges, TEXT(",")), *FString::Join(Variables, TEXT(",")));
		}
	};

	/** Get Mood -> Switch: the enum variable Mood, holding Value, on the value pin. */
	FScript MoodSwitch(const FString& Value, const TArray<FString>& Values, const TArray<FString>& Wired)
	{
		FScript Script;
		Script.Node(TEXT("mood"), TEXT("getEnum"), TEXT(R"("variable":"var_Mood")"))
			.Switch(Values, Wired, TEXT("mood"))
			.Variable(TEXT("Mood"), TEXT("enum"), FString::Printf(TEXT(R"("%s")"), *Value),
				FString::Printf(TEXT(R"("enumValues":["%s"])"), *FString::Join(Values, TEXT("\",\""))));
		return Script;
	}

	/** An imported project of test scripts, a component to play them and the errors it reported. */
	struct FFixture
	{
		StoryFlowTestWorld::FScopedWorld W;
		UStoryFlowProjectAsset* Project = nullptr;
		UStoryFlowTagAccumulator* Errors = nullptr;
		const FString Root = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("SwitchOnEnumValueTests"), FGuid::NewGuid().ToString(EGuidFormats::Digits));
		const FString Content = TEXT("/Game/StoryFlowSwitchOnEnumValueTests/") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		TMap<FString, FString> Files;

		void Script(const FString& Name, const FScript& Json) { Files.Add(Name + TEXT(".json"), Json.Json()); }

		bool Import()
		{
			Files.Add(TEXT("project.json"), TEXT(R"({"version":"1.8.2","apiVersion":"1.0","metadata":{},"startupScript":"main.json"})"));
			const FString Build = FPaths::Combine(Root, TEXT("build"));
			IFileManager::Get().MakeDirectory(*Build, true);
			for (const TPair<FString, FString>& File : Files)
			{
				if (!FFileHelper::SaveStringToFile(File.Value, *FPaths::Combine(Build, File.Key))) { return false; }
			}
			if (!W.Init()) { return false; }
			Project = UStoryFlowImporter::ImportProject(Build, Content);
			if (!Project) { return false; }
			W.Subsystem->SetProject(Project);
			W.Component->bTraceEnabled = false;
			Errors = NewObject<UStoryFlowTagAccumulator>(W.Component);
			W.Component->OnError.AddDynamic(Errors, &UStoryFlowTagAccumulator::OnTag);
			return true;
		}

		~FFixture()
		{
			if (W.Component) { W.Component->StopDialogue(); }
			if (W.Subsystem) { W.Subsystem->SetProject(nullptr); }
			if (Project) { UEditorAssetLibrary::DeleteDirectory(Content); }
			IFileManager::Get().DeleteDirectory(*Root, false, true);
		}

		/** A fresh run of one script: the line it stopped on ("no line" when it stopped before any) and the errors reported. */
		FString Run(const FString& ScriptPath)
		{
			W.Component->StopDialogue();
			W.Subsystem->ResetAllState();
			Errors->Tags.Reset();
			W.Component->StartDialogueWithScript(ScriptPath);
			const FString Line = W.Component->IsWaitingForInput() ? W.Component->GetCurrentDialogue().NodeId : FString(TEXT("no line"));
			return FString::Printf(TEXT("%s errors=%d"), *Line, Errors->Tags.Num());
		}
	};

	/**
	 * Start -> a switch over [Yes, yes] while Mood holds Value: this node reads Mood on its pin, the older
	 * Switch on Enum (bValuePin false) names Mood itself. Yes leads to the line "capital" and yes to the line
	 * "small", the Yes wire exported first when bCapitalFirst. The lines are not named after the values
	 * because a script's nodes are keyed ignoring case, so "Yes" and "yes" would be one node.
	 */
	FScript CaseSwitch(bool bValuePin, const FString& Value, bool bCapitalFirst)
	{
		FScript Script;
		if (bValuePin)
		{
			Script.Node(TEXT("mood"), TEXT("getEnum"), TEXT(R"("variable":"var_Mood")"))
				.Node(TEXT("sw"), TEXT("switchOnEnumValue"), TEXT(R"("enumValues":["Yes","yes"])"))
				.Edge(TEXT("mood"), TEXT("enum-"), TEXT("sw"), TEXT("enum-1"));
		}
		else
		{
			Script.Node(TEXT("sw"), TEXT("switchOnEnum"), TEXT(R"("variable":"var_Mood","enumValues":["Yes","yes"])"));
		}
		Script.Edge(TEXT("0"), TEXT(""), TEXT("sw"))
			.Node(TEXT("capital"), TEXT("dialogue"), TEXT(R"("text":"Yes","choices":[])"))
			.Node(TEXT("small"), TEXT("dialogue"), TEXT(R"("text":"yes","choices":[])"))
			.Variable(TEXT("Mood"), TEXT("enum"), FString::Printf(TEXT(R"("%s")"), *Value), TEXT(R"("enumValues":["Yes","yes"])"));
		if (bCapitalFirst)
		{
			Script.Edge(TEXT("sw"), TEXT("Yes"), TEXT("capital")).Edge(TEXT("sw"), TEXT("yes"), TEXT("small"));
		}
		else
		{
			Script.Edge(TEXT("sw"), TEXT("yes"), TEXT("small")).Edge(TEXT("sw"), TEXT("Yes"), TEXT("capital"));
		}
		return Script;
	}

	/** Yes and yes are two values with two outputs, as in the editor: each leaves through its own, whichever wire comes first. */
	void TestCaseOutputs(FAutomationTestBase& Test, bool bValuePin)
	{
		FFixture F;
		F.Script(TEXT("small_second"), CaseSwitch(bValuePin, TEXT("yes"), true));
		F.Script(TEXT("small_first"), CaseSwitch(bValuePin, TEXT("yes"), false));
		F.Script(TEXT("capital_first"), CaseSwitch(bValuePin, TEXT("Yes"), true));
		F.Script(TEXT("capital_second"), CaseSwitch(bValuePin, TEXT("Yes"), false));
		if (!Test.TestTrue(TEXT("fixture imported"), F.Import())) { return; }

		Test.TestEqual(TEXT("yes leaves through yes, not through the Yes wire listed before it"), *F.Run(TEXT("small_second")), TEXT("small errors=0"));
		Test.TestEqual(TEXT("yes leaves through yes when its wire is listed first"), *F.Run(TEXT("small_first")), TEXT("small errors=0"));
		Test.TestEqual(TEXT("Yes leaves through Yes when its wire is listed first"), *F.Run(TEXT("capital_first")), TEXT("capital errors=0"));
		Test.TestEqual(TEXT("Yes leaves through Yes, not through the yes wire listed before it"), *F.Run(TEXT("capital_second")), TEXT("capital errors=0"));
	}
}

// ============================================================================
// What can drive the value pin
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowSwitchOnEnumValueVariableTest,
	"StoryFlow.SwitchOnEnumValue.EnumVariableOnPinPicksItsOutput",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowSwitchOnEnumValueVariableTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowSwitchOnEnumValueTests;
	// main: Get Mood (Sad) -> Switch [Happy, Sad] -> line Happy / line Sad
	FFixture F;
	F.Script(TEXT("main"), MoodSwitch(TEXT("Sad"), { TEXT("Happy"), TEXT("Sad") }, { TEXT("Happy"), TEXT("Sad") }));
	if (!TestTrue(TEXT("fixture imported"), F.Import())) { return false; }

	TestEqual(TEXT("the switch leaves through the output named by the enum variable on its pin"), *F.Run(TEXT("main")), TEXT("Sad errors=0"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowSwitchOnEnumValueCharacterTest,
	"StoryFlow.SwitchOnEnumValue.CharacterEnumVariableOnPinPicksItsOutput",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowSwitchOnEnumValueCharacterTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowSwitchOnEnumValueTests;
	// main: Get Character Variable (Relationship Type, bound to Alice by id) -> Switch [Friend, Rival, Lover] -> one line per value.
	// Alice holds Rival and Bob holds Lover. The node's path field names Bob, so only the id can pick Alice.
	FFixture F;
	F.Files.Add(TEXT("characters.json"), TEXT(R"JSON({"characters":{
		"chars\\alice.sfc":{"name":"Alice","variables":{"var_rel":{"name":"Relationship Type","type":"enum","value":"Rival","enumValues":["Friend","Rival","Lover"]}}},
		"chars\\bob.sfc":{"name":"Bob","variables":{"var_rel":{"name":"Relationship Type","type":"enum","value":"Lover","enumValues":["Friend","Rival","Lover"]}}}}})JSON"));
	F.Files.Add(TEXT("character-index.json"), TEXT(R"JSON({"schemaVersion":"1","characters":{"da_alice0001":"chars\\alice.sfc","da_bob000001":"chars\\bob.sfc"}})JSON"));
	FScript Main;
	Main.Node(TEXT("rel"), TEXT("getCharacterVar"), TEXT(R"("characterPath":"chars\\bob.sfc","variable":"Relationship Type","variableType":"enum","characterId":"da_alice0001")"))
		.Switch({ TEXT("Friend"), TEXT("Rival"), TEXT("Lover") }, { TEXT("Friend"), TEXT("Rival"), TEXT("Lover") }, TEXT("rel"));
	F.Script(TEXT("main"), Main);
	if (!TestTrue(TEXT("fixture imported"), F.Import())) { return false; }

	TestEqual(TEXT("the switch leaves through the output named by the character's enum variable on its pin"), *F.Run(TEXT("main")), TEXT("Rival errors=0"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowSwitchOnEnumValueConversionTest,
	"StoryFlow.SwitchOnEnumValue.ConversionsMapIntoTheSwitchList",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowSwitchOnEnumValueConversionTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowSwitchOnEnumValueTests;
	// Int to Enum and String to Enum carry no list of their own in the export: they map into the list of the
	// node their output feeds, which here is the switch's.
	//   index: Get Index (1) -> Int to Enum -> Switch [Friend, Rival, Lover]
	//   word:  Get Word (Lover) -> String to Enum -> Switch [Friend, Rival, Lover]
	//   stray: Get Word (Nobody) -> String to Enum -> Switch [Friend, Rival, Lover]
	const TArray<FString> Values = { TEXT("Friend"), TEXT("Rival"), TEXT("Lover") };
	const auto WordSwitch = [&Values](const TCHAR* Word)
	{
		FScript Script;
		Script.Node(TEXT("word"), TEXT("getString"), TEXT(R"("variable":"var_Word")")).Node(TEXT("conv"), TEXT("stringToEnum"))
			.Edge(TEXT("word"), TEXT("string-"), TEXT("conv"), TEXT("string-"))
			.Switch(Values, Values, TEXT("conv"))
			.Variable(TEXT("Word"), TEXT("string"), FString::Printf(TEXT(R"("%s")"), Word));
		return Script;
	};
	FFixture F;
	FScript Index;
	Index.Node(TEXT("index"), TEXT("getInt"), TEXT(R"("variable":"var_Index")")).Node(TEXT("conv"), TEXT("intToEnum"))
		.Edge(TEXT("index"), TEXT("integer-"), TEXT("conv"), TEXT("integer-"))
		.Switch(Values, Values, TEXT("conv"))
		.Variable(TEXT("Index"), TEXT("integer"), TEXT("1"));
	F.Script(TEXT("index"), Index);
	F.Script(TEXT("word"), WordSwitch(TEXT("Lover")));
	F.Script(TEXT("stray"), WordSwitch(TEXT("Nobody")));
	if (!TestTrue(TEXT("fixture imported"), F.Import())) { return false; }

	TestEqual(TEXT("Int to Enum picks the switch's value at its index"), *F.Run(TEXT("index")), TEXT("Rival errors=0"));
	TestEqual(TEXT("String to Enum passes a value of the switch's list through"), *F.Run(TEXT("word")), TEXT("Lover errors=0"));
	TestEqual(TEXT("String to Enum falls back to the first value of the switch's list"), *F.Run(TEXT("stray")), TEXT("Friend errors=0"));
	return true;
}

// ============================================================================
// Which output the value leaves through
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowSwitchOnEnumValueExactTest,
	"StoryFlow.SwitchOnEnumValue.OnlyTheOutputNamedExactlyAfterTheValueIsTaken",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowSwitchOnEnumValueExactTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowSwitchOnEnumValueTests;
	// One value can start another. Act10's wire is exported first, so a lookup by prefix would find it for Act1.
	//   both:   Get Mood (Act1) -> Switch [Act1, Act10], both outputs wired, Act10 first
	//   ten:    the same with Mood at Act10
	//   longer: Get Mood (Act1) -> Switch [Act1, Act10], only Act10 wired
	AddExpectedError(TEXT("switchOnEnumValue - No output connected for enum value 'Act1'"), EAutomationExpectedErrorFlags::Contains, 1);
	const TArray<FString> Values = { TEXT("Act1"), TEXT("Act10") };
	FFixture F;
	F.Script(TEXT("both"), MoodSwitch(TEXT("Act1"), Values, { TEXT("Act10"), TEXT("Act1") }));
	F.Script(TEXT("ten"), MoodSwitch(TEXT("Act10"), Values, { TEXT("Act10"), TEXT("Act1") }));
	F.Script(TEXT("longer"), MoodSwitch(TEXT("Act1"), Values, { TEXT("Act10") }));
	if (!TestTrue(TEXT("fixture imported"), F.Import())) { return false; }

	TestEqual(TEXT("Act1 leaves through Act1, not through the Act10 wire listed before it"), *F.Run(TEXT("both")), TEXT("Act1 errors=0"));
	TestEqual(TEXT("Act10 leaves through Act10"), *F.Run(TEXT("ten")), TEXT("Act10 errors=0"));
	TestEqual(TEXT("Act1 with only Act10 wired stops instead of leaving through Act10"), *F.Run(TEXT("longer")), TEXT("no line errors=0"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowSwitchOnEnumValueCaseTest,
	"StoryFlow.SwitchOnEnumValue.ValuesDifferingOnlyInCaseTakeTheirOwnOutputs",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowSwitchOnEnumValueCaseTest::RunTest(const FString& Parameters)
{
	StoryFlowSwitchOnEnumValueTests::TestCaseOutputs(*this, /*bValuePin=*/true);
	return true;
}

// The older Switch on Enum routes through the same connection index, so its case test sits beside this one.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowSwitchOnEnumCaseTest,
	"StoryFlow.SwitchOnEnum.ValuesDifferingOnlyInCaseTakeTheirOwnOutputs",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowSwitchOnEnumCaseTest::RunTest(const FString& Parameters)
{
	StoryFlowSwitchOnEnumValueTests::TestCaseOutputs(*this, /*bValuePin=*/false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowSwitchOnEnumValueDefaultTest,
	"StoryFlow.SwitchOnEnumValue.ValueWithNoOutputOfItsOwnTakesDefault",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowSwitchOnEnumValueDefaultTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowSwitchOnEnumValueTests;
	// main: Get Mood (Sad) -> Switch [Happy, Sad] with Happy and Default wired, Happy's wire listed first. Sad
	// has no output of its own, so it leaves through Default. Every value's handle starts with Default's
	// (source-sw-), so a lookup by prefix would take Happy.
	FFixture F;
	F.Script(TEXT("main"), MoodSwitch(TEXT("Sad"), { TEXT("Happy"), TEXT("Sad") }, { TEXT("Happy") }).Default());
	if (!TestTrue(TEXT("fixture imported"), F.Import())) { return false; }

	TestEqual(TEXT("a value with no output of its own leaves through Default"), *F.Run(TEXT("main")), TEXT("default errors=0"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowSwitchOnEnumValueOwnOutputTest,
	"StoryFlow.SwitchOnEnumValue.ValueWithItsOwnOutputDoesNotTakeDefault",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowSwitchOnEnumValueOwnOutputTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowSwitchOnEnumValueTests;
	// main: Get Mood (Sad) -> Switch [Happy, Sad] with Happy, Sad and Default wired, Default's wire listed first.
	// Sad leaves through its own output: Default is for a value that has none.
	FFixture F;
	FScript Main;
	Main.Default()
		.Node(TEXT("mood"), TEXT("getEnum"), TEXT(R"("variable":"var_Mood")"))
		.Switch({ TEXT("Happy"), TEXT("Sad") }, { TEXT("Happy"), TEXT("Sad") }, TEXT("mood"))
		.Variable(TEXT("Mood"), TEXT("enum"), TEXT(R"("Sad")"), TEXT(R"("enumValues":["Happy","Sad"])"));
	F.Script(TEXT("main"), Main);
	if (!TestTrue(TEXT("fixture imported"), F.Import())) { return false; }

	TestEqual(TEXT("a value with its own output leaves through it, not through the Default wire listed before it"), *F.Run(TEXT("main")), TEXT("Sad errors=0"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowSwitchOnEnumValueCaseDefaultTest,
	"StoryFlow.SwitchOnEnumValue.ValueDifferingOnlyInCaseFromAWiredOneTakesDefault",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowSwitchOnEnumValueCaseDefaultTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowSwitchOnEnumValueTests;
	// main: Get Mood (yes) -> Switch [Yes, yes] with Yes and Default wired. Yes is not the output of yes, which
	// has none of its own, so yes leaves through Default.
	FFixture F;
	F.Script(TEXT("main"), MoodSwitch(TEXT("yes"), { TEXT("Yes"), TEXT("yes") }, { TEXT("Yes") }).Default());
	if (!TestTrue(TEXT("fixture imported"), F.Import())) { return false; }

	TestEqual(TEXT("yes leaves through Default, not through Yes"), *F.Run(TEXT("main")), TEXT("default errors=0"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowSwitchOnEnumValueUnwiredTest,
	"StoryFlow.SwitchOnEnumValue.UnwiredPinTakesDefault",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowSwitchOnEnumValueUnwiredTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowSwitchOnEnumValueTests;
	// Switch [Happy, Sad] with nothing on its value pin and both value outputs wired. The empty value has no
	// output of its own and is Default's, so the walk takes Default rather than the first value:
	//   with_default:    Default wired too, after the value wires
	//   without_default: no Default wire, so the walk stops there
	AddExpectedError(TEXT("switchOnEnumValue - No output connected for enum value ''"), EAutomationExpectedErrorFlags::Contains, 1);
	FFixture F;
	FScript WithDefault;
	WithDefault.Switch({ TEXT("Happy"), TEXT("Sad") }, { TEXT("Happy"), TEXT("Sad") }).Default();
	FScript WithoutDefault;
	WithoutDefault.Switch({ TEXT("Happy"), TEXT("Sad") }, { TEXT("Happy"), TEXT("Sad") });
	F.Script(TEXT("with_default"), WithDefault);
	F.Script(TEXT("without_default"), WithoutDefault);
	if (!TestTrue(TEXT("fixture imported"), F.Import())) { return false; }

	TestEqual(TEXT("an unwired value pin takes Default"), *F.Run(TEXT("with_default")), TEXT("default errors=0"));
	TestEqual(TEXT("an unwired value pin with no Default wire takes no output"), *F.Run(TEXT("without_default")), TEXT("no line errors=0"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowSwitchOnEnumValueHandleCaseTest,
	"StoryFlow.SwitchOnEnumValue.WiresOnHandlesDifferingOnlyInCaseAreNotRead",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowSwitchOnEnumValueHandleCaseTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowSwitchOnEnumValueTests;
	// Each script reaches the line Rival if one of its wires is read, but an end of that wire is a handle that
	// differs from the editor's only in case. The editor does not match it, so the switch reads nothing.
	//   pin:    Get Rel (Rival) -> Switch [Friend, Rival, Lover], landing on target-sw-Enum-1 (the pin is enum-1)
	//   input:  Get Index (1) -> Int to Enum -> the switch, the index landing on target-conv-Integer- (integer-)
	//   output: Get Index (1) -> Int to Enum -> the switch, leaving the conversion by source-conv-Enum- (enum-),
	//           so Int to Enum finds no node to take its list from
	AddExpectedError(TEXT("switchOnEnumValue - No output connected for enum value ''"), EAutomationExpectedErrorFlags::Contains, 3);
	const TArray<FString> Values = { TEXT("Friend"), TEXT("Rival"), TEXT("Lover") };
	const auto Conversion = [&Values](const TCHAR* IndexPin, bool bCaseOnOutput)
	{
		FScript Script;
		Script.Node(TEXT("index"), TEXT("getInt"), TEXT(R"("variable":"var_Index")")).Node(TEXT("conv"), TEXT("intToEnum"))
			.Edge(TEXT("index"), TEXT("integer-"), TEXT("conv"), IndexPin)
			.Switch(Values, Values, bCaseOnOutput ? FString() : FString(TEXT("conv")))
			.Variable(TEXT("Index"), TEXT("integer"), TEXT("1"));
		if (bCaseOnOutput)
		{
			Script.Edge(TEXT("conv"), TEXT("Enum-"), TEXT("sw"), TEXT("enum-1"));
		}
		return Script;
	};
	FFixture F;
	FScript Pin;
	Pin.Node(TEXT("rel"), TEXT("getEnum"), TEXT(R"("variable":"var_Rel")"))
		.Switch(Values, Values)
		.Edge(TEXT("rel"), TEXT("enum-"), TEXT("sw"), TEXT("Enum-1"))
		.Variable(TEXT("Rel"), TEXT("enum"), TEXT(R"("Rival")"), TEXT(R"("enumValues":["Friend","Rival","Lover"])"));
	F.Script(TEXT("pin"), Pin);
	F.Script(TEXT("input"), Conversion(TEXT("Integer-"), false));
	F.Script(TEXT("output"), Conversion(TEXT("integer-"), true));
	if (!TestTrue(TEXT("fixture imported"), F.Import())) { return false; }

	TestEqual(TEXT("a wire on a pin's handle in another case is not read"), *F.Run(TEXT("pin")), TEXT("no line errors=0"));
	TestEqual(TEXT("a wire on a numbered pin's handle in another case is not read"), *F.Run(TEXT("input")), TEXT("no line errors=0"));
	TestEqual(TEXT("an output handle in another case does not lead to a list"), *F.Run(TEXT("output")), TEXT("no line errors=0"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowSwitchOnEnumValueUnconnectedTest,
	"StoryFlow.SwitchOnEnumValue.UnconnectedOutputForTheValueStopsTheWalk",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowSwitchOnEnumValueUnconnectedTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowSwitchOnEnumValueTests;
	// main: Get Mood (Sad) -> Switch [Happy, Sad] with Happy wired and nothing on Sad or Default. Outside a loop
	// the walk stops with a warning.
	AddExpectedError(TEXT("switchOnEnumValue - No output connected for enum value 'Sad'"), EAutomationExpectedErrorFlags::Contains, 1);
	FFixture F;
	F.Script(TEXT("main"), MoodSwitch(TEXT("Sad"), { TEXT("Happy"), TEXT("Sad") }, { TEXT("Happy") }));
	if (!TestTrue(TEXT("fixture imported"), F.Import())) { return false; }

	TestEqual(TEXT("a value whose output is not connected stops the walk"), *F.Run(TEXT("main")), TEXT("no line errors=0"));
	return true;
}

// ============================================================================
// Import
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowSwitchOnEnumValueImportTest,
	"StoryFlow.SwitchOnEnumValue.ImportKeepsTypeAndValues",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowSwitchOnEnumValueImportTest::RunTest(const FString& Parameters)
{
	// The node as the export writes it: its list and no variable. A node the editor has not resolved a list
	// for yet is written as type and id alone.
	const FString Json = TEXT(R"JSON(
	{
		"startNode": "0",
		"nodes": {
			"0": { "type": "start", "id": "0" },
			"sw": { "type": "switchOnEnumValue", "id": "sw", "enumValues": ["Friend", "Rival", "Lover"] },
			"bare": { "type": "switchOnEnumValue", "id": "bare" }
		},
		"connections": [
			{ "id": "c1", "source": "0", "target": "sw", "sourceHandle": "source-0-", "targetHandle": "target-sw-0" }
		]
	}
	)JSON");

	TSharedPtr<FJsonObject> JsonObject;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
	if (!TestTrue(TEXT("Fixture JSON parses"), FJsonSerializer::Deserialize(Reader, JsonObject) && JsonObject.IsValid()))
	{
		return false;
	}

	// A stale asset from an earlier run carries a matching hash and would be skipped rather than re-parsed
	const FString Content = TEXT("/Game/StoryFlowSwitchOnEnumValueTests");
	UEditorAssetLibrary::DeleteDirectory(Content);
	UStoryFlowScriptAsset* Script = UStoryFlowImporter::ImportScriptFromJson(JsonObject, TEXT("switch_on_enum_value_import_test"), Content);
	if (!TestNotNull(TEXT("Script imported"), Script))
	{
		UEditorAssetLibrary::DeleteDirectory(Content);
		return false;
	}

	if (const FStoryFlowNode* Switch = Script->Nodes.Find(TEXT("sw")))
	{
		TestTrue(TEXT("the type parses as Switch on Enum with a value pin"), Switch->Type == EStoryFlowNodeType::SwitchOnEnumValue);
		TestEqual(TEXT("the type string is kept"), *Switch->TypeString, TEXT("switchOnEnumValue"));
		TestEqual(TEXT("enumValues are kept, in order"), *FString::Join(Switch->Data.EnumValues, TEXT("|")), TEXT("Friend|Rival|Lover"));
		TestTrue(TEXT("no variable is bound"), Switch->Data.Variable.IsEmpty());
	}
	else
	{
		AddError(TEXT("the switch node is missing"));
	}
	if (const FStoryFlowNode* Bare = Script->Nodes.Find(TEXT("bare")))
	{
		TestTrue(TEXT("a switch with no list yet still parses as the type"), Bare->Type == EStoryFlowNodeType::SwitchOnEnumValue);
		TestEqual(TEXT("a switch with no list yet has no values"), Bare->Data.EnumValues.Num(), 0);
	}
	else
	{
		AddError(TEXT("the switch node with no list is missing"));
	}

	// Remove the asset the importer saved into the project.
	UEditorAssetLibrary::DeleteDirectory(Content);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
