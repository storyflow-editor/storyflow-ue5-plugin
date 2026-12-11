// Copyright 2026 StoryFlow. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "StoryFlowTemplateTestKit.h"
#include "StoryFlowWidgetSpy.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/PanelWidget.h"
#include "Components/StoryFlowComponent.h"
#include "Components/TextBlock.h"
#include "Data/StoryFlowDialogueLogTypes.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Logging/MessageLog.h"
#include "Misc/EngineVersionComparison.h"
#include "UI/Templates/StoryFlowTemplateTween.h"
#include "UObject/Script.h"

// FBlueprintExceptionInfo and EBlueprintExceptionType moved out of UObject/Script.h
// into their own header in 5.4; Script.h only forward-declares them since.
#if !UE_VERSION_OLDER_THAN(5, 4, 0)
#include "Blueprint/BlueprintExceptionInfo.h"
#endif

/**
 * The dialogue template base, on the kit's test template bound to a real component on the fixture's parity and revisit
 * stories: Back, Leave, the keys, hover, clicks, line audio, binding again, fades cut short, the player's input, the
 * frame's width, option rows, text and the fade curves.
 */
namespace StoryFlowTemplateBaseTests
{
	using namespace StoryFlowTemplateTests;

	UStoryFlowTestTemplate* TestTemplateOf(const FTemplateRig& Rig)
	{
		return Cast<UStoryFlowTestTemplate>(Rig.Template);
	}

	/** A rig on Case with the test template, started and painted at 1920 du. */
	bool Ready(FAutomationTestBase& Test, FTemplateRig& Rig, const TCHAR* Case = TEXT("parity"), const bool bRollback = true)
	{
		if (!CanPaint(Test) || !Rig.Init(Test, Case, UStoryFlowTestTemplate::StaticClass(), bRollback)) return false;
		Rig.Start();
		return Test.TestNotNull(TEXT("starting a dialogue makes the test template"), TestTemplateOf(Rig))
			&& Test.TestTrue(TEXT("the template paints"), Rig.Paint(1920.f));
	}

	FModifierKeysState Held(const bool bControl, const bool bAlt, const bool bCommand)
	{
		return FModifierKeysState(false, false, bControl, false, bAlt, false, bCommand, false, false);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowTemplateBaseBackTest, "StoryFlow.Templates.Base.Back",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowTemplateBaseBackTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowTemplateBaseTests;

	{
		FTemplateRig Rig;
		if (!Ready(*this, Rig)) return false;
		UStoryFlowTemplateWidget* Template = Rig.Template;
		UButton* Back = Template->Back;
		TestTrue(TEXT("Back is hidden on the first line"), IsVisibility(Back, ESlateVisibility::Hidden));
		TestFalse(TEXT("the base leaves Back disabled on the first line"), Back->GetIsEnabled());
		TestFalse(TEXT("a hidden Back is not drawn"), Rig.RectOf(TEXT("Back")).IsSet());

		Template->PressKey(EKeys::SpaceBar);
		TestEqual(TEXT("Space advances to the second line"), NodeOn(Rig), FString(Speaker));
		TestTrue(TEXT("Back shows once there is a line to go back to"), IsVisibility(Back, ESlateVisibility::Visible));
		TestTrue(TEXT("the base enables it then"), Back->GetIsEnabled());

		Template->SetBackAllowed(false);
		TestTrue(TEXT("Back hides when the game forbids it"), IsVisibility(Back, ESlateVisibility::Hidden));
		TestFalse(TEXT("the base disables a forbidden Back"), Back->GetIsEnabled());
		Template->SetBackAllowed(true);
		TestTrue(TEXT("Back shows again when the game allows it"), IsVisibility(Back, ESlateVisibility::Visible));
		TestTrue(TEXT("the base enables it again"), Back->GetIsEnabled());

		Back->OnClicked.Broadcast();
		TestEqual(TEXT("a Back click goes back to the first line"), NodeOn(Rig), FString(Narration));
		TestTrue(TEXT("Back hides with nothing left to go back to"), IsVisibility(Back, ESlateVisibility::Hidden));
		TestFalse(TEXT("the base disables it then"), Back->GetIsEnabled());
	}
	{
		FTemplateRig Rig;
		if (!Ready(*this, Rig, TEXT("parity"), false)) return false;
		Rig.Template->PressKey(EKeys::SpaceBar);
		TestEqual(TEXT("with rollback disabled Space still advances"), NodeOn(Rig), FString(Speaker));
		TestTrue(TEXT("Back stays hidden with rollback disabled"), IsVisibility(Rig.Template->Back, ESlateVisibility::Hidden));
		TestFalse(TEXT("the base leaves it disabled"), Rig.Template->Back->GetIsEnabled());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowTemplateBaseLeaveAndEscapeTest, "StoryFlow.Templates.Base.LeaveAndEscape",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowTemplateBaseLeaveAndEscapeTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowTemplateBaseTests;

	FTemplateRig Rig;
	if (!Ready(*this, Rig)) return false;
	UStoryFlowTemplateWidget* First = Rig.Template;
	First->Leave->OnClicked.Broadcast();
	TestFalse(TEXT("a Leave click ends the dialogue"), Rig.W.Component->IsDialogueActive());
	TestTrue(TEXT("the template hides at once"), IsVisibility(First, ESlateVisibility::Collapsed));
	TestFalse(TEXT("and hands the player's input back"), First->bOwnsInput);

	Rig.Start();
	if (!TestNotNull(TEXT("a new start makes a template"), Rig.Template)) return false;
	TestTrue(TEXT("Escape is the template's key"), Rig.Template->PressKey(EKeys::Escape));
	TestFalse(TEXT("Escape ends the dialogue"), Rig.W.Component->IsDialogueActive());
	TestFalse(TEXT("once the dialogue ended no key is the template's"), Rig.Template->PressKey(EKeys::Escape));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowTemplateBaseKeysTest, "StoryFlow.Templates.Base.Keys",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowTemplateBaseKeysTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowTemplateBaseTests;

	{
		// While the frame fades in at the start, the gamepad's south button chooses nothing, as Enter does
		FTemplateRig Revisit;
		if (!CanPaint(*this) || !Revisit.Init(*this, TEXT("revisit"), UStoryFlowTestTemplate::StaticClass())) return false;
		Revisit.Start();
		UStoryFlowTestTemplate* AtStart = TestTemplateOf(Revisit);
		if (!TestNotNull(TEXT("starting a dialogue with options makes the test template"), AtStart)) return false;
		AtStart->HighlightForTest(0);
		AtStart->StepFades(0.2f);
		TestTrue(TEXT("the south button is the template's while the frame fades in"), AtStart->PressKey(GamepadAccept()));
		TestEqual(TEXT("but chooses nothing yet"), AtStart->Shows.Num(), 1);
		AtStart->StepFades(0.3f);
		TestTrue(TEXT("the frame is in"), AtStart->IsSettled());
		AtStart->PressKey(GamepadAccept());
		TestEqual(TEXT("then the south button chooses the highlighted option"), AtStart->Shows.Num(), 2);
	}

	FTemplateRig Rig;
	if (!Ready(*this, Rig)) return false;
	UStoryFlowTemplateWidget* Template = Rig.Template;
	Template->PressKey(EKeys::SpaceBar);
	Template->PressKey(EKeys::SpaceBar);
	if (!TestEqual(TEXT("two advances reach the line with three options"), NodeOn(Rig), FString(ThreeOptions))) return false;
	TestFalse(TEXT("its options are fading in"), Template->IsSettled());

	// Every key the dialogue uses but Escape is the template's while the options fade in, and none of them acts
	const FKey Keys[] = {
		EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine,
		EKeys::NumPadOne, EKeys::NumPadTwo, EKeys::NumPadThree, EKeys::NumPadFour, EKeys::NumPadFive, EKeys::NumPadSix,
		EKeys::NumPadSeven, EKeys::NumPadEight, EKeys::NumPadNine, EKeys::Up, EKeys::Down, EKeys::Enter, EKeys::F, EKeys::SpaceBar };
	for (const FKey& Key : Keys)
	{
		TestTrue(FString::Printf(TEXT("%s is the template's key"), *Key.ToString()), Template->PressKey(Key));
	}
	TestEqual(TEXT("no key acts while the options fade in"), NodeOn(Rig), FString(ThreeOptions));
	TestEqual(TEXT("nor moves the highlight"), Template->GetHighlight(), -1);
	TestFalse(TEXT("G is the game's"), Template->PressKey(EKeys::G));

	if (!TestTrue(TEXT("the template paints"), Rig.Paint(1920.f))) return false;
	TestTrue(TEXT("7 is the template's key"), Template->PressKey(EKeys::Seven));
	TestEqual(TEXT("7 does nothing with three options"), NodeOn(Rig), FString(ThreeOptions));
	Template->PressKey(EKeys::SpaceBar);
	TestEqual(TEXT("Space does nothing on a line with options"), NodeOn(Rig), FString(ThreeOptions));
	Template->PressKey(EKeys::Enter);
	Template->PressKey(EKeys::F);
	TestEqual(TEXT("Enter and F do nothing without a highlight"), NodeOn(Rig), FString(ThreeOptions));

	Template->PressKey(EKeys::Down);
	TestEqual(TEXT("Down from none highlights the first option"), Template->GetHighlight(), 0);
	Template->PressKey(EKeys::Down);
	Template->PressKey(EKeys::Down);
	Template->PressKey(EKeys::Down);
	TestEqual(TEXT("Down stops at the last option"), Template->GetHighlight(), 2);

	// Through Slate: Ctrl, Alt or Command leave a key or the wheel to the game, a held key repeats only Up and Down
	TestFalse(TEXT("Up with Ctrl held is the game's"), Rig.KeyDown(EKeys::Up, Held(true, false, false)).IsEventHandled());
	TestFalse(TEXT("Up with Alt held is the game's"), Rig.KeyDown(EKeys::Up, Held(false, true, false)).IsEventHandled());
	TestFalse(TEXT("Up with Command held is the game's"), Rig.KeyDown(EKeys::Up, Held(false, false, true)).IsEventHandled());
	TestFalse(TEXT("the wheel with Ctrl held is the game's"), Rig.WheelOver(TEXT("Line"), 1.f, Held(true, false, false)).IsEventHandled());
	TestFalse(TEXT("the wheel with Command held is the game's"), Rig.WheelOver(TEXT("Line"), 1.f, Held(false, false, true)).IsEventHandled());
	TestEqual(TEXT("and none of them moves the highlight"), Template->GetHighlight(), 2);
	TestTrue(TEXT("the wheel over the stage is the template's"), Rig.WheelOver(TEXT("Line"), 1.f).IsEventHandled());
	TestEqual(TEXT("turned up it moves the highlight up"), Template->GetHighlight(), 1);
	Rig.WheelOver(TEXT("Line"), -1.f);
	TestEqual(TEXT("turned down it moves it down"), Template->GetHighlight(), 2);
	TestTrue(TEXT("a held F's repeat is the template's"), Rig.KeyDown(EKeys::F, FModifierKeysState(), true).IsEventHandled());
	TestEqual(TEXT("and chooses nothing"), NodeOn(Rig), FString(ThreeOptions));
	TestTrue(TEXT("a held Up's repeat is the template's"), Rig.KeyDown(EKeys::Up, FModifierKeysState(), true).IsEventHandled());
	TestEqual(TEXT("and moves the highlight"), Template->GetHighlight(), 1);
	TestTrue(TEXT("Down through Slate is the template's"), Rig.KeyDown(EKeys::Down).IsEventHandled());
	TestEqual(TEXT("and moves the highlight"), Template->GetHighlight(), 2);
	TestFalse(TEXT("G through Slate is the game's"), Rig.KeyDown(EKeys::G).IsEventHandled());

	Template->PressKey(EKeys::F);
	TestEqual(TEXT("F chooses the highlighted option"), LastReply(Rig), FString(TEXT("We should leave before dark.")));
	TestEqual(TEXT("which leads to the line with six options"), NodeOn(Rig), FString(SixOptions));
	TestEqual(TEXT("a key highlight does not carry into the next line"), Template->GetHighlight(), -1);
	Template->FinishReveal();
	Template->PressKey(EKeys::Up);
	TestEqual(TEXT("Up from none highlights the last option"), Template->GetHighlight(), 5);
	for (int32 Press = 0; Press < 6; ++Press) Template->PressKey(EKeys::Up);
	TestEqual(TEXT("Up stops at the first option"), Template->GetHighlight(), 0);
	Template->PressKey(EKeys::Enter);
	TestEqual(TEXT("Enter chooses the highlighted option"), LastReply(Rig), FString(TEXT("Stay here.")));
	TestEqual(TEXT("which leads to the last line"), NodeOn(Rig), FString(LastLine));
	TestTrue(TEXT("a held Space's repeat is the template's"), Rig.KeyDown(EKeys::SpaceBar, FModifierKeysState(), true).IsEventHandled());
	TestEqual(TEXT("and does not advance"), NodeOn(Rig), FString(LastLine));
	Template->PressKey(EKeys::SpaceBar);
	TestFalse(TEXT("Space advances a line that can advance, here to the end"), Rig.W.Component->IsDialogueActive());

	// The digits choose by their number, from the number row and the keypad
	Rig.Start();
	Template = Rig.Template;
	if (!TestNotNull(TEXT("a new start makes a template"), Template)) return false;
	Template->FinishReveal();
	Template->PressKey(EKeys::SpaceBar);
	Template->PressKey(EKeys::SpaceBar);
	Template->FinishReveal();
	Template->PressKey(EKeys::One);
	TestEqual(TEXT("1 chooses the first option"), LastReply(Rig), FString(TEXT("Tell me what happened.")));
	Template->FinishReveal();
	Template->PressKey(EKeys::NumPadTwo);
	TestEqual(TEXT("the keypad's 2 chooses the second option"), LastReply(Rig), FString(TEXT("Head for the river.")));
	TestEqual(TEXT("which leads to the last line"), NodeOn(Rig), FString(LastLine));
	TestTrue(TEXT("Escape is the template's key"), Template->PressKey(EKeys::Escape));
	TestFalse(TEXT("Escape leaves"), Rig.W.Component->IsDialogueActive());

	// The number row chooses by its place whatever its label, as AZERTY's top row gives Ampersand for 1
	Rig.Start();
	Template = Rig.Template;
	if (!TestNotNull(TEXT("another start makes a template"), Template)) return false;
	Template->FinishReveal();
	Template->PressKey(EKeys::SpaceBar);
	Template->PressKey(EKeys::SpaceBar);
	Template->FinishReveal();
	if (!TestEqual(TEXT("two advances reach the line with three options again"), NodeOn(Rig), FString(ThreeOptions))) return false;
	TestFalse(TEXT("Ampersand with no key code is the game's"), Rig.KeyDown(EKeys::Ampersand).IsEventHandled());
	TestEqual(TEXT("and chooses nothing"), NodeOn(Rig), FString(ThreeOptions));
#if PLATFORM_WINDOWS
	TestTrue(TEXT("Ampersand on the key of 1 is the template's"),
		Rig.KeyDown(EKeys::Ampersand, FModifierKeysState(), false, '1').IsEventHandled());
	TestEqual(TEXT("and chooses the first option"), LastReply(Rig), FString(TEXT("Tell me what happened.")));
#endif

	// A gamepad: the D-pad and the left stick move the highlight as Up and Down do, the south button advances as Space
	// does or chooses as Enter does, and the other directions are the template's, so Slate's navigation can't move the
	// focus away from it. The east button is left to the game.
	Rig.Start();
	UStoryFlowTestTemplate* Pad = TestTemplateOf(Rig);
	if (!TestNotNull(TEXT("a start for the gamepad makes a template"), Pad)) return false;
	TestTrue(TEXT("the south button is the template's"), Rig.KeyDown(GamepadAccept()).IsEventHandled());
	TestEqual(TEXT("it advances a line that can advance, while the frame fades in too"), NodeOn(Rig), FString(Speaker));
	Pad->FinishReveal();
	Pad->PressKey(GamepadAccept());
	if (!TestEqual(TEXT("and again to the line with three options"), NodeOn(Rig), FString(ThreeOptions))) return false;
	TestFalse(TEXT("its options are fading in"), Pad->IsSettled());
	Pad->HighlightForTest(1);
	TestTrue(TEXT("the south button is the template's while the options fade in"), Pad->PressKey(GamepadAccept()));
	TestEqual(TEXT("but chooses nothing then, though an option is highlighted"), NodeOn(Rig), FString(ThreeOptions));
	Pad->FinishReveal();

	TestTrue(TEXT("the D-pad's Down is the template's"), Rig.KeyDown(EKeys::Gamepad_DPad_Down).IsEventHandled());
	TestEqual(TEXT("and moves the highlight down"), Pad->GetHighlight(), 2);
	TestTrue(TEXT("a held D-pad Up's repeat is the template's"), Rig.KeyDown(EKeys::Gamepad_DPad_Up, FModifierKeysState(), true).IsEventHandled());
	TestEqual(TEXT("and moves the highlight up"), Pad->GetHighlight(), 1);
	TestTrue(TEXT("the left stick's Up is the template's"), Rig.KeyDown(EKeys::Gamepad_LeftStick_Up).IsEventHandled());
	TestEqual(TEXT("and moves the highlight up"), Pad->GetHighlight(), 0);
	TestTrue(TEXT("a held left stick Down's repeat is the template's"),
		Rig.KeyDown(EKeys::Gamepad_LeftStick_Down, FModifierKeysState(), true).IsEventHandled());
	TestEqual(TEXT("and moves the highlight down"), Pad->GetHighlight(), 1);
	for (const FKey& Key : { EKeys::Gamepad_DPad_Left, EKeys::Gamepad_DPad_Right, EKeys::Gamepad_LeftStick_Left, EKeys::Gamepad_LeftStick_Right })
	{
		const FReply Reply = Rig.KeyDown(Key);
		TestTrue(FString::Printf(TEXT("%s is the template's"), *Key.ToString()), Reply.IsEventHandled());
		TestTrue(FString::Printf(TEXT("and %s asks Slate for no navigation"), *Key.ToString()), Reply.GetNavigationType() == EUINavigation::Invalid);
	}
	for (const FKey& Axis : { EKeys::Gamepad_LeftX, EKeys::Gamepad_LeftY })
	{
		for (const float Value : { 1.f, -1.f })
		{
			const FReply Reply = Rig.StickTo(Axis, Value);
			const FString Turn = FString::Printf(TEXT("%s at %.0f"), *Axis.ToString(), Value);
			TestTrue(Turn + TEXT(" is the template's"), Reply.IsEventHandled());
			TestTrue(Turn + TEXT(" asks Slate for no navigation"), Reply.GetNavigationType() == EUINavigation::Invalid);
		}
	}
	TestEqual(TEXT("and none of the other directions moves the highlight"), Pad->GetHighlight(), 1);
	TestFalse(TEXT("the east button is the game's"), Rig.KeyDown(GamepadBack()).IsEventHandled());
	TestTrue(TEXT("a held south button's repeat is the template's"), Rig.KeyDown(GamepadAccept(), FModifierKeysState(), true).IsEventHandled());
	TestEqual(TEXT("and chooses nothing"), NodeOn(Rig), FString(ThreeOptions));
	TestFalse(TEXT("the south button with Ctrl held is the game's"), Rig.KeyDown(GamepadAccept(), Held(true, false, false)).IsEventHandled());
	TestEqual(TEXT("and chooses nothing"), NodeOn(Rig), FString(ThreeOptions));
	TestTrue(TEXT("the south button through Slate is the template's"), Rig.KeyDown(GamepadAccept()).IsEventHandled());
	TestEqual(TEXT("and chooses the highlighted option"), LastReply(Rig), FString(TEXT("I brought what you asked for.")));
	if (!TestEqual(TEXT("which leads to the line with six options"), NodeOn(Rig), FString(SixOptions))) return false;
	Pad->FinishReveal();
	Pad->PressKey(GamepadAccept());
	TestEqual(TEXT("the south button chooses nothing without a highlight"), NodeOn(Rig), FString(SixOptions));
	Pad->PressKey(EKeys::Gamepad_DPad_Down);
	TestEqual(TEXT("the D-pad's Down from none highlights the first option"), Pad->GetHighlight(), 0);
	Pad->PressKey(GamepadAccept());
	TestEqual(TEXT("the south button chooses it"), LastReply(Rig), FString(TEXT("Stay here.")));
	if (!TestEqual(TEXT("which leads to the last line"), NodeOn(Rig), FString(LastLine))) return false;
	Pad->PressKey(GamepadAccept());
	TestFalse(TEXT("the south button advances a line that can advance, here to the end"), Rig.W.Component->IsDialogueActive());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowTemplateBaseEnterTest, "StoryFlow.Templates.Base.Enter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/**
 * Enter chooses the highlighted option once the options take input, and otherwise does as Space does. Unreal gives the
 * keypad's Enter the same key as the main Enter, so these presses stand for both.
 */
bool FStoryFlowTemplateBaseEnterTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowTemplateBaseTests;

	FTemplateRig Rig;
	if (!Ready(*this, Rig)) return false;
	UStoryFlowTemplateWidget* Template = Rig.Template;
	TestTrue(TEXT("F is the template's on a line without options"), Template->PressKey(EKeys::F));
	TestEqual(TEXT("but F does not go on from it"), NodeOn(Rig), FString(Narration));
	TestFalse(TEXT("Enter with Ctrl held is the game's"), Rig.KeyDown(EKeys::Enter, Held(true, false, false)).IsEventHandled());
	TestEqual(TEXT("and does not go on"), NodeOn(Rig), FString(Narration));
	TestTrue(TEXT("a held Enter's repeat is the template's"), Rig.KeyDown(EKeys::Enter, FModifierKeysState(), true).IsEventHandled());
	TestEqual(TEXT("and does not go on"), NodeOn(Rig), FString(Narration));
	TestTrue(TEXT("Enter through Slate is the template's"), Rig.KeyDown(EKeys::Enter).IsEventHandled());
	TestEqual(TEXT("and goes on from a line without options, as Space does"), NodeOn(Rig), FString(Speaker));
	TestFalse(TEXT("the new line is fading in"), Template->IsSettled());
	TestTrue(TEXT("Enter is the template's"), Template->PressKey(EKeys::Enter));
	if (!TestEqual(TEXT("and goes on while the line fades in, as Space does"), NodeOn(Rig), FString(ThreeOptions))) return false;

	TestTrue(TEXT("Enter is the template's while the options fade in"), Template->PressKey(EKeys::Enter));
	TestEqual(TEXT("and goes on nowhere"), NodeOn(Rig), FString(ThreeOptions));
	Template->FinishReveal();
	Template->PressKey(EKeys::Enter);
	TestEqual(TEXT("with options shown and none highlighted Enter goes on nowhere"), NodeOn(Rig), FString(ThreeOptions));
	Template->PressKey(EKeys::Down);
	Template->PressKey(EKeys::Down);
	Template->PressKey(EKeys::Down);
	Template->PressKey(EKeys::Enter);
	TestEqual(TEXT("Enter chooses the highlighted option"), LastReply(Rig), FString(TEXT("We should leave before dark.")));
	if (!TestEqual(TEXT("which leads to the line with six options"), NodeOn(Rig), FString(SixOptions))) return false;
	Template->FinishReveal();
	Template->PressKey(EKeys::Down);
	Template->PressKey(EKeys::Enter);
	TestEqual(TEXT("Enter chooses the first option"), LastReply(Rig), FString(TEXT("Stay here.")));
	if (!TestEqual(TEXT("which leads to the last line"), NodeOn(Rig), FString(LastLine))) return false;
	Template->FinishReveal();
	Template->PressKey(EKeys::Enter);
	TestFalse(TEXT("Enter goes on from the last line, here to the end"), Rig.W.Component->IsDialogueActive());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowTemplateBaseHoverTest, "StoryFlow.Templates.Base.Hover",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowTemplateBaseHoverTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowTemplateBaseTests;

	FTemplateRig Rig;
	if (!Ready(*this, Rig)) return false;
	UStoryFlowTemplateWidget* Template = Rig.Template;
	Template->PressKey(EKeys::SpaceBar);
	Template->PressKey(EKeys::SpaceBar);
	if (!TestTrue(TEXT("the line with three options paints"), Rig.Paint(1920.f))) return false;
	UStoryFlowTemplateOptionRow* First = Cast<UStoryFlowTemplateOptionRow>(Template->FindPart(TEXT("Option1")));
	UStoryFlowTemplateOptionRow* Second = Cast<UStoryFlowTemplateOptionRow>(Template->FindPart(TEXT("Option2")));
	if (!TestNotNull(TEXT("Option1 is a row"), First) || !TestNotNull(TEXT("Option2 is a row"), Second)) return false;

	// The row's button draws nothing of its own, so only the highlight lights a row, and pressed looks as lit
	const FButtonStyle& Style = First->Button->GetStyle();
	TestTrue(TEXT("the button draws nothing when normal"), Style.Normal.DrawAs == ESlateBrushDrawType::NoDrawType);
	TestTrue(TEXT("nor when hovered"), Style.Hovered.DrawAs == ESlateBrushDrawType::NoDrawType);
	TestTrue(TEXT("nor when pressed"), Style.Pressed.DrawAs == ESlateBrushDrawType::NoDrawType);
	TestTrue(TEXT("nor when disabled"), Style.Disabled.DrawAs == ESlateBrushDrawType::NoDrawType);
	TestTrue(TEXT("a pressed row keeps its padding"), Style.PressedPadding == Style.NormalPadding);
	TestEqual(TEXT("an unlit row wears the normal fill"), First->Fill->GetBrushColor(), First->NormalFill);

	Rig.PointerEnter(TEXT("Option2"));
	TestEqual(TEXT("entering a row highlights it"), Template->GetHighlight(), 1);
	TestTrue(TEXT("and lights it"), Second->IsHighlighted());
	TestEqual(TEXT("in the highlight fill"), Second->Fill->GetBrushColor(), Second->HighlightFill);
	Rig.PointerLeave(TEXT("Option2"));
	TestEqual(TEXT("leaving it takes the highlight away"), Template->GetHighlight(), -1);
	TestEqual(TEXT("in the normal fill again"), Second->Fill->GetBrushColor(), Second->NormalFill);

	// A highlight keys gave stays when the pointer leaves the row
	Rig.PointerEnter(TEXT("Option2"));
	Template->PressKey(EKeys::Down);
	Template->PressKey(EKeys::Up);
	TestEqual(TEXT("keys move the highlight back to the hovered row"), Template->GetHighlight(), 1);
	Rig.PointerLeave(TEXT("Option2"));
	TestEqual(TEXT("a highlight keys gave stays when the pointer leaves"), Template->GetHighlight(), 1);

	// The lit look tints the fill's own brush
	FSlateBrush Image;
	Image.DrawAs = ESlateBrushDrawType::Box;
	Image.Margin = FMargin(0.25f);
	First->Fill->SetBrush(Image);
	Template->PressKey(EKeys::Up);
	TestEqual(TEXT("the lit look tints the row's own brush"), First->Fill->GetBrushColor(), First->HighlightFill);
	TestTrue(TEXT("and keeps it"), First->Fill->Background.DrawAs == ESlateBrushDrawType::Box && First->Fill->Background.Margin == FMargin(0.25f));

	// A row that arrives under a still pointer stays unlit until the pointer moves over it
	Rig.PointerEnter(TEXT("Option1"));
	Template->PressKey(EKeys::One);
	TestEqual(TEXT("1 chooses"), NodeOn(Rig), FString(SixOptions));
	TestEqual(TEXT("no highlight carries into the next line"), Template->GetHighlight(), -1);
	TestFalse(TEXT("the row under the still pointer is unlit"), First->IsHighlighted());
	if (!TestTrue(TEXT("the line with six options paints"), Rig.Paint(1920.f))) return false;
	Rig.PointerEnter(TEXT("Option4"), false);
	TestEqual(TEXT("a row arriving under the still pointer stays unlit"), Template->GetHighlight(), -1);
	Rig.MoveTo(TEXT("Option4"), FVector2D(12.0, 6.0));
	TestEqual(TEXT("the pointer's first motion over it highlights it"), Template->GetHighlight(), 3);

	// A press dragged off a row leaves it unlit and chooses nothing
	Rig.PointerEnter(TEXT("Option2"));
	TestEqual(TEXT("entering another row moves the highlight"), Template->GetHighlight(), 1);
	TestTrue(TEXT("a press on a row is its button's"), Rig.PressAt(TEXT("Option2"), FVector2D(12.0, 6.0)).IsEventHandled());
	Rig.PointerLeave(TEXT("Option2"));
	TestEqual(TEXT("dragged off, the row is unlit"), Template->GetHighlight(), -1);
	TestEqual(TEXT("and nothing was chosen"), NodeOn(Rig), FString(SixOptions));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowTemplateBaseStageClickTest, "StoryFlow.Templates.Base.StageClick",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowTemplateBaseStageClickTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowTemplateBaseTests;

	FTemplateRig Rig;
	if (!CanPaint(*this) || !Rig.Init(*this, TEXT("parity"), UStoryFlowTestTemplate::StaticClass())) return false;
	Rig.Start();
	UStoryFlowTemplateWidget* Template = Rig.Template;
	if (!TestNotNull(TEXT("starting a dialogue makes the test template"), Template)) return false;
	TestFalse(TEXT("the frame fades in at the start"), Template->IsSettled());
	TestTrue(TEXT("a click on the stage is the template's"), Template->ClickStage());
	TestEqual(TEXT("it advances a line that can advance, while the frame fades in too"), NodeOn(Rig), FString(Speaker));

	if (!TestTrue(TEXT("the template paints"), Rig.Paint(1920.f))) return false;
	TestTrue(TEXT("a press on Back is Back's"), Rig.PressAt(TEXT("Back"), FVector2D(16.0, 16.0)).IsEventHandled());
	TestEqual(TEXT("and does not advance"), NodeOn(Rig), FString(Speaker));
	TestTrue(TEXT("a press over the line reaches the stage"), Rig.PressAt(TEXT("Line"), FVector2D(4.0, 4.0)).IsEventHandled());
	TestEqual(TEXT("and advances"), NodeOn(Rig), FString(ThreeOptions));
	TestTrue(TEXT("a click on a line with options is the template's"), Template->ClickStage());
	TestEqual(TEXT("and does nothing"), NodeOn(Rig), FString(ThreeOptions));

	if (!TestTrue(TEXT("the rows paint"), Rig.Paint(1920.f))) return false;
	TestTrue(TEXT("a press on a row is its button's"), Rig.PressAt(TEXT("Option1"), FVector2D(8.0, 8.0)).IsEventHandled());
	TestEqual(TEXT("and chooses nothing without a click"), NodeOn(Rig), FString(ThreeOptions));
	UStoryFlowTemplateOptionRow* First = Cast<UStoryFlowTemplateOptionRow>(Template->FindPart(TEXT("Option1")));
	if (!TestNotNull(TEXT("Option1 is a row"), First)) return false;
	First->Button->OnClicked.Broadcast();
	TestEqual(TEXT("a click on a row chooses its option"), LastReply(Rig), FString(TEXT("Tell me what happened.")));
	Template->FinishReveal();
	Template->PressKey(EKeys::One);
	if (!TestEqual(TEXT("two choices reach the last line"), NodeOn(Rig), FString(LastLine))) return false;
	if (!TestTrue(TEXT("the last line paints"), Rig.Paint(1920.f))) return false;
	TestTrue(TEXT("the second click of a double click is the template's too"), Rig.PressAt(TEXT("Line"), FVector2D(4.0, 4.0), true).IsEventHandled());
	TestFalse(TEXT("and advances, here to the end"), Rig.W.Component->IsDialogueActive());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowTemplateBaseAudioWaitTest, "StoryFlow.Templates.Base.AudioWait",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowTemplateBaseAudioWaitTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowTemplateBaseTests;

	FTemplateRig Rig;
	if (!Ready(*this, Rig)) return false;
	UStoryFlowTestTemplate* Template = TestTemplateOf(Rig);

	ShowWaitingForAudio(Rig);
	TestTrue(TEXT("the same line shown again is an update"), Template->Shows.Last() == EStoryFlowTemplateShow::Update);
	Template->bAudioPlayingForTest = true;
	TestFalse(TEXT("the line waits for its audio"), Template->CanAdvance());
	TestTrue(TEXT("a click on the stage is still the template's"), Template->ClickStage());
	TestEqual(TEXT("but does not advance while the audio plays"), NodeOn(Rig), FString(Narration));
	Template->PressKey(EKeys::SpaceBar);
	TestEqual(TEXT("nor does Space"), NodeOn(Rig), FString(Narration));
	Template->bAudioPlayingForTest = false;
	TestTrue(TEXT("once the audio stopped, as when it failed or ended, the line can advance"), Template->CanAdvance());
	Template->ClickStage();
	TestEqual(TEXT("and a click advances it"), NodeOn(Rig), FString(Speaker));

	ShowWaitingForAudio(Rig);
	Template->bAudioPlayingForTest = true;
	Template->PressKey(EKeys::SpaceBar);
	TestEqual(TEXT("Space waits for the audio too"), NodeOn(Rig), FString(Speaker));
	Template->ClickStage();
	TestEqual(TEXT("as does a click"), NodeOn(Rig), FString(Speaker));
	Template->bAudioPlayingForTest = false;
	Template->PressKey(EKeys::SpaceBar);
	TestEqual(TEXT("and advances once the audio stopped"), NodeOn(Rig), FString(ThreeOptions));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowTemplateBaseRebindTest, "StoryFlow.Templates.Base.Rebind",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowTemplateBaseRebindTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowTemplateBaseTests;

	FTemplateRig Rig;
	if (!Ready(*this, Rig)) return false;
	UStoryFlowTestTemplate* Template = TestTemplateOf(Rig);
	TestEqual(TEXT("the first line shows once"), Template->Shows.Num(), 1);
	Template->InitializeWithComponent(Rig.W.Component);
	Template->InitializeWithComponent(Rig.W.Component);
	TestEqual(TEXT("binding the template again draws nothing again"), Template->Shows.Num(), 1);
	Template->PressKey(EKeys::SpaceBar);
	TestEqual(TEXT("the next line shows once"), Template->Shows.Num(), 2);
	TestTrue(TEXT("as a new line"), Template->Shows.Last() == EStoryFlowTemplateShow::New);
	Template->PressKey(EKeys::SpaceBar);
	TestEqual(TEXT("and the one after it once"), Template->Shows.Num(), 3);
	TestEqual(TEXT("which is the line with three options"), Template->ShownNodes.Last(), FString(ThreeOptions));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowTemplateBaseMidFadeTest, "StoryFlow.Templates.Base.MidFade",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowTemplateBaseMidFadeTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowTemplateBaseTests;

	FTemplateRig Rig;
	if (!Rig.Init(*this, TEXT("parity"), UStoryFlowTestTemplate::StaticClass())) return false;
	FLogTally Tally;

	// Leave during the frame fade, then a new start
	Rig.Start();
	UStoryFlowTemplateWidget* Left = Rig.Template;
	if (!TestNotNull(TEXT("starting a dialogue makes the test template"), Left)) return false;
	TestFalse(TEXT("the frame fades in at the start"), Left->IsSettled());
	Left->Leave->OnClicked.Broadcast();
	TestFalse(TEXT("Leave ends the dialogue while the frame fades in"), Rig.W.Component->IsDialogueActive());
	TestTrue(TEXT("every fade it started ends at rest"), Left->IsSettled());
	TestEqual(TEXT("the frame at full opacity"), Left->GetRootWidget()->GetRenderOpacity(), 1.f);
	Rig.Start();
	if (!TestTrue(TEXT("a new start makes a new template"), Rig.Template && Rig.Template != Left)) return false;
	TestTrue(TEXT("which takes the keys"), Rig.Template->PressKey(EKeys::SpaceBar));
	TestEqual(TEXT("and advances"), NodeOn(Rig), FString(Speaker));
	TestFalse(TEXT("while the template that left does not"), Left->PressKey(EKeys::SpaceBar));

	// Back during the line fade: the restored line fades in again and ends at full opacity
	Rig.Template->FinishReveal();
	Rig.Template->PressKey(EKeys::SpaceBar);
	UWidget* Line = Rig.Template->FindPart(TEXT("Line"));
	Rig.Template->StepFades(0.03f);
	TestTrue(TEXT("the line fades in"), Line && Line->GetRenderOpacity() > 0.f && Line->GetRenderOpacity() < 1.f);
	Rig.Template->Back->OnClicked.Broadcast();
	TestEqual(TEXT("Back goes back during the fade"), NodeOn(Rig), FString(Speaker));
	Rig.Template->StepFades(1.f);
	TestTrue(TEXT("the template settles"), Rig.Template->IsSettled());
	TestEqual(TEXT("the restored line ends at full opacity"), Line ? Line->GetRenderOpacity() : 0.f, 1.f);

	// Two starts in a row while the game keeps the first template on screen: only the newest acts
	{
		TSharedPtr<SWidget> KeptOnScreen = Rig.Slate;
		UStoryFlowTemplateWidget* Replaced = Rig.Template;
		Rig.Start();
		UStoryFlowTemplateWidget* Newest = Rig.Template;
		if (!TestTrue(TEXT("the second start makes another template"), Newest && Newest != Replaced)) return false;
		TestTrue(TEXT("the newest template holds the player's input"), Newest->bOwnsInput);
		TestFalse(TEXT("which the replaced one gave up to it"), Replaced->bOwnsInput);
		TestFalse(TEXT("the replaced template takes no key"), Replaced->PressKey(EKeys::SpaceBar));
		TestFalse(TEXT("nor a click"), Replaced->ClickStage());
		TestEqual(TEXT("so the new dialogue stays on its first line"), NodeOn(Rig), FString(Narration));
		TestTrue(TEXT("the newest template acts"), Newest->PressKey(EKeys::SpaceBar));
		TestEqual(TEXT("and advances"), NodeOn(Rig), FString(Speaker));
		Replaced->StepFades(1.f);
		TestTrue(TEXT("the replaced template's fades end at rest"), Replaced->IsSettled());
		// The game lets the replaced template go: it gives the newest one's input nothing back
		KeptOnScreen.Reset();
		TestTrue(TEXT("the replaced template going leaves the cursor shown"), Rig.Player->bShowMouseCursor != 0);
		TestTrue(TEXT("and the newest template's claim in place"), Newest->bOwnsInput);
	}

	// A log listener that stops the dialogue, removed before the scope ends
	{
		UStoryFlowComponent* Component = Rig.W.Component;
		UStoryFlowDialogueLogRecorder* Stopper = NewObject<UStoryFlowDialogueLogRecorder>();
		Stopper->OnHeard = [Component]() { Component->StopDialogue(); };
		Component->OnDialogueLogChanged.AddDynamic(Stopper, &UStoryFlowDialogueLogRecorder::Heard);
		Rig.Template->PressKey(EKeys::SpaceBar);
		Component->OnDialogueLogChanged.RemoveDynamic(Stopper, &UStoryFlowDialogueLogRecorder::Heard);
		Stopper->OnHeard = nullptr;
		TestTrue(TEXT("the listener heard the log change"), Stopper->Count > 0);
		TestFalse(TEXT("and stopped the dialogue"), Component->IsDialogueActive());
		TestTrue(TEXT("the template hid"), IsVisibility(Rig.Template, ESlateVisibility::Collapsed));
		TestTrue(TEXT("at rest"), Rig.Template->IsSettled());
		TestFalse(TEXT("it gave the player's input back"), Rig.Template->bOwnsInput);
		TestFalse(TEXT("with the cursor as it was before the first of the two starts"), Rig.Player->bShowMouseCursor != 0);
	}

	// The component destroyed mid-fade
	Rig.Start();
	UStoryFlowTemplateWidget* Orphan = Rig.Template;
	if (!TestNotNull(TEXT("a new start makes a template"), Orphan)) return false;
	Orphan->FinishReveal();
	Orphan->PressKey(EKeys::SpaceBar);
	Orphan->StepFades(0.03f);
	Rig.W.Component->DestroyComponent();
	TestFalse(TEXT("a template whose component is gone takes no key"), Orphan->PressKey(EKeys::SpaceBar));
	TestFalse(TEXT("nor a click"), Orphan->ClickStage());
	Orphan->StepFades(1.f);
	TestTrue(TEXT("and its fades end at rest"), Orphan->IsSettled());
	UWidget* OrphanLine = Orphan->FindPart(TEXT("Line"));
	TestEqual(TEXT("its line at full opacity"), OrphanLine ? OrphanLine->GetRenderOpacity() : 0.f, 1.f);

	TestEqual(TEXT("no error was logged"), Tally.Errors(), 0);
	TestEqual(TEXT("no warning was logged"), Tally.Warnings(), 0);
	if (Tally.Errors() + Tally.Warnings() > 0) AddInfo(Tally.Lines());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowTemplateBaseInputTest, "StoryFlow.Templates.Base.Input",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowTemplateBaseInputTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowTemplateBaseTests;

	// Templates read the keyboard through their own key events, which only reach a widget that holds focus
	TestTrue(TEXT("the base's class default can take keyboard focus"), GetDefault<UStoryFlowTemplateWidget>()->IsFocusable());
	TestTrue(TEXT("so can a template's"), GetDefault<UStoryFlowTestTemplate>()->IsFocusable());

	// The component places each template here, and placing it asks for a game viewport this world never has: that
	// complaint is expected once per start, as in the lifecycle tests. The rig holds the Slate widget, which constructs it.
	AddExpectedMessage(TEXT("No game viewport was found"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2);
	{
		FTemplateRig Rig;
		if (!Rig.Init(*this, TEXT("parity"), UStoryFlowTestTemplate::StaticClass())) return false;
		Rig.W.Component->bAutoAddWidgetToViewport = true;
		Rig.Player->bShowMouseCursor = false;
		Rig.Start();
		if (!TestNotNull(TEXT("starting a dialogue makes the test template"), Rig.Template)) return false;
		TestTrue(TEXT("constructing the template takes the player's input"), Rig.Template->bOwnsInput);
		TestTrue(TEXT("and shows the cursor"), Rig.Player->bShowMouseCursor != 0);
		Rig.W.Component->StopDialogue();
		TestFalse(TEXT("the dialogue's end gives the claim up"), Rig.Template->bOwnsInput);
		TestFalse(TEXT("and puts the cursor back as it was"), Rig.Player->bShowMouseCursor != 0);
	}
	{
		FTemplateRig Rig;
		if (!Rig.Init(*this, TEXT("parity"), UStoryFlowTestTemplate::StaticClass())) return false;
		Rig.W.Component->bAutoAddWidgetToViewport = true;
		Rig.Start();
		UStoryFlowTemplateWidget* Template = Rig.Template;
		if (!TestNotNull(TEXT("starting a dialogue makes the test template"), Template)) return false;
		TestTrue(TEXT("constructing the template takes the player's input"), Template->bOwnsInput);

		// The player goes first, as when Play in Editor stops
		Rig.W.World->DestroyActor(Rig.Player);
		Rig.Player = nullptr;
		if (!TestNull(TEXT("the template has outlived its player"), Template->GetOwningPlayer())) return false;

		int32 ScriptErrors = 0;
		const FDelegateHandle Listener = FBlueprintCoreDelegates::OnScriptException.AddLambda(
			[&ScriptErrors](const UObject*, const FFrame&, const FBlueprintExceptionInfo& Info)
			{
				// Breakpoints and tracepoints belong to the debugger and are not failures.
				if (Info.GetType() >= EBlueprintExceptionType::AccessViolation) { ++ScriptErrors; }
			});
		FMessageLog PieLog(TEXT("PIE"));
		const int32 PieErrorsBefore = PieLog.NumMessages(EMessageSeverity::Error);
		Rig.W.Component->StopDialogue();
		FBlueprintCoreDelegates::OnScriptException.Remove(Listener);

		TestEqual(TEXT("ending the dialogue raises no script error"), ScriptErrors, 0);
		TestEqual(TEXT("ending the dialogue reports no input mode error"), PieLog.NumMessages(EMessageSeverity::Error) - PieErrorsBefore, 0);
		TestFalse(TEXT("the template still gives its claim up"), Template->bOwnsInput);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowTemplateBaseStageTest, "StoryFlow.Templates.Base.Stage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowTemplateBaseStageTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowTemplateBaseTests;

	FTemplateRig Rig;
	if (!Ready(*this, Rig)) return false;
	// A line Back can go back from, so Back shows
	Rig.Template->PressKey(EKeys::SpaceBar);
	for (const double Width : { 1440.0, 1920.0, 2520.0 })
	{
		if (!TestTrue(FString::Printf(TEXT("the template paints at %.0f du"), Width), Rig.Paint(float(Width)))) continue;
		ExpectRect(*this, Rig, TEXT("Back"), Width, FStoryFlowWheelRect{ Width - 96.0, 24.0, 32.0, 32.0 });
		ExpectRect(*this, Rig, TEXT("Leave"), Width, FStoryFlowWheelRect{ Width - 56.0, 24.0, 32.0, 32.0 });
	}

	// The frame narrows while the line shows
	if (Rig.Paint(1920.f) && TestTrue(TEXT("the template paints again at 1440 du"), Rig.Paint(1440.f)))
	{
		ExpectRect(*this, Rig, TEXT("Back"), 1440.0, FStoryFlowWheelRect{ 1344.0, 24.0, 32.0, 32.0 });
		ExpectRect(*this, Rig, TEXT("Leave"), 1440.0, FStoryFlowWheelRect{ 1384.0, 24.0, 32.0, 32.0 });
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowTemplateBaseRowsTest, "StoryFlow.Templates.Base.Rows",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowTemplateBaseRowsTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowTemplateBaseTests;

	{
		FTemplateRig Rig;
		if (!CanPaint(*this) || !Rig.Init(*this, TEXT("revisit"), UStoryFlowTestTemplate::StaticClass())) return false;
		Rig.Start();
		UStoryFlowTestTemplate* Template = TestTemplateOf(Rig);
		if (!TestNotNull(TEXT("starting a dialogue makes the test template"), Template)) return false;
		UStoryFlowTemplateOptionRow* FirstRow = Template->RowAt(0);
		UStoryFlowTemplateOptionRow* SecondRow = Template->RowAt(1);
		if (!TestNotNull(TEXT("the first option has a row"), FirstRow) || !TestNotNull(TEXT("so has the second"), SecondRow)) return false;

		// While the frame fades in at the start, the options wait for it
		Template->StepFades(0.2f);
		TestTrue(TEXT("1 is the template's key while the frame fades in"), Template->PressKey(EKeys::One));
		TestEqual(TEXT("but chooses nothing yet"), Template->Shows.Num(), 1);
		Template->StepFades(0.3f);
		TestTrue(TEXT("the frame is in"), Template->IsSettled());

		{
			FLogTally Tally;
			for (int32 Time = 0; Time < 20; ++Time)
			{
				Template->FinishReveal();
				Template->PressKey(EKeys::One);
			}
			TestEqual(TEXT("Again chosen 20 times shows the line 21 times"), Template->Shows.Num(), 21);
			TestTrue(TEXT("each time as a new line"), Template->Shows.Last() == EStoryFlowTemplateShow::New);
			TestEqual(TEXT("with no error"), Tally.Errors(), 0);
			TestEqual(TEXT("and no warning"), Tally.Warnings(), 0);
			if (Tally.Errors() + Tally.Warnings() > 0) AddInfo(Tally.Lines());
		}
		TestTrue(TEXT("the first row is the one made first"), Template->RowAt(0) == FirstRow);
		TestTrue(TEXT("and so is the second"), Template->RowAt(1) == SecondRow);
		TestNull(TEXT("two options show two rows"), Template->RowAt(2));
		UPanelWidget* Options = Cast<UPanelWidget>(Template->FindPart(TEXT("Options")));
		TestEqual(TEXT("the options hold one pool of two rows"), Options ? Options->GetChildrenCount() : 0, 2);

		// Ten options give Option1 to Option10, and fewer hide the rest
		FStoryFlowDialogueState Ten = Rig.W.Component->GetCurrentDialogue();
		Ten.Options.Reset();
		for (int32 Number = 1; Number <= 10; ++Number)
		{
			FStoryFlowDialogueOption Option;
			Option.Id = FString::Printf(TEXT("ten-%d"), Number);
			Option.Text = FString::Printf(TEXT("Choice %d"), Number);
			Ten.Options.Add(Option);
		}
		Rig.Show(Ten);
		for (int32 Number = 1; Number <= 10; ++Number)
		{
			const FString Name = FString::Printf(TEXT("Option%d"), Number);
			UStoryFlowTemplateOptionRow* Row = Cast<UStoryFlowTemplateOptionRow>(Template->FindPart(FName(*Name)));
			if (!TestNotNull(Name + TEXT(" is a row"), Row)) continue;
			TestEqual(Name + TEXT(" shows its option"), Row->Label->GetText().ToString(), FString::Printf(TEXT("Choice %d"), Number));
			TestEqual(Name + TEXT(" shows its number"), Row->Number->GetText().ToString(), FString::FromInt(Number));
			TestTrue(Name + TEXT(" shows"), Row->IsVisible());
		}
		Rig.Show(Rig.W.Component->GetCurrentDialogue());
		TestNull(TEXT("two options again show two rows"), Template->RowAt(2));
		for (int32 Number = 3; Number <= 10; ++Number)
		{
			const FString Name = FString::Printf(TEXT("Option%d"), Number);
			TestTrue(Name + TEXT(" is hidden"), IsVisibility(Template->FindPart(FName(*Name)), ESlateVisibility::Collapsed));
		}
	}
	{
		// A template without an OptionRowClass says so once, makes no rows and still chooses by key
		FTemplateRig Rig;
		if (!Rig.Init(*this, TEXT("parity"), UStoryFlowTestTemplate::StaticClass())) return false;
		Rig.Start();
		UStoryFlowTemplateWidget* Template = Rig.Template;
		if (!TestNotNull(TEXT("starting a dialogue makes the test template"), Template)) return false;
		Template->OptionRowClass = nullptr;
		AddExpectedMessage(TEXT("dialogue template StoryFlowTestTemplate has no OptionRowClass"), ELogVerbosity::Error,
			EAutomationExpectedMessageFlags::Contains, 1);
		Template->PressKey(EKeys::SpaceBar);
		Template->PressKey(EKeys::SpaceBar);
		TestEqual(TEXT("the line with three options shows"), NodeOn(Rig), FString(ThreeOptions));
		TestNull(TEXT("with no rows"), Template->FindPart(TEXT("Option1")));
		Template->FinishReveal();
		Template->PressKey(EKeys::One);
		TestEqual(TEXT("1 still chooses"), LastReply(Rig), FString(TEXT("Tell me what happened.")));
		TestEqual(TEXT("and the next line shows, saying nothing more"), NodeOn(Rig), FString(SixOptions));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowTemplateBaseTextTest, "StoryFlow.Templates.Base.Text",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowTemplateBaseTextTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("runs of white space collapse to one space, none at either end"),
		UStoryFlowTestTemplate::Collapse(TEXT("a \n\t b  ")), FString(TEXT("a b")));
	TestEqual(TEXT("carriage returns and form feeds are white space too"),
		UStoryFlowTestTemplate::Collapse(TEXT("\r\fx\r\n\fy")), FString(TEXT("x y")));
	TestEqual(TEXT("other text stays as written"), UStoryFlowTestTemplate::Collapse(TEXT("<b>x</b> &lt;")), FString(TEXT("<b>x</b> &lt;")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowTemplateBaseCurvesTest, "StoryFlow.Templates.Base.Curves",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowTemplateBaseCurvesTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowTemplateBaseTests;

	TestEqual(TEXT("CSS ease-out at half time"), StoryFlowTemplateEase(EStoryFlowTemplateEase::CssEaseOut, 0.5f), 0.684f, 0.001f);
	TestEqual(TEXT("CSS ease-out starts at 0"), StoryFlowTemplateEase(EStoryFlowTemplateEase::CssEaseOut, 0.f), 0.f, 1e-6f);
	TestEqual(TEXT("and ends at 1"), StoryFlowTemplateEase(EStoryFlowTemplateEase::CssEaseOut, 1.f), 1.f, 1e-6f);
	bool bRises = true;
	float Previous = 0.f;
	for (int32 Step = 1; Step <= 200; ++Step)
	{
		const float Value = StoryFlowTemplateEase(EStoryFlowTemplateEase::CssEaseOut, Step / 200.f);
		bRises &= Value > Previous;
		Previous = Value;
	}
	TestTrue(TEXT("CSS ease-out rises monotonically"), bRises);
	for (int32 Step = 0; Step <= 20; ++Step)
	{
		const float T = Step / 20.f;
		TestEqual(FString::Printf(TEXT("the quadratic ease-out at %.2f"), T), StoryFlowTemplateEase(EStoryFlowTemplateEase::QuadOut, T),
			1.f - (1.f - T) * (1.f - T), 1e-6f);
	}
	TestEqual(TEXT("linear is time itself"), StoryFlowTemplateEase(EStoryFlowTemplateEase::Linear, 0.25f), 0.25f, 1e-6f);

	FTemplateRig Rig;
	if (!Ready(*this, Rig)) return false;
	UStoryFlowTestTemplate* Template = TestTemplateOf(Rig);
	Template->PressKey(EKeys::SpaceBar);
	Template->PressKey(EKeys::SpaceBar);
	UWidget* Line = Template->FindPart(TEXT("Line"));
	UWidget* Options = Template->FindPart(TEXT("Options"));
	if (!TestNotNull(TEXT("the template has a Line"), Line) || !TestNotNull(TEXT("and Options"), Options)) return false;
	TestEqual(TEXT("a new line starts clear"), Line->GetRenderOpacity(), 0.f);
	Template->StepFades(0.06f);
	TestEqual(TEXT("Line In eases out quadratically over 0.12 s"), Line->GetRenderOpacity(), 0.75f, 1e-4f);
	TestEqual(TEXT("the options ease out as CSS does over 0.18 s"), Options->GetRenderOpacity(),
		StoryFlowTemplateEase(EStoryFlowTemplateEase::CssEaseOut, 1.f / 3.f), 1e-4f);
	TestFalse(TEXT("the template is not settled while they fade"), Template->IsSettled());
	Template->StepFades(1.f);
	TestTrue(TEXT("past every duration the template is settled"), Template->IsSettled());
	TestEqual(TEXT("with the frame at full opacity"), Template->GetRootWidget()->GetRenderOpacity(), 1.f);
	TestEqual(TEXT("the line too"), Line->GetRenderOpacity(), 1.f);
	TestEqual(TEXT("and the options"), Options->GetRenderOpacity(), 1.f);

	// A template's own motion counts, and FinishReveal finishes it too
	Template->bBusyForTest = true;
	TestFalse(TEXT("a template's own motion keeps it unsettled"), Template->IsSettled());
	Template->FinishReveal();
	TestTrue(TEXT("FinishReveal finishes the template's own motion too"), Template->IsSettled());

	// The frame at a start: clear for 0.22 s, then linear to full opacity at 0.44 s
	Rig.Start();
	UWidget* Frame = Rig.Template ? Rig.Template->GetRootWidget() : nullptr;
	if (!TestNotNull(TEXT("a new start makes a template with a frame"), Frame)) return false;
	TestEqual(TEXT("the frame starts clear"), Frame->GetRenderOpacity(), 0.f);
	Rig.Template->StepFades(0.2f);
	TestEqual(TEXT("and stays clear for 0.22 s"), Frame->GetRenderOpacity(), 0.f);
	Rig.Template->StepFades(0.13f);
	TestEqual(TEXT("then fades in linearly"), Frame->GetRenderOpacity(), 0.5f, 1e-4f);
	Rig.Template->StepFades(1.f);
	TestEqual(TEXT("to full opacity"), Frame->GetRenderOpacity(), 1.f);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
