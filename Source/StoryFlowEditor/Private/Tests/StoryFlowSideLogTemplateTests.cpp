// Copyright 2026 StoryFlow. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "StoryFlowTemplateTestKit.h"
#include "Components/Button.h"
#include "Components/ScrollBox.h"
#include "Components/StoryFlowComponent.h"
#include "InputCoreTypes.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Internationalization/TextTransformer.h"
#include "Misc/ScopeExit.h"
#include "UI/Templates/StoryFlowLogEntryText.h"
#include "UI/Templates/StoryFlowSideLogWidget.h"

/**
 * The Side Log template's Widget Blueprint, WBP_Dialogue_SideLog, bound to a real component on the fixture's parity
 * story and painted at 1920 du: its parts where the Side Log build sheet's section 5 measures them at each parity
 * state, the log's entries as the dialogue log holds them, story text shown as written, the scroll to the newest entry
 * and the mouse wheel (ruling UP8), the stage at other widths, keys past the shown options, the fills by pixel (ruling
 * UP13) and the colours the WBP sets. Its assets are checked by StoryFlow.Templates.SideLog.Assets, with the other
 * templates' assets.
 */
namespace StoryFlowSideLogTemplateTests
{
	using namespace StoryFlowTemplateTests;

	const TCHAR* const SideLogClassPath = TEXT("/StoryFlowPlugin/Templates/WBP_Dialogue_SideLog.WBP_Dialogue_SideLog_C");

	/** The sheet's tolerance: 2 du, or 4 for the parts whose size follows a text */
	constexpr double Exact = 2.0;
	constexpr double TextSized = 4.0;

	/** One line of log text is 27 du tall */
	constexpr double LineHeight = 27.0;

	/** How far one notch of the mouse wheel scrolls the log: three lines */
	constexpr double NotchDu = 3.0 * LineHeight;

	/** A rig on LogCase with WBP_Dialogue_SideLog, started and painted at 1920 du. */
	bool Ready(FAutomationTestBase& Test, FTemplateRig& Rig, const TCHAR* LogCase = TEXT("parity"))
	{
		if (!CanPaint(Test)) return false;
		UClass* Class = LoadClass<UStoryFlowSideLogWidget>(nullptr, SideLogClassPath);
		if (!Test.TestNotNull(TEXT("WBP_Dialogue_SideLog loads as a Side Log template"), Class)) return false;
		if (!Rig.Init(Test, LogCase, Class)) return false;
		Rig.Start();
		return Test.TestNotNull(TEXT("starting a dialogue makes the Side Log template"), Cast<UStoryFlowSideLogWidget>(Rig.Template))
			&& Test.TestTrue(TEXT("the template paints"), Rig.Paint(1920.f));
	}

	/** Ready, then Space twice to the line with three options, painted at 1920 du. */
	bool ReadyAtThreeOptions(FAutomationTestBase& Test, FTemplateRig& Rig)
	{
		if (!Ready(Test, Rig)) return false;
		Rig.Template->PressKey(EKeys::SpaceBar);
		Rig.Template->PressKey(EKeys::SpaceBar);
		return Test.TestEqual(TEXT("Space twice reaches three options"), NodeOn(Rig), FString(ThreeOptions))
			&& Test.TestTrue(TEXT("the options line paints"), Rig.Paint(1920.f));
	}

	/** The log's entry at Index from the top, as the template names its pooled entries: Entry1 and so on */
	UStoryFlowLogEntryText* EntryAt(const FTemplateRig& Rig, const int32 Index)
	{
		return Cast<UStoryFlowLogEntryText>(Rig.Template->FindPart(*FString::Printf(TEXT("Entry%d"), Index + 1)));
	}

	UScrollBox* ScrollOf(const FTemplateRig& Rig)
	{
		return Cast<UScrollBox>(Rig.Template->FindPart(TEXT("LogScroll")));
	}

	/** What an entry shows for a log entry: a speaker's name upper-cased then the text, then each block on its own line */
	FString ShownFor(const FStoryFlowDialogueLogEntry& Entry)
	{
		TArray<FString> Lines;
		const FString Head = Entry.Speaker.ToUpper() + Entry.Text;
		if (!Head.IsEmpty()) Lines.Add(Head);
		for (const FString& Block : Entry.TextBlocks)
		{
			if (!Block.IsEmpty()) Lines.Add(Block);
		}
		return FString::Join(Lines, TEXT("\n"));
	}

	/**
	 * Expects the parts where the sheet's section 5 measures them at 1920 du: the Panel, the Log LogHeight tall, Rows
	 * option rows 40 du apart from y RowsTop, Continue at ContinueY when it shows (a negative ContinueY: absent), Back
	 * when bBack and Leave always. A part not shown is absent.
	 */
	void ExpectState(FAutomationTestBase& Test, const FTemplateRig& Rig, const FString& State, const double LogHeight, const int32 Rows,
		const double RowsTop, const double ContinueY, const bool bBack)
	{
		Test.AddInfo(FString::Printf(TEXT("At the %s state:"), *State));
		ExpectRect(Test, Rig, TEXT("Panel"), 1920.0, FStoryFlowWheelRect{ 1280.0, 0.0, 640.0, 1080.0 }, Exact);
		ExpectRect(Test, Rig, TEXT("Log"), 1920.0, FStoryFlowWheelRect{ 1312.0, 88.0, 576.0, LogHeight }, TextSized);
		if (Rows > 0)
		{
			ExpectRect(Test, Rig, TEXT("Options"), 1920.0, FStoryFlowWheelRect{ 1312.0, RowsTop, 576.0, Rows * 40.0 }, Exact);
			for (int32 Index = 0; Index < Rows; ++Index)
			{
				const FString Name = FString::Printf(TEXT("Option%d"), Index + 1);
				ExpectRect(Test, Rig, *Name, 1920.0, FStoryFlowWheelRect{ 1312.0, RowsTop + Index * 40.0, 576.0, 40.0 }, Exact);
				// Hover reaches a row only through its Button, so the Button covers the whole row
				const UStoryFlowTemplateOptionRow* Row = Cast<UStoryFlowTemplateOptionRow>(Rig.Template->FindPart(*Name));
				if (Test.TestTrue(Name + TEXT(" is a row with a Button"), Row && Row->Button))
				{
					const FVector2f RowSize = Row->GetCachedGeometry().GetAbsoluteSize();
					const FVector2f ButtonSize = Row->Button->GetCachedGeometry().GetAbsoluteSize();
					Test.TestTrue(Name + TEXT("'s Button covers the row"), RowSize.Equals(ButtonSize, 0.01f)
						&& Row->GetCachedGeometry().GetAbsolutePosition().Equals(Row->Button->GetCachedGeometry().GetAbsolutePosition(), 0.01f));
				}
			}
			ExpectAbsent(Test, Rig, *FString::Printf(TEXT("Option%d"), Rows + 1), State);
		}
		else
		{
			ExpectAbsent(Test, Rig, TEXT("Options"), State);
			ExpectAbsent(Test, Rig, TEXT("Option1"), State);
		}
		if (ContinueY >= 0.0) ExpectRect(Test, Rig, TEXT("Continue"), 1920.0, FStoryFlowWheelRect{ 1312.0, ContinueY, 32.0, 32.0 }, Exact);
		else ExpectAbsent(Test, Rig, TEXT("Continue"), State);
		if (bBack) ExpectRect(Test, Rig, TEXT("Back"), 1920.0, FStoryFlowWheelRect{ 1304.0, 24.0, 32.0, 32.0 }, Exact);
		else ExpectAbsent(Test, Rig, TEXT("Back"), State);
		ExpectRect(Test, Rig, TEXT("Leave"), 1920.0, FStoryFlowWheelRect{ 1864.0, 24.0, 32.0, 32.0 }, Exact);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowSideLogRectsTest, "StoryFlow.Templates.SideLog.Rects",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowSideLogRectsTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowSideLogTemplateTests;

	FTemplateRig Rig;
	if (!Ready(*this, Rig)) return false;
	UStoryFlowTemplateWidget* Template = Rig.Template;
	// The parity walk: advance, advance, choose 1, choose 1, Back
	ExpectState(*this, Rig, TEXT("narration"), 27.0, 0, 0.0, 129.0, false);

	Template->PressKey(EKeys::SpaceBar);
	if (!TestEqual(TEXT("Space reaches the speaker's line"), NodeOn(Rig), FString(Speaker)) || !Rig.Paint(1920.f)) return false;
	ExpectState(*this, Rig, TEXT("speaker"), 95.0, 0, 0.0, 197.0, true);

	Template->PressKey(EKeys::SpaceBar);
	if (!TestEqual(TEXT("Space reaches three options"), NodeOn(Rig), FString(ThreeOptions)) || !Rig.Paint(1920.f)) return false;
	ExpectState(*this, Rig, TEXT("options-3"), 136.0, 3, 238.0, -1.0, true);

	Template->PressKey(EKeys::One);
	if (!TestEqual(TEXT("1 reaches six options"), NodeOn(Rig), FString(SixOptions)) || !Rig.Paint(1920.f)) return false;
	ExpectState(*this, Rig, TEXT("options-6"), 218.0, 6, 320.0, -1.0, true);

	Template->PressKey(EKeys::One);
	if (!TestEqual(TEXT("1 reaches the log line"), NodeOn(Rig), FString(LastLine)) || !Rig.Paint(1920.f)) return false;
	ExpectState(*this, Rig, TEXT("log"), 300.0, 0, 0.0, 402.0, true);

	Template->Back->OnClicked.Broadcast();
	if (!TestEqual(TEXT("Back returns to six options"), NodeOn(Rig), FString(SixOptions)) || !Rig.Paint(1920.f)) return false;
	ExpectState(*this, Rig, TEXT("back"), 218.0, 6, 320.0, -1.0, true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowSideLogEntriesTest, "StoryFlow.Templates.SideLog.Entries",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowSideLogEntriesTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowSideLogTemplateTests;

	{
		FTemplateRig Rig;
		if (!Ready(*this, Rig)) return false;
		UStoryFlowTemplateWidget* Template = Rig.Template;
		Template->PressKey(EKeys::SpaceBar);
		Template->PressKey(EKeys::SpaceBar);
		Template->PressKey(EKeys::One);
		Template->PressKey(EKeys::One);
		if (!TestEqual(TEXT("the walk reaches the log line"), NodeOn(Rig), FString(LastLine)) || !Rig.Paint(1920.f)) return false;

		const TArray<FStoryFlowDialogueLogEntry> Log = Rig.W.Component->GetDialogueLog();
		TestEqual(TEXT("the log holds seven entries"), Log.Num(), 7);
		for (int32 Index = 0; Index < Log.Num(); ++Index)
		{
			const UStoryFlowLogEntryText* Entry = EntryAt(Rig, Index);
			if (!TestNotNull(FString::Printf(TEXT("Entry%d shows"), Index + 1), Entry)) continue;
			TestEqual(FString::Printf(TEXT("Entry%d shows its log entry"), Index + 1), Entry->GetShownText(), ShownFor(Log[Index]));
			const bool bReply = Log[Index].Kind == EStoryFlowDialogueLogEntryKind::Reply;
			const bool bNamed = !bReply && !Log[Index].Speaker.IsEmpty();
			TArray<FName> Expected;
			if (bReply) Expected = { TEXT("Reply") };
			else if (bNamed) Expected = { TEXT("Name"), TEXT("Gap"), TEXT("Text") };
			else Expected = { TEXT("Text") };
			TestEqual(FString::Printf(TEXT("Entry%d's runs"), Index + 1), FString::Join(Entry->GetRunStyles(), TEXT(" ")),
				FString::JoinBy(Expected, TEXT(" "), [](const FName& Name) { return Name.ToString(); }));
		}
		TestEqual(TEXT("a speaker's entry reads the name upper-cased, then the text"), EntryAt(Rig, 1) ? EntryAt(Rig, 1)->GetShownText() : FString(),
			FString(TEXT("MARAYou came back. I was starting to think you wouldn't.")));
		TestEqual(TEXT("a reply's entry reads the option as written"), EntryAt(Rig, 3) ? EntryAt(Rig, 3)->GetShownText() : FString(),
			FString(TEXT("Tell me what happened.")));
		ExpectAbsent(*this, Rig, TEXT("Entry8"), TEXT("with seven entries"));
		const UStoryFlowLogEntryText* Reply = EntryAt(Rig, 3);
		if (TestNotNull(TEXT("the reply's entry shows"), Reply))
		{
			TestEqual(TEXT("a reply skews 0.25"), Reply->ReplyStyle.Font.SkewAmount, 0.25f, 0.0001f);
			TestEqual(TEXT("a line does not skew"), Reply->TextStyle.Font.SkewAmount, 0.f, 0.0001f);
		}

		// Back trims the log, and the entries past it go
		Template->Back->OnClicked.Broadcast();
		if (!TestEqual(TEXT("Back returns to six options"), NodeOn(Rig), FString(SixOptions)) || !Rig.Paint(1920.f)) return false;
		TestEqual(TEXT("the log holds five entries"), Rig.W.Component->GetDialogueLog().Num(), 5);
		ExpectAbsent(*this, Rig, TEXT("Entry6"), TEXT("after Back"));
		ExpectRect(*this, Rig, TEXT("Entry5"), 1920.0, FStoryFlowWheelRect{ 1312.0, 279.0, 576.0, 27.0 }, TextSized);
	}

	{
		// Names upper-case by invariant rules whatever the game's culture (Side Log sheet 7.2): Turkish would dot the I
		FTemplateRig Rig;
		if (!Ready(*this, Rig)) return false;
		UStoryFlowLogEntryText* Entry = EntryAt(Rig, 0);
		if (!TestNotNull(TEXT("the narration's entry shows"), Entry)) return false;
		FInternationalization& I18N = FInternationalization::Get();
		const FString Language = I18N.GetCurrentLanguage()->GetName();
		const FString Locale = I18N.GetCurrentLocale()->GetName();
		// The culture goes back before the rig's locals go
		ON_SCOPE_EXIT
		{
			I18N.SetCurrentLanguage(Language);
			I18N.SetCurrentLocale(Locale);
		};
		if (!TestTrue(TEXT("the culture turns Turkish"), I18N.SetCurrentLanguageAndLocale(TEXT("tr-TR")))) return false;
		TestEqual(TEXT("the Turkish culture dots an upper-case i, so the case below means something"), FTextTransformer::ToUpper(TEXT("i")),
			FString(TEXT("\u0130")));
		FStoryFlowDialogueLogEntry Line;
		Line.Text = TEXT("Hello.");
		Line.Speaker = TEXT("Mira");
		Entry->SetEntry(Line);
		TestEqual(TEXT("under a Turkish culture Mira's name reads MIRA"), Entry->GetShownText(), FString(TEXT("MIRAHello.")));
		Line.Speaker = TEXT("\u00c9va \u00df");
		Entry->SetEntry(Line);
		TestEqual(TEXT("a name beyond ASCII upper-cases too, an e acute and a sharp s included"), Entry->GetShownText(),
			FString(TEXT("\u00c9VA SSHello.")));
	}

	// A line's blocks each take a line of their own, and an empty text takes none
	FTemplateRig Rig;
	if (!Ready(*this, Rig, TEXT("blocks"))) return false;
	const UStoryFlowLogEntryText* First = EntryAt(Rig, 0);
	if (TestNotNull(TEXT("the first entry shows"), First))
	{
		TestEqual(TEXT("a line with blocks shows each on its own line"), First->GetShownText(), FString(TEXT("A\nFirst block\nSecond block")));
		ExpectRect(*this, Rig, TEXT("Entry1"), 1920.0, FStoryFlowWheelRect{ 1312.0, 88.0, 576.0, 3.0 * LineHeight }, TextSized);
	}
	Rig.Template->PressKey(EKeys::SpaceBar);
	if (!Rig.Paint(1920.f)) return false;
	const UStoryFlowLogEntryText* Second = EntryAt(Rig, 1);
	if (TestNotNull(TEXT("the second entry shows"), Second))
	{
		TestEqual(TEXT("a line of blocks alone shows the blocks"), Second->GetShownText(), FString(TEXT("Only block")));
		ExpectRect(*this, Rig, TEXT("Entry2"), 1920.0, FStoryFlowWheelRect{ 1312.0, 88.0 + 3.0 * LineHeight + 14.0, 576.0, LineHeight }, TextSized);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowSideLogTextTest, "StoryFlow.Templates.SideLog.Text",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowSideLogTextTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowSideLogTemplateTests;

	FTemplateRig Rig;
	if (!Ready(*this, Rig)) return false;
	UStoryFlowLogEntryText* Entry = EntryAt(Rig, 0);
	if (!TestNotNull(TEXT("the narration's entry shows"), Entry)) return false;

	// Story text is shown as written: the entry never reads markup from it (Review Focus 4)
	const FString Markup = TEXT("<b>x</b> </> <img id=\"a\"/> &amp;");
	FStoryFlowDialogueLogEntry Line;
	Line.Speaker = TEXT("<b>Mara</b>");
	Line.Text = Markup;
	Entry->SetEntry(Line);
	TestEqual(TEXT("a line that looks like markup shows exactly as written"), Entry->GetShownText(), FString(TEXT("<B>MARA</B>")) + Markup);
	if (!TestTrue(TEXT("the markup line paints"), Rig.Paint(1920.f))) return false;
	ExpectRect(*this, Rig, TEXT("Entry1"), 1920.0, FStoryFlowWheelRect{ 1312.0, 88.0, 576.0, LineHeight }, TextSized);
	const TOptional<FStoryFlowWheelRect> Shown = Rig.RectOf(TEXT("Entry1"));

	FStoryFlowDialogueLogEntry Reply;
	Reply.Kind = EStoryFlowDialogueLogEntryKind::Reply;
	Reply.Text = Markup;
	Entry->SetEntry(Reply);
	TestEqual(TEXT("a reply that looks like markup shows exactly as written"), Entry->GetShownText(), Markup);
	Entry->SetNumbered(3, Markup);
	TestEqual(TEXT("a numbered option that looks like markup shows exactly as written"), Entry->GetShownText(), FString(TEXT("3. ")) + Markup);

	// Line breaks stay, whichever way the text writes them
	Line.Speaker.Reset();
	Line.Text = TEXT("a\nb\r\nc\rd");
	Entry->SetEntry(Line);
	TestEqual(TEXT("a line with breaks keeps them"), Entry->GetShownText(), FString(TEXT("a\nb\nc\nd")));
	if (!TestTrue(TEXT("the line with breaks paints"), Rig.Paint(1920.f))) return false;
	ExpectRect(*this, Rig, TEXT("Entry1"), 1920.0, FStoryFlowWheelRect{ 1312.0, 88.0, 576.0, 4.0 * LineHeight }, TextSized);

	// A long word wraps inside the column
	Line.Text = FString::ChrN(300, TEXT('W'));
	Entry->SetEntry(Line);
	if (!TestTrue(TEXT("a 300-character word paints"), Rig.Paint(1920.f))) return false;
	const TOptional<FStoryFlowWheelRect> Long = Rig.RectOf(TEXT("Entry1"));
	if (TestTrue(TEXT("the long word's entry shows"), Long.IsSet()))
	{
		TestEqual(TEXT("it keeps the column's width"), Long->W, 576.0, TextSized);
		TestTrue(TEXT("and wraps onto more lines"), Long->H > 2.0 * LineHeight);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowSideLogScrollTest, "StoryFlow.Templates.SideLog.Scroll",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowSideLogScrollTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowSideLogTemplateTests;

	FTemplateRig Rig;
	if (!Ready(*this, Rig, TEXT("revisit"))) return false;
	UStoryFlowTemplateWidget* Template = Rig.Template;
	UScrollBox* Scroll = ScrollOf(Rig);
	if (!TestNotNull(TEXT("LogScroll is a scroll box"), Scroll)) return false;
	TestEqual(TEXT("node A offers Again first"), Template->GetShownState().Options.Num() > 0 ? Template->GetShownState().Options[0].Text : FString(),
		FString(TEXT("Again")));

	// A log too short to scroll leaves the wheel over it to the highlight
	TestEqual(TEXT("a short log cannot scroll"), Scroll->GetScrollOffsetOfEnd(), 0.f, 0.5f);
	TestTrue(TEXT("the wheel over a short log is the template's"), Rig.WheelOver(TEXT("LogScroll"), -1.f).IsEventHandled());
	TestEqual(TEXT("and moves the highlight down to option 1"), Template->GetHighlight(), 0);
	Rig.WheelOver(TEXT("LogScroll"), 1.f);

	for (int32 Time = 0; Time < 30; ++Time)
	{
		Template->FinishReveal();
		Template->PressKey(EKeys::One);
	}
	if (!TestEqual(TEXT("Again chosen 30 times logs 61 entries"), Rig.W.Component->GetDialogueLog().Num(), 61)) return false;
	Template->FinishReveal();
	if (!TestTrue(TEXT("the long log paints"), Rig.Paint(1920.f))) return false;

	// The view jumps to its end, so the newest entry and the options under it show
	const float End = Scroll->GetScrollOffsetOfEnd();
	TestTrue(FString::Printf(TEXT("the log can scroll, to %.1f du"), End), End > 1000.f);
	TestEqual(TEXT("the view is at its end"), Scroll->GetScrollOffset(), End, 0.5f);
	const TOptional<FStoryFlowWheelRect> Newest = Rig.RectOf(TEXT("Entry61"));
	const TOptional<FStoryFlowWheelRect> Options = Rig.RectOf(TEXT("Options"));
	if (TestTrue(TEXT("the newest entry and the options show"), Newest.IsSet() && Options.IsSet()))
	{
		TestTrue(FString::Printf(TEXT("the newest entry, at y %.1f, lies inside the Panel below the header"), Newest->Y), Newest->Y >= 56.0 && Newest->Y + Newest->H <= 1080.0);
		TestEqual(TEXT("the options end the column, 32 du above the frame's bottom"), Options->Y + Options->H, 1080.0 - 32.0, Exact);
	}
	// The bar takes its 6 du from the column while it shows (E15)
	const TOptional<FStoryFlowWheelRect> Log = Rig.RectOf(TEXT("Log"));
	if (TestTrue(TEXT("the Log shows"), Log.IsSet()))
	{
		TestEqual(TEXT("the Log keeps its x"), Log->X, 1312.0, Exact);
		TestEqual(TEXT("and is 570 du wide while the bar shows"), Log->W, 570.0, Exact);
	}
	TestEqual(TEXT("the highlight starts unset on the newest line"), Template->GetHighlight(), -1);

	// UP8: while the log can scroll, the wheel over it only scrolls it, at its ends too
	Scroll->SetScrollOffset(End * 0.5f);
	if (!Rig.Paint(1920.f)) return false;
	TestTrue(TEXT("the wheel over the log mid-way is handled"), Rig.WheelOver(TEXT("LogScroll"), -1.f).IsEventHandled());
	if (!Rig.Paint(1920.f)) return false;
	const float Notch = Scroll->GetScrollOffset() - End * 0.5f;
	AddInfo(FString::Printf(TEXT("one wheel notch scrolls the log %.2f du"), Notch));
	TestEqual(TEXT("one notch down scrolls the log three lines"), static_cast<double>(Notch), NotchDu, 0.5);
	TestEqual(TEXT("and leaves the highlight alone"), Template->GetHighlight(), -1);

	Scroll->SetScrollOffset(End);
	if (!Rig.Paint(1920.f)) return false;
	TestTrue(TEXT("the wheel down over the log at its end is handled"), Rig.WheelOver(TEXT("LogScroll"), -1.f).IsEventHandled());
	TestEqual(TEXT("and leaves the highlight alone"), Template->GetHighlight(), -1);
	TestEqual(TEXT("and the log at its end"), Scroll->GetScrollOffset(), End, 0.5f);

	Scroll->SetScrollOffset(0.f);
	if (!Rig.Paint(1920.f)) return false;
	TestTrue(TEXT("the wheel up over the log at its top is handled"), Rig.WheelOver(TEXT("LogScroll"), 1.f).IsEventHandled());
	TestEqual(TEXT("and leaves the highlight alone"), Template->GetHighlight(), -1);
	TestEqual(TEXT("and the log at its top"), Scroll->GetScrollOffset(), 0.f, 0.5f);

	// Over the header strip and outside the Panel the wheel moves the highlight
	TestTrue(TEXT("the wheel over Leave is the template's"), Rig.WheelOver(TEXT("Leave"), -1.f).IsEventHandled());
	TestEqual(TEXT("and moves the highlight down to option 1"), Template->GetHighlight(), 0);
	TestTrue(TEXT("the wheel outside the Panel is the template's"), Rig.WheelOver(TEXT("Frame"), -1.f).IsEventHandled());
	TestEqual(TEXT("and moves the highlight down to option 2"), Template->GetHighlight(), 1);

	// A highlighted row scrolls into view
	if (!Rig.Paint(1920.f)) return false;
	const TOptional<FStoryFlowWheelRect> Row = Rig.RectOf(TEXT("Option2"));
	if (TestTrue(TEXT("the highlighted row shows"), Row.IsSet()))
	{
		TestTrue(FString::Printf(TEXT("the highlighted row, at y %.1f, scrolled into the log's view"), Row->Y), Row->Y >= 56.0 && Row->Y + Row->H <= 1080.0);
	}
	TestTrue(TEXT("the template settles"), Template->IsSettled());

	// The next change jumps back to the end
	Scroll->SetScrollOffset(0.f);
	Template->FinishReveal();
	Template->PressKey(EKeys::One);
	TestFalse(TEXT("a change waits for the next layout to scroll"), Template->IsSettled());
	Template->FinishReveal();
	TestTrue(TEXT("FinishReveal settles it"), Template->IsSettled());
	if (!Rig.Paint(1920.f)) return false;
	TestEqual(TEXT("the next change jumps back to the end"), Scroll->GetScrollOffset(), Scroll->GetScrollOffsetOfEnd(), 0.5f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowSideLogStageTest, "StoryFlow.Templates.SideLog.Stage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowSideLogStageTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowSideLogTemplateTests;

	FTemplateRig Rig;
	if (!ReadyAtThreeOptions(*this, Rig)) return false;
	for (const double Width : { 1440.0, 2520.0, 1920.0 })
	{
		if (!TestTrue(FString::Printf(TEXT("the template paints at %.0f du"), Width), Rig.Paint(static_cast<float>(Width)))) return false;
		ExpectRect(*this, Rig, TEXT("Panel"), Width, FStoryFlowWheelRect{ Width - 640.0, 0.0, 640.0, 1080.0 }, Exact);
		ExpectRect(*this, Rig, TEXT("Log"), Width, FStoryFlowWheelRect{ Width - 608.0, 88.0, 576.0, 136.0 }, TextSized);
		ExpectRect(*this, Rig, TEXT("Options"), Width, FStoryFlowWheelRect{ Width - 608.0, 238.0, 576.0, 120.0 }, Exact);
		ExpectRect(*this, Rig, TEXT("Back"), Width, FStoryFlowWheelRect{ Width - 616.0, 24.0, 32.0, 32.0 }, Exact);
		ExpectRect(*this, Rig, TEXT("Leave"), Width, FStoryFlowWheelRect{ Width - 56.0, 24.0, 32.0, 32.0 }, Exact);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowSideLogKeysTest, "StoryFlow.Templates.SideLog.Keys",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowSideLogKeysTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowSideLogTemplateTests;

	FTemplateRig Rig;
	if (!ReadyAtThreeOptions(*this, Rig)) return false;
	UStoryFlowTemplateWidget* Template = Rig.Template;
	const int32 Logged = Rig.W.Component->GetDialogueLog().Num();

	// Keys reach only the options shown (Review Focus 3)
	for (const FKey& Key : { EKeys::Four, EKeys::Seven })
	{
		TestTrue(FString::Printf(TEXT("%s is the template's key"), *Key.ToString()), Template->PressKey(Key));
		TestEqual(FString::Printf(TEXT("%s on three options chooses nothing"), *Key.ToString()), NodeOn(Rig), FString(ThreeOptions));
		TestEqual(TEXT("and logs no reply"), Rig.W.Component->GetDialogueLog().Num(), Logged);
		TestEqual(TEXT("and highlights nothing"), Template->GetHighlight(), -1);
	}
	ExpectAbsent(*this, Rig, TEXT("Option4"), TEXT("on three options"));

	Template->PressKey(EKeys::Two);
	TestEqual(TEXT("2 chooses option 2"), LastReply(Rig), FString(TEXT("I brought what you asked for.")));
	TestEqual(TEXT("which leads to six options"), NodeOn(Rig), FString(SixOptions));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowSideLogContinueTest, "StoryFlow.Templates.SideLog.Continue",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowSideLogContinueTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowSideLogTemplateTests;

	FTemplateRig Rig;
	if (!Ready(*this, Rig)) return false;
	UWidget* Continue = Rig.Template->FindPart(TEXT("Continue"));
	if (!TestNotNull(TEXT("Continue is a part"), Continue)) return false;
	TestTrue(TEXT("a line that can advance shows Continue, which takes no hits"), IsVisibility(Continue, ESlateVisibility::HitTestInvisible));

	// A click on Continue falls through to the template and advances (E11)
	Rig.Template->FinishReveal();
	TestTrue(TEXT("a click on Continue is the template's"), Rig.PressAt(TEXT("Continue"), FVector2D(16.0, 16.0)).IsEventHandled());
	Rig.ReleaseAt(TEXT("Continue"), FVector2D(16.0, 16.0));
	TestEqual(TEXT("and advances the line"), NodeOn(Rig), FString(Speaker));

	// A line waiting for audio that does not play shows it once the tick notices
	ShowWaitingForAudio(Rig);
	if (!Rig.Paint(1920.f)) return false;
	TestTrue(TEXT("a line waiting for audio that does not play shows Continue"), IsVisibility(Continue, ESlateVisibility::HitTestInvisible));

	FStoryFlowDialogueState Stuck = Rig.W.Component->GetCurrentDialogue();
	Stuck.bCanAdvance = false;
	Rig.Show(Stuck);
	if (!Rig.Paint(1920.f)) return false;
	TestTrue(TEXT("a line that can't advance collapses Continue"), IsVisibility(Continue, ESlateVisibility::Collapsed));
	ExpectAbsent(*this, Rig, TEXT("Continue"), TEXT("on a line that can't advance"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowSideLogFillTest, "StoryFlow.Templates.SideLog.Fill",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowSideLogFillTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowSideLogTemplateTests;

	FTemplateRig Rig;
	if (!ReadyAtThreeOptions(*this, Rig)) return false;
	TArray<FColor> Pixels;
	if (!TestTrue(TEXT("the options line draws at 1920x1080"), Rig.Draw(FIntPoint(1920, 1080), 1.f, &Pixels))) return false;

	// Over black the Panel's #080a0ed9 reads (7, 9, 12), as the editor's options-3 capture does at these points, and an
	// unlit row draws no fill of its own; the frame outside the Panel stays clear
	ExpectPixel(*this, Pixels, 1920, 1900, 1000, FColor(7, 9, 12), TEXT("the Panel"));
	ExpectPixel(*this, Pixels, 1920, 1290, 40, FColor(7, 9, 12), TEXT("the Panel's header"));
	ExpectPixel(*this, Pixels, 1920, 1884, 258, FColor(7, 9, 12), TEXT("Option1's right padding, unlit"));
	ExpectPixel(*this, Pixels, 1920, 1270, 500, FColor(0, 0, 0), TEXT("the frame left of the Panel"));

	// The highlighted row wears the hover fill #ffffff0f over the Panel: (21, 23, 26), as the sheet's section 3 reads it
	Rig.Template->PressKey(EKeys::Down);
	if (!TestEqual(TEXT("Down highlights option 1"), Rig.Template->GetHighlight(), 0)) return false;
	if (!TestTrue(TEXT("the highlighted row draws"), Rig.Draw(FIntPoint(1920, 1080), 1.f, &Pixels))) return false;
	ExpectPixel(*this, Pixels, 1920, 1884, 258, FColor(21, 23, 26), TEXT("Option1's right padding, highlighted"));
	ExpectPixel(*this, Pixels, 1920, 1884, 298, FColor(7, 9, 12), TEXT("Option2's right padding, unlit"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowSideLogColoursTest, "StoryFlow.Templates.SideLog.Colours",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowSideLogColoursTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowSideLogTemplateTests;

	FTemplateRig Rig;
	if (!ReadyAtThreeOptions(*this, Rig)) return false;
	const UStoryFlowLogEntryText* Entry = EntryAt(Rig, 0);
	const UStoryFlowSideLogOptionRow* Row = Cast<UStoryFlowSideLogOptionRow>(Rig.Template->FindPart(TEXT("Option1")));
	if (!TestNotNull(TEXT("the first entry shows"), Entry) || !TestTrue(TEXT("Option1 is a Side Log row with its Text"), Row && Row->Text)) return false;

	// The WBP sets every colour the sheet gives (section 3); the classes' own are white, so none comes from C++
	const auto Srgb = [](const uint32 Hex)
	{
		return FLinearColor::FromSRGBColor(FColor(static_cast<uint8>(Hex >> 24), static_cast<uint8>(Hex >> 16), static_cast<uint8>(Hex >> 8),
			static_cast<uint8>(Hex)));
	};
	const UStoryFlowLogEntryText* BareEntry = GetDefault<UStoryFlowLogEntryText>();
	const UStoryFlowTemplateOptionRow* BareRow = GetDefault<UStoryFlowTemplateOptionRow>();
	struct FCase { const TCHAR* Name; FLinearColor Got; FLinearColor Want; FLinearColor Default; };
	const FCase Cases[] = {
		{ TEXT("an entry's name"), Entry->NameStyle.ColorAndOpacity.GetSpecifiedColor(), Srgb(0xe2b04aff), BareEntry->NameStyle.ColorAndOpacity.GetSpecifiedColor() },
		{ TEXT("an entry's text"), Entry->TextStyle.ColorAndOpacity.GetSpecifiedColor(), Srgb(0xe6e9eeff), BareEntry->TextStyle.ColorAndOpacity.GetSpecifiedColor() },
		{ TEXT("an entry's reply"), Entry->ReplyStyle.ColorAndOpacity.GetSpecifiedColor(), Srgb(0x9aa4b1ff), BareEntry->ReplyStyle.ColorAndOpacity.GetSpecifiedColor() },
		{ TEXT("a row's number"), Row->Text->NumberStyle.ColorAndOpacity.GetSpecifiedColor(), Srgb(0xe2b04aff), BareEntry->NumberStyle.ColorAndOpacity.GetSpecifiedColor() },
		{ TEXT("a row's text"), Row->Text->TextStyle.ColorAndOpacity.GetSpecifiedColor(), Srgb(0xe2b04aff), BareEntry->TextStyle.ColorAndOpacity.GetSpecifiedColor() },
		{ TEXT("a row's normal fill"), Row->NormalFill, Srgb(0x00000000), BareRow->NormalFill },
		{ TEXT("a row's highlight fill"), Row->HighlightFill, Srgb(0xffffff0f), BareRow->HighlightFill },
		{ TEXT("a row's pressed fill, the hover's"), Row->PressedFill, Srgb(0xffffff0f), BareRow->PressedFill },
		{ TEXT("a row's disabled fill"), Row->DisabledFill, Srgb(0x00000000), BareRow->DisabledFill } };
	for (const FCase& Case : Cases)
	{
		TestTrue(FString::Printf(TEXT("%s is the sheet's %s, not %s"), Case.Name, *Case.Want.ToString(), *Case.Got.ToString()), Case.Got.Equals(Case.Want, 0.0005f));
		TestTrue(FString::Printf(TEXT("the class's own %s is white, %s"), Case.Name, *Case.Default.ToString()), Case.Default.Equals(FLinearColor::White));
	}
	TestEqual(TEXT("an entry's gap after a name"), Entry->NameGap, 11.33f, 0.005f);
	TestTrue(TEXT("an entry's name is Rubik Bold"), Entry->NameStyle.Font.FontObject && Entry->NameStyle.Font.FontObject->GetName() == TEXT("Rubik_Bold"));
	TestTrue(TEXT("an entry's text is Rubik Regular"), Entry->TextStyle.Font.FontObject && Entry->TextStyle.Font.FontObject->GetName() == TEXT("Rubik_Regular"));
	TestEqual(TEXT("at 17 pt"), Entry->TextStyle.Font.Size, 17.f, 0.001f);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
