// Copyright 2026 StoryFlow. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "Input/Events.h"
#include "Input/Reply.h"
#include "Misc/AutomationTest.h"
#include "StoryFlowScopedWorld.h"
#include "UI/Templates/StoryFlowTemplateOptionRow.h"
#include "UI/Templates/StoryFlowTemplateWidget.h"
#include "UI/Templates/StoryFlowWheelLayout.h"
#include "Widgets/SWidget.h"
#include "StoryFlowTemplateTestKit.generated.h"

class UTextBlock;
class UVerticalBox;

/**
 * The shared kit of the dialogue template tests: a test template and its row built in code, and the rig that binds a
 * template to a real component and paints it. The tests of every template use it, and add what they need here rather
 * than copying it into their suite.
 */

/** The option row the test template makes: Fill, a border, holding Button, which holds Number and Label. */
UCLASS()
class UStoryFlowTestOptionRow : public UStoryFlowTemplateOptionRow
{
	GENERATED_BODY()

protected:
	virtual void InitializeNativeClassData() override;
};

/**
 * The dialogue template the base's tests drive, built in code: the Stage, a canvas that takes the clicks no button
 * takes, holding Line and Options at its bottom centre and Back and Leave, 32 du square, at [W-96, 24] and [W-56, 24].
 * Its rows are UStoryFlowTestOptionRow.
 */
UCLASS()
class UStoryFlowTestTemplate : public UStoryFlowTemplateWidget
{
	GENERATED_BODY()

public:
	UStoryFlowTestTemplate();

	/** What IsLineAudioPlaying answers. */
	bool bAudioPlayingForTest = false;
	/** What IsBusy answers. FinishOwnMotion clears it. */
	bool bBusyForTest = false;
	/** How each ShowState showed its line, oldest first. */
	TArray<EStoryFlowTemplateShow> Shows;
	/** The node of each ShowState's line, oldest first. */
	TArray<FString> ShownNodes;
	/** How many times OnLogChanged ran. */
	int32 LogChanges = 0;

	// The base's helpers, for the tests
	UStoryFlowTemplateOptionRow* RowAt(const int32 Index) const { return GetRow(Index); }
	bool CanAdvance() const { return CanAdvanceNow(); }
	/** Highlights the shown option at Index as the keys do, whatever the fades, as a pointer resting on a row can. */
	void HighlightForTest(const int32 Index) { Highlight(Index, EStoryFlowHighlightSource::Keys); }
	static FString Collapse(const FString& Text) { return CollapseWhiteSpace(Text); }

protected:
	virtual void InitializeNativeClassData() override;
	virtual void ShowState(const FStoryFlowDialogueState& State, EStoryFlowTemplateShow How) override;
	virtual UPanelWidget* GetOptionsPanel() const override;
	virtual void OnLogChanged() override { ++LogChanges; }
	virtual bool IsLineAudioPlaying() const override { return bAudioPlayingForTest; }
	virtual bool IsBusy() const override { return bBusyForTest; }
	virtual void FinishOwnMotion() override { bBusyForTest = false; }

private:
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> Line;

	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> Options;
};

#if WITH_DEV_AUTOMATION_TESTS

class APlayerController;
class UStoryFlowProjectAsset;
class UTexture2D;

namespace StoryFlowTemplateTests
{
	/** Whether this run can paint. Under -nullrhi it fails Test, saying to run with --render. */
	bool CanPaint(FAutomationTestBase& Test);

	/** The warning and error lines the game thread logs while it lives. */
	class FLogTally : public FOutputDevice
	{
	public:
		FLogTally();
		virtual ~FLogTally() override;
		virtual bool CanBeUsedOnMultipleThreads() const override { return true; }
		virtual void Serialize(const TCHAR* Line, ELogVerbosity::Type Verbosity, const FName& Category) override;

		int32 Warnings() const;
		int32 Errors() const;
		/** Every line counted, one per line, for a failing test's message. */
		FString Lines() const;

	private:
		mutable FCriticalSection Guard;
		int32 WarningCount = 0;
		int32 ErrorCount = 0;
		TArray<FString> Counted;
	};

	/**
	 * A template bound to a real component on a case of TestContent/dialogue-log-v1, in a world of its own with a local
	 * player, torn down with the scope. The component leaves placing the template to the test (bAutoAddWidgetToViewport
	 * false) unless a test sets it, and Start holds the template's Slate widget, which constructs it as a viewport would.
	 *
	 * The pointer helpers send synthetic Slate events to a part's own widget at its cached geometry, so a template is
	 * painted before a test points at it. The pointer starts off the frame and each helper moves it, so an event carries
	 * the motion from where the last one left it; entering a part the pointer already rests on carries none, as Slate's
	 * enter for a widget that arrives under a still pointer.
	 */
	struct FTemplateRig
	{
		StoryFlowTestWorld::FScopedWorld W;
		APlayerController* Player = nullptr;
		UStoryFlowProjectAsset* Project = nullptr;
		FString Content;
		/** The template the newest Start made. */
		UStoryFlowTemplateWidget* Template = nullptr;
		/** The newest template's Slate widget, held from Start. */
		TSharedPtr<SWidget> Slate;

		/** Imports TestContent/dialogue-log-v1/<LogCase> as FFixture does and has the component make TemplateClass. */
		bool Init(FAutomationTestBase& Test, const TCHAR* LogCase, UClass* TemplateClass, bool bRollback = true);
		/** Has the component make TemplateClass on InProject, which the caller imported and deletes. */
		bool Init(FAutomationTestBase& Test, UStoryFlowProjectAsset* InProject, UClass* TemplateClass);
		/** Lets the last template's Slate widget go, starts the case's startup script and holds the new template's. */
		void Start();
		/**
		 * Paints the template at scale 1 into WidthDu x 1080, then again after FinishReveal, reading the target back
		 * before the renderer goes. False when there is nothing to paint or the target could not be read.
		 */
		bool Paint(float WidthDu);
		/**
		 * Paints the template once into a Frame-pixel target at Scale, as a screen of that size at that DPI scale shows it,
		 * and reads the target back into Pixels, when given, before the renderer goes. False when there is nothing to paint
		 * or the target could not be read.
		 */
		bool Draw(FIntPoint Frame, float Scale, TArray<FColor>* Pixels = nullptr);
		/**
		 * Part's rect from the template's top left as the last paint placed it, in du after Paint and in the frame's pixels after
		 * Draw; unset when Part does not show.
		 */
		TOptional<FStoryFlowWheelRect> RectOf(FName Part) const;
		/** Calls the template's OnDialogueUpdated with State through ProcessEvent, as the component's event does. */
		void Show(const FStoryFlowDialogueState& State);

		/**
		 * Sends Part's widget a mouse enter at its centre: moving the pointer there from where it was, or with bMoving
		 * false placing it there with no motion, as Slate's enter for a widget that arrives under a still pointer.
		 */
		void PointerEnter(FName Part, bool bMoving = true);
		/** Moves the pointer off the frame and sends Part's widget a mouse leave. */
		void PointerLeave(FName Part);
		/** Moves the pointer to LocalDu in Part and sends Part's widget a mouse move. */
		FReply MoveTo(FName Part, FVector2D LocalDu);
		/**
		 * Presses the left button at LocalDu in Part, routed as Slate routes it: from the widget under the pointer (a row's
		 * Button) up through the widgets it sits in to the template, until one handles it. bDoubleClick sends the press
		 * as the second click of a double click.
		 */
		FReply PressAt(FName Part, FVector2D LocalDu, bool bDoubleClick = false);
		/**
		 * Releases the left button at LocalDu in Part, routed as Slate routes it: to the widget the last press captured the
		 * mouse for, wherever the pointer is, else from the widget under the pointer up to the template, until one handles
		 * it. A release that lets the mouse go ends the capture.
		 */
		FReply ReleaseAt(FName Part, FVector2D LocalDu);
		/** Turns the mouse wheel by Delta over Part's centre with Modifiers held, routed as a press is. */
		FReply WheelOver(FName Part, float Delta, const FModifierKeysState& Modifiers = FModifierKeysState());
		/** Sends the template a key press as Slate's preview of it, with Modifiers held and the platform's KeyCode. */
		FReply KeyDown(const FKey& Key, const FModifierKeysState& Modifiers = FModifierKeysState(), bool bRepeat = false, uint32 KeyCode = 0);
		/** Sends the template a gamepad axis's new Value as Slate does, along the focus path to the template. */
		FReply StickTo(const FKey& Axis, float Value);
		/** Whether a press took the mouse and no release let it go yet: Slate then sends every pointer event to the captor. */
		bool HasCaptor() const { return Captor.IsValid(); }

		~FTemplateRig();

	private:
		FVector2D Pointer = FVector2D(-10000.0, -10000.0);
		/** The widget the last press captured the mouse for, until a release lets it go */
		TWeakPtr<SWidget> Captor;
		// Events point at these, so they live as long as the rig
		TSet<FKey> NoButtons;
		TSet<FKey> LeftButton = { EKeys::LeftMouseButton };

		FPointerEvent PointerEventTo(FVector2D At, const TSet<FKey>& Pressed, FKey Effecting, float WheelDelta = 0.f,
			const FModifierKeysState& Modifiers = FModifierKeysState());
		FReply Route(UWidget* From, TFunctionRef<FReply(SWidget&, const FGeometry&)> Send) const;
	};

	/**
	 * A gamepad's accept and back buttons as the platform has them, which are what a pad sends: its south and east face
	 * buttons where the tests run. The engine's own names for them changed in 5.7, so the tests ask the platform.
	 */
	FKey GamepadAccept();
	FKey GamepadBack();

	// The parity story's lines (the fixture's parity case): narration, a speaker, three options, six options, then one
	// more line before the end
	inline const TCHAR* const Narration = TEXT("b9568c11723c4fe883682894e51e5c40");
	inline const TCHAR* const Speaker = TEXT("0dc413f68bdc4bc29f42dbce73719fdd");
	inline const TCHAR* const ThreeOptions = TEXT("3b13255852244761b557e85c684c5198");
	inline const TCHAR* const SixOptions = TEXT("82444aa3015e4e529f6e88441314c307");
	inline const TCHAR* const LastLine = TEXT("a39ca5eb08c94383b689b035e2a3eb7e");

	/** The node of the line the rig's component shows. */
	FString NodeOn(const FTemplateRig& Rig);

	/** The text of the newest reply in the rig's dialogue log: the option chosen last, empty before any. */
	FString LastReply(const FTemplateRig& Rig);

	bool IsVisibility(const UWidget* Widget, ESlateVisibility Visibility);

	/** Shows the line on screen again as one that advances when its audio ends, which the player may not skip. */
	void ShowWaitingForAudio(FTemplateRig& Rig);

	/** The line on screen with Count options of its own, "Option 1" and so on, as a state Rig.Show takes. */
	FStoryFlowDialogueState WithOptions(const FTemplateRig& Rig, int32 Count);

	/**
	 * Expects Part to show at Expected, each value within Tolerance du, and, with bInFrame, to lie inside the WidthDu x
	 * 1080 frame, as the last paint placed it. A part that may run past the frame's edges, as the Visual Novel's portrait
	 * does, is checked with bInFrame false.
	 */
	void ExpectRect(FAutomationTestBase& Test, const FTemplateRig& Rig, const TCHAR* Part, double WidthDu, const FStoryFlowWheelRect& Expected,
		double Tolerance = 0.01, bool bInFrame = true);

	/** Expects Part not to show: hidden, collapsed, transparent or of no size, as the parity captures leave it out. */
	void ExpectAbsent(FAutomationTestBase& Test, const FTemplateRig& Rig, const TCHAR* Part, const FString& When);

	/** A transient Width x Height texture filled with Colour, as a picture the story sets: a backdrop or a portrait. */
	UTexture2D* TransientTexture(int32 Width, int32 Height, FColor Colour);

	/**
	 * Expects the pixel at (X, Y) of a Width-pixel-wide frame Draw read back to read Expected, each channel within
	 * Tolerance. What names the pixel in the message.
	 */
	void ExpectPixel(FAutomationTestBase& Test, const TArray<FColor>& Pixels, int32 Width, int32 X, int32 Y, FColor Expected, const FString& What,
		int32 Tolerance = 2);
}

#endif // WITH_DEV_AUTOMATION_TESTS
