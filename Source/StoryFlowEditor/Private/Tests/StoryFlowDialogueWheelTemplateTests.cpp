// Copyright 2026 StoryFlow. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "StoryFlowTemplateTestKit.h"
#include "Components/Button.h"
#include "Components/StoryFlowComponent.h"
#include "Components/TextBlock.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "InputCoreTypes.h"
#include "Rendering/SlateRenderer.h"
#include "UI/Templates/StoryFlowDialogueWheelWidget.h"
#include "UI/Templates/StoryFlowWheel.h"

/**
 * The Dialogue Wheel template's Widget Blueprint, WBP_Dialogue_Wheel, bound to a real component on the fixture's parity
 * story and painted at 1920 du: its parts where the Wheel build sheet's section 6 measures them at each parity state,
 * 32 du lower as the sheet's changes of 2026-12-07 move them, the wheel's hit testing, pointer and mesh (section 4),
 * the list past six options (section 4.8), the stage at other widths, the normal fill by pixel (ruling UP13), the
 * text outline and the room it takes. Its assets are checked by StoryFlow.Templates.DialogueWheel.Assets, with the
 * other templates' assets.
 */
namespace StoryFlowDialogueWheelTemplateTests
{
	using namespace StoryFlowTemplateTests;

	const TCHAR* const WheelClassPath = TEXT("/StoryFlowPlugin/Templates/WBP_Dialogue_Wheel.WBP_Dialogue_Wheel_C");

	/** The sheet's tolerance: 2 du, or 4 for the parts whose size follows a text */
	constexpr double Exact = 2.0;
	constexpr double TextSized = 4.0;

	/** The text outline the Line, the wheel's labels and the list's rows wear: OutlineSize, opaque black */
	constexpr int32 TextOutline = 2;

	/** The sheet's section 6 at options-6, 32 du lower: Option1 to Option6, segment boxes on the 1920 stage */
	const FStoryFlowWheelRect SixOptionRects[] = {
		{ 994.0, 838.0, 104.0, 41.0 }, { 1075.0, 880.0, 38.0, 64.0 }, { 994.0, 933.0, 104.0, 53.0 },
		{ 822.0, 838.0, 104.0, 41.0 }, { 807.0, 880.0, 38.0, 64.0 }, { 822.0, 933.0, 104.0, 53.0 } };

	/** Points on the template's wheel, in its 1100 x 320 du: inside segment 2 (right-middle) and 3 (right-bottom), and
	 * on the wheel but on no option */
	const FVector2D InSegment2(689.0, 160.0);
	const FVector2D InSegment3(639.8, 210.5);
	const FVector2D OnNoOption(550.0, 20.0);

	/** A rig on the parity story with WBP_Dialogue_Wheel, started and painted at 1920 du. */
	bool Ready(FAutomationTestBase& Test, FTemplateRig& Rig)
	{
		if (!CanPaint(Test)) return false;
		UClass* Class = LoadClass<UStoryFlowDialogueWheelWidget>(nullptr, WheelClassPath);
		if (!Test.TestNotNull(TEXT("WBP_Dialogue_Wheel loads as a Dialogue Wheel template"), Class)) return false;
		if (!Rig.Init(Test, TEXT("parity"), Class)) return false;
		Rig.Start();
		return Test.TestNotNull(TEXT("starting a dialogue makes the Dialogue Wheel template"), Cast<UStoryFlowDialogueWheelWidget>(Rig.Template))
			&& Test.TestTrue(TEXT("the template paints"), Rig.Paint(1920.f));
	}

	/** Ready, then Space twice to the line with three options, settled and painted at 1920 du. */
	bool ReadyAtThreeOptions(FAutomationTestBase& Test, FTemplateRig& Rig)
	{
		if (!Ready(Test, Rig)) return false;
		Rig.Template->PressKey(EKeys::SpaceBar);
		Rig.Template->PressKey(EKeys::SpaceBar);
		return Test.TestEqual(TEXT("Space twice reaches three options"), NodeOn(Rig), FString(ThreeOptions))
			&& Test.TestTrue(TEXT("the template paints"), Rig.Paint(1920.f));
	}

	UStoryFlowWheel* ArtOf(const FTemplateRig& Rig)
	{
		return Cast<UStoryFlowWheel>(Rig.Template->FindPart(TEXT("WheelArt")));
	}

	/** Option Index's segment box on a WidthDu stage among Count options: Compute's box for its slot, at the Wheel's place */
	FStoryFlowWheelRect SegmentRect(const int32 Count, const int32 Index, const double WidthDu)
	{
		const FStoryFlowWheelGeometry G = FStoryFlowWheelLayout::Compute(1100.0, 320.0, 16.0);
		const FStoryFlowWheelRect& Box = G.Slots[FStoryFlowWheelLayout::Slots(Count).GetValue()[Index]].Box;
		return FStoryFlowWheelRect{ (WidthDu - 1100.0) / 2.0 + Box.X, 752.0 + Box.Y, Box.W, Box.H };
	}

	/**
	 * Expects the parts where the sheet's section 6 measures them at 1920 du, 32 lower: the Line always, the Wheel and
	 * Count segments when the line has options, Back as asked and Leave always. A part not shown is absent.
	 */
	void ExpectState(FAutomationTestBase& Test, const FTemplateRig& Rig, const FString& State, const int32 Count, const bool bBack)
	{
		Test.AddInfo(FString::Printf(TEXT("At the %s state:"), *State));
		ExpectRect(Test, Rig, TEXT("Line"), 1920.0, FStoryFlowWheelRect{ 520.0, 699.0, 880.0, 27.0 }, TextSized);
		if (Count > 0)
		{
			ExpectRect(Test, Rig, TEXT("Wheel"), 1920.0, FStoryFlowWheelRect{ 410.0, 752.0, 1100.0, 320.0 }, Exact);
			for (int32 Index = 0; Index < Count; ++Index)
			{
				const FString Name = FString::Printf(TEXT("Option%d"), Index + 1);
				ExpectRect(Test, Rig, *Name, 1920.0, Count == 6 ? SixOptionRects[Index] : SegmentRect(Count, Index, 1920.0), Exact);
			}
			for (int32 Index = Count; Index < 6; ++Index)
			{
				ExpectAbsent(Test, Rig, *FString::Printf(TEXT("Option%d"), Index + 1), State);
			}
		}
		else
		{
			ExpectAbsent(Test, Rig, TEXT("Wheel"), State);
			ExpectAbsent(Test, Rig, TEXT("Option1"), State);
		}
		ExpectAbsent(Test, Rig, TEXT("List"), State);
		if (bBack) ExpectRect(Test, Rig, TEXT("Back"), 1920.0, FStoryFlowWheelRect{ 24.0, 1024.0, 32.0, 32.0 }, Exact);
		else ExpectAbsent(Test, Rig, TEXT("Back"), State);
		ExpectRect(Test, Rig, TEXT("Leave"), 1920.0, FStoryFlowWheelRect{ 1864.0, 1024.0, 32.0, 32.0 }, Exact);
	}

	/**
	 * Expects the six labels where section 4.4 puts them on the 1920 stage: the right ones from x 1209.472 and the left
	 * ones to x 710.528, centred on y 804.925, 912 and 1019.075, each reading its option
	 */
	void ExpectLabels(FAutomationTestBase& Test, const FTemplateRig& Rig)
	{
		const double Centres[] = { 804.925, 912.0, 1019.075 };
		for (int32 Index = 0; Index < 6; ++Index)
		{
			const FString Name = FString::Printf(TEXT("OptionLabel%d"), Index + 1);
			const TOptional<FStoryFlowWheelRect> Rect = Rig.RectOf(*Name);
			if (!Test.TestTrue(Name + TEXT(" shows"), Rect.IsSet())) continue;
			if (Index < 3) Test.TestEqual(Name + TEXT(" starts 16 du after its leader"), Rect->X, 1209.472, Exact);
			else Test.TestEqual(Name + TEXT(" ends 16 du before its leader"), Rect->X + Rect->W, 710.528, Exact);
			Test.TestEqual(Name + TEXT(" centres on its slot's height"), Rect->Y + Rect->H / 2.0, Centres[Index % 3], Exact);
			const UTextBlock* Text = Cast<UTextBlock>(Rig.Template->FindPart(*Name));
			Test.TestTrue(Name + TEXT(" reads its option"), Text && !Text->GetText().IsEmpty());
		}
	}

	FSlateColor LabelColour(const FTemplateRig& Rig, const int32 Index)
	{
		const UTextBlock* Text = Cast<UTextBlock>(Rig.Template->FindPart(*FString::Printf(TEXT("OptionLabel%d"), Index + 1)));
		return Text ? Text->GetColorAndOpacity() : FSlateColor();
	}

	/** The wheel's colours as the Wheel build sheet authors them in sRGB (ruling UP13), the pointer in the hover text colour (UP7) */
	FStoryFlowWheelLook SheetLook()
	{
		const FColor Normal(0x82, 0x91, 0xa2, 0x8c);
		const FColor Lit(0xff, 0x8a, 0x1f, 0xd9);
		const TPair<FColor, FColor> Hub = FStoryFlowWheelLayout::HubFill(Normal);
		FStoryFlowWheelLook Look;
		Look.NormalFill = FLinearColor::FromSRGBColor(Normal);
		Look.HighlightFill = FLinearColor::FromSRGBColor(Lit);
		Look.DisabledFill = FLinearColor::FromSRGBColor(FColor(0x82, 0x91, 0xa2, 0x33));
		Look.ShadeLight = FLinearColor::White;
		Look.ShadeDark = FLinearColor::Black;
		Look.HubFar = FLinearColor::FromSRGBColor(Hub.Key);
		Look.HubNear = FLinearColor::FromSRGBColor(Hub.Value);
		Look.NormalLeader = FLinearColor::FromSRGBColor(FStoryFlowWheelLayout::LeaderColor(Normal));
		Look.HighlightLeader = FLinearColor::FromSRGBColor(FStoryFlowWheelLayout::LeaderColor(Lit));
		Look.Pointer = FLinearColor::FromSRGBColor(FColor(0xff, 0x8a, 0x1f));
		Look.BackFill = FLinearColor::FromSRGBColor(FStoryFlowWheelLayout::BackColor());
		Look.EdgeColor = FLinearColor::FromSRGBColor(FStoryFlowWheelLayout::EdgeColor());
		return Look;
	}

	/** The first of Mesh's positions from From on that lies at Point in Color; -1 for none */
	int32 FindVertex(const FStoryFlowWheelMesh& Mesh, const FVector2D& Point, const FColor Color, const int32 From = 0)
	{
		for (int32 Index = From; Index < Mesh.Positions.Num(); ++Index)
		{
			if (Mesh.Colors[Index] == Color && FVector2D(Mesh.Positions[Index]).Equals(Point, 0.01)) return Index;
		}
		return INDEX_NONE;
	}

	/** How far Point lies towards the ellipse of Radii about Centre: 1 on it */
	double ReachOf(const FVector2f& Point, const FVector2D& Centre, const FVector2D& Radii)
	{
		return FVector2D((Point.X - Centre.X) / Radii.X, (Point.Y - Centre.Y) / Radii.Y).Size();
	}

	/** Text's margin, which has no accessor in 5.3; null if the engine has no such property */
	FMargin* MarginOf(UTextBlock& Text)
	{
		const FStructProperty* Property = FindFProperty<FStructProperty>(UTextLayoutWidget::StaticClass(), TEXT("Margin"));
		return Property ? Property->ContainerPtrToValuePtr<FMargin>(&Text) : nullptr;
	}

	/** The share of its own height Text gives each line, which has no accessor in 5.3; null if the engine has no such property */
	float* LineHeightOf(UTextBlock& Text)
	{
		const FFloatProperty* Property = FindFProperty<FFloatProperty>(UTextLayoutWidget::StaticClass(), TEXT("LineHeightPercentage"));
		return Property ? Property->ContainerPtrToValuePtr<float>(&Text) : nullptr;
	}

	/**
	 * Expects Text to wear the wheel's text outline and what takes back the room UMG makes for it, so the text stands
	 * where it stands without one. UMG draws an outlined text's glyphs the outline's width in from the left and down from
	 * the top, counts the outline again at the text's end and makes every line twice the outline taller. So the margin is
	 * minus the outline at the left, the top and the right, each line is scaled back to the height it has without the
	 * outline, and the margin at the bottom is the outline, which gives the text's height back what the top's took.
	 */
	void ExpectOutline(FAutomationTestBase& Test, const FString& What, UTextBlock& Text)
	{
		const FSlateFontInfo Font = Text.GetFont();
		Test.TestEqual(What + TEXT("'s outline size"), Font.OutlineSettings.OutlineSize, TextOutline);
		Test.TestTrue(What + TEXT("'s outline is opaque black, not ") + Font.OutlineSettings.OutlineColor.ToString(),
			Font.OutlineSettings.OutlineColor.Equals(FLinearColor::Black));
		const float Outline = static_cast<float>(TextOutline);
		const FMargin* Margin = MarginOf(Text);
		if (Test.TestNotNull(TEXT("a text block has a Margin"), Margin))
		{
			Test.TestTrue(FString::Printf(TEXT("%s's margin is minus its outline at the left, the top and the right and its outline at the bottom, not (%.2f, %.2f, %.2f, %.2f)"),
				*What, Margin->Left, Margin->Top, Margin->Right, Margin->Bottom), *Margin == FMargin(-Outline, -Outline, -Outline, Outline));
		}
		// A line's height as Slate's text run makes it: the font's, which counts the outline once, the shadow's offset,
		// which counts though the shadow is clear, and the outline again
		const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
		FSlateFontInfo Bare = Font;
		Bare.OutlineSettings.OutlineSize = 0;
		const float Shadow = FMath::Abs(static_cast<float>(Text.GetShadowOffset().Y));
		const float BareHeight = Measure->GetMaxCharacterHeight(Bare, 1.f) + Shadow;
		const float OutlinedHeight = Measure->GetMaxCharacterHeight(Font, 1.f) + Shadow + Outline;
		const float* LineHeight = LineHeightOf(Text);
		if (Test.TestNotNull(TEXT("a text block has a LineHeightPercentage"), LineHeight))
		{
			Test.TestEqual(FString::Printf(TEXT("%s's lines, %.0f du tall with the outline, scaled back to the %.0f du they are without it"), *What, OutlinedHeight,
				BareHeight), *LineHeight * OutlinedHeight, BareHeight, 0.01f);
		}
	}

	/** Takes Text's outline off with what makes up for it: no outline, no margin and lines of the font's own height */
	void Unoutline(UTextBlock& Text)
	{
		FSlateFontInfo Font = Text.GetFont();
		Font.OutlineSettings.OutlineSize = 0;
		Text.SetFont(Font);
		if (FMargin* Margin = MarginOf(Text)) *Margin = FMargin(0.f);
		if (float* LineHeight = LineHeightOf(Text)) *LineHeight = 1.f;
		Text.SynchronizeProperties();
	}

	/**
	 * Expects a text to take the room outlined that it takes plain: its top and its height to half a du. Slate counts an
	 * outline at a text's two ends only, so a wrapped text's lines may measure the two outlines narrower, 4 du
	 */
	void ExpectSameRoom(FAutomationTestBase& Test, const FString& What, const FStoryFlowWheelRect& Outlined, const FStoryFlowWheelRect& Plain)
	{
		Test.TestEqual(What + TEXT(" outlined starts where it starts plain: y"), Outlined.Y, Plain.Y, 0.5);
		Test.TestEqual(What + TEXT(" outlined is as tall as it is plain"), Outlined.H, Plain.H, 0.5);
		Test.TestEqual(What + TEXT(" outlined starts where it starts plain: x"), Outlined.X, Plain.X, 2.0 * TextOutline);
		Test.TestEqual(What + TEXT(" outlined is as wide as it is plain"), Outlined.W, Plain.W, 2.0 * TextOutline);
	}

	/**
	 * The box of the pixels in Area, of a frame Width pixels wide, that a glyph's fill lights: brighter than any shade,
	 * shadow or outline. Unset when none is lit.
	 */
	TOptional<FIntRect> LitBox(const TArray<FColor>& Pixels, const int32 Width, const FIntRect& Area)
	{
		FIntRect Lit(MAX_int32, MAX_int32, MIN_int32, MIN_int32);
		for (int32 Y = Area.Min.Y; Y < Area.Max.Y; ++Y)
		{
			for (int32 X = Area.Min.X; X < Area.Max.X; ++X)
			{
				const FColor& Pixel = Pixels[Y * Width + X];
				if (FMath::Min3(Pixel.R, Pixel.G, Pixel.B) <= 170) continue;
				Lit.Min = FIntPoint(FMath::Min(Lit.Min.X, X), FMath::Min(Lit.Min.Y, Y));
				Lit.Max = FIntPoint(FMath::Max(Lit.Max.X, X + 1), FMath::Max(Lit.Max.Y, Y + 1));
			}
		}
		if (Lit.Min.X > Lit.Max.X) return {};
		return Lit;
	}

	void ExpectPoint(FAutomationTestBase& Test, const FString& What, const FVector2D Got, const double X, const double Y)
	{
		Test.TestEqual(What + TEXT(": x"), Got.X, X, 0.002);
		Test.TestEqual(What + TEXT(": y"), Got.Y, Y, 0.002);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDialogueWheelRectsTest, "StoryFlow.Templates.DialogueWheel.Rects",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowDialogueWheelRectsTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowDialogueWheelTemplateTests;

	FTemplateRig Rig;
	if (!Ready(*this, Rig)) return false;
	UStoryFlowTemplateWidget* Template = Rig.Template;
	// The parity walk: advance, advance, choose 1, choose 1, Back
	ExpectState(*this, Rig, TEXT("narration"), 0, false);

	Template->PressKey(EKeys::SpaceBar);
	if (!TestEqual(TEXT("Space reaches the speaker's line"), NodeOn(Rig), FString(Speaker)) || !Rig.Paint(1920.f)) return false;
	ExpectState(*this, Rig, TEXT("speaker"), 0, true);

	Template->PressKey(EKeys::SpaceBar);
	if (!TestEqual(TEXT("Space reaches three options"), NodeOn(Rig), FString(ThreeOptions)) || !Rig.Paint(1920.f)) return false;
	ExpectState(*this, Rig, TEXT("options-3"), 3, true);

	Template->PressKey(EKeys::One);
	if (!TestEqual(TEXT("1 reaches six options"), NodeOn(Rig), FString(SixOptions)) || !Rig.Paint(1920.f)) return false;
	ExpectState(*this, Rig, TEXT("options-6"), 6, true);
	ExpectLabels(*this, Rig);

	Template->PressKey(EKeys::One);
	if (!TestEqual(TEXT("1 reaches the log line"), NodeOn(Rig), FString(LastLine)) || !Rig.Paint(1920.f)) return false;
	ExpectState(*this, Rig, TEXT("log"), 0, true);

	Template->Back->OnClicked.Broadcast();
	if (!TestEqual(TEXT("Back returns to six options"), NodeOn(Rig), FString(SixOptions)) || !Rig.Paint(1920.f)) return false;
	ExpectState(*this, Rig, TEXT("back"), 6, true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDialogueWheelHitTestTest, "StoryFlow.Templates.DialogueWheel.HitTest",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowDialogueWheelHitTestTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowDialogueWheelTemplateTests;

	FTemplateRig Rig;
	if (!ReadyAtThreeOptions(*this, Rig)) return false;
	UStoryFlowWheel* Art = ArtOf(Rig);
	if (!TestNotNull(TEXT("WheelArt is the wheel"), Art)) return false;

	TestEqual(TEXT("a point inside segment 2's outline is option 2's"), Art->SegmentAt(InSegment2), 1);
	const FStoryFlowWheelRect Box = FStoryFlowWheelLayout::Compute(1100.0, 320.0, 16.0).Slots[TEXT("right-middle")].Box;
	TestEqual(TEXT("the top right corner of Option2's box lies outside its outline, on no option"),
		Art->SegmentAt(FVector2D(Box.X + Box.W - 0.5, Box.Y + 0.5)), -1);
	TestEqual(TEXT("a point inside segment 3 is option 3's"), Art->SegmentAt(InSegment3), 2);
	TestEqual(TEXT("option 3's label takes the pointer for it"), Art->SegmentAt(FVector2D(805.0, 267.075)), 2);
	TestEqual(TEXT("an unused slot is no option's"), Art->SegmentAt(FVector2D(1100.0 - InSegment2.X, InSegment2.Y)), -1);
	TestEqual(TEXT("the wheel above the ring is no option's"), Art->SegmentAt(OnNoOption), -1);

	Rig.MoveTo(TEXT("WheelArt"), InSegment2);
	TestEqual(TEXT("moving onto segment 2 highlights option 2"), Rig.Template->GetHighlight(), 1);
	TestEqual(TEXT("the wheel lights option 2"), Art->GetHighlight(), 1);
	TestTrue(TEXT("option 2's label takes the highlight text colour"), LabelColour(Rig, 1) == FSlateColor(Art->HighlightText));
	TestTrue(TEXT("option 1's label keeps the normal text colour"), LabelColour(Rig, 0) == FSlateColor(Art->NormalText));

	Rig.MoveTo(TEXT("WheelArt"), OnNoOption);
	TestEqual(TEXT("leaving the segment for no option takes the highlight away"), Rig.Template->GetHighlight(), -1);
	TestTrue(TEXT("option 2's label goes back to the normal text colour"), LabelColour(Rig, 1) == FSlateColor(Art->NormalText));

	TestTrue(TEXT("a press on the wheel off the options is the template's"), Rig.PressAt(TEXT("WheelArt"), OnNoOption).IsEventHandled());
	TestEqual(TEXT("and chooses nothing"), NodeOn(Rig), FString(ThreeOptions));

	// A click chooses (section 3): a press takes the mouse, and only its release over the same option chooses it
	Rig.MoveTo(TEXT("WheelArt"), InSegment2);
	TestEqual(TEXT("moving back onto segment 2 highlights option 2 again"), Rig.Template->GetHighlight(), 1);
	const FReply Press = Rig.PressAt(TEXT("WheelArt"), InSegment2);
	TestTrue(TEXT("a press on segment 2 is the wheel's"), Press.IsEventHandled());
	TestTrue(TEXT("and takes the mouse"), Press.GetMouseCaptor().IsValid());
	TestEqual(TEXT("a press alone chooses nothing"), NodeOn(Rig), FString(ThreeOptions));
	Rig.MoveTo(TEXT("WheelArt"), OnNoOption);
	const FReply Off = Rig.ReleaseAt(TEXT("WheelArt"), OnNoOption);
	TestTrue(TEXT("dragged off and released on no option, the release is the wheel's"), Off.IsEventHandled());
	TestTrue(TEXT("and lets the mouse go"), Off.ShouldReleaseMouse());
	TestEqual(TEXT("and chooses nothing"), NodeOn(Rig), FString(ThreeOptions));

	Rig.MoveTo(TEXT("WheelArt"), InSegment2);
	Rig.PressAt(TEXT("WheelArt"), InSegment2);
	Rig.MoveTo(TEXT("WheelArt"), InSegment3);
	TestTrue(TEXT("pressed on option 2 and released on option 3, the mouse goes"), Rig.ReleaseAt(TEXT("WheelArt"), InSegment3).ShouldReleaseMouse());
	TestEqual(TEXT("and nothing is chosen"), NodeOn(Rig), FString(ThreeOptions));
	Rig.ReleaseAt(TEXT("WheelArt"), InSegment3);
	TestEqual(TEXT("a release with no press before it chooses nothing"), NodeOn(Rig), FString(ThreeOptions));

	Rig.MoveTo(TEXT("WheelArt"), InSegment2);
	Rig.PressAt(TEXT("WheelArt"), InSegment2);
	const FReply On = Rig.ReleaseAt(TEXT("WheelArt"), InSegment2);
	TestTrue(TEXT("released on the option it pressed, the release is the wheel's"), On.IsEventHandled() && On.ShouldReleaseMouse());
	TestEqual(TEXT("it chooses option 2"), LastReply(Rig), FString(TEXT("I brought what you asked for.")));
	if (!TestEqual(TEXT("which leads to six options"), NodeOn(Rig), FString(SixOptions))) return false;

	// A press the wheel forgets while the button is held, as when the game writes the line's options or a key chooses,
	// still lets the mouse go on its release and chooses nothing, so the next press goes where the pointer is
	const FStoryFlowDialogueState Six = Rig.W.Component->GetCurrentDialogue();
	if (!TestTrue(TEXT("six options paint"), Rig.Paint(1920.f))) return false;
	Rig.MoveTo(TEXT("WheelArt"), InSegment2);
	TestTrue(TEXT("a press on segment 2 takes the mouse"), Rig.PressAt(TEXT("WheelArt"), InSegment2).GetMouseCaptor().IsValid());
	Rig.Show(WithOptions(Rig, 1));
	const FReply Forgotten = Rig.ReleaseAt(TEXT("WheelArt"), InSegment2);
	TestTrue(TEXT("released after the line shows one option, the release is the wheel's"), Forgotten.IsEventHandled());
	TestTrue(TEXT("and lets the mouse go"), Forgotten.ShouldReleaseMouse());
	TestFalse(TEXT("so nothing holds the mouse"), Rig.HasCaptor());
	TestEqual(TEXT("and nothing is chosen"), NodeOn(Rig), FString(SixOptions));

	Rig.Show(Six);
	if (!TestTrue(TEXT("six options paint again"), Rig.Paint(1920.f))) return false;
	Rig.MoveTo(TEXT("WheelArt"), InSegment2);
	TestTrue(TEXT("another press on segment 2 takes the mouse"), Rig.PressAt(TEXT("WheelArt"), InSegment2).GetMouseCaptor().IsValid());
	Rig.Template->PressKey(EKeys::Two);
	TestEqual(TEXT("2 chooses while the button is held"), LastReply(Rig), FString(TEXT("Head for the river.")));
	if (!TestEqual(TEXT("which leads to the last line"), NodeOn(Rig), FString(LastLine))) return false;
	const FReply AfterKey = Rig.ReleaseAt(TEXT("WheelArt"), InSegment2);
	TestTrue(TEXT("the release after the new line lets the mouse go"), AfterKey.IsEventHandled() && AfterKey.ShouldReleaseMouse());
	TestFalse(TEXT("so nothing holds the mouse"), Rig.HasCaptor());
	TestEqual(TEXT("and chooses nothing"), NodeOn(Rig), FString(LastLine));
	if (!TestTrue(TEXT("the last line paints"), Rig.Paint(1920.f))) return false;
	const TOptional<FStoryFlowWheelRect> Back = Rig.RectOf(TEXT("Back"));
	if (!TestTrue(TEXT("Back shows on the last line"), Back.IsSet())) return false;
	const FVector2D Middle(Back->W / 2.0, Back->H / 2.0);
	// SButton clicks and lets the mouse go only under Slate's own hover and capture, which the rig does not give, so this
	// checks that the press and its release reach Back and no longer the wheel
	const FReply BackPress = Rig.PressAt(TEXT("Back"), Middle);
	TestTrue(TEXT("a later press on Back is Back's"), BackPress.IsEventHandled());
	TestTrue(TEXT("and takes the mouse for Back"), BackPress.GetMouseCaptor().IsValid() && BackPress.GetMouseCaptor() != ArtOf(Rig)->GetCachedWidget());
	TestTrue(TEXT("and its release reaches Back"), Rig.ReleaseAt(TEXT("Back"), Middle).IsEventHandled());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDialogueWheelHubAndLeadersTest, "StoryFlow.Templates.DialogueWheel.HubAndLeaders",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowDialogueWheelHubAndLeadersTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowDialogueWheelTemplateTests;

	FTemplateRig Rig;
	if (!ReadyAtThreeOptions(*this, Rig)) return false;
	UStoryFlowWheel* Art = ArtOf(Rig);
	if (!TestNotNull(TEXT("WheelArt is the wheel"), Art)) return false;

	// An option's share of the hub is the slice under its segment's angles, from the hub's centre out to the inner edge
	const FStoryFlowWheelGeometry G = FStoryFlowWheelLayout::Compute(1100.0, 320.0, 16.0);
	const auto InHub = [&G](const double Angle)
	{
		const double Rad = FMath::DegreesToRadians(Angle);
		return FVector2D(G.Cx + 0.6 * G.Inner * FMath::Cos(Rad), G.Hy + FStoryFlowWheelLayout::FWheel::Tilt * 0.6 * G.Inner * FMath::Sin(Rad));
	};
	TestEqual(TEXT("the hub at right-top's angle is option 1's"), Art->SegmentAt(InHub(-50.0)), 0);
	TestEqual(TEXT("the hub at right-middle's angle is option 2's"), Art->SegmentAt(InHub(0.0)), 1);
	TestEqual(TEXT("the hub at right-bottom's angle is option 3's"), Art->SegmentAt(InHub(50.0)), 2);
	TestEqual(TEXT("the hub under an unused slot is no option's"), Art->SegmentAt(InHub(180.0)), -1);
	TestEqual(TEXT("the hub under the top stretch is no option's"), Art->SegmentAt(InHub(-90.0)), -1);
	TestEqual(TEXT("the hub in the gap between two slices is no option's"), Art->SegmentAt(InHub(-25.0)), -1);

	// A band 16 du wide along each leader line, on across the gap to its label, takes the pointer for its option
	const FStoryFlowWheelSlot& Middle = G.Slots[TEXT("right-middle")];
	const double Along = (G.Cx + G.Outer + Middle.Label.X) / 2.0;
	TestEqual(TEXT("on option 2's leader line is option 2's"), Art->SegmentAt(FVector2D(Along, Middle.Label.Y)), 1);
	TestEqual(TEXT("7 du off the line is option 2's still"), Art->SegmentAt(FVector2D(Along, Middle.Label.Y - 7.0)), 1);
	TestEqual(TEXT("9 du off the line is no option's"), Art->SegmentAt(FVector2D(Along, Middle.Label.Y - 9.0)), -1);
	TestEqual(TEXT("the gap between the line and its label is option 2's"), Art->SegmentAt(FVector2D(Middle.Label.X - 4.0, Middle.Label.Y + 6.0)), 1);
	TestEqual(TEXT("an unused slot's leader place is no option's"), Art->SegmentAt(FVector2D(1100.0 - Along, Middle.Label.Y)), -1);

	// Through the mouse: the hub lights option 2 and a click there chooses it
	Rig.MoveTo(TEXT("WheelArt"), InHub(0.0));
	TestEqual(TEXT("moving into option 2's share of the hub highlights option 2"), Rig.Template->GetHighlight(), 1);
	TestTrue(TEXT("and lights its label"), LabelColour(Rig, 1) == FSlateColor(Art->HighlightText));
	TestEqual(TEXT("and turns the pointer to it"), Art->GetPointerAngle(), FStoryFlowWheelLayout::SlotAngle(TEXT("right-middle")));
	Rig.PressAt(TEXT("WheelArt"), InHub(0.0));
	TestTrue(TEXT("released in the hub where it was pressed, the release is the wheel's"), Rig.ReleaseAt(TEXT("WheelArt"), InHub(0.0)).IsEventHandled());
	TestEqual(TEXT("it chooses option 2"), LastReply(Rig), FString(TEXT("I brought what you asked for.")));
	if (!TestEqual(TEXT("which leads to six options"), NodeOn(Rig), FString(SixOptions)) || !TestTrue(TEXT("six options paint"), Rig.Paint(1920.f))) return false;

	// And a leader line lights its option and a click on it chooses: option 5, left-middle, on the six
	const FVector2D OnLeftLine(1100.0 - Along, Middle.Label.Y + 5.0);
	const FString Fifth = Rig.W.Component->GetCurrentDialogue().Options[4].Text;
	Rig.MoveTo(TEXT("WheelArt"), OnLeftLine);
	TestEqual(TEXT("moving onto option 5's leader line highlights option 5"), Rig.Template->GetHighlight(), 4);
	Rig.PressAt(TEXT("WheelArt"), OnLeftLine);
	Rig.ReleaseAt(TEXT("WheelArt"), OnLeftLine);
	TestEqual(TEXT("a click on it chooses option 5"), LastReply(Rig), Fifth);
	TestEqual(TEXT("which leads to the last line"), NodeOn(Rig), FString(LastLine));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDialogueWheelHeldTest, "StoryFlow.Templates.DialogueWheel.HeldBetweenLines",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowDialogueWheelHeldTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowDialogueWheelTemplateTests;

	FTemplateRig Rig;
	if (!Ready(*this, Rig)) return false;
	UStoryFlowTemplateWidget* Template = Rig.Template;
	UWidget* Wheel = Template->FindPart(TEXT("Wheel"));
	if (!TestNotNull(TEXT("the template has its Wheel"), Wheel)) return false;
	Template->PressKey(EKeys::SpaceBar);
	Template->PressKey(EKeys::SpaceBar);
	if (!TestEqual(TEXT("Space twice reaches three options"), NodeOn(Rig), FString(ThreeOptions))) return false;
	// The first wheel comes up: it fades in
	TestEqual(TEXT("the first wheel starts its fade at 0"), Wheel->GetRenderOpacity(), 0.f);
	TestFalse(TEXT("so the template is not settled"), Template->IsSettled());
	Template->FinishReveal();

	// An option chosen, the next line's wheel takes its place at once, whole, with no fade
	Template->PressKey(EKeys::One);
	if (!TestEqual(TEXT("1 reaches six options"), NodeOn(Rig), FString(SixOptions))) return false;
	TestEqual(TEXT("the next wheel shows whole at once"), Wheel->GetRenderOpacity(), 1.f);
	TestTrue(TEXT("and shows"), IsVisibility(Wheel, ESlateVisibility::SelfHitTestInvisible));
	Template->PressKey(EKeys::One);
	if (!TestEqual(TEXT("1 chooses at once on the held wheel"), NodeOn(Rig), FString(LastLine))) return false;

	// A line with no options takes the wheel down, and the wheel after it comes up with its fade again
	Template->FinishReveal();
	Template->Back->OnClicked.Broadcast();
	if (!TestEqual(TEXT("Back returns to six options"), NodeOn(Rig), FString(SixOptions))) return false;
	TestEqual(TEXT("after a line with no options the wheel fades in from 0"), Wheel->GetRenderOpacity(), 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDialogueWheelCountsTest, "StoryFlow.Templates.DialogueWheel.Counts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowDialogueWheelCountsTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowDialogueWheelTemplateTests;

	FTemplateRig Rig;
	if (!ReadyAtThreeOptions(*this, Rig)) return false;

	// Past six the options list in the Wheel's place (section 4.8): rows 40 tall, 16 apart, 1100 wide and centred, the
	// list's bottom at 1072, so the Line rises with it
	for (const int32 Count : { 7, 10 })
	{
		Rig.Show(WithOptions(Rig, Count));
		if (!TestTrue(FString::Printf(TEXT("%d options paint"), Count), Rig.Paint(1920.f))) return false;
		const FString With = FString::Printf(TEXT("with %d options"), Count);
		TestTrue(TEXT("the Wheel collapses ") + With, IsVisibility(Rig.Template->FindPart(TEXT("Wheel")), ESlateVisibility::Collapsed));
		ExpectAbsent(*this, Rig, TEXT("Wheel"), With);
		ExpectAbsent(*this, Rig, TEXT("Option1"), With);
		const double Top = 1072.0 - (Count * 40.0 + (Count - 1) * 16.0);
		ExpectRect(*this, Rig, TEXT("List"), 1920.0, FStoryFlowWheelRect{ 410.0, Top, 1100.0, 1072.0 - Top }, Exact);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const FString Name = FString::Printf(TEXT("ListOption%d"), Index + 1);
			ExpectRect(*this, Rig, *Name, 1920.0, FStoryFlowWheelRect{ 410.0, Top + Index * 56.0, 1100.0, 40.0 }, Exact);
			const UStoryFlowTemplateOptionRow* Row = Cast<UStoryFlowTemplateOptionRow>(Rig.Template->FindPart(*Name));
			if (TestTrue(Name + TEXT(" is a row with a Button and a Label"), Row && Row->Button && Row->Label))
			{
				TestEqual(Name + TEXT(" reads its option"), Row->Label->GetText().ToString(), FString::Printf(TEXT("Option %d"), Index + 1));
				// Hover reaches a row only through its Button, so the Button covers the whole row
				const FVector2f RowSize = Row->GetCachedGeometry().GetAbsoluteSize();
				const FVector2f ButtonSize = Row->Button->GetCachedGeometry().GetAbsoluteSize();
				TestTrue(Name + TEXT("'s Button covers the row"), RowSize.Equals(ButtonSize, 0.01f)
					&& Row->GetCachedGeometry().GetAbsolutePosition().Equals(Row->Button->GetCachedGeometry().GetAbsolutePosition(), 0.01f));
			}
		}
		ExpectAbsent(*this, Rig, *FString::Printf(TEXT("ListOption%d"), Count + 1), With);
		ExpectRect(*this, Rig, TEXT("Line"), 1920.0, FStoryFlowWheelRect{ 520.0, Top - 16.0 - 10.0 - 27.0, 880.0, 27.0 }, TextSized);
	}

	Rig.Show(WithOptions(Rig, 1));
	if (!TestTrue(TEXT("one option paints"), Rig.Paint(1920.f))) return false;
	ExpectAbsent(*this, Rig, TEXT("List"), TEXT("with one option"));
	ExpectRect(*this, Rig, TEXT("Wheel"), 1920.0, FStoryFlowWheelRect{ 410.0, 752.0, 1100.0, 320.0 }, Exact);
	const FStoryFlowWheelRect Middle = SegmentRect(1, 0, 1920.0);
	TestEqual(TEXT("one option takes right-middle"), FStoryFlowWheelLayout::Slots(1).GetValue()[0], FString(TEXT("right-middle")));
	ExpectRect(*this, Rig, TEXT("Option1"), 1920.0, Middle, Exact);
	TestEqual(TEXT("right-middle's box is the sheet's Option2 box"), Middle.X, 1074.838, 0.001);
	ExpectAbsent(*this, Rig, TEXT("Option2"), TEXT("with one option"));

	// Keys reach only the options shown
	Rig.Show(WithOptions(Rig, 6));
	const int32 Logged = Rig.W.Component->GetDialogueLog().Num();
	TestTrue(TEXT("9 is the template's key"), Rig.Template->PressKey(EKeys::Nine));
	TestEqual(TEXT("9 on six options chooses nothing"), NodeOn(Rig), FString(ThreeOptions));
	TestEqual(TEXT("and logs no reply"), Rig.W.Component->GetDialogueLog().Num(), Logged);
	TestEqual(TEXT("and highlights nothing"), Rig.Template->GetHighlight(), -1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDialogueWheelKeysTest, "StoryFlow.Templates.DialogueWheel.Keys",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowDialogueWheelKeysTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowDialogueWheelTemplateTests;

	FTemplateRig Rig;
	if (!ReadyAtThreeOptions(*this, Rig)) return false;
	UStoryFlowTemplateWidget* Template = Rig.Template;
	const FStoryFlowDialogueState Three = Rig.W.Component->GetCurrentDialogue();

	// From 7 options the list shows instead of the wheel, and a key past its rows does nothing
	Rig.Show(WithOptions(Rig, 7));
	if (!TestTrue(TEXT("seven options paint"), Rig.Paint(1920.f))) return false;
	const int32 Logged = Rig.W.Component->GetDialogueLog().Num();
	TestTrue(TEXT("8 is the template's key"), Template->PressKey(EKeys::Eight));
	TestEqual(TEXT("8 on seven options chooses nothing"), NodeOn(Rig), FString(ThreeOptions));
	TestEqual(TEXT("and logs no reply"), Rig.W.Component->GetDialogueLog().Num(), Logged);
	Template->PressKey(EKeys::Up);
	TestEqual(TEXT("Up highlights the last shown row"), Template->GetHighlight(), 6);
	const UStoryFlowTemplateOptionRow* Last = Cast<UStoryFlowTemplateOptionRow>(Template->FindPart(TEXT("ListOption7")));
	TestTrue(TEXT("ListOption7 wears the highlight"), Last && Last->IsHighlighted());
	TestEqual(TEXT("the wheel lights nothing while the list shows"), ArtOf(Rig)->GetHighlight(), -1);

	// The wheel's own options: 4 on three options does nothing, 2 chooses option 2
	Rig.Show(Three);
	if (!TestTrue(TEXT("three options paint again"), Rig.Paint(1920.f))) return false;
	Template->PressKey(EKeys::Four);
	TestEqual(TEXT("4 on three options chooses nothing"), NodeOn(Rig), FString(ThreeOptions));
	Template->PressKey(EKeys::Two);
	TestEqual(TEXT("2 chooses option 2"), LastReply(Rig), FString(TEXT("I brought what you asked for.")));
	if (!TestEqual(TEXT("which leads to six options"), NodeOn(Rig), FString(SixOptions))) return false;

	// A gamepad reaches the wheel's options through the same highlight: the D-pad or the left stick moves it, the south
	// button chooses
	Template->FinishReveal();
	TestTrue(TEXT("the D-pad's Down is the template's"), Rig.KeyDown(EKeys::Gamepad_DPad_Down).IsEventHandled());
	Rig.KeyDown(EKeys::Gamepad_LeftStick_Down);
	TestEqual(TEXT("the D-pad and the stick move the highlight to option 2"), Template->GetHighlight(), 1);
	TestEqual(TEXT("which the wheel lights"), ArtOf(Rig)->GetHighlight(), 1);
	TestTrue(TEXT("the D-pad's Left is the template's, so Slate's navigation keeps away"), Rig.KeyDown(EKeys::Gamepad_DPad_Left).IsEventHandled());
	TestEqual(TEXT("and leaves the highlight"), Template->GetHighlight(), 1);
	TestTrue(TEXT("the south button is the template's"), Rig.KeyDown(GamepadAccept()).IsEventHandled());
	TestEqual(TEXT("and chooses option 2"), LastReply(Rig), FString(TEXT("Head for the river.")));
	TestEqual(TEXT("which leads to the last line"), NodeOn(Rig), FString(LastLine));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDialogueWheelPointerTest, "StoryFlow.Templates.DialogueWheel.Pointer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowDialogueWheelPointerTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowDialogueWheelTemplateTests;

	FTemplateRig Rig;
	if (!ReadyAtThreeOptions(*this, Rig)) return false;
	UStoryFlowWheel* Art = ArtOf(Rig);
	if (!TestNotNull(TEXT("WheelArt is the wheel"), Art)) return false;
	TestEqual(TEXT("a new line's pointer rests at angle 0"), Art->GetPointerAngle(), 0.0);
	TestEqual(TEXT("in the hub"), Art->GetPointerSlide(), 0.0);
	TestTrue(TEXT("the template is settled"), Rig.Template->IsSettled());

	// Highlighted from rest facing another angle, the pointer faces it at once and slides out over 150 ms
	Rig.MoveTo(TEXT("WheelArt"), InSegment3);
	TestEqual(TEXT("moving onto segment 3 highlights option 3"), Rig.Template->GetHighlight(), 2);
	TestEqual(TEXT("the pointer faces right-bottom at once"), Art->GetPointerAngle(), FStoryFlowWheelLayout::SlotAngle(TEXT("right-bottom")));
	TestTrue(TEXT("its slide keeps the template unsettled"), Art->IsMoving() && !Rig.Template->IsSettled());
	Art->StepMotion(0.075f);
	TestTrue(TEXT("halfway through the turn it is partway out"), Art->GetPointerSlide() > 0.0 && Art->GetPointerSlide() < 1.0);
	Art->StepMotion(0.075f);
	TestEqual(TEXT("settled, the pointer is at right-bottom"), Art->GetPointerAngle(), FStoryFlowWheelLayout::SlotAngle(TEXT("right-bottom")));
	TestEqual(TEXT("and out"), Art->GetPointerSlide(), 1.0);
	TestTrue(TEXT("and the template is settled"), Rig.Template->IsSettled());

	// Out already, it turns the short way round to the next option
	Rig.MoveTo(TEXT("WheelArt"), InSegment2);
	Art->StepMotion(0.15f);
	TestEqual(TEXT("turned to right-middle"), Art->GetPointerAngle(), FStoryFlowWheelLayout::SlotAngle(TEXT("right-middle")));
	TestEqual(TEXT("still out"), Art->GetPointerSlide(), 1.0);

	// The highlight goes: 450 ms later the pointer slides back into the hub at its angle, over 150 ms
	Rig.MoveTo(TEXT("WheelArt"), OnNoOption);
	TestEqual(TEXT("leaving the options takes the highlight away"), Rig.Template->GetHighlight(), -1);
	TestFalse(TEXT("a rest still to come keeps the template unsettled"), Rig.Template->IsSettled());
	Art->StepMotion(0.4f);
	TestEqual(TEXT("0.4 s after, the pointer is still out"), Art->GetPointerSlide(), 1.0);
	Art->StepMotion(0.05f);
	Art->StepMotion(0.15f);
	TestEqual(TEXT("0.45 s after, it goes to rest, back in the hub 150 ms later"), Art->GetPointerSlide(), 0.0);
	TestEqual(TEXT("at the angle it had"), Art->GetPointerAngle(), FStoryFlowWheelLayout::SlotAngle(TEXT("right-middle")));
	TestTrue(TEXT("the template settles"), Rig.Template->IsSettled());

	// A highlight back within the 450 ms keeps it out
	Rig.MoveTo(TEXT("WheelArt"), InSegment2);
	Art->StepMotion(0.15f);
	Rig.MoveTo(TEXT("WheelArt"), OnNoOption);
	Art->StepMotion(0.3f);
	Rig.MoveTo(TEXT("WheelArt"), InSegment3);
	Art->StepMotion(0.5f);
	TestEqual(TEXT("highlighted again before its rest, it stays out"), Art->GetPointerSlide(), 1.0);
	TestEqual(TEXT("turned to right-bottom"), Art->GetPointerAngle(), FStoryFlowWheelLayout::SlotAngle(TEXT("right-bottom")));

	// The keys move the pointer too, and a new line's wheel starts at rest at angle 0
	Rig.Template->PressKey(EKeys::Up);
	Art->FinishMotion();
	TestEqual(TEXT("Up turns the pointer to right-middle"), Art->GetPointerAngle(), FStoryFlowWheelLayout::SlotAngle(TEXT("right-middle")));
	Rig.Template->PressKey(EKeys::Two);
	TestEqual(TEXT("2 reaches six options"), NodeOn(Rig), FString(SixOptions));
	TestEqual(TEXT("the new line's pointer rests"), Art->GetPointerSlide(), 0.0);
	TestEqual(TEXT("at angle 0"), Art->GetPointerAngle(), 0.0);

	// The same line shown again with another count keeps its wheel: the pointer stays out, a hovered option still shown
	// keeps the pointer's hover, and one no longer shown loses it
	if (!TestTrue(TEXT("six options paint"), Rig.Paint(1920.f))) return false;
	Rig.MoveTo(TEXT("WheelArt"), FVector2D(1100.0 - InSegment2.X, InSegment2.Y));
	TestEqual(TEXT("moving onto option 5 highlights it"), Rig.Template->GetHighlight(), 4);
	Rig.Show(WithOptions(Rig, 3));
	TestEqual(TEXT("shown again with three options, option 5's highlight goes"), Rig.Template->GetHighlight(), -1);
	TestEqual(TEXT("and the wheel lights nothing"), Art->GetHighlight(), -1);
	Rig.Show(WithOptions(Rig, 6));
	if (!TestTrue(TEXT("six options paint again"), Rig.Paint(1920.f))) return false;
	Rig.MoveTo(TEXT("WheelArt"), InSegment2);
	Art->FinishMotion();
	TestEqual(TEXT("option 2 is highlighted"), Rig.Template->GetHighlight(), 1);
	Rig.Show(WithOptions(Rig, 3));
	TestEqual(TEXT("shown again with three options, option 2 keeps its highlight"), Rig.Template->GetHighlight(), 1);
	TestEqual(TEXT("and the pointer stays out"), Art->GetPointerSlide(), 1.0);
	if (!TestTrue(TEXT("three options paint"), Rig.Paint(1920.f))) return false;
	Rig.MoveTo(TEXT("WheelArt"), OnNoOption);
	TestEqual(TEXT("moving off the options then takes the highlight away"), Rig.Template->GetHighlight(), -1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDialogueWheelMeshTest, "StoryFlow.Templates.DialogueWheel.Mesh",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowDialogueWheelMeshTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowDialogueWheelTemplateTests;

	const FStoryFlowWheelGeometry G = FStoryFlowWheelLayout::Compute(1100.0, 320.0, 16.0);
	const FStoryFlowWheelLook Look = SheetLook();
	struct FCase { int32 Count; int32 Highlight; double Turn; double Slide; };
	for (const FCase& Case : { FCase{ 3, -1, 0.0, 0.0 }, FCase{ 6, 2, 50.0, 1.0 }, FCase{ 1, 0, 0.0, 0.5 }, FCase{ 6, 3, 230.0, 1.0 } })
	{
		const FString What = FString::Printf(TEXT("%d options, highlight %d, pointer at %.0f out %.1f"), Case.Count, Case.Highlight, Case.Turn, Case.Slide);
		const FStoryFlowWheelMesh Mesh = BuildWheelMesh(G, Look, Case.Count, Case.Highlight, Case.Turn, Case.Slide);
		if (!TestTrue(What + TEXT(": the mesh is not empty"), Mesh.Indices.Num() > 0)) continue;
		TestEqual(What + TEXT(": a colour per position"), Mesh.Colors.Num(), Mesh.Positions.Num());
		TestEqual(What + TEXT(": whole triangles"), Mesh.Indices.Num() % 3, 0);
		int32 Outside = 0;
		for (const FVector2f& Position : Mesh.Positions)
		{
			if (Position.X < 0.f || Position.Y < 0.f || Position.X > 1100.f || Position.Y > 320.f) ++Outside;
		}
		TestEqual(What + TEXT(": every position lies inside [0, 0, 1100, 320]"), Outside, 0);
		int32 Stray = 0;
		for (const uint32 Index : Mesh.Indices)
		{
			if (Index >= static_cast<uint32>(Mesh.Positions.Num())) ++Stray;
		}
		TestEqual(What + TEXT(": every index names a position"), Stray, 0);
		// Section 4.2's order as the build sheet's changes amend it: the back's fill comes first, then the line round it,
		// then the first option's segment in its state's fill as authored in sRGB
		const FColor Back = FStoryFlowWheelLayout::BackColor(), Edge = FStoryFlowWheelLayout::EdgeColor();
		const FColor First = Mesh.Colors[0];
		TestTrue(What + FString::Printf(TEXT(": the back's fill comes first, not (%d, %d, %d, %d)"), First.R, First.G, First.B, First.A), First == Back);
		int32 AfterBack = 0;
		while (AfterBack < Mesh.Colors.Num() && (Mesh.Colors[AfterBack] == Back || Mesh.Colors[AfterBack] == Edge)) ++AfterBack;
		TestTrue(What + TEXT(": the line round the back comes before the segments"), Mesh.Colors.Find(Edge) < AfterBack);
		TestEqual(What + TEXT(": nothing after the back wears its fill"), Mesh.Colors.FindLast(Back) < AfterBack, true);
		const FColor Expected = Case.Highlight == 0 ? FColor(0xff, 0x8a, 0x1f, 0xd9) : FColor(0x82, 0x91, 0xa2, 0x8c);
		if (TestTrue(What + TEXT(": something follows the back"), AfterBack < Mesh.Colors.Num()))
		{
			const FColor Segment = Mesh.Colors[AfterBack];
			TestTrue(What + FString::Printf(TEXT(": the first segment is option 1's fill, not (%d, %d, %d, %d)"), Segment.R, Segment.G, Segment.B, Segment.A),
				Segment == Expected);
		}

		// Each option's edge between its section and its leader, in the one edge colour lit or not; no unused slot has one
		const TArray<FString> Taken = FStoryFlowWheelLayout::Slots(Case.Count).GetValue();
		for (int32 Index = 0; Index < Case.Count; ++Index)
		{
			const FStoryFlowWheelSlot& Slot = G.Slots[Taken[Index]];
			const bool bLit = Index == Case.Highlight;
			const FColor Fill = bLit ? FColor(0xff, 0x8a, 0x1f, 0xd9) : FColor(0x82, 0x91, 0xa2, 0x8c);
			const FColor Leader = FStoryFlowWheelLayout::LeaderColor(Fill);
			const int32 SegmentAt = FindVertex(Mesh, FStoryFlowWheelLayout::Placed(Slot)[0], Fill);
			const int32 EdgeAt = FindVertex(Mesh, FStoryFlowWheelLayout::Placed(Slot.Edge)[0], Edge);
			const int32 LeaderAt = FindVertex(Mesh, FStoryFlowWheelLayout::Placed(Slot.Leader)[0], Leader);
			const FString Option = What + FString::Printf(TEXT(": option %d"), Index + 1);
			TestTrue(Option + TEXT(" draws its segment, its edge and its leader"), SegmentAt >= 0 && EdgeAt >= 0 && LeaderAt >= 0);
			TestTrue(Option + TEXT("'s edge lies over its segment and under its leader"), SegmentAt < EdgeAt && EdgeAt < LeaderAt);
			int32 Corners = 0;
			for (const FVector2D& Point : FStoryFlowWheelLayout::Placed(Slot.Edge))
			{
				if (FindVertex(Mesh, Point, Edge) >= 0) ++Corners;
			}
			TestEqual(Option + TEXT("'s edge has its six corners"), Corners, 6);
		}
		for (const TPair<FString, FStoryFlowWheelSlot>& Slot : G.Slots)
		{
			if (Taken.Contains(Slot.Key)) continue;
			int32 Corners = 0;
			for (const FVector2D& Point : FStoryFlowWheelLayout::Placed(Slot.Value.Edge))
			{
				if (FindVertex(Mesh, Point, Edge) >= 0) ++Corners;
			}
			TestEqual(What + TEXT(": the unused ") + Slot.Key + TEXT(" has no edge"), Corners, 0);
		}
	}

	// The back at [1100, 320]: filled within the outer edge's ellipse about (550, 160), radii (153.6, 76.8), and its line
	// between that ellipse and the one 1.5 du out, (155.1, 78.3). The fill stops where the line starts, so the two share
	// their seam and never overlap.
	const FStoryFlowWheelRect BackBox = FStoryFlowWheelLayout::BackRect(G);
	TestTrue(TEXT("the back's box is the outer edge's ellipse grown by 1.5 du"), FMath::IsNearlyEqual(BackBox.X, 394.9, 0.001) && FMath::IsNearlyEqual(BackBox.Y, 81.7, 0.001)
		&& FMath::IsNearlyEqual(BackBox.W, 310.2, 0.001) && FMath::IsNearlyEqual(BackBox.H, 156.6, 0.001));
	const FStoryFlowWheelMesh Three = BuildWheelMesh(G, Look, 3, -1, 0.0, 0.0);
	const FVector2D Centre(550.0, 160.0), Ring(153.6, 76.8), Grown(155.1, 78.3);
	int32 FillOut = 0, Seams = 0, Unshared = 0, LineOff = 0, LineOuter = 0;
	// The back's parts, everything before the first segment
	for (int32 Index = 0; Index < Three.Positions.Num() && (Three.Colors[Index] == FStoryFlowWheelLayout::BackColor()
		|| Three.Colors[Index] == FStoryFlowWheelLayout::EdgeColor()); ++Index)
	{
		const FVector2f& Point = Three.Positions[Index];
		if (Three.Colors[Index] == FStoryFlowWheelLayout::BackColor())
		{
			const double Reach = ReachOf(Point, Centre, Ring);
			if (Reach > 1.0001) ++FillOut;
			if (Reach > 0.5)
			{
				++Seams;
				if (FindVertex(Three, FVector2D(Point), FStoryFlowWheelLayout::EdgeColor()) < 0) ++Unshared;
			}
		}
		else
		{
			// The line round the back: on the ring's edge or on the grown ellipse
			const bool bOnRing = FMath::IsNearlyEqual(ReachOf(Point, Centre, Ring), 1.0, 0.0001);
			const bool bOnGrown = FMath::IsNearlyEqual(ReachOf(Point, Centre, Grown), 1.0, 0.0001);
			if (bOnGrown) ++LineOuter;
			else if (!bOnRing) ++LineOff;
		}
	}
	TestEqual(TEXT("no point of the back's fill lies outside the ring's outer edge"), FillOut, 0);
	TestTrue(TEXT("the back's fill reaches the ring's outer edge"), Seams > 0);
	TestEqual(TEXT("every point of the fill's rim is a point of the line, so they meet with no overlap"), Unshared, 0);
	TestTrue(TEXT("the line reaches the ellipse 1.5 du out"), LineOuter > 0);
	TestEqual(TEXT("no point of the line lies off its two ellipses"), LineOff, 0);
	TestEqual(TEXT("no options draw nothing"), BuildWheelMesh(G, Look, 0, -1, 0.0, 0.0).Indices.Num(), 0);
	TestEqual(TEXT("seven options draw no wheel"), BuildWheelMesh(G, Look, 7, -1, 0.0, 0.0).Indices.Num(), 0);

	// wheelLabelCss, worked out by hand at [1100, 320] gap 16: the ring's middle radius is (153.6 + 125.952) / 2 =
	// 139.776, so right-top's label centres on 160 + 139.776 sin(-50 deg) = 52.925, a 24 du label from 40.925 to 64.925
	const FStoryFlowWheelLabel& Label = G.Slots[TEXT("right-top")].Label;
	TestEqual(TEXT("right-top's label centres on 52.925"), Label.Y, 52.925, 0.001);
	const FStoryFlowWheelRect LabelBox = FStoryFlowWheelLayout::LabelRect(Label, 24.0);
	TestEqual(TEXT("its box's x"), LabelBox.X, 799.472, 0.001);
	TestEqual(TEXT("its box's y, translateY(-50%)"), LabelBox.Y, 40.925, 0.001);
	TestEqual(TEXT("its box's width"), LabelBox.W, 300.528, 0.001);
	TestEqual(TEXT("its box's height"), LabelBox.H, 24.0, 0.001);

	// wheelSegmentCss: a shape's outline placed at its box's corner
	const FStoryFlowWheelSlot& RightMiddle = G.Slots[TEXT("right-middle")];
	const TArray<FVector2D> Placed = FStoryFlowWheelLayout::Placed(RightMiddle);
	if (TestEqual(TEXT("a segment's outline has its points placed"), Placed.Num(), RightMiddle.Points.Num()))
	{
		TestEqual(TEXT("placed at its box's x"), Placed[0].X, RightMiddle.Box.X + RightMiddle.Points[0].X, 0.0001);
		TestEqual(TEXT("and its box's y"), Placed[0].Y, RightMiddle.Box.Y + RightMiddle.Points[0].Y, 0.0001);
	}

	// The rims' inward border: the outer rim's line between its box's ellipse and one 1 du inside it
	const FStoryFlowWheelRimLine Rim = FStoryFlowWheelLayout::RimLine(G, true);
	ExpectPoint(*this, TEXT("the outer rim's centre"), Rim.Centre, 550.0, 160.0);
	ExpectPoint(*this, TEXT("the outer rim's outer radii"), Rim.Outer, 153.6, 76.8);
	ExpectPoint(*this, TEXT("the outer rim's inner radii"), Rim.Inner, 152.6, 75.8);
	const FStoryFlowWheelRimLine InnerRim = FStoryFlowWheelLayout::RimLine(G, false);
	ExpectPoint(*this, TEXT("the inner rim's centre, the hub's"), InnerRim.Centre, 550.0, 153.856);
	ExpectPoint(*this, TEXT("the inner rim's outer radii"), InnerRim.Outer, 125.952, 62.976);

	// wheelPointerTurnCss and wheelPointerCircleTurnCss, worked out by hand at [1100, 320] gap 16: the arrow's box is
	// [534.64, 138.496, 30.72, 30.72] about (550, 153.856), its tip (28.262, 15.36) in it, 12.902 right of the middle.
	// Out, translateX(310.5%) is 95.3856, so the tip lies 108.2876 along the angle: at -50 deg that is
	// (69.6059, -82.9529), squashed by scaleY(0.5) to (69.6059, -41.4764), so (619.6059, 112.3794).
	const FStoryFlowWheelPose Out = FStoryFlowWheelLayout::PointerArrow(G, true);
	const FStoryFlowWheelPose Rest = FStoryFlowWheelLayout::PointerArrow(G, false);
	TestEqual(TEXT("out, the arrow slides 310.5% of its box"), Out.Out, 95.3856, 0.0011);
	TestEqual(TEXT("at full size"), Out.Scale, 1.0);
	TestEqual(TEXT("and strength"), Out.Opacity, 1.0);
	TestEqual(TEXT("at rest, the arrow is in the hub"), Rest.Out, 0.0);
	TestEqual(TEXT("at 0.35"), Rest.Scale, 0.35);
	TestEqual(TEXT("and gone"), Rest.Opacity, 0.0);
	const FStoryFlowWheelPose CircleRest = FStoryFlowWheelLayout::PointerCircle(false);
	const FStoryFlowWheelPose CircleOut = FStoryFlowWheelLayout::PointerCircle(true);
	TestTrue(TEXT("at rest the circle is whole at 0.4"), CircleRest.Scale == 1.0 && CircleRest.Opacity == 0.4);
	TestTrue(TEXT("with the arrow out it shrinks to 0.35 and goes"), CircleOut.Scale == 0.35 && CircleOut.Opacity == 0.0);
	const TArray<FVector2D> Points = FStoryFlowWheelLayout::PointerPoints(G);
	ExpectPoint(*this, TEXT("the tip out at right-top"), FStoryFlowWheelLayout::PointerChain(G, Points[0], -50.0, Out.Out, 1.0), 619.6059, 112.3794);
	// The notch, (9.83, 15.36), 5.53 left of the middle: 89.8556 along -50 deg is (57.7581, -68.8335), so
	// (607.7581, 119.4393) after the squash
	ExpectPoint(*this, TEXT("the notch out at right-top"), FStoryFlowWheelLayout::PointerChain(G, Points[2], -50.0, Out.Out, 1.0), 607.7581, 119.4393);
	// At rest, scale(0.35) about the middle at 0 deg: the tip 12.902 x 0.35 = 4.5157 right, the back corner
	// (2.458, 0.614) 12.902 left and 14.746 up, x 0.35 then halved: (545.4843, 151.2755)
	ExpectPoint(*this, TEXT("the tip at rest"), FStoryFlowWheelLayout::PointerChain(G, Points[0], 0.0, Rest.Out, Rest.Scale), 554.5157, 153.856);
	ExpectPoint(*this, TEXT("a back corner at rest"), FStoryFlowWheelLayout::PointerChain(G, Points[1], 0.0, Rest.Out, Rest.Scale), 545.4843, 151.2755);
	ExpectPoint(*this, TEXT("the tip out at right-bottom"), FStoryFlowWheelLayout::PointerChain(G, Points[0], 50.0, Out.Out, 1.0), 619.6059, 195.3326);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDialogueWheelStageTest, "StoryFlow.Templates.DialogueWheel.Stage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowDialogueWheelStageTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowDialogueWheelTemplateTests;

	FTemplateRig Rig;
	if (!ReadyAtThreeOptions(*this, Rig)) return false;
	for (const double Width : { 1440.0, 2520.0 })
	{
		if (!TestTrue(FString::Printf(TEXT("the template paints at %.0f du"), Width), Rig.Paint(static_cast<float>(Width)))) return false;
		ExpectRect(*this, Rig, TEXT("Wheel"), Width, FStoryFlowWheelRect{ (Width - 1100.0) / 2.0, 752.0, 1100.0, 320.0 }, Exact);
		ExpectRect(*this, Rig, TEXT("Line"), Width, FStoryFlowWheelRect{ (Width - 880.0) / 2.0, 699.0, 880.0, 27.0 }, TextSized);
		for (int32 Index = 0; Index < 3; ++Index)
		{
			ExpectRect(*this, Rig, *FString::Printf(TEXT("Option%d"), Index + 1), Width, SegmentRect(3, Index, Width), Exact);
		}
		ExpectRect(*this, Rig, TEXT("Back"), Width, FStoryFlowWheelRect{ 24.0, 1024.0, 32.0, 32.0 }, Exact);
		ExpectRect(*this, Rig, TEXT("Leave"), Width, FStoryFlowWheelRect{ Width - 56.0, 1024.0, 32.0, 32.0 }, Exact);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDialogueWheelFillTest, "StoryFlow.Templates.DialogueWheel.Fill",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowDialogueWheelFillTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowDialogueWheelTemplateTests;

	FTemplateRig Rig;
	if (!ReadyAtThreeOptions(*this, Rig)) return false;
	TArray<FColor> Pixels;
	if (!TestTrue(TEXT("the options line draws at 1920x1080"), Rig.Draw(FIntPoint(1920, 1080), 1.f, &Pixels))) return false;

	// Option 2's segment, unlit, over black and the wheel's black back: (56, 63, 69) at (1094, 912), as the editor's
	// options-3 capture read it over black, the normal fill #8291a28c under its shade. A fill taken through linear light would read far brighter.
	const FColor Pixel = Pixels[912 * 1920 + 1094];
	TestTrue(FString::Printf(TEXT("option 2's segment reads (56, 63, 69), not (%d, %d, %d)"), Pixel.R, Pixel.G, Pixel.B),
		FMath::Abs(Pixel.R - 56) <= 2 && FMath::Abs(Pixel.G - 63) <= 2 && FMath::Abs(Pixel.B - 69) <= 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDialogueWheelColoursTest, "StoryFlow.Templates.DialogueWheel.Colours",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowDialogueWheelColoursTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowDialogueWheelTemplateTests;

	FTemplateRig Rig;
	if (!Ready(*this, Rig)) return false;
	const UStoryFlowWheel* Art = ArtOf(Rig);
	if (!TestNotNull(TEXT("WheelArt is the wheel"), Art)) return false;

	// The WBP sets every colour the sheet gives on WheelArt (UE12); the class's own are distinct neutral greys, none of
	// them the sheet's, so none comes from C++ and the outline records each
	const FStoryFlowWheelLook Sheet = SheetLook();
	const UStoryFlowWheel* Bare = GetDefault<UStoryFlowWheel>();
	struct FCase { const TCHAR* Name; FLinearColor Got; FLinearColor Want; FLinearColor Default; };
	const FCase Cases[] = {
		{ TEXT("NormalFill"), Art->NormalFill, Sheet.NormalFill, Bare->NormalFill },
		{ TEXT("HighlightFill"), Art->HighlightFill, Sheet.HighlightFill, Bare->HighlightFill },
		{ TEXT("DisabledFill"), Art->DisabledFill, Sheet.DisabledFill, Bare->DisabledFill },
		{ TEXT("ShadeLight"), Art->ShadeLight, Sheet.ShadeLight, Bare->ShadeLight },
		{ TEXT("ShadeDark"), Art->ShadeDark, Sheet.ShadeDark, Bare->ShadeDark },
		{ TEXT("HubFar"), Art->HubFar, Sheet.HubFar, Bare->HubFar },
		{ TEXT("HubNear"), Art->HubNear, Sheet.HubNear, Bare->HubNear },
		{ TEXT("NormalLeader"), Art->NormalLeader, Sheet.NormalLeader, Bare->NormalLeader },
		{ TEXT("HighlightLeader"), Art->HighlightLeader, Sheet.HighlightLeader, Bare->HighlightLeader },
		{ TEXT("NormalText"), Art->NormalText, FLinearColor::FromSRGBColor(FColor(0xfc, 0xfd, 0xfe)), Bare->NormalText },
		{ TEXT("HighlightText"), Art->HighlightText, Sheet.Pointer, Bare->HighlightText } };
	for (const FCase& Case : Cases)
	{
		TestTrue(FString::Printf(TEXT("WheelArt's %s is the sheet's %s, not %s"), Case.Name, *Case.Want.ToString(), *Case.Got.ToString()),
			Case.Got.Equals(Case.Want, 0.0005f));
		TestFalse(FString::Printf(TEXT("the class's own %s, %s, is not the sheet's"), Case.Name, *Case.Default.ToString()), Case.Default.Equals(Case.Want, 0.0005f));
	}
	// A wheel a game drops into its own Widget Blueprint shows its highlight before it is coloured
	TestTrue(TEXT("the class's own normal fill differs from its highlight fill"), !Bare->NormalFill.Equals(Bare->HighlightFill));
	TestTrue(TEXT("and from its normal text"), !Bare->NormalFill.Equals(Bare->NormalText));
	TestTrue(TEXT("its normal text differs from its highlight text"), !Bare->NormalText.Equals(Bare->HighlightText));
	TestTrue(TEXT("and its normal leader from its highlight leader"), !Bare->NormalLeader.Equals(Bare->HighlightLeader));

	// The dark back and edge are the class's own too, the golden's dark, so a wheel in a game's own Widget Blueprint
	// takes them with no resave; the WBP sets them all the same
	const FCase Dark[] = {
		{ TEXT("BackFill"), Art->BackFill, Sheet.BackFill, Bare->BackFill },
		{ TEXT("EdgeColor"), Art->EdgeColor, Sheet.EdgeColor, Bare->EdgeColor } };
	for (const FCase& Case : Dark)
	{
		TestTrue(FString::Printf(TEXT("WheelArt's %s is the golden's %s, not %s"), Case.Name, *Case.Want.ToString(), *Case.Got.ToString()),
			Case.Got.Equals(Case.Want, 0.0005f));
		TestTrue(FString::Printf(TEXT("the class's own %s is the golden's too, not %s"), Case.Name, *Case.Default.ToString()), Case.Default.Equals(Case.Want, 0.0005f));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDialogueWheelTextOutlineTest, "StoryFlow.Templates.DialogueWheel.TextOutline",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowDialogueWheelTextOutlineTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowDialogueWheelTemplateTests;

	// The Line's text, the six labels and the list's rows wear a black outline, 2 du of it outside every glyph as the
	// editor's 4 du stroke behind the fill shows, the same in every state. As the editor's stroke it takes no room: each
	// text's margin and line height give back what UMG measures for it
	FTemplateRig Rig;
	if (!ReadyAtThreeOptions(*this, Rig)) return false;
	UTextBlock* LineText = Cast<UTextBlock>(Rig.Template->FindPart(TEXT("LineText")));
	if (TestNotNull(TEXT("the Line has its text"), LineText)) ExpectOutline(*this, TEXT("LineText"), *LineText);
	for (int32 Index = 1; Index <= 6; ++Index)
	{
		const FString Name = FString::Printf(TEXT("OptionLabel%d"), Index);
		UTextBlock* Label = Cast<UTextBlock>(Rig.Template->FindPart(*Name));
		if (TestNotNull(Name + TEXT(" is a text"), Label)) ExpectOutline(*this, Name, *Label);
	}
	Rig.Show(WithOptions(Rig, 7));
	if (!TestTrue(TEXT("seven options paint"), Rig.Paint(1920.f))) return false;
	const UStoryFlowTemplateOptionRow* Row = Cast<UStoryFlowTemplateOptionRow>(Rig.Template->FindPart(TEXT("ListOption1")));
	if (TestTrue(TEXT("ListOption1 is a row with a Label"), Row && Row->Label)) ExpectOutline(*this, TEXT("ListOption1's Label"), *Row->Label);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDialogueWheelOutlineRoomTest, "StoryFlow.Templates.DialogueWheel.OutlineRoom",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowDialogueWheelOutlineRoomTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowDialogueWheelTemplateTests;

	// The editor's stroke takes no room, so an outlined text stands where it stands without its outline however many
	// lines it wraps to: the Line over three lines or more, and a label and a row of the list over two or more
	FTemplateRig Rig;
	if (!ReadyAtThreeOptions(*this, Rig)) return false;
	UTextBlock* LineText = Cast<UTextBlock>(Rig.Template->FindPart(TEXT("LineText")));
	UTextBlock* Label = Cast<UTextBlock>(Rig.Template->FindPart(TEXT("OptionLabel1")));
	if (!TestTrue(TEXT("the Line and the first label are texts"), LineText && Label)) return false;

	FStoryFlowDialogueState Wrapped = WithOptions(Rig, 3);
	Wrapped.Text = TEXT("The rain had not stopped since morning, and by the time the lamps were lit along the quay the river had climbed the third step, ")
		TEXT("where it stood black and patient under the windows of the customs house.");
	Wrapped.Options[0].Text = TEXT("Tell me everything that happened the night the river rose.");
	Rig.Show(Wrapped);
	TArray<FColor> Outlined, Plain;
	if (!TestTrue(TEXT("the long line draws outlined"), Rig.Paint(1920.f) && Rig.Draw(FIntPoint(1920, 1080), 1.f, &Outlined))) return false;
	const TOptional<FStoryFlowWheelRect> OutlinedLine = Rig.RectOf(TEXT("LineText")), OutlinedLabel = Rig.RectOf(TEXT("OptionLabel1"));
	Unoutline(*LineText);
	Unoutline(*Label);
	if (!TestTrue(TEXT("the long line draws plain"), Rig.Paint(1920.f) && Rig.Draw(FIntPoint(1920, 1080), 1.f, &Plain))) return false;
	const TOptional<FStoryFlowWheelRect> PlainLine = Rig.RectOf(TEXT("LineText")), PlainLabel = Rig.RectOf(TEXT("OptionLabel1"));
	if (TestTrue(TEXT("the Line and the label show both ways"), OutlinedLine.IsSet() && OutlinedLabel.IsSet() && PlainLine.IsSet() && PlainLabel.IsSet()))
	{
		TestTrue(FString::Printf(TEXT("the Line takes three lines or more, %.1f du tall"), PlainLine->H), PlainLine->H > 70.0);
		ExpectSameRoom(*this, TEXT("the Line"), *OutlinedLine, *PlainLine);
		TestTrue(FString::Printf(TEXT("the label takes two lines or more, %.1f du tall"), PlainLabel->H), PlainLabel->H > 36.0);
		ExpectSameRoom(*this, TEXT("the first label"), *OutlinedLabel, *PlainLabel);
	}

	// The Line's glyphs by pixel, above the wheel: on the same rows, and on the same columns to the 2 du a wrapped line
	// stands right of its place, as Slate counts the outline at a text's two ends and not at each line's
	const FIntRect AboveTheWheel(520, 540, 1400, 740);
	const TOptional<FIntRect> OutlinedGlyphs = LitBox(Outlined, 1920, AboveTheWheel), PlainGlyphs = LitBox(Plain, 1920, AboveTheWheel);
	if (TestTrue(TEXT("the Line's glyphs draw both ways"), OutlinedGlyphs.IsSet() && PlainGlyphs.IsSet()))
	{
		TestTrue(FString::Printf(TEXT("the outlined Line's glyphs stand on the rows they stand on plain, %d to %d, not %d to %d"), PlainGlyphs->Min.Y, PlainGlyphs->Max.Y,
			OutlinedGlyphs->Min.Y, OutlinedGlyphs->Max.Y), FMath::Abs(OutlinedGlyphs->Min.Y - PlainGlyphs->Min.Y) <= 1 && FMath::Abs(OutlinedGlyphs->Max.Y - PlainGlyphs->Max.Y) <= 1);
		TestTrue(FString::Printf(TEXT("and on the columns they stand on plain, %d to %d, not %d to %d"), PlainGlyphs->Min.X, PlainGlyphs->Max.X, OutlinedGlyphs->Min.X,
			OutlinedGlyphs->Max.X), FMath::Abs(OutlinedGlyphs->Min.X - PlainGlyphs->Min.X) <= 3 && FMath::Abs(OutlinedGlyphs->Max.X - PlainGlyphs->Max.X) <= 3);
	}

	// A row of the list, past six options: it grows with its label's lines, and by no more for the outline
	FStoryFlowDialogueState Listed = WithOptions(Rig, 7);
	Listed.Options[0].Text = TEXT("Tell me everything that happened the night the river rose, from the first bell at the customs house to the hour the lamps ")
		TEXT("went out along the quay and the boats were cut loose.");
	Rig.Show(Listed);
	if (!TestTrue(TEXT("seven options paint outlined"), Rig.Paint(1920.f))) return false;
	const UStoryFlowTemplateOptionRow* Row = Cast<UStoryFlowTemplateOptionRow>(Rig.Template->FindPart(TEXT("ListOption1")));
	if (!TestTrue(TEXT("ListOption1 is a row with a Label"), Row && Row->Label)) return false;
	const TOptional<FStoryFlowWheelRect> OutlinedRow = Rig.RectOf(TEXT("ListOption1"));
	Unoutline(*Row->Label);
	if (!TestTrue(TEXT("seven options paint plain"), Rig.Paint(1920.f))) return false;
	const TOptional<FStoryFlowWheelRect> PlainRow = Rig.RectOf(TEXT("ListOption1"));
	if (TestTrue(TEXT("the row shows both ways"), OutlinedRow.IsSet() && PlainRow.IsSet()))
	{
		TestTrue(FString::Printf(TEXT("the row's label takes two lines or more, the row %.1f du tall"), PlainRow->H), PlainRow->H > 50.0);
		ExpectSameRoom(*this, TEXT("the list's first row"), *OutlinedRow, *PlainRow);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
