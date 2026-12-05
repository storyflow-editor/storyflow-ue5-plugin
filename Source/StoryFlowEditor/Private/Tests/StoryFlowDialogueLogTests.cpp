// Copyright 2026 StoryFlow. All Rights Reserved.
#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "StoryFlowScopedWorld.h"
#include "StoryFlowWidgetSpy.h"
#include "StoryFlowRollbackSpy.h"
#include "Components/StoryFlowComponent.h"
#include "Data/StoryFlowDialogueLogTypes.h"
#include "Data/StoryFlowProjectAsset.h"
#include "Data/StoryFlowScriptAsset.h"
#include "Evaluation/StoryFlowDialogueLog.h"
#include "Evaluation/StoryFlowRollbackController.h"
#include "Import/StoryFlowImporter.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonSerializer.h"
#include "EditorAssetLibrary.h"

/**
 * The dialogue log against StoryFlow Editor's fixture (TestContent/dialogue-log-v1, copied from the editor's
 * src/__tests__/fixtures/dialogue-log-v1 without its .ts files): the log's own rules through scenarios.json, and the
 * component's hooks through each case's trace, then what no trace reaches.
 */
namespace StoryFlowDialogueLogTests
{
	FString Fixtures()
	{
		return FPaths::Combine(IPluginManager::Get().FindPlugin(TEXT("StoryFlowPlugin"))->GetBaseDir(), TEXT("TestContent/dialogue-log-v1"));
	}

	TSharedPtr<FJsonObject> ReadObject(const FString& Path)
	{
		FString Text;
		TSharedPtr<FJsonObject> Json;
		if (FFileHelper::LoadFileToString(Text, *Path))
		{
			FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json);
		}
		return Json;
	}

	TArray<TSharedPtr<FJsonValue>> ReadArray(const FString& Path)
	{
		FString Text;
		TArray<TSharedPtr<FJsonValue>> Json;
		if (FFileHelper::LoadFileToString(Text, *Path))
		{
			FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json);
		}
		return Json;
	}

	/** One entry as text with every field and its sequence, so two logs compare as text, case-sensitively. */
	FString DescribeEntry(const int32 Sequence, const bool bReply, const FString& NodeId, const FString& Speaker, const FString& Text, const TArray<FString>& Blocks)
	{
		if (bReply)
		{
			return FString::Printf(TEXT("#%d reply \"%s\""), Sequence, *Text);
		}
		TArray<FString> Quoted;
		for (const FString& Block : Blocks)
		{
			Quoted.Add(FString::Printf(TEXT("\"%s\""), *Block));
		}
		return FString::Printf(TEXT("#%d line %s \"%s\" \"%s\" [%s]"), Sequence, *NodeId, *Speaker, *Text, *FString::Join(Quoted, TEXT(", ")));
	}

	FString Describe(const FStoryFlowDialogueLogEntry& Entry)
	{
		const bool bReply = Entry.Kind == EStoryFlowDialogueLogEntryKind::Reply;
		FString Seen = DescribeEntry(Entry.Sequence, bReply, Entry.NodeId, Entry.Speaker, Entry.Text, Entry.TextBlocks);
		// A reply carries its text alone
		if (bReply && (!Entry.NodeId.IsEmpty() || !Entry.Speaker.IsEmpty() || Entry.TextBlocks.Num() > 0))
		{
			Seen += TEXT(" with a line's fields");
		}
		return Seen;
	}

	FString LogText(const TArray<FString>& Entries)
	{
		return Entries.Num() > 0 ? FString::Join(Entries, TEXT(" | ")) : FString(TEXT("(empty)"));
	}

	FString Describe(const TArray<FStoryFlowDialogueLogEntry>& Entries)
	{
		TArray<FString> Lines;
		for (const FStoryFlowDialogueLogEntry& Entry : Entries)
		{
			Lines.Add(Describe(Entry));
		}
		return LogText(Lines);
	}

	/** A log as the fixture gives it: the editor's own entries. */
	FString DescribeFixture(const TArray<TSharedPtr<FJsonValue>>& Entries)
	{
		TArray<FString> Lines;
		for (const TSharedPtr<FJsonValue>& Value : Entries)
		{
			const TSharedPtr<FJsonObject> Entry = Value->AsObject();
			TArray<FString> Blocks;
			const TArray<TSharedPtr<FJsonValue>>* Shown = nullptr;
			if (Entry->TryGetArrayField(TEXT("blocks"), Shown))
			{
				for (const TSharedPtr<FJsonValue>& Block : *Shown)
				{
					Blocks.Add(Block->AsString());
				}
			}
			FString NodeId, Speaker;
			Entry->TryGetStringField(TEXT("nodeId"), NodeId);
			Entry->TryGetStringField(TEXT("speaker"), Speaker);
			const bool bReply = Entry->GetStringField(TEXT("kind")).Equals(TEXT("reply"), ESearchCase::CaseSensitive);
			Lines.Add(DescribeEntry(int32(Entry->GetNumberField(TEXT("seq"))), bReply, NodeId, Speaker, Entry->GetStringField(TEXT("text")), Blocks));
		}
		return LogText(Lines);
	}

	FString LineEntry(const int32 Sequence, const FString& NodeId, const FString& Text, const TArray<FString>& Blocks = TArray<FString>(), const FString& Speaker = FString())
	{
		return DescribeEntry(Sequence, false, NodeId, Speaker, Text, Blocks);
	}

	FString ReplyEntry(const int32 Sequence, const FString& Text)
	{
		return DescribeEntry(Sequence, true, FString(), FString(), Text, TArray<FString>());
	}

	/** FString's == and UE 5.3's TestEqual on strings ignore case, and a log must not. */
	void CheckText(FAutomationTestBase& Test, const FString& What, const FString& Actual, const FString& Expected)
	{
		if (!Actual.Equals(Expected, ESearchCase::CaseSensitive))
		{
			Test.AddError(FString::Printf(TEXT("%s: got %s, expected %s"), *What, *Actual, *Expected));
		}
	}

	void CheckLog(FAutomationTestBase& Test, const FString& What, const TArray<FStoryFlowDialogueLogEntry>& Actual, const FString& Expected)
	{
		CheckText(Test, What + TEXT(" log"), Describe(Actual), Expected);
	}

	UStoryFlowDialogueLogRecorder* Record(UStoryFlowComponent* Component)
	{
		UStoryFlowDialogueLogRecorder* Recorder = NewObject<UStoryFlowDialogueLogRecorder>(Component);
		Component->OnDialogueLogChanged.AddDynamic(Recorder, &UStoryFlowDialogueLogRecorder::Heard);
		return Recorder;
	}

	/** A fixture case imported and set on the subsystem, torn down with the scope. */
	struct FFixture
	{
		StoryFlowTestWorld::FScopedWorld W;
		UStoryFlowProjectAsset* P = nullptr;
		FString Content;

		bool Init(FAutomationTestBase& Test, const FString& Case, const bool bRollback = true)
		{
			if (!Test.TestTrue(TEXT("world"), W.Init()))
			{
				return false;
			}
			Content = TEXT("/Game/DialogueLogNative/") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
			P = UStoryFlowImporter::ImportProject(FPaths::Combine(Fixtures(), Case), Content);
			if (!Test.TestNotNull(TEXT("imported ") + Case, P))
			{
				return false;
			}
			P->Metadata.DialogueRollback.bEnabled = bRollback;
			W.Subsystem->SetProject(P);
			W.Component->bTraceEnabled = false;
			return true;
		}

		UStoryFlowScriptAsset* Script() const
		{
			return P ? P->GetScriptByPath(P->StartupScript) : nullptr;
		}

		void Start()
		{
			W.Subsystem->GetUsedOnceOnlyOptions().Reset();
			W.Component->StartDialogueWithScript(P->StartupScript);
		}

		~FFixture()
		{
			if (W.Component)
			{
				W.Component->StopDialogue();
			}
			if (W.Subsystem)
			{
				W.Subsystem->SetProject(nullptr);
			}
			if (!Content.IsEmpty())
			{
				UEditorAssetLibrary::DeleteDirectory(Content);
			}
		}
	};

	/**
	 * Plays a case's trace: `choose` is SelectOption, `advance` AdvanceDialogue and `back` a GoBack that must succeed.
	 * At each `assert` the line on screen and the whole log, sequences included, are the editor's. Every call raises
	 * the log's event once when it changed the log and never when it did not.
	 */
	bool RunTrace(FAutomationTestBase& Test, const FString& Case, const bool bRollback = true)
	{
		const TSharedPtr<FJsonObject> Traces = ReadObject(FPaths::Combine(Fixtures(), TEXT("expected-traces.json")));
		const TArray<TSharedPtr<FJsonValue>>* Steps = nullptr;
		if (!Test.TestTrue(Case + TEXT(" has a trace"), Traces.IsValid() && Traces->TryGetArrayField(Case, Steps)))
		{
			return false;
		}
		FFixture F;
		if (!F.Init(Test, Case, bRollback))
		{
			return false;
		}
		UStoryFlowComponent* C = F.W.Component;
		UStoryFlowDialogueLogRecorder* Heard = Record(C);
		const auto Act = [&Test, C, Heard](const FString& What, TFunctionRef<void()> Call)
		{
			const FString Before = Describe(C->GetDialogueLog());
			Heard->Count = 0;
			Call();
			Test.TestEqual(What + TEXT(" log events"), Heard->Count, Describe(C->GetDialogueLog()).Equals(Before, ESearchCase::CaseSensitive) ? 0 : 1);
		};
		Act(Case + TEXT(" start"), [&F]() { F.Start(); });
		if (!bRollback)
		{
			Act(Case + TEXT(" Back without rollback"), [&Test, &Case, C]() { CheckText(Test, Case + TEXT(" Back without rollback"), C->GoBack().Reason, TEXT("disabled")); });
		}
		int32 Asserts = 0;
		for (int32 Index = 0; Index < Steps->Num(); ++Index)
		{
			const TSharedPtr<FJsonObject> Step = (*Steps)[Index]->AsObject();
			const FString Op = Step->GetStringField(TEXT("op"));
			const FString At = FString::Printf(TEXT("%s step %d (%s)"), *Case, Index + 1, *Op);
			if (Op.Equals(TEXT("assert"), ESearchCase::CaseSensitive))
			{
				++Asserts;
				CheckText(Test, At + TEXT(" line"), C->GetCurrentDialogue().NodeId, Step->GetStringField(TEXT("node")));
				CheckLog(Test, At, C->GetDialogueLog(), DescribeFixture(Step->GetArrayField(TEXT("log"))));
			}
			else if (Op.Equals(TEXT("choose"), ESearchCase::CaseSensitive))
			{
				Act(At, [C, &Step]() { C->SelectOption(Step->GetStringField(TEXT("option"))); });
			}
			else if (Op.Equals(TEXT("advance"), ESearchCase::CaseSensitive))
			{
				Act(At, [C]() { C->AdvanceDialogue(); });
			}
			else if (Op.Equals(TEXT("back"), ESearchCase::CaseSensitive))
			{
				Act(At, [&Test, &At, C]() { Test.TestTrue(At + TEXT(" goes back"), C->GoBack().bOk); });
			}
			else
			{
				Test.AddError(At + TEXT(": an op this test does not know"));
				return false;
			}
		}
		return Test.TestTrue(Case + TEXT(" asserts something"), Asserts > 0);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDialogueLogScenariosTest, "StoryFlow.DialogueLog.Scenarios", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowDialogueLogScenariosTest::RunTest(const FString&)
{
	using namespace StoryFlowDialogueLogTests;
	const TArray<TSharedPtr<FJsonValue>> Scenarios = ReadArray(FPaths::Combine(Fixtures(), TEXT("scenarios.json")));
	if (!TestTrue(TEXT("scenarios.json has scenarios"), Scenarios.Num() > 0))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : Scenarios)
	{
		const TSharedPtr<FJsonObject> Scenario = Value->AsObject();
		const FString Name = Scenario->GetStringField(TEXT("name"));
		FStoryFlowDialogueLog Log(int32(Scenario->GetNumberField(TEXT("limit"))));
		TMap<FString, FStoryFlowDialogueLogMark> Marks;
		// Changes since the last expect, as the editor's scenarios count them
		int32 Changes = 0;
		int32 Expects = 0;
		for (const TSharedPtr<FJsonValue>& OpValue : Scenario->GetArrayField(TEXT("ops")))
		{
			const TSharedPtr<FJsonObject> Op = OpValue->AsObject();
			const FString Kind = Op->GetStringField(TEXT("op"));
			if (Kind.Equals(TEXT("enter"), ESearchCase::CaseSensitive))
			{
				Log.Enter();
			}
			else if (Kind.Equals(TEXT("present"), ESearchCase::CaseSensitive))
			{
				const TSharedPtr<FJsonObject> Line = Op->GetObjectField(TEXT("line"));
				TArray<FString> Blocks;
				for (const TSharedPtr<FJsonValue>& Block : Line->GetArrayField(TEXT("blocks")))
				{
					Blocks.Add(Block->AsString());
				}
				Changes += Log.Present(Line->GetStringField(TEXT("nodeId")), Line->GetStringField(TEXT("speaker")), Line->GetStringField(TEXT("text")), Blocks) ? 1 : 0;
			}
			else if (Kind.Equals(TEXT("leave"), ESearchCase::CaseSensitive))
			{
				Log.Leave();
			}
			else if (Kind.Equals(TEXT("reply"), ESearchCase::CaseSensitive))
			{
				Changes += Log.Reply(Op->GetStringField(TEXT("text"))) ? 1 : 0;
			}
			else if (Kind.Equals(TEXT("clear"), ESearchCase::CaseSensitive))
			{
				Changes += Log.Clear() ? 1 : 0;
			}
			else if (Kind.Equals(TEXT("mark"), ESearchCase::CaseSensitive))
			{
				Marks.Add(Op->GetStringField(TEXT("as")), Log.Mark());
			}
			else if (Kind.Equals(TEXT("restore"), ESearchCase::CaseSensitive))
			{
				const FStoryFlowDialogueLogMark* Mark = Marks.Find(Op->GetStringField(TEXT("mark")));
				if (!TestNotNull(Name + TEXT(": the mark it restores"), Mark))
				{
					break;
				}
				Changes += Log.Restore(*Mark) ? 1 : 0;
			}
			else if (Kind.Equals(TEXT("expect"), ESearchCase::CaseSensitive))
			{
				const FString At = FString::Printf(TEXT("%s, expect %d"), *Name, ++Expects);
				CheckLog(*this, At, Log.Entries(), DescribeFixture(Op->GetArrayField(TEXT("entries"))));
				const TSharedPtr<FJsonObject> Mark = Op->GetObjectField(TEXT("mark"));
				const FStoryFlowDialogueLogMark Seen = Log.Mark();
				TestEqual(At + TEXT(" mark seq"), Seen.Sequence, int32(Mark->GetNumberField(TEXT("seq"))));
				double Live = 0;
				const FString ExpectedLive = Mark->TryGetNumberField(TEXT("live"), Live) ? FString::FromInt(int32(Live)) : FString(TEXT("null"));
				CheckText(*this, At + TEXT(" mark live"), Seen.Live.IsSet() ? FString::FromInt(Seen.Live.GetValue()) : FString(TEXT("null")), ExpectedLive);
				TestEqual(At + TEXT(" changes"), Changes, int32(Op->GetNumberField(TEXT("changes"))));
				Changes = 0;
			}
			else
			{
				AddError(Name + TEXT(": an op this test does not know: ") + Kind);
			}
		}
		TestTrue(Name + TEXT(" expects something"), Expects > 0);
	}
	return true;
}

#define STORYFLOW_DIALOGUE_LOG_TRACE(Name, Case) \
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDialogueLogTrace##Name, "StoryFlow.DialogueLog.Trace." #Name, EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter) \
bool FStoryFlowDialogueLogTrace##Name::RunTest(const FString&) { return StoryFlowDialogueLogTests::RunTrace(*this, TEXT(Case)); }
STORYFLOW_DIALOGUE_LOG_TRACE(Parity, "parity")
STORYFLOW_DIALOGUE_LOG_TRACE(Revisit, "revisit")
STORYFLOW_DIALOGUE_LOG_TRACE(Blocks, "blocks")
STORYFLOW_DIALOGUE_LOG_TRACE(SetReturn, "set-return")
STORYFLOW_DIALOGUE_LOG_TRACE(DeadEnd, "dead-end")
STORYFLOW_DIALOGUE_LOG_TRACE(NoWireReply, "no-wire-reply")
STORYFLOW_DIALOGUE_LOG_TRACE(BackTrim, "back-trim")
STORYFLOW_DIALOGUE_LOG_TRACE(Follows, "follows")
#undef STORYFLOW_DIALOGUE_LOG_TRACE

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDialogueLogHostWriteTest, "StoryFlow.DialogueLog.HostWriteFollowsTheLine", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowDialogueLogHostWriteTest::RunTest(const FString&)
{
	using namespace StoryFlowDialogueLogTests;
	FFixture F;
	if (!F.Init(*this, TEXT("follows")))
	{
		return false;
	}
	F.Start();
	UStoryFlowComponent* C = F.W.Component;
	CheckLog(*this, TEXT("shown"), C->GetDialogueLog(), LogText({ LineEntry(1, TEXT("A"), TEXT("Gold: 5")) }));
	UStoryFlowDialogueLogRecorder* Heard = Record(C);
	C->SetIntVariable(TEXT("gold"), 7, true);
	CheckLog(*this, TEXT("after the host write"), C->GetDialogueLog(), LogText({ LineEntry(1, TEXT("A"), TEXT("Gold: 7")) }));
	TestEqual(TEXT("host write log events"), Heard->Count, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDialogueLogUpdatedListenerTest, "StoryFlow.DialogueLog.UpdatedListenerSeesTheLine", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowDialogueLogUpdatedListenerTest::RunTest(const FString&)
{
	using namespace StoryFlowDialogueLogTests;
	FFixture F;
	if (!F.Init(*this, TEXT("back-trim")))
	{
		return false;
	}
	UStoryFlowComponent* C = F.W.Component;
	TArray<FString> Order;
	UStoryFlowRollbackObserver* Updates = NewObject<UStoryFlowRollbackObserver>(C);
	C->OnDialogueUpdated.AddDynamic(Updates, &UStoryFlowRollbackObserver::Update);
	Updates->OnUpdate = [&Order, C]() { Order.Add(TEXT("updated: ") + Describe(C->GetDialogueLog())); };
	UStoryFlowDialogueLogRecorder* Heard = Record(C);
	Heard->OnHeard = [&Order, C]() { Order.Add(TEXT("log event: ") + Describe(C->GetDialogueLog())); };

	F.Start();
	const FString First = LogText({ LineEntry(1, TEXT("A"), TEXT("A")) });
	CheckText(*this, TEXT("start"), FString::Join(Order, TEXT(" ; ")), TEXT("updated: ") + First + TEXT(" ; log event: ") + First);

	Order.Reset();
	C->AdvanceDialogue();
	const FString Second = LogText({ LineEntry(1, TEXT("A"), TEXT("A")), LineEntry(2, TEXT("B"), TEXT("B")) });
	CheckText(*this, TEXT("advance"), FString::Join(Order, TEXT(" ; ")), TEXT("updated: ") + Second + TEXT(" ; log event: ") + Second);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDialogueLogRefusedBackTest, "StoryFlow.DialogueLog.RefusedAndFailedBackChangeNothing", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowDialogueLogRefusedBackTest::RunTest(const FString&)
{
	using namespace StoryFlowDialogueLogTests;
	FFixture F;
	if (!F.Init(*this, TEXT("back-trim")))
	{
		return false;
	}
	F.Start();
	UStoryFlowComponent* C = F.W.Component;
	UStoryFlowDialogueLogRecorder* Heard = Record(C);
	TestFalse(TEXT("Back on the first line is refused"), C->GoBack().bOk);
	CheckLog(*this, TEXT("after the refused Back"), C->GetDialogueLog(), LogText({ LineEntry(1, TEXT("A"), TEXT("A")) }));
	TestEqual(TEXT("refused Back log events"), Heard->Count, 0);

	C->AdvanceDialogue();
	C->AdvanceDialogue();
	const FString Three = LogText({ LineEntry(1, TEXT("A"), TEXT("A")), LineEntry(2, TEXT("B"), TEXT("B")), LineEntry(3, TEXT("C"), TEXT("C")) });
	CheckLog(*this, TEXT("on C"), C->GetDialogueLog(), Three);
	Heard->Count = 0;
	FStoryFlowRollbackController::bFailCommit = true;
	const FStoryFlowRollbackResult Failed = C->GoBack();
	FStoryFlowRollbackController::bFailCommit = false;
	TestFalse(TEXT("Back fails in its commit"), Failed.bOk);
	CheckText(*this, TEXT("failed Back reason"), Failed.Reason, TEXT("restoreFailed"));
	CheckText(*this, TEXT("line after the failed Back"), C->GetCurrentDialogue().NodeId, TEXT("C"));
	CheckLog(*this, TEXT("after the failed Back"), C->GetDialogueLog(), Three);
	TestEqual(TEXT("failed Back log events"), Heard->Count, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDialogueLogStopAndStartTest, "StoryFlow.DialogueLog.StopKeepsAndStartClears", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowDialogueLogStopAndStartTest::RunTest(const FString&)
{
	using namespace StoryFlowDialogueLogTests;
	FFixture F;
	if (!F.Init(*this, TEXT("back-trim")))
	{
		return false;
	}
	F.Start();
	UStoryFlowComponent* C = F.W.Component;
	C->AdvanceDialogue();
	const FString TwoLines = LogText({ LineEntry(1, TEXT("A"), TEXT("A")), LineEntry(2, TEXT("B"), TEXT("B")) });
	FString ReadAtTheEnd;
	UStoryFlowRollbackObserver* Ended = NewObject<UStoryFlowRollbackObserver>(C);
	C->OnDialogueEnded.AddDynamic(Ended, &UStoryFlowRollbackObserver::End);
	Ended->OnEnd = [&ReadAtTheEnd, C]() { ReadAtTheEnd = Describe(C->GetDialogueLog()); };
	UStoryFlowDialogueLogRecorder* Heard = Record(C);

	C->StopDialogue();
	// The fixture stops the next dialogue after ReadAtTheEnd is gone
	Ended->OnEnd = nullptr;
	TestFalse(TEXT("stopped"), C->IsDialogueActive());
	CheckText(*this, TEXT("log read in OnDialogueEnded"), ReadAtTheEnd, TwoLines);
	CheckLog(*this, TEXT("after the stop"), C->GetDialogueLog(), TwoLines);
	TestEqual(TEXT("stop log events"), Heard->Count, 0);

	FString ReadOnTheEvent;
	Heard->OnHeard = [&ReadOnTheEvent, C]() { ReadOnTheEvent = Describe(C->GetDialogueLog()); };
	F.Start();
	const FString Restarted = LogText({ LineEntry(1, TEXT("A"), TEXT("A")) });
	CheckLog(*this, TEXT("after the next start"), C->GetDialogueLog(), Restarted);
	TestEqual(TEXT("start log events"), Heard->Count, 1);
	CheckText(*this, TEXT("log read on the start's event"), ReadOnTheEvent, Restarted);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDialogueLogNewestTest, "StoryFlow.DialogueLog.KeepsTheNewest200", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowDialogueLogNewestTest::RunTest(const FString&)
{
	using namespace StoryFlowDialogueLogTests;
	FFixture F;
	if (!F.Init(*this, TEXT("revisit")))
	{
		return false;
	}
	F.Start();
	UStoryFlowComponent* C = F.W.Component;
	for (int32 Index = 0; Index < 110; ++Index)
	{
		C->SelectOption(TEXT("again"));
	}
	// 221 entries in all: A, then Again and A each time
	const TArray<FStoryFlowDialogueLogEntry> Kept = C->GetDialogueLog();
	TestEqual(TEXT("entries kept"), Kept.Num(), 200);
	if (Kept.Num() == 200)
	{
		CheckText(*this, TEXT("oldest entry kept"), Describe(Kept[0]), ReplyEntry(22, TEXT("Again")));
		CheckText(*this, TEXT("newest entry"), Describe(Kept.Last()), LineEntry(221, TEXT("A"), TEXT("A")));
		for (int32 Index = 1; Index < Kept.Num(); ++Index)
		{
			if (Kept[Index].Sequence != Kept[Index - 1].Sequence + 1)
			{
				AddError(FString::Printf(TEXT("entry %d follows #%d with #%d"), Index, Kept[Index - 1].Sequence, Kept[Index].Sequence));
				break;
			}
		}
	}

	// Back through the whole history (its limit is 100). The oldest line it restores was shown as #21, which the cap
	// has dropped, so that line enters the log anew with the next sequence: Back never rewinds it.
	int32 Backs = 0;
	while (Backs < 101 && C->GoBack().bOk)
	{
		++Backs;
	}
	TestEqual(TEXT("Backs the history holds"), Backs, 100);
	CheckText(*this, TEXT("line after the last Back"), C->GetCurrentDialogue().NodeId, TEXT("A"));
	CheckLog(*this, TEXT("after the last Back"), C->GetDialogueLog(), LogText({ LineEntry(222, TEXT("A"), TEXT("A")) }));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDialogueLogListenersTest, "StoryFlow.DialogueLog.ListenersCanStopAndStart", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowDialogueLogListenersTest::RunTest(const FString&)
{
	using namespace StoryFlowDialogueLogTests;
	FFixture F;
	if (!F.Init(*this, TEXT("back-trim")))
	{
		return false;
	}
	F.Start();
	UStoryFlowComponent* C = F.W.Component;
	const FString TwoLines = LogText({ LineEntry(1, TEXT("A"), TEXT("A")), LineEntry(2, TEXT("B"), TEXT("B")) });
	UStoryFlowDialogueLogRecorder* Heard = Record(C);

	// Any error the stop reported would fail this test
	Heard->OnHeard = [C]() { C->StopDialogue(); };
	C->AdvanceDialogue();
	TestFalse(TEXT("the listener ended the dialogue"), C->IsDialogueActive());
	TestEqual(TEXT("log events with a listener that stops"), Heard->Count, 1);
	CheckLog(*this, TEXT("after the listener's stop"), C->GetDialogueLog(), TwoLines);

	Heard->OnHeard = nullptr;
	F.Start();
	Heard->Count = 0;
	TArray<FString> Seen;
	bool bStarted = false;
	Heard->OnHeard = [&Seen, &bStarted, &F, C]()
	{
		Seen.Add(Describe(C->GetDialogueLog()));
		if (!bStarted)
		{
			bStarted = true;
			F.Start();
		}
	};
	C->AdvanceDialogue();
	const FString Restarted = LogText({ LineEntry(1, TEXT("A"), TEXT("A")) });
	TestEqual(TEXT("log events with a listener that starts again"), Heard->Count, 2);
	CheckText(*this, TEXT("log read on each event"), FString::Join(Seen, TEXT(" ; ")), TwoLines + TEXT(" ; ") + Restarted);
	TestTrue(TEXT("the new dialogue runs"), C->IsDialogueActive());
	CheckText(*this, TEXT("line after the listener's start"), C->GetCurrentDialogue().NodeId, TEXT("A"));
	CheckLog(*this, TEXT("after the listener's start"), C->GetDialogueLog(), Restarted);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDialogueLogRefusedStartTest, "StoryFlow.DialogueLog.RefusedStartKeepsTheLog", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowDialogueLogRefusedStartTest::RunTest(const FString&)
{
	using namespace StoryFlowDialogueLogTests;
	FFixture F;
	if (!F.Init(*this, TEXT("back-trim")))
	{
		return false;
	}
	F.Start();
	UStoryFlowComponent* C = F.W.Component;
	C->AdvanceDialogue();
	UStoryFlowDialogueLogRecorder* Heard = Record(C);
	AddExpectedError(TEXT("StartDialogueWithScript called with empty ScriptPath"), EAutomationExpectedErrorFlags::Contains, 1);
	C->StartDialogueWithScript(FString());
	CheckLog(*this, TEXT("after the refused start"), C->GetDialogueLog(), LogText({ LineEntry(1, TEXT("A"), TEXT("A")), LineEntry(2, TEXT("B"), TEXT("B")) }));
	TestEqual(TEXT("refused start log events"), Heard->Count, 0);
	CheckText(*this, TEXT("line after the refused start"), C->GetCurrentDialogue().NodeId, TEXT("B"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDialogueLogWithoutRollbackTest, "StoryFlow.DialogueLog.WithoutRollback", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowDialogueLogWithoutRollbackTest::RunTest(const FString&)
{
	// Every case whose trace has no Back
	for (const TCHAR* Case : { TEXT("revisit"), TEXT("blocks"), TEXT("set-return"), TEXT("dead-end"), TEXT("no-wire-reply"), TEXT("follows") })
	{
		StoryFlowDialogueLogTests::RunTrace(*this, Case, false);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDialogueLogWidgetEventTest, "StoryFlow.DialogueLog.WidgetEvent", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowDialogueLogWidgetEventTest::RunTest(const FString&)
{
	using namespace StoryFlowDialogueLogTests;
	FFixture F;
	if (!F.Init(*this, TEXT("back-trim")))
	{
		return false;
	}
	UStoryFlowComponent* C = F.W.Component;
	UStoryFlowWidgetSpy* Widget = NewObject<UStoryFlowWidgetSpy>(F.W.World);
	Widget->InitializeWithComponent(C);
	TestEqual(TEXT("widget log events on bind"), Widget->DialogueLogChangedCount, 1);
	CheckLog(*this, TEXT("read by the widget on bind"), Widget->GetDialogueLog(), TEXT("(empty)"));

	F.Start();
	TestEqual(TEXT("widget log events after the start"), Widget->DialogueLogChangedCount, 2);
	C->AdvanceDialogue();
	TestEqual(TEXT("widget log events after an advance"), Widget->DialogueLogChangedCount, 3);
	TestTrue(TEXT("Back"), C->GoBack().bOk);
	TestEqual(TEXT("widget log events after a Back"), Widget->DialogueLogChangedCount, 4);
	CheckLog(*this, TEXT("read by the widget"), Widget->GetDialogueLog(), LogText({ LineEntry(1, TEXT("A"), TEXT("A")) }));

	Widget->DetachFromComponent();
	C->AdvanceDialogue();
	TestEqual(TEXT("widget log events after the detach"), Widget->DialogueLogChangedCount, 4);
	CheckLog(*this, TEXT("read by the detached widget"), Widget->GetDialogueLog(), TEXT("(empty)"));
	CheckLog(*this, TEXT("the component's"), C->GetDialogueLog(), LogText({ LineEntry(1, TEXT("A"), TEXT("A")), LineEntry(3, TEXT("B"), TEXT("B")) }));
	return true;
}

// What no trace reaches

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDialogueLogWalkBackTest, "StoryFlow.DialogueLog.WalkBackWithoutEntering", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowDialogueLogWalkBackTest::RunTest(const FString&)
{
	using namespace StoryFlowDialogueLogTests;
	const FString Logged = LogText({ LineEntry(1, TEXT("A"), TEXT("A")), ReplyEntry(2, TEXT("Set")) });

	// With nothing after them Unreal walks back from these to the line, where StoryFlow Editor ends the walk: the line
	// is shown again without a new entry
	struct FWalkBack
	{
		EStoryFlowNodeType Type;
		const TCHAR* Name;
	};
	const FWalkBack WalkBacks[] = { { EStoryFlowNodeType::PlayAudio, TEXT("playAudio") }, { EStoryFlowNodeType::SetBackgroundImage, TEXT("setBackgroundImage") } };
	for (const FWalkBack& WalkBack : WalkBacks)
	{
		FFixture F;
		if (!F.Init(*this, TEXT("set-return")))
		{
			return false;
		}
		FStoryFlowNode* Node = F.Script() ? F.Script()->Nodes.Find(TEXT("setX")) : nullptr;
		if (!TestNotNull(TEXT("the Set node"), Node))
		{
			return false;
		}
		Node->Type = WalkBack.Type;
		Node->TypeString = WalkBack.Name;
		Node->Data.Value = FStoryFlowVariant();
		F.Start();
		UStoryFlowDialogueLogRecorder* Heard = Record(F.W.Component);
		F.W.Component->SelectOption(TEXT("set"));
		const FString What = FString(WalkBack.Name) + TEXT(" with nothing after it");
		CheckText(*this, What + TEXT(": line"), F.W.Component->GetCurrentDialogue().NodeId, TEXT("A"));
		TestTrue(What + TEXT(": the line takes input"), F.W.Component->IsWaitingForInput());
		CheckLog(*this, What, F.W.Component->GetDialogueLog(), Logged);
		TestEqual(What + TEXT(": log events"), Heard->Count, 1);
	}

	// A Set node whose exec input comes from somewhere else first: Unreal still walks back to the line, StoryFlow Editor
	// does not
	FFixture F;
	if (!F.Init(*this, TEXT("set-return")))
	{
		return false;
	}
	UStoryFlowScriptAsset* Script = F.Script();
	if (!TestNotNull(TEXT("the script"), Script))
	{
		return false;
	}
	FStoryFlowNode Branch;
	Branch.Id = TEXT("B");
	Branch.Type = EStoryFlowNodeType::Branch;
	Branch.TypeString = TEXT("branch");
	Script->Nodes.Add(Branch.Id, Branch);
	FStoryFlowConnection FromBranch;
	FromBranch.Id = TEXT("B--setX-0");
	FromBranch.Source = TEXT("B");
	FromBranch.Target = TEXT("setX");
	FromBranch.SourceHandle = TEXT("source-B-true");
	FromBranch.TargetHandle = TEXT("target-setX-0");
	Script->Connections.Insert(FromBranch, 0);
	Script->BuildConnectionIndices();
	F.Start();
	UStoryFlowDialogueLogRecorder* Heard = Record(F.W.Component);
	F.W.Component->SelectOption(TEXT("set"));
	CheckText(*this, TEXT("Set node fed first by a Branch: line"), F.W.Component->GetCurrentDialogue().NodeId, TEXT("A"));
	CheckLog(*this, TEXT("Set node fed first by a Branch"), F.W.Component->GetDialogueLog(), Logged);
	TestEqual(TEXT("Set node fed first by a Branch: log events"), Heard->Count, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDialogueLogAuthoredBlocksTest, "StoryFlow.DialogueLog.BlockWithoutAuthoredText", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowDialogueLogAuthoredBlocksTest::RunTest(const FString&)
{
	using namespace StoryFlowDialogueLogTests;
	FFixture F;
	if (!F.Init(*this, TEXT("back-trim")))
	{
		return false;
	}
	UStoryFlowScriptAsset* Script = F.Script();
	FStoryFlowNode* Line = Script ? Script->Nodes.Find(TEXT("A")) : nullptr;
	if (!TestNotNull(TEXT("line A"), Line))
	{
		return false;
	}
	// No authored text (the export writes an empty key), authored text shown as nothing, and authored text
	const auto Block = [](const TCHAR* Id, const TCHAR* Key)
	{
		FStoryFlowTextBlock Made;
		Made.Id = Id;
		Made.Text = Key;
		return Made;
	};
	Line->Data.TextBlocks = { Block(TEXT("A-none"), TEXT("")), Block(TEXT("A-blank"), TEXT("A-blank")), Block(TEXT("A-written"), TEXT("A-written")) };
	Script->Strings.Add(TEXT("en.A-blank"), FString());
	Script->Strings.Add(TEXT("en.A-written"), TEXT("Written"));

	F.Start();
	UStoryFlowComponent* C = F.W.Component;
	TestEqual(TEXT("blocks the line's state keeps"), C->GetCurrentDialogue().TextBlocks.Num(), 3);
	const FString Shown = LogText({ LineEntry(1, TEXT("A"), TEXT("A"), { FString(), TEXT("Written") }) });
	CheckLog(*this, TEXT("shown"), C->GetDialogueLog(), Shown);

	// The restored line is presented the same way
	C->AdvanceDialogue();
	UStoryFlowDialogueLogRecorder* Heard = Record(C);
	TestTrue(TEXT("Back"), C->GoBack().bOk);
	CheckLog(*this, TEXT("restored"), C->GetDialogueLog(), Shown);
	TestEqual(TEXT("Back log events"), Heard->Count, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDialogueLogNestedWalkTest, "StoryFlow.DialogueLog.UpdatedListenerAdvances", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowDialogueLogNestedWalkTest::RunTest(const FString&)
{
	using namespace StoryFlowDialogueLogTests;
	FFixture F;
	if (!F.Init(*this, TEXT("back-trim")))
	{
		return false;
	}
	F.Start();
	UStoryFlowComponent* C = F.W.Component;
	// An OnDialogueUpdated listener that advances from B walks on inside the advance that showed B
	bool bAdvanced = false;
	UStoryFlowRollbackObserver* Updates = NewObject<UStoryFlowRollbackObserver>(C);
	C->OnDialogueUpdated.AddDynamic(Updates, &UStoryFlowRollbackObserver::Update);
	Updates->OnUpdate = [&bAdvanced, C]()
	{
		if (!bAdvanced && C->GetCurrentDialogue().NodeId.Equals(TEXT("B"), ESearchCase::CaseSensitive))
		{
			bAdvanced = true;
			C->AdvanceDialogue();
		}
	};
	TArray<FString> Seen;
	UStoryFlowDialogueLogRecorder* Heard = Record(C);
	Heard->OnHeard = [&Seen, C]() { Seen.Add(Describe(C->GetDialogueLog())); };

	C->AdvanceDialogue();
	CheckText(*this, TEXT("line"), C->GetCurrentDialogue().NodeId, TEXT("C"));
	TestEqual(TEXT("log events for the outer advance"), Heard->Count, 1);
	CheckText(*this, TEXT("log read on the event"), FString::Join(Seen, TEXT(" ; ")), LogText({ LineEntry(1, TEXT("A"), TEXT("A")), LineEntry(2, TEXT("B"), TEXT("B")), LineEntry(3, TEXT("C"), TEXT("C")) }));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDialogueLogAdvanceDeadEndTest, "StoryFlow.DialogueLog.AdvanceReachesNoLine", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowDialogueLogAdvanceDeadEndTest::RunTest(const FString&)
{
	using namespace StoryFlowDialogueLogTests;
	FFixture F;
	if (!F.Init(*this, TEXT("dead-end")))
	{
		return false;
	}
	// dead-end's line without its options, its "stop" wire moved to the line's own output: an advance walks to two
	// Set nodes and stops there with no line, and the line stays on screen
	UStoryFlowScriptAsset* Script = F.Script();
	FStoryFlowNode* Line = Script ? Script->Nodes.Find(TEXT("A")) : nullptr;
	FStoryFlowConnection* Wire = Script ? Script->Connections.FindByPredicate([](const FStoryFlowConnection& Connection)
		{ return Connection.Id.Equals(TEXT("A-stop-setX-0"), ESearchCase::CaseSensitive); }) : nullptr;
	if (!TestNotNull(TEXT("line A"), Line) || !TestNotNull(TEXT("the wire into setX"), Wire))
	{
		return false;
	}
	Line->Data.Options.Reset();
	Wire->SourceHandle = TEXT("source-A-");
	Script->BuildConnectionIndices();
	F.Start();
	UStoryFlowComponent* C = F.W.Component;
	const FString Shown = LogText({ LineEntry(1, TEXT("A"), TEXT("A")) });
	CheckLog(*this, TEXT("shown"), C->GetDialogueLog(), Shown);

	UStoryFlowDialogueLogRecorder* Heard = Record(C);
	C->AdvanceDialogue();
	CheckText(*this, TEXT("line after the advance"), C->GetCurrentDialogue().NodeId, TEXT("A"));
	TestTrue(TEXT("the line takes input again"), C->IsWaitingForInput());
	// Unreal shows the line again, and the log keeps its one entry as StoryFlow Editor's does
	CheckLog(*this, TEXT("after the advance"), C->GetDialogueLog(), Shown);
	TestEqual(TEXT("advance log events"), Heard->Count, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDialogueLogResumeTest, "StoryFlow.DialogueLog.ResumeChangesNothing", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowDialogueLogResumeTest::RunTest(const FString&)
{
	using namespace StoryFlowDialogueLogTests;
	FFixture F;
	if (!F.Init(*this, TEXT("follows")))
	{
		return false;
	}
	F.Start();
	UStoryFlowComponent* C = F.W.Component;
	UStoryFlowDialogueLogRecorder* Heard = Record(C);
	// Resume shows the line on screen again, which the log already holds as shown
	C->PauseDialogue();
	C->ResumeDialogue();
	CheckLog(*this, TEXT("after the resume"), C->GetDialogueLog(), LogText({ LineEntry(1, TEXT("A"), TEXT("Gold: 5")) }));
	TestEqual(TEXT("resume log events"), Heard->Count, 0);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
