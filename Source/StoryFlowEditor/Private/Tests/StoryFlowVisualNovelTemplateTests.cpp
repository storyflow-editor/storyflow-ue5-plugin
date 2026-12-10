// Copyright 2026 StoryFlow. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "StoryFlowTemplateTestKit.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/Image.h"
#include "Components/StoryFlowComponent.h"
#include "Components/TextBlock.h"
#include "Engine/Font.h"
#include "Engine/Texture2D.h"
#include "HAL/IConsoleManager.h"
#include "InputCoreTypes.h"
#include "UI/Templates/StoryFlowVisualNovelWidget.h"
#include "UObject/StrongObjectPtr.h"

/**
 * The Visual Novel template's Widget Blueprint, WBP_Dialogue_VisualNovel, bound to a real component on the fixture's
 * parity story and painted at 1920 du. The story has no pictures, so each state is shown again through the rig's Show
 * with a 1920x1080 backdrop and, for Mara, an 800x1200 portrait, made in memory as the parity build's pictures are
 * sized. It checks the parts where the Visual Novel build sheet's section 6 measures them at each parity state, the
 * pictures (section 4 and section 7 item 2), pictures the editor is still building when they are shown, story text
 * shown as written (Review Focus 4), the box growing upward for a long line, the line shown whole while its options
 * fade in (UE13),
 * the stage at other widths, a narrow one included (ruling UP9), keys past the shown options (Review Focus 3), the
 * fills by pixel (ruling UP13) and the look the WBP sets. Its assets are checked by
 * StoryFlow.Templates.VisualNovel.Assets, with the other templates' assets.
 */
namespace StoryFlowVisualNovelTemplateTests
{
	using namespace StoryFlowTemplateTests;

	const TCHAR* const VisualNovelClassPath = TEXT("/StoryFlowPlugin/Templates/WBP_Dialogue_VisualNovel.WBP_Dialogue_VisualNovel_C");

	/** The sheet's tolerance: 2 du, or 4 for the parts whose size follows a text */
	constexpr double Exact = 2.0;
	constexpr double TextSized = 4.0;

	/** One line of the Line, Rubik Regular at 22 pt, as the editor measures it */
	constexpr double LineHeight = 34.0;

	/** The name plates Play measured: "Mara" and "Ren" in Rubik Bold at 20 pt, plus 36 du of padding */
	constexpr double MaraPlate = 101.0;
	constexpr double RenPlate = 87.0;

	/** The parity build's pictures, made in memory at their sizes: the backdrop and Mara's portrait */
	struct FPictures
	{
		TStrongObjectPtr<UTexture2D> Backdrop;
		TStrongObjectPtr<UTexture2D> Mara;

		FPictures()
			: Backdrop(TransientTexture(1920, 1080, FColor(40, 60, 90)))
			, Mara(TransientTexture(800, 1200, FColor(200, 170, 150)))
		{
		}
	};

	/**
	 * Has the editor build textures in the background for as long as it lives, as it does unless a project's editor
	 * settings turn that off, and puts the setting back after: a test of a picture still building must not depend on
	 * the settings of the project it runs in.
	 */
	struct FBackgroundTextureBuilds
	{
		IConsoleVariable* const Setting = IConsoleManager::Get().FindConsoleVariable(TEXT("Editor.AsyncTextureCompilation"));
		const int32 Before = Setting ? Setting->GetInt() : 0;

		FBackgroundTextureBuilds()
		{
			if (Setting) Setting->SetWithCurrentPriority(1);
		}

		~FBackgroundTextureBuilds()
		{
			if (Setting) Setting->SetWithCurrentPriority(Before);
		}
	};

	/**
	 * A picture with a source and the settings the importer gives a story's pictures. Unlike TransientTexture's it goes
	 * through the editor's texture build, as a picture loaded from its asset does.
	 */
	UTexture2D* BuiltTexture(const int32 Width, const int32 Height, const FColor Colour)
	{
		UTexture2D* Texture = NewObject<UTexture2D>(GetTransientPackage(), NAME_None, RF_Transient);
		TArray<FColor> Texels;
		Texels.Init(Colour, Width * Height);
		Texture->Source.Init(Width, Height, 1, 1, TSF_BGRA8, reinterpret_cast<const uint8*>(Texels.GetData()));
		Texture->CompressionSettings = TC_EditorIcon;
		Texture->MipGenSettings = TMGS_NoMipmaps;
		Texture->LODGroup = TEXTUREGROUP_UI;
		Texture->SRGB = true;
		Texture->UpdateResource();
		return Texture;
	}

	/** A rig on LogCase with WBP_Dialogue_VisualNovel, started and painted at 1920 du. */
	bool Ready(FAutomationTestBase& Test, FTemplateRig& Rig, const TCHAR* LogCase = TEXT("parity"))
	{
		if (!CanPaint(Test)) return false;
		UClass* Class = LoadClass<UStoryFlowVisualNovelWidget>(nullptr, VisualNovelClassPath);
		if (!Test.TestNotNull(TEXT("WBP_Dialogue_VisualNovel loads as a Visual Novel template"), Class)) return false;
		if (!Rig.Init(Test, LogCase, Class)) return false;
		Rig.Start();
		return Test.TestNotNull(TEXT("starting a dialogue makes the Visual Novel template"), Cast<UStoryFlowVisualNovelWidget>(Rig.Template))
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

	/**
	 * Shows the line on screen again with the parity build's pictures, as its story sets them: the backdrop behind
	 * every line and Mara's portrait while she speaks (Ren has none), then paints at WidthDu.
	 */
	bool ShowWithPictures(FAutomationTestBase& Test, FTemplateRig& Rig, const FPictures& Pictures, const float WidthDu = 1920.f)
	{
		FStoryFlowDialogueState State = Rig.W.Component->GetCurrentDialogue();
		State.Image = Pictures.Backdrop.Get();
		if (State.Character.Name == TEXT("Mara")) State.Character.Image = Pictures.Mara.Get();
		Rig.Show(State);
		return Test.TestTrue(TEXT("the line with its pictures paints"), Rig.Paint(WidthDu));
	}

	/**
	 * The text box's height for Rows option rows under a one-line Line: 28 du of padding above and below its content,
	 * which is the Line, then 14 du and the rows, 40 du tall and 4 apart, and at least 244 du tall
	 */
	double BoxHeightFor(const int32 Rows)
	{
		const double Content = LineHeight + (Rows > 0 ? 14.0 + 44.0 * Rows - 4.0 : 0.0);
		return 56.0 + FMath::Max(244.0, Content);
	}

	/**
	 * Expects the parts where the editor measures them at 1920 du: the Background and the TextBox always, 300 du tall
	 * while its content fits and growing upward past that, the Portrait when bPortrait, the plate PlateWidth wide on the
	 * box's top edge (none for a negative PlateWidth), the Line at the top of the box's content and under it Rows option
	 * rows in a 900 du column 14 du below the Line, Continue at the box's bottom right when bContinue, Leave at its top
	 * right always (E7) and Back under Leave when bBack. A part not shown is absent.
	 */
	void ExpectState(FAutomationTestBase& Test, const FTemplateRig& Rig, const FString& State, const bool bPortrait, const double PlateWidth,
		const int32 Rows, const bool bContinue, const bool bBack)
	{
		Test.AddInfo(FString::Printf(TEXT("At the %s state:"), *State));
		const double BoxHeight = BoxHeightFor(Rows);
		const double Top = 1080.0 - BoxHeight;
		const double ContentTop = Top + 28.0;
		ExpectRect(Test, Rig, TEXT("Background"), 1920.0, FStoryFlowWheelRect{ 0.0, 0.0, 1920.0, 1080.0 }, Exact);
		// The portrait's square stands on the frame's bottom edge
		if (bPortrait) ExpectRect(Test, Rig, TEXT("Portrait"), 1920.0, FStoryFlowWheelRect{ 447.0, 54.0, 1026.0, 1026.0 }, Exact, false);
		else ExpectAbsent(Test, Rig, TEXT("Portrait"), State);
		ExpectRect(Test, Rig, TEXT("TextBox"), 1920.0, FStoryFlowWheelRect{ 0.0, Top, 1920.0, BoxHeight }, Exact);
		ExpectRect(Test, Rig, TEXT("Line"), 1920.0, FStoryFlowWheelRect{ 48.0, ContentTop, 1768.0, LineHeight }, TextSized);
		if (PlateWidth > 0.0) ExpectRect(Test, Rig, TEXT("Speaker"), 1920.0, FStoryFlowWheelRect{ 48.0, Top - 22.0, PlateWidth, 44.0 }, TextSized);
		else ExpectAbsent(Test, Rig, TEXT("Speaker"), State);
		if (Rows > 0)
		{
			const double Height = 44.0 * Rows - 4.0;
			const double OptionsTop = ContentTop + LineHeight + 14.0;
			ExpectRect(Test, Rig, TEXT("Options"), 1920.0, FStoryFlowWheelRect{ 48.0, OptionsTop, 900.0, Height }, Exact);
			for (int32 Index = 0; Index < Rows; ++Index)
			{
				const FString Name = FString::Printf(TEXT("Option%d"), Index + 1);
				ExpectRect(Test, Rig, *Name, 1920.0, FStoryFlowWheelRect{ 48.0, OptionsTop + 44.0 * Index, 900.0, 40.0 }, Exact);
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
		if (bContinue) ExpectRect(Test, Rig, TEXT("Continue"), 1920.0, FStoryFlowWheelRect{ 1840.0, 1020.0, 32.0, 32.0 }, Exact);
		else ExpectAbsent(Test, Rig, TEXT("Continue"), State);
		if (bBack) ExpectRect(Test, Rig, TEXT("Back"), 1920.0, FStoryFlowWheelRect{ 1840.0, ContentTop + 48.0, 32.0, 32.0 }, Exact);
		else ExpectAbsent(Test, Rig, TEXT("Back"), State);
		ExpectRect(Test, Rig, TEXT("Leave"), 1920.0, FStoryFlowWheelRect{ 1840.0, ContentTop, 32.0, 32.0 }, Exact);
	}

	/** The brightest luma of the frame's pixels in [X0, X1) x [Y0, Y1) of a Width-pixel-wide frame */
	int32 BrightestLuma(const TArray<FColor>& Pixels, const int32 Width, const int32 X0, const int32 Y0, const int32 X1, const int32 Y1)
	{
		int32 Brightest = 0;
		for (int32 Y = Y0; Y < Y1; ++Y)
		{
			for (int32 X = X0; X < X1; ++X)
			{
				const FColor& Pixel = Pixels[Y * Width + X];
				Brightest = FMath::Max(Brightest, (299 * Pixel.R + 587 * Pixel.G + 114 * Pixel.B) / 1000);
			}
		}
		return Brightest;
	}

	/** The darkest luma of the frame's pixels in [X0, X1) x [Y0, Y1) of a Width-pixel-wide frame */
	int32 DarkestLuma(const TArray<FColor>& Pixels, const int32 Width, const int32 X0, const int32 Y0, const int32 X1, const int32 Y1)
	{
		int32 Darkest = 255;
		for (int32 Y = Y0; Y < Y1; ++Y)
		{
			for (int32 X = X0; X < X1; ++X)
			{
				const FColor& Pixel = Pixels[Y * Width + X];
				Darkest = FMath::Min(Darkest, (299 * Pixel.R + 587 * Pixel.G + 114 * Pixel.B) / 1000);
			}
		}
		return Darkest;
	}

	FString LineTextOf(const FTemplateRig& Rig)
	{
		const UTextBlock* Line = Cast<UTextBlock>(Rig.Template->FindPart(TEXT("Line")));
		return Line ? Line->GetText().ToString() : FString();
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowVisualNovelRectsTest, "StoryFlow.Templates.VisualNovel.Rects",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowVisualNovelRectsTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowVisualNovelTemplateTests;

	const FPictures Pictures;
	FTemplateRig Rig;
	if (!Ready(*this, Rig)) return false;
	UStoryFlowTemplateWidget* Template = Rig.Template;
	// The parity walk: advance, advance, choose 1, choose 1, Back
	if (!ShowWithPictures(*this, Rig, Pictures)) return false;
	ExpectState(*this, Rig, TEXT("narration"), false, -1.0, 0, true, false);

	Template->PressKey(EKeys::SpaceBar);
	if (!TestEqual(TEXT("Space reaches the speaker's line"), NodeOn(Rig), FString(Speaker)) || !ShowWithPictures(*this, Rig, Pictures)) return false;
	ExpectState(*this, Rig, TEXT("speaker"), true, MaraPlate, 0, true, true);

	Template->PressKey(EKeys::SpaceBar);
	if (!TestEqual(TEXT("Space reaches three options"), NodeOn(Rig), FString(ThreeOptions)) || !ShowWithPictures(*this, Rig, Pictures)) return false;
	ExpectState(*this, Rig, TEXT("options-3"), true, MaraPlate, 3, false, true);

	Template->FinishReveal();
	Template->PressKey(EKeys::One);
	if (!TestEqual(TEXT("1 reaches six options"), NodeOn(Rig), FString(SixOptions)) || !ShowWithPictures(*this, Rig, Pictures)) return false;
	ExpectState(*this, Rig, TEXT("options-6"), true, MaraPlate, 6, false, true);

	Template->FinishReveal();
	Template->PressKey(EKeys::One);
	if (!TestEqual(TEXT("1 reaches the log line"), NodeOn(Rig), FString(LastLine)) || !ShowWithPictures(*this, Rig, Pictures)) return false;
	ExpectState(*this, Rig, TEXT("log"), false, RenPlate, 0, true, true);

	Template->Back->OnClicked.Broadcast();
	if (!TestEqual(TEXT("Back returns to six options"), NodeOn(Rig), FString(SixOptions)) || !ShowWithPictures(*this, Rig, Pictures)) return false;
	ExpectState(*this, Rig, TEXT("back"), true, MaraPlate, 6, false, true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowVisualNovelMediaTest, "StoryFlow.Templates.VisualNovel.Media",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowVisualNovelMediaTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowVisualNovelTemplateTests;

	const FPictures Pictures;
	const TStrongObjectPtr<UTexture2D> Wide(TransientTexture(1600, 800, FColor(90, 140, 90)));
	FTemplateRig Rig;
	if (!Ready(*this, Rig)) return false;
	Rig.Template->PressKey(EKeys::SpaceBar);
	if (!TestEqual(TEXT("Space reaches the speaker's line"), NodeOn(Rig), FString(Speaker))) return false;
	const FStoryFlowDialogueState Speaking = Rig.W.Component->GetCurrentDialogue();

	// A tall portrait fills its square's height, centred across and standing on its bottom edge (section 3, Portrait)
	if (!ShowWithPictures(*this, Rig, Pictures)) return false;
	ExpectRect(*this, Rig, TEXT("PortraitImage"), 1920.0, FStoryFlowWheelRect{ 618.0, 54.0, 684.0, 1026.0 }, Exact, false);

	// A wide one shrinks to the square's width and stands on its bottom edge too (section 7, item 2)
	FStoryFlowDialogueState State = Speaking;
	State.Image = Pictures.Backdrop.Get();
	State.Character.Image = Wide.Get();
	Rig.Show(State);
	if (!Rig.Paint(1920.f)) return false;
	ExpectRect(*this, Rig, TEXT("Portrait"), 1920.0, FStoryFlowWheelRect{ 447.0, 54.0, 1026.0, 1026.0 }, Exact, false);
	ExpectRect(*this, Rig, TEXT("PortraitImage"), 1920.0, FStoryFlowWheelRect{ 447.0, 567.0, 1026.0, 513.0 }, Exact, false);

	// A speaker without a portrait hides only the Portrait
	State.Character.Image = nullptr;
	Rig.Show(State);
	if (!Rig.Paint(1920.f)) return false;
	ExpectAbsent(*this, Rig, TEXT("Portrait"), TEXT("for a speaker without a portrait"));
	ExpectRect(*this, Rig, TEXT("Speaker"), 1920.0, FStoryFlowWheelRect{ 48.0, 758.0, MaraPlate, 44.0 }, TextSized);
	ExpectRect(*this, Rig, TEXT("Background"), 1920.0, FStoryFlowWheelRect{ 0.0, 0.0, 1920.0, 1080.0 }, Exact);

	// Narration hides the plate and the Portrait, even with a picture left in the state
	State.Character = FStoryFlowCharacterData();
	State.Character.Image = Pictures.Mara.Get();
	Rig.Show(State);
	if (!Rig.Paint(1920.f)) return false;
	ExpectAbsent(*this, Rig, TEXT("Speaker"), TEXT("for narration"));
	ExpectAbsent(*this, Rig, TEXT("Portrait"), TEXT("for narration"));
	ExpectRect(*this, Rig, TEXT("Background"), 1920.0, FStoryFlowWheelRect{ 0.0, 0.0, 1920.0, 1080.0 }, Exact);

	// A state without a picture hides the Background, so the game shows through
	State = Speaking;
	State.Character.Image = Pictures.Mara.Get();
	State.Image = nullptr;
	Rig.Show(State);
	if (!Rig.Paint(1920.f)) return false;
	ExpectAbsent(*this, Rig, TEXT("Background"), TEXT("without a picture"));
	ExpectRect(*this, Rig, TEXT("Portrait"), 1920.0, FStoryFlowWheelRect{ 447.0, 54.0, 1026.0, 1026.0 }, Exact, false);

	// The backdrop covers the stage, centred: a 4:3 stage crops an eighth from each side of the 16:9 picture
	State.Image = Pictures.Backdrop.Get();
	Rig.Show(State);
	if (!Rig.Paint(1440.f)) return false;
	ExpectRect(*this, Rig, TEXT("Background"), 1440.0, FStoryFlowWheelRect{ 0.0, 0.0, 1440.0, 1080.0 }, Exact);
	const UImage* Background = Cast<UImage>(Rig.Template->FindPart(TEXT("Background")));
	if (TestNotNull(TEXT("the Background is an image"), Background))
	{
		const FBox2f Region = Background->GetBrush().GetUVRegion();
		TestTrue(TEXT("its picture draws a part of itself"), Region.bIsValid);
		TestEqual(TEXT("from an eighth in"), Region.Min.X, 0.125f, 0.001f);
		TestEqual(TEXT("to an eighth from its right edge"), Region.Max.X, 0.875f, 0.001f);
		TestEqual(TEXT("its whole height: top"), Region.Min.Y, 0.f, 0.001f);
		TestEqual(TEXT("its whole height: bottom"), Region.Max.Y, 1.f, 0.001f);
	}
	if (!Rig.Paint(1920.f)) return false;
	if (Background)
	{
		const FBox2f Region = Background->GetBrush().GetUVRegion();
		TestTrue(TEXT("on a 16:9 stage it draws whole"), Region.Min.Equals(FVector2f(0.f, 0.f), 0.001f) && Region.Max.Equals(FVector2f(1.f, 1.f), 0.001f));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowVisualNovelPicturesStillBuildingTest, "StoryFlow.Templates.VisualNovel.PicturesStillBuilding",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowVisualNovelPicturesStillBuildingTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowVisualNovelTemplateTests;

	FTemplateRig Rig;
	if (!Ready(*this, Rig)) return false;
	Rig.Template->PressKey(EKeys::SpaceBar);
	if (!TestEqual(TEXT("Space reaches the speaker's line"), NodeOn(Rig), FString(Speaker))) return false;

	// The component loads a line's pictures as it shows the line, and a picture the editor had not loaded yet is
	// still building then: until it is built it answers with the size of the engine's stand-in, a 32 px square
	const FBackgroundTextureBuilds InTheBackground;
	const TStrongObjectPtr<UTexture2D> Backdrop(BuiltTexture(1920, 1080, FColor(40, 60, 90)));
	const TStrongObjectPtr<UTexture2D> Mara(BuiltTexture(800, 1200, FColor(200, 170, 150)));
	if (!TestTrue(TEXT("the backdrop is still building when it is shown"), Backdrop->IsCompiling())
		|| !TestTrue(TEXT("the portrait is still building when it is shown"), Mara->IsCompiling()))
	{
		return false;
	}
	FStoryFlowDialogueState State = Rig.W.Component->GetCurrentDialogue();
	State.Image = Backdrop.Get();
	State.Character.Image = Mara.Get();
	Rig.Show(State);

	// The backdrop covers a 4:3 stage as the 16:9 picture it is, an eighth cropped from each side, and not as a square
	if (!Rig.Paint(1440.f)) return false;
	const UImage* Background = Cast<UImage>(Rig.Template->FindPart(TEXT("Background")));
	if (TestNotNull(TEXT("the Background is an image"), Background))
	{
		const FBox2f Region = Background->GetBrush().GetUVRegion();
		TestEqual(TEXT("the backdrop draws from an eighth in"), Region.Min.X, 0.125f, 0.001f);
		TestEqual(TEXT("to an eighth from its right edge"), Region.Max.X, 0.875f, 0.001f);
		TestEqual(TEXT("its whole height: top"), Region.Min.Y, 0.f, 0.001f);
		TestEqual(TEXT("its whole height: bottom"), Region.Max.Y, 1.f, 0.001f);
	}

	// The tall portrait fills its square's height at its own shape, and not the whole square (section 3, Portrait)
	if (!Rig.Paint(1920.f)) return false;
	ExpectRect(*this, Rig, TEXT("PortraitImage"), 1920.0, FStoryFlowWheelRect{ 618.0, 54.0, 684.0, 1026.0 }, Exact, false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowVisualNovelTextTest, "StoryFlow.Templates.VisualNovel.Text",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowVisualNovelTextTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowVisualNovelTemplateTests;

	FTemplateRig Rig;
	if (!Ready(*this, Rig)) return false;
	const FStoryFlowDialogueState First = Rig.W.Component->GetCurrentDialogue();
	const UTextBlock* Line = Cast<UTextBlock>(Rig.Template->FindPart(TEXT("Line")));
	const UTextBlock* SpeakerName = Cast<UTextBlock>(Rig.Template->FindPart(TEXT("SpeakerName")));
	if (!TestNotNull(TEXT("the Line is a text block"), Line) || !TestNotNull(TEXT("SpeakerName is a text block"), SpeakerName)) return false;

	// Story text shows as written: nothing reads markup from it (Review Focus 4)
	FStoryFlowDialogueState State = First;
	State.Text = TEXT("<b>x</b> </> <img id=\"a\"/> &lt; {x}");
	State.Character.Name = TEXT("<b>Mara</b>");
	Rig.Show(State);
	if (!Rig.Paint(1920.f)) return false;
	TestEqual(TEXT("a line that looks like markup shows exactly as written"), LineTextOf(Rig), State.Text);
	TestEqual(TEXT("and so does a name"), SpeakerName->GetText().ToString(), State.Character.Name);

	// Line breaks stay, a CRLF or a lone CR as one, and the text blocks follow on lines of their own
	State = First;
	State.Text = TEXT("One\nTwo\r\nThree\rFour  five");
	Rig.Show(State);
	if (!Rig.Paint(1920.f)) return false;
	TestEqual(TEXT("a line with breaks keeps them"), LineTextOf(Rig), FString(TEXT("One\nTwo\nThree\nFour  five")));
	const float FourLines = Line->GetDesiredSize().Y;
	State.Text = TEXT("One");
	Rig.Show(State);
	if (!Rig.Paint(1920.f)) return false;
	const float OneLine = Line->GetDesiredSize().Y;
	AddInfo(FString::Printf(TEXT("one Line line is %.2f du tall"), OneLine));
	TestEqual(TEXT("and lays them out as four lines"), FourLines, 4.f * OneLine, 1.f);

	State = First;
	State.Text = TEXT("The rain had not stopped.");
	for (const TCHAR* Block : { TEXT("A door creaks."), TEXT(""), TEXT("Somewhere, a bell.") })
	{
		FStoryFlowDialogueOption& Added = State.TextBlocks.AddDefaulted_GetRef();
		Added.Text = Block;
	}
	Rig.Show(State);
	TestEqual(TEXT("the text blocks follow the line, each on its own line, an empty one taking none"), LineTextOf(Rig),
		FString(TEXT("The rain had not stopped.\nA door creaks.\nSomewhere, a bell.")));
	State.Text.Reset();
	Rig.Show(State);
	TestEqual(TEXT("with no text the first block starts the Line"), LineTextOf(Rig), FString(TEXT("A door creaks.\nSomewhere, a bell.")));

	// A nine-line text shows all nine lines: the box grows upward to hold them, its bottom on the stage's
	State = First;
	TArray<FString> Lines;
	for (int32 Index = 1; Index <= 9; ++Index) Lines.Add(FString::Printf(TEXT("WWWWWWWW line %d"), Index));
	State.Text = FString::Join(Lines, TEXT("\n"));
	Rig.Show(State);
	if (!Rig.Paint(1920.f)) return false;
	const TOptional<FStoryFlowWheelRect> Grown = Rig.RectOf(TEXT("TextBox"));
	if (!TestTrue(TEXT("the TextBox shows"), Grown.IsSet())) return false;
	AddInfo(FString::Printf(TEXT("nine lines make the TextBox %.2f du tall"), Grown->H));
	TestTrue(TEXT("nine lines grow the TextBox past 300 du"), Grown->H > 300.0 + 2.0);
	TestEqual(TEXT("and it keeps its bottom on the stage's"), Grown->Y + Grown->H, 1080.0, Exact);
	ExpectRect(*this, Rig, TEXT("Line"), 1920.0, FStoryFlowWheelRect{ 48.0, Grown->Y + 28.0, 1768.0, 9.0 * OneLine }, TextSized);
	TArray<FColor> Pixels;
	if (!TestTrue(TEXT("the nine lines draw at 1920x1080"), Rig.Draw(FIntPoint(1920, 1080), 1.f, &Pixels))) return false;
	const int32 Ninth = FMath::RoundToInt(Grown->Y + 28.0 + 8.0 * OneLine);
	const int32 NinthLuma = BrightestLuma(Pixels, 1920, 48, Ninth, 400, FMath::Min(Ninth + FMath::RoundToInt(OneLine), 1080));
	AddInfo(FString::Printf(TEXT("the ninth line's band reads luma %d"), NinthLuma));
	TestTrue(TEXT("the ninth line draws"), NinthLuma > 128);

	// A word longer than the box breaks inside it, keeping the box
	State.Text = FString::ChrN(300, TEXT('W'));
	Rig.Show(State);
	if (!Rig.Paint(1920.f)) return false;
	TestTrue(TEXT("a 300-character word breaks onto more lines"), Line->GetDesiredSize().Y > 1.5f * OneLine);
	const TOptional<FStoryFlowWheelRect> Broken = Rig.RectOf(TEXT("Line"));
	if (TestTrue(TEXT("the broken word's Line shows"), Broken.IsSet()))
	{
		TestEqual(TEXT("and keeps the box's width: x"), Broken->X, 48.0, Exact);
		TestEqual(TEXT("and keeps the box's width: width"), Broken->W, 1768.0, Exact);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowVisualNovelNoTypewriterTest, "StoryFlow.Templates.VisualNovel.NoTypewriter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowVisualNovelNoTypewriterTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowVisualNovelTemplateTests;

	FTemplateRig Rig;
	if (!Ready(*this, Rig)) return false;
	UStoryFlowTemplateWidget* Template = Rig.Template;
	Template->FinishReveal();
	Template->PressKey(EKeys::SpaceBar);
	Template->PressKey(EKeys::SpaceBar);
	if (!TestEqual(TEXT("Space twice reaches three options"), NodeOn(Rig), FString(ThreeOptions))) return false;
	UWidget* Line = Template->FindPart(TEXT("Line"));
	UWidget* Options = Template->FindPart(TEXT("Options"));
	if (!TestNotNull(TEXT("the Line is a part"), Line) || !TestNotNull(TEXT("Options is a part"), Options)) return false;

	// UE13: no typewriter, so right after a new line the Line holds the whole text, at full opacity
	TestEqual(TEXT("the Line holds the whole text at once"), LineTextOf(Rig), Rig.W.Component->GetCurrentDialogue().Text);
	TestEqual(TEXT("and shows at full opacity"), Line->GetRenderOpacity(), 1.f);
	// while its options fade in with it, taking no key, click or wheel until they show
	TestEqual(TEXT("the options start clear"), Options->GetRenderOpacity(), 0.f);
	TestFalse(TEXT("and the template is not settled"), Template->IsSettled());
	const int32 Logged = Rig.W.Component->GetDialogueLog().Num();
	TestTrue(TEXT("1 is the template's key while they fade"), Template->PressKey(EKeys::One));
	TestTrue(TEXT("Down too"), Template->PressKey(EKeys::Down));
	// One draw lays the rows out without ending the fade, as Paint's second pass would
	if (!TestTrue(TEXT("the fading options draw"), Rig.Draw(FIntPoint(1920, 1080), 1.f))) return false;
	TestFalse(TEXT("and still fade"), Template->IsSettled());
	Rig.PressAt(TEXT("Option1"), FVector2D(200.0, 20.0));
	Rig.ReleaseAt(TEXT("Option1"), FVector2D(200.0, 20.0));
	TestEqual(TEXT("but neither a key nor a click chooses while they fade"), NodeOn(Rig), FString(ThreeOptions));
	TestEqual(TEXT("nor logs a reply"), Rig.W.Component->GetDialogueLog().Num(), Logged);
	TestEqual(TEXT("nor highlights a row"), Template->GetHighlight(), -1);

	// An update of the same line mid-fade keeps the options fading and refusing input
	Template->StepFades(0.09f);
	const float Midway = Options->GetRenderOpacity();
	TestTrue(FString::Printf(TEXT("half way the options are part shown (%.3f)"), Midway), Midway > 0.f && Midway < 1.f);
	Rig.Show(Rig.W.Component->GetCurrentDialogue());
	TestEqual(TEXT("an update of the line keeps its text whole"), LineTextOf(Rig), Rig.W.Component->GetCurrentDialogue().Text);
	TestFalse(TEXT("and its options still fading"), Template->IsSettled());
	Template->PressKey(EKeys::One);
	TestEqual(TEXT("so 1 still chooses nothing"), NodeOn(Rig), FString(ThreeOptions));

	// The fade ends at 0.18 s, the options whole; then they take input
	Template->StepFades(0.1f);
	TestTrue(TEXT("after 0.18 s the template settles"), Template->IsSettled());
	TestEqual(TEXT("with the options whole"), Options->GetRenderOpacity(), 1.f);
	Template->PressKey(EKeys::One);
	TestEqual(TEXT("and 1 chooses option 1"), LastReply(Rig), FString(TEXT("Tell me what happened.")));
	TestEqual(TEXT("which leads to six options"), NodeOn(Rig), FString(SixOptions));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowVisualNovelStageTest, "StoryFlow.Templates.VisualNovel.Stage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowVisualNovelStageTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowVisualNovelTemplateTests;

	const FPictures Pictures;
	FTemplateRig Rig;
	if (!ReadyAtThreeOptions(*this, Rig)) return false;
	// UP9: on a 1080x1920 screen the stage is 607.5 du wide. The box, the plate, the Line, Leave, Back and Continue stay
	// where W places them; the Portrait's square keeps its size, centred, running past the stage's edges, and the option
	// list its 900 du at the Line's left while the box's content is that wide, narrowing to the content's width past that
	for (const double Width : { 1440.0, 2520.0, 607.5, 1920.0 })
	{
		if (!ShowWithPictures(*this, Rig, Pictures, static_cast<float>(Width))) return false;
		const double Centre = Width / 2.0;
		ExpectRect(*this, Rig, TEXT("Background"), Width, FStoryFlowWheelRect{ 0.0, 0.0, Width, 1080.0 }, Exact);
		ExpectRect(*this, Rig, TEXT("Portrait"), Width, FStoryFlowWheelRect{ Centre - 513.0, 54.0, 1026.0, 1026.0 }, Exact, false);
		ExpectRect(*this, Rig, TEXT("TextBox"), Width, FStoryFlowWheelRect{ 0.0, 780.0, Width, 300.0 }, Exact);
		ExpectRect(*this, Rig, TEXT("Line"), Width, FStoryFlowWheelRect{ 48.0, 808.0, Width - 152.0, LineHeight }, TextSized);
		ExpectRect(*this, Rig, TEXT("Speaker"), Width, FStoryFlowWheelRect{ 48.0, 758.0, MaraPlate, 44.0 }, TextSized);
		const double Column = FMath::Min(900.0, Width - 96.0);
		ExpectRect(*this, Rig, TEXT("Options"), Width, FStoryFlowWheelRect{ 48.0, 856.0, Column, 128.0 }, Exact);
		ExpectRect(*this, Rig, TEXT("Option3"), Width, FStoryFlowWheelRect{ 48.0, 944.0, Column, 40.0 }, Exact);
		ExpectRect(*this, Rig, TEXT("Back"), Width, FStoryFlowWheelRect{ Width - 80.0, 856.0, 32.0, 32.0 }, Exact);
		ExpectRect(*this, Rig, TEXT("Leave"), Width, FStoryFlowWheelRect{ Width - 80.0, 808.0, 32.0, 32.0 }, Exact);
	}
	// Continue shows on the next line, at the narrow stage's right edge too
	Rig.Template->FinishReveal();
	FStoryFlowDialogueState Going = Rig.W.Component->GetCurrentDialogue();
	Going.Options.Reset();
	Going.bCanAdvance = true;
	Rig.Show(Going);
	for (const double Width : { 607.5, 1920.0 })
	{
		if (!Rig.Paint(static_cast<float>(Width))) return false;
		ExpectRect(*this, Rig, TEXT("Continue"), Width, FStoryFlowWheelRect{ Width - 80.0, 1020.0, 32.0, 32.0 }, Exact);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowVisualNovelKeysTest, "StoryFlow.Templates.VisualNovel.Keys",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowVisualNovelKeysTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowVisualNovelTemplateTests;

	FTemplateRig Rig;
	if (!ReadyAtThreeOptions(*this, Rig)) return false;
	UStoryFlowTemplateWidget* Template = Rig.Template;
	Template->FinishReveal();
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

	// A click on the stage on a line with options goes nowhere; Continue does not show
	TestTrue(TEXT("a click on the box is the template's"), Rig.PressAt(TEXT("TextBox"), FVector2D(400.0, 150.0)).IsEventHandled());
	Rig.ReleaseAt(TEXT("TextBox"), FVector2D(400.0, 150.0));
	TestEqual(TEXT("and goes nowhere on a line with options"), NodeOn(Rig), FString(ThreeOptions));

	Template->PressKey(EKeys::Two);
	TestEqual(TEXT("2 chooses option 2"), LastReply(Rig), FString(TEXT("I brought what you asked for.")));
	TestEqual(TEXT("which leads to six options"), NodeOn(Rig), FString(SixOptions));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowVisualNovelContinueTest, "StoryFlow.Templates.VisualNovel.Continue",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowVisualNovelContinueTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowVisualNovelTemplateTests;

	const FPictures Pictures;
	FTemplateRig Rig;
	if (!Ready(*this, Rig)) return false;
	UWidget* Continue = Rig.Template->FindPart(TEXT("Continue"));
	if (!TestNotNull(TEXT("Continue is a part"), Continue)) return false;
	TestTrue(TEXT("a line that can advance shows Continue, which takes no hits"), IsVisibility(Continue, ESlateVisibility::HitTestInvisible));

	// A click on Continue, the portrait or the plate falls through to the template and advances (E11)
	Rig.Template->FinishReveal();
	TestTrue(TEXT("a click on Continue is the template's"), Rig.PressAt(TEXT("Continue"), FVector2D(16.0, 16.0)).IsEventHandled());
	Rig.ReleaseAt(TEXT("Continue"), FVector2D(16.0, 16.0));
	TestEqual(TEXT("and advances the line"), NodeOn(Rig), FString(Speaker));
	if (!ShowWithPictures(*this, Rig, Pictures)) return false;
	TestTrue(TEXT("a click on the portrait is the template's"), Rig.PressAt(TEXT("Portrait"), FVector2D(513.0, 300.0)).IsEventHandled());
	Rig.ReleaseAt(TEXT("Portrait"), FVector2D(513.0, 300.0));
	TestEqual(TEXT("and advances the line"), NodeOn(Rig), FString(ThreeOptions));

	// A line waiting for audio that does not play shows it once the tick notices
	FStoryFlowDialogueState Going = Rig.W.Component->GetCurrentDialogue();
	Going.Options.Reset();
	Going.bCanAdvance = true;
	Going.bAudioAdvanceOnEnd = true;
	Going.bAudioAllowSkip = false;
	Rig.Show(Going);
	if (!Rig.Paint(1920.f)) return false;
	TestTrue(TEXT("a line waiting for audio that does not play shows Continue"), IsVisibility(Continue, ESlateVisibility::HitTestInvisible));

	Going.bCanAdvance = false;
	Rig.Show(Going);
	if (!Rig.Paint(1920.f)) return false;
	TestTrue(TEXT("a line that can't advance collapses Continue"), IsVisibility(Continue, ESlateVisibility::Collapsed));
	ExpectAbsent(*this, Rig, TEXT("Continue"), TEXT("on a line that can't advance"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowVisualNovelFillTest, "StoryFlow.Templates.VisualNovel.Fill",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowVisualNovelFillTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowVisualNovelTemplateTests;

	FTemplateRig Rig;
	if (!ReadyAtThreeOptions(*this, Rig)) return false;
	Rig.Template->FinishReveal();
	TArray<FColor> Pixels;
	if (!TestTrue(TEXT("the options line draws at 1920x1080"), Rig.Draw(FIntPoint(1920, 1080), 1.f, &Pixels))) return false;

	// The story has no pictures, so the fills draw over black as a browser blends the sheet's colours (UP13): the box's
	// #080a0ed1 reads (7, 8, 11) and an unlit row's #ffffff12 over it (25, 25, 28); the stage above them stays clear
	ExpectPixel(*this, Pixels, 1920, 1000, 1066, FColor(7, 8, 11), TEXT("the TextBox"));
	ExpectPixel(*this, Pixels, 1920, 1880, 790, FColor(7, 8, 11), TEXT("the TextBox's top right"));
	ExpectPixel(*this, Pixels, 1920, 900, 876, FColor(25, 25, 28), TEXT("Option1's right end, unlit"));
	ExpectPixel(*this, Pixels, 1920, 1000, 300, FColor(0, 0, 0), TEXT("the stage above the options"));
	// The plate is opaque #e2b04a
	ExpectPixel(*this, Pixels, 1920, 52, 762, FColor(226, 176, 74), TEXT("the name plate's corner"));
	// and the name draws on it in #14171c: the plate reads luma 181, the name's glyphs near 22. The probe's brightest-pixel
	// check passes on the gold alone, so this is what proves the name reaches the frame
	const TOptional<FStoryFlowWheelRect> Name = Rig.RectOf(TEXT("SpeakerName"));
	if (TestTrue(TEXT("the speaker's name shows"), Name.IsSet() && Name->W > 0.0 && Name->H > 0.0))
	{
		const int32 NameLuma = DarkestLuma(Pixels, 1920, FMath::FloorToInt32(Name->X), FMath::FloorToInt32(Name->Y),
			FMath::CeilToInt32(Name->X + Name->W), FMath::CeilToInt32(Name->Y + Name->H));
		AddInfo(FString::Printf(TEXT("the name's darkest pixel reads luma %d"), NameLuma));
		TestTrue(FString::Printf(TEXT("the name draws dark on the plate (darkest luma %d, under 60)"), NameLuma), NameLuma < 60);
	}

	// The highlighted row wears the gold #e2b04a, the plate's
	Rig.Template->PressKey(EKeys::Down);
	if (!TestEqual(TEXT("Down highlights option 1"), Rig.Template->GetHighlight(), 0)) return false;
	if (!TestTrue(TEXT("the highlighted row draws"), Rig.Draw(FIntPoint(1920, 1080), 1.f, &Pixels))) return false;
	ExpectPixel(*this, Pixels, 1920, 900, 876, FColor(226, 176, 74), TEXT("Option1's right end, highlighted"));
	ExpectPixel(*this, Pixels, 1920, 900, 920, FColor(25, 25, 28), TEXT("Option2's right end, unlit"));
	// and nothing draws past the 900 du column
	ExpectPixel(*this, Pixels, 1920, 1000, 876, FColor(7, 8, 11), TEXT("the box right of Option1"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowVisualNovelPressedTest, "StoryFlow.Templates.VisualNovel.Pressed",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowVisualNovelPressedTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowVisualNovelTemplateTests;

	FTemplateRig Rig;
	if (!ReadyAtThreeOptions(*this, Rig)) return false;
	Rig.Template->FinishReveal();
	if (!TestTrue(TEXT("the options line paints"), Rig.Paint(1920.f))) return false;
	UStoryFlowTemplateOptionRow* Row = Cast<UStoryFlowTemplateOptionRow>(Rig.Template->FindPart(TEXT("Option1")));
	if (!TestTrue(TEXT("Option1 is a row with its Fill and Label"), Row && Row->Fill && Row->Label)) return false;
	const FLinearColor Gold = FLinearColor::FromSRGBColor(FColor(0xe2, 0xb0, 0x4a, 0xff));
	const FLinearColor DarkGold = FLinearColor::FromSRGBColor(FColor(0xc9, 0x9a, 0x3c, 0xff));
	const FLinearColor Ink = FLinearColor::FromSRGBColor(FColor(0x14, 0x17, 0x1c, 0xff));
	const auto FillIs = [Row](const FLinearColor& Want) { return Row->Fill->GetBrushColor().Equals(Want, 0.0005f); };
	const auto TextIs = [Row](const FLinearColor& Want) { return Row->Label->GetColorAndOpacity().GetSpecifiedColor().Equals(Want, 0.0005f); };

	// The pointer lights the row gold, and a press on it darkens the gold to the template's pressed #c99a3c
	Rig.PointerEnter(TEXT("Option1"));
	TestTrue(TEXT("the hovered row wears the gold #e2b04a"), FillIs(Gold));
	TestTrue(TEXT("a press on the row is its button's"), Rig.PressAt(TEXT("Option1"), FVector2D(200.0, 20.0)).IsEventHandled());
	TestTrue(FString::Printf(TEXT("the pressed row wears #c99a3c, not %s"), *Row->Fill->GetBrushColor().ToString()), FillIs(DarkGold));
	TestTrue(TEXT("with the #14171c text"), TextIs(Ink));
	TArray<FColor> Pixels;
	if (TestTrue(TEXT("the pressed row draws"), Rig.Draw(FIntPoint(1920, 1080), 1.f, &Pixels)))
	{
		ExpectPixel(*this, Pixels, 1920, 900, 876, FColor(201, 154, 60), TEXT("Option1's right end, pressed"));
	}

	// Released, the row is lit gold again and nothing was chosen, the release falling off the button
	Rig.ReleaseAt(TEXT("Option1"), FVector2D(200.0, 20.0));
	TestTrue(TEXT("released, the row wears the gold again"), FillIs(Gold));
	TestEqual(TEXT("and the release chose nothing"), NodeOn(Rig), FString(ThreeOptions));

	// A press dragged off the row leaves it unlit, its button still held
	Rig.PointerEnter(TEXT("Option1"));
	Rig.PressAt(TEXT("Option1"), FVector2D(200.0, 20.0));
	TestTrue(TEXT("pressed again, the row wears #c99a3c"), FillIs(DarkGold));
	Rig.PointerLeave(TEXT("Option1"));
	TestTrue(FString::Printf(TEXT("dragged off, the row wears its normal fill, not %s"), *Row->Fill->GetBrushColor().ToString()), FillIs(Row->NormalFill));
	TestTrue(TEXT("and its normal text"), TextIs(Row->NormalText));
	Rig.ReleaseAt(TEXT("Option1"), FVector2D(200.0, 20.0));
	TestEqual(TEXT("and nothing was chosen"), NodeOn(Rig), FString(ThreeOptions));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowVisualNovelLookTest, "StoryFlow.Templates.VisualNovel.Look",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowVisualNovelLookTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowVisualNovelTemplateTests;

	FTemplateRig Rig;
	if (!ReadyAtThreeOptions(*this, Rig)) return false;
	const UStoryFlowVisualNovelWidget* Template = Cast<UStoryFlowVisualNovelWidget>(Rig.Template);
	const UStoryFlowTemplateOptionRow* Row = Cast<UStoryFlowTemplateOptionRow>(Rig.Template->FindPart(TEXT("Option1")));
	const UTextBlock* Line = Cast<UTextBlock>(Rig.Template->FindPart(TEXT("Line")));
	const UTextBlock* SpeakerName = Cast<UTextBlock>(Rig.Template->FindPart(TEXT("SpeakerName")));
	const UBorder* TextBox = Cast<UBorder>(Rig.Template->FindPart(TEXT("TextBox")));
	const UBorder* Plate = Cast<UBorder>(Rig.Template->FindPart(TEXT("Speaker")));
	if (!TestNotNull(TEXT("the template is a Visual Novel"), Template) || !TestTrue(TEXT("Option1 is a row with its Label"), Row && Row->Label)
		|| !TestTrue(TEXT("the Line and SpeakerName are text blocks"), Line && SpeakerName)
		|| !TestTrue(TEXT("the TextBox and the Speaker plate are borders"), TextBox && Plate))
	{
		return false;
	}

	// The WBP sets every colour the sheet gives (section 3); the row class's own are white, so none comes from C++
	const auto Srgb = [](const uint32 Hex)
	{
		return FLinearColor::FromSRGBColor(FColor(static_cast<uint8>(Hex >> 24), static_cast<uint8>(Hex >> 16), static_cast<uint8>(Hex >> 8),
			static_cast<uint8>(Hex)));
	};
	const UStoryFlowTemplateOptionRow* BareRow = GetDefault<UStoryFlowTemplateOptionRow>();
	struct FCase { const TCHAR* Name; FLinearColor Got; FLinearColor Want; };
	const FCase Cases[] = {
		{ TEXT("the TextBox's fill"), TextBox->Background.TintColor.GetSpecifiedColor(), Srgb(0x080a0ed1) },
		{ TEXT("the plate's fill"), Plate->Background.TintColor.GetSpecifiedColor(), Srgb(0xe2b04aff) },
		{ TEXT("the Line's text"), Line->GetColorAndOpacity().GetSpecifiedColor(), Srgb(0xf2f4f8ff) },
		{ TEXT("the name's text"), SpeakerName->GetColorAndOpacity().GetSpecifiedColor(), Srgb(0x14171cff) },
		{ TEXT("a row's normal fill"), Row->NormalFill, Srgb(0xffffff12) },
		{ TEXT("a row's highlight fill"), Row->HighlightFill, Srgb(0xe2b04aff) },
		{ TEXT("a row's pressed fill"), Row->PressedFill, Srgb(0xc99a3cff) },
		{ TEXT("a row's disabled fill"), Row->DisabledFill, Srgb(0xffffff08) },
		{ TEXT("a row's normal text"), Row->NormalText, Srgb(0xf2f4f8ff) },
		{ TEXT("a row's highlight text"), Row->HighlightText, Srgb(0x14171cff) },
		{ TEXT("a row's pressed text"), Row->PressedText, Srgb(0x14171cff) },
		{ TEXT("a row's disabled text"), Row->DisabledText, Srgb(0xf2f4f866) } };
	for (const FCase& Case : Cases)
	{
		TestTrue(FString::Printf(TEXT("%s is the sheet's %s, not %s"), Case.Name, *Case.Want.ToString(), *Case.Got.ToString()), Case.Got.Equals(Case.Want, 0.0005f));
	}
	for (const FLinearColor& Default : { BareRow->NormalFill, BareRow->HighlightFill, BareRow->PressedFill, BareRow->DisabledFill,
		BareRow->NormalText, BareRow->HighlightText, BareRow->PressedText, BareRow->DisabledText })
	{
		TestTrue(FString::Printf(TEXT("the row class's own colour is white, %s"), *Default.ToString()), Default.Equals(FLinearColor::White));
	}

	// Fonts in points: the Line Rubik Regular 22, the name Rubik Bold 20, a row's label Rubik Regular 18
	const auto IsFont = [](const FSlateFontInfo& Font, const TCHAR* Name, const float Size)
	{
		return Font.FontObject && Font.FontObject->GetName() == Name && FMath::IsNearlyEqual(Font.Size, Size, 0.001f);
	};
	TestTrue(TEXT("the Line is Rubik Regular at 22 pt"), IsFont(Line->GetFont(), TEXT("Rubik_Regular"), 22.f));
	TestTrue(TEXT("the name is Rubik Bold at 20 pt"), IsFont(SpeakerName->GetFont(), TEXT("Rubik_Bold"), 20.f));
	TestTrue(TEXT("a row's label is Rubik Regular at 18 pt"), IsFont(Row->Label->GetFont(), TEXT("Rubik_Regular"), 18.f));

	// A row is a plain fill with no icon, its label 16 du in from either side
	TestNull(TEXT("a row draws no icon"), Row->GetWidgetFromName(TEXT("Icon")));
	if (const UButtonSlot* LabelSlot = Cast<UButtonSlot>(Row->Label->Slot); TestNotNull(TEXT("a row's label sits in its Button"), LabelSlot))
	{
		TestTrue(TEXT("16 du in from either side"), LabelSlot->GetPadding() == FMargin(16.f, 0.f, 16.f, 0.f));
	}
	const TOptional<FStoryFlowWheelRect> LabelRect = Rig.RectOf(TEXT("Option1"));
	if (TestTrue(TEXT("Option1 shows"), LabelRect.IsSet())) TestEqual(TEXT("a row is 40 du tall"), LabelRect->H, 40.0, Exact);

	// The Line wraps 4 du short of its box, at W - 156 (section 7, item 4); UTextLayoutWidget's Margin has no getter in 5.3
	const FStructProperty* MarginProperty = FindFProperty<FStructProperty>(UTextLayoutWidget::StaticClass(), TEXT("Margin"));
	if (TestNotNull(TEXT("a text block has a Margin"), MarginProperty))
	{
		const FMargin& Margin = *MarginProperty->ContainerPtrToValuePtr<FMargin>(Line);
		TestTrue(FString::Printf(TEXT("the Line keeps 4 du free at its right and none elsewhere, not (%.2f, %.2f, %.2f, %.2f)"), Margin.Left, Margin.Top,
			Margin.Right, Margin.Bottom), Margin == FMargin(0.f, 0.f, 4.f, 0.f));
		TestTrue(TEXT("and wraps"), Line->GetAutoWrapText());
	}

	// The plate is 44.004 du tall whatever the name's own line height (section 7, item 11)
	const TOptional<FStoryFlowWheelRect> Shown = Rig.RectOf(TEXT("Speaker"));
	if (TestTrue(TEXT("the plate shows"), Shown.IsSet())) TestEqual(TEXT("the plate is 44.004 du tall"), Shown->H, 44.004, 0.01);

	// No line fade and the options' 0.18 s, set in the WBP
	TestEqual(TEXT("a new line shows at once"), Template->LineFadeDuration, 0.f);
	TestEqual(TEXT("its options fade in over 0.18 s"), Template->OptionsFadeDuration, 0.18f, 0.0001f);
	TestEqual(TEXT("its rows stand 4 du apart"), Template->RowGap, 4.f);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
