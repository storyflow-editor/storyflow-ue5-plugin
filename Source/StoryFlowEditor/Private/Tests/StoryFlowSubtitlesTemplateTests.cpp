// Copyright 2026 StoryFlow. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "StoryFlowTemplateTestKit.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/StoryFlowComponent.h"
#include "Components/TextBlock.h"
#include "InputCoreTypes.h"
#include "UI/Templates/StoryFlowSubtitlesWidget.h"

/**
 * The Subtitles template's Widget Blueprint, WBP_Dialogue_Subtitles, bound to a real component on the fixture's parity
 * story and painted at 1920 du: its parts where the Subtitles build sheet's section 5 measures them at each parity
 * state, ShowReplies by ruling R37, story text that looks like markup or runs long, and option counts. Its assets are
 * checked by StoryFlow.Templates.Subtitles.Assets, with the other templates' assets.
 */
namespace StoryFlowSubtitlesTemplateTests
{
	using namespace StoryFlowTemplateTests;

	const TCHAR* const SubtitlesClassPath = TEXT("/StoryFlowPlugin/Templates/WBP_Dialogue_Subtitles.WBP_Dialogue_Subtitles_C");

	/** The sheet's tolerance: 2 du, or 4 for the parts whose size follows a text */
	constexpr double Exact = 2.0;
	constexpr double TextSized = 4.0;

	/** A rig on the parity story with WBP_Dialogue_Subtitles, started and painted at 1920 du. */
	bool Ready(FAutomationTestBase& Test, FTemplateRig& Rig)
	{
		if (!CanPaint(Test)) return false;
		UClass* Class = LoadClass<UStoryFlowSubtitlesWidget>(nullptr, SubtitlesClassPath);
		if (!Test.TestNotNull(TEXT("WBP_Dialogue_Subtitles loads as a Subtitles template"), Class)) return false;
		if (!Rig.Init(Test, TEXT("parity"), Class)) return false;
		Rig.Start();
		return Test.TestNotNull(TEXT("starting a dialogue makes the Subtitles template"), Cast<UStoryFlowSubtitlesWidget>(Rig.Template))
			&& Test.TestTrue(TEXT("the template paints"), Rig.Paint(1920.f));
	}

	FString TextOf(const FTemplateRig& Rig, const TCHAR* Part)
	{
		const UTextBlock* Text = Cast<UTextBlock>(Rig.Template->FindPart(Part));
		return Text ? Text->GetText().ToString() : FString(TEXT("<no such text>"));
	}

	UButton* ShowRepliesOf(const FTemplateRig& Rig)
	{
		return Cast<UButton>(Rig.Template->FindPart(TEXT("ShowReplies")));
	}

	/**
	 * Expects the parts where the sheet's section 5 measures them at 1920 du: the Line always, Rows option rows 5 apart
	 * with the last at y 865 and Options around them, ShowReplies and Back as asked, Leave always. A part not shown is
	 * absent.
	 */
	void ExpectState(FAutomationTestBase& Test, const FTemplateRig& Rig, const FString& State, const int32 Rows, const bool bShowReplies, const bool bBack)
	{
		Test.AddInfo(FString::Printf(TEXT("At the %s state:"), *State));
		ExpectRect(Test, Rig, TEXT("Line"), 1920.0, FStoryFlowWheelRect{ 510.0, 971.0, 900.0, 47.0 }, TextSized);
		if (Rows > 0)
		{
			const double Top = 905.0 - (Rows * 40.0 + (Rows - 1) * 5.0);
			ExpectRect(Test, Rig, TEXT("Options"), 1920.0, FStoryFlowWheelRect{ 680.0, Top, 560.0, 905.0 - Top }, Exact);
			for (int32 Index = 0; Index < Rows; ++Index)
			{
				const FString Name = FString::Printf(TEXT("Option%d"), Index + 1);
				ExpectRect(Test, Rig, *Name, 1920.0, FStoryFlowWheelRect{ 680.0, Top + Index * 45.0, 560.0, 40.0 }, Exact);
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
		if (bShowReplies) ExpectRect(Test, Rig, TEXT("ShowReplies"), 1920.0, FStoryFlowWheelRect{ 1630.0, 1037.0, 110.0, 22.0 }, TextSized);
		else ExpectAbsent(Test, Rig, TEXT("ShowReplies"), State);
		ExpectRect(Test, Rig, TEXT("Leave"), 1920.0, FStoryFlowWheelRect{ 1764.0, 1037.0, 92.0, 22.0 }, TextSized);
		if (bBack) ExpectRect(Test, Rig, TEXT("Back"), 1920.0, FStoryFlowWheelRect{ 1864.0, 1032.0, 32.0, 32.0 }, Exact);
		else ExpectAbsent(Test, Rig, TEXT("Back"), State);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowSubtitlesRectsTest, "StoryFlow.Templates.Subtitles.Rects",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowSubtitlesRectsTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowSubtitlesTemplateTests;

	FTemplateRig Rig;
	if (!Ready(*this, Rig)) return false;
	UStoryFlowTemplateWidget* Template = Rig.Template;
	// The parity walk: advance, advance, choose 1, choose 1, Back
	ExpectState(*this, Rig, TEXT("narration"), 0, true, false);

	Template->PressKey(EKeys::SpaceBar);
	if (!TestEqual(TEXT("Space reaches the speaker's line"), NodeOn(Rig), FString(Speaker)) || !Rig.Paint(1920.f)) return false;
	ExpectState(*this, Rig, TEXT("speaker"), 0, true, true);

	Template->PressKey(EKeys::SpaceBar);
	if (!TestEqual(TEXT("Space reaches three options"), NodeOn(Rig), FString(ThreeOptions)) || !Rig.Paint(1920.f)) return false;
	ExpectState(*this, Rig, TEXT("options-3"), 3, false, true);

	Template->PressKey(EKeys::One);
	if (!TestEqual(TEXT("1 reaches six options"), NodeOn(Rig), FString(SixOptions)) || !Rig.Paint(1920.f)) return false;
	ExpectState(*this, Rig, TEXT("options-6"), 6, false, true);

	Template->PressKey(EKeys::One);
	if (!TestEqual(TEXT("1 reaches the log line"), NodeOn(Rig), FString(LastLine)) || !Rig.Paint(1920.f)) return false;
	ExpectState(*this, Rig, TEXT("log"), 0, true, true);

	Template->Back->OnClicked.Broadcast();
	if (!TestEqual(TEXT("Back returns to six options"), NodeOn(Rig), FString(SixOptions)) || !Rig.Paint(1920.f)) return false;
	ExpectState(*this, Rig, TEXT("back"), 6, false, true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowSubtitlesShowRepliesTest, "StoryFlow.Templates.Subtitles.ShowReplies",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowSubtitlesShowRepliesTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowSubtitlesTemplateTests;

	FTemplateRig Rig;
	if (!Ready(*this, Rig)) return false;
	UStoryFlowTemplateWidget* Template = Rig.Template;
	UButton* ShowReplies = ShowRepliesOf(Rig);
	if (!TestNotNull(TEXT("ShowReplies is a button"), ShowReplies)) return false;

	TestTrue(TEXT("a line that can advance shows ShowReplies"), IsVisibility(ShowReplies, ESlateVisibility::Visible));
	TestEqual(TEXT("reading Skip line"), TextOf(Rig, TEXT("ShowRepliesLabel")), FString(TEXT("Skip line")));
	ShowReplies->OnClicked.Broadcast();
	TestEqual(TEXT("its click advances the line"), NodeOn(Rig), FString(Speaker));

	Template->PressKey(EKeys::SpaceBar);
	if (!TestEqual(TEXT("Space reaches three options"), NodeOn(Rig), FString(ThreeOptions))) return false;
	TestFalse(TEXT("the options fade in"), Template->IsSettled());
	TestTrue(TEXT("ShowReplies shows while they fade in"), IsVisibility(ShowReplies, ESlateVisibility::Visible));
	TestEqual(TEXT("reading Show replies"), TextOf(Rig, TEXT("ShowRepliesLabel")), FString(TEXT("Show replies")));
	ShowReplies->OnClicked.Broadcast();
	TestTrue(TEXT("its click finishes the fade"), Template->IsSettled());
	TestEqual(TEXT("and chooses nothing"), NodeOn(Rig), FString(ThreeOptions));
	TestTrue(TEXT("ShowReplies hides once the options show, keeping its place"), IsVisibility(ShowReplies, ESlateVisibility::Hidden));

	Template->PressKey(EKeys::One);
	if (!TestEqual(TEXT("1 reaches six options"), NodeOn(Rig), FString(SixOptions))) return false;
	TestEqual(TEXT("ShowReplies reads Show replies again while the next options fade in"), TextOf(Rig, TEXT("ShowRepliesLabel")), FString(TEXT("Show replies")));
	Template->StepFades(1.f);
	TestTrue(TEXT("the fades run to their end"), Template->IsSettled());
	// The tick notices the options showing; painting ticks the template
	if (!TestTrue(TEXT("the template paints"), Rig.Paint(1920.f))) return false;
	TestTrue(TEXT("ShowReplies hides once the options show by themselves"), IsVisibility(ShowReplies, ESlateVisibility::Hidden));
	ExpectAbsent(*this, Rig, TEXT("ShowReplies"), TEXT("once the options show"));

	Template->PressKey(EKeys::One);
	if (!TestEqual(TEXT("1 reaches the log line"), NodeOn(Rig), FString(LastLine))) return false;
	TestTrue(TEXT("a line without options shows ShowReplies"), IsVisibility(ShowReplies, ESlateVisibility::Visible));
	TestEqual(TEXT("reading Skip line again"), TextOf(Rig, TEXT("ShowRepliesLabel")), FString(TEXT("Skip line")));

	// A line set to advance when its audio ends, which the player may not skip, advances once no audio plays
	ShowWaitingForAudio(Rig);
	TestTrue(TEXT("a line waiting for audio that does not play shows ShowReplies"), IsVisibility(ShowReplies, ESlateVisibility::Visible));
	TestEqual(TEXT("reading Skip line"), TextOf(Rig, TEXT("ShowRepliesLabel")), FString(TEXT("Skip line")));

	FStoryFlowDialogueState Stuck = Rig.W.Component->GetCurrentDialogue();
	Stuck.bCanAdvance = false;
	Rig.Show(Stuck);
	TestTrue(TEXT("a line that can't advance hides ShowReplies"), IsVisibility(ShowReplies, ESlateVisibility::Hidden));
	Rig.Show(Rig.W.Component->GetCurrentDialogue());
	ShowReplies->OnClicked.Broadcast();
	TestFalse(TEXT("ShowReplies' click advances the last line to the end"), Rig.W.Component->IsDialogueActive());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowSubtitlesTextTest, "StoryFlow.Templates.Subtitles.Text",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowSubtitlesTextTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowSubtitlesTemplateTests;

	FTemplateRig Rig;
	if (!Ready(*this, Rig)) return false;
	TestEqual(TEXT("narration shows its text alone"), TextOf(Rig, TEXT("LineText")), FString(TEXT("The rain had not stopped since morning.")));

	FStoryFlowDialogueState State = Rig.W.Component->GetCurrentDialogue();
	const FString Markup = TEXT("<b>x</b> {y} <img id=\"a\"/> </> &lt;");
	State.Text = Markup;
	Rig.Show(State);
	TestEqual(TEXT("text that looks like markup shows exactly as written"), TextOf(Rig, TEXT("LineText")), Markup);

	State.Text = TEXT("a\nb  \t c\r\n\n d");
	Rig.Show(State);
	TestEqual(TEXT("breaks and runs of spaces collapse to one space"), TextOf(Rig, TEXT("LineText")), FString(TEXT("a b c d")));

	State.Text = FString::ChrN(300, TEXT('W'));
	Rig.Show(State);
	if (!TestTrue(TEXT("a 300-character word paints"), Rig.Paint(1920.f))) return false;
	const TOptional<FStoryFlowWheelRect> Line = Rig.RectOf(TEXT("Line"));
	const TOptional<FStoryFlowWheelRect> Text = Rig.RectOf(TEXT("LineText"));
	if (TestTrue(TEXT("the Line and its text show"), Line.IsSet() && Text.IsSet()))
	{
		TestEqual(TEXT("the Line keeps its x"), Line->X, 510.0, TextSized);
		TestEqual(TEXT("and its 900 du"), Line->W, 900.0, TextSized);
		TestTrue(TEXT("the word wraps onto more lines"), Line->H > 47.0 + 20.0);
		TestTrue(TEXT("inside the Line's padding"), Text->X >= 520.0 - 0.5 && Text->X + Text->W <= 1400.0 + 0.5);
		TestEqual(TEXT("the Line keeps its bottom"), Line->Y + Line->H, 1018.0, TextSized);
	}

	Rig.Template->PressKey(EKeys::SpaceBar);
	TestEqual(TEXT("a speaker's line shows as Speaker: text"), TextOf(Rig, TEXT("LineText")),
		FString(TEXT("Mara: You came back. I was starting to think you wouldn't.")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowSubtitlesCountsTest, "StoryFlow.Templates.Subtitles.Counts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowSubtitlesCountsTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowSubtitlesTemplateTests;

	FTemplateRig Rig;
	if (!Ready(*this, Rig)) return false;
	Rig.Template->PressKey(EKeys::SpaceBar);
	Rig.Template->PressKey(EKeys::SpaceBar);
	if (!TestEqual(TEXT("Space twice reaches three options"), NodeOn(Rig), FString(ThreeOptions))) return false;
	Rig.Template->FinishReveal();

	for (const int32 Count : { 1, 10, 1 })
	{
		Rig.Show(WithOptions(Rig, Count));
		if (!TestTrue(FString::Printf(TEXT("%d options paint"), Count), Rig.Paint(1920.f))) return false;
		const double Top = 905.0 - (Count * 40.0 + (Count - 1) * 5.0);
		ExpectRect(*this, Rig, TEXT("Options"), 1920.0, FStoryFlowWheelRect{ 680.0, Top, 560.0, 905.0 - Top }, Exact);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const FString Name = FString::Printf(TEXT("Option%d"), Index + 1);
			ExpectRect(*this, Rig, *Name, 1920.0, FStoryFlowWheelRect{ 680.0, Top + Index * 45.0, 560.0, 40.0 }, Exact);
			const UStoryFlowTemplateOptionRow* Row = Cast<UStoryFlowTemplateOptionRow>(Rig.Template->FindPart(*Name));
			if (TestTrue(Name + TEXT(" has a label"), Row && Row->Label))
			{
				TestEqual(Name + TEXT(" reads its option"), Row->Label->GetText().ToString(), FString::Printf(TEXT("Option %d"), Index + 1));
			}
		}
		for (int32 Index = Count; Index < 11; ++Index)
		{
			ExpectAbsent(*this, Rig, *FString::Printf(TEXT("Option%d"), Index + 1), FString::Printf(TEXT("with %d options"), Count));
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowSubtitlesFillTest, "StoryFlow.Templates.Subtitles.Fill",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowSubtitlesFillTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowSubtitlesTemplateTests;

	FTemplateRig Rig;
	if (!Ready(*this, Rig)) return false;
	Rig.Template->PressKey(EKeys::SpaceBar);
	Rig.Template->PressKey(EKeys::SpaceBar);
	if (!TestEqual(TEXT("Space twice reaches three options"), NodeOn(Rig), FString(ThreeOptions)) || !Rig.Paint(1920.f)) return false;
	TArray<FColor> Pixels;
	if (!TestTrue(TEXT("the options line draws at 1920x1080"), Rig.Draw(FIntPoint(1920, 1080), 1.f, &Pixels))) return false;

	// An unlit row over black reads as the editor's #8291a2 at 0.4 does, (52, 58, 65), in its right padding
	for (const TCHAR* Part : { TEXT("Option1"), TEXT("Option2"), TEXT("Option3") })
	{
		const TOptional<FStoryFlowWheelRect> Rect = Rig.RectOf(Part);
		if (!TestTrue(FString::Printf(TEXT("%s shows"), Part), Rect.IsSet())) continue;
		const FColor Pixel = Pixels[FMath::RoundToInt32(Rect->Y + Rect->H * 0.5) * 1920 + FMath::RoundToInt32(Rect->X + Rect->W - 4.0)];
		TestTrue(FString::Printf(TEXT("%s's fill reads (52, 58, 65), not (%d, %d, %d)"), Part, Pixel.R, Pixel.G, Pixel.B),
			FMath::Abs(Pixel.R - 52) <= 2 && FMath::Abs(Pixel.G - 58) <= 2 && FMath::Abs(Pixel.B - 65) <= 2);
	}

	// A pressed row looks as the hovered one, the template's pressed colours being its hover's: #8291a2a6 and #fcfdfe
	UStoryFlowTemplateOptionRow* Row = Cast<UStoryFlowTemplateOptionRow>(Rig.Template->FindPart(TEXT("Option1")));
	if (!TestTrue(TEXT("Option1 is a row with its Fill and Label"), Row && Row->Fill && Row->Label)) return false;
	const FLinearColor HoverFill = FLinearColor::FromSRGBColor(FColor(0x82, 0x91, 0xa2, 0xa6));
	const FLinearColor HoverText = FLinearColor::FromSRGBColor(FColor(0xfc, 0xfd, 0xfe, 0xff));
	Rig.PointerEnter(TEXT("Option1"));
	TestTrue(TEXT("a press on the row is its button's"), Rig.PressAt(TEXT("Option1"), FVector2D(12.0, 6.0)).IsEventHandled());
	TestTrue(FString::Printf(TEXT("the pressed row wears the hover fill, not %s"), *Row->Fill->GetBrushColor().ToString()),
		Row->Fill->GetBrushColor().Equals(HoverFill, 0.0005f));
	TestTrue(TEXT("and the hover text"), Row->Label->GetColorAndOpacity().GetSpecifiedColor().Equals(HoverText, 0.0005f));
	Rig.ReleaseAt(TEXT("Option1"), FVector2D(12.0, 6.0));
	TestTrue(TEXT("released, the row still wears the hover fill"), Row->Fill->GetBrushColor().Equals(HoverFill, 0.0005f));
	TestEqual(TEXT("and the release chose nothing"), NodeOn(Rig), FString(ThreeOptions));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
