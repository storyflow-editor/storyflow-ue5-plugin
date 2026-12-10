// Copyright 2026 StoryFlow. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UI/StoryFlowDialogueWidget.h"
#include "UI/Templates/StoryFlowTemplateTween.h"
#include "StoryFlowTemplateWidget.generated.h"

class UButton;
class UPanelWidget;
class UStoryFlowTemplateOptionRow;
struct FKey;

/** How a template is to show a line */
UENUM()
enum class EStoryFlowTemplateShow : uint8
{
	/** A line entered anew or brought back by Back: it shows whole, fades in and starts with no highlight */
	New,
	/** The line on screen shown again, as after a variable it shows changed: nothing fades */
	Update
};

/** What gave a template its highlight */
enum class EStoryFlowHighlightSource : uint8
{
	/** The keys or the mouse wheel: the highlight stays when the pointer leaves its row */
	Keys,
	/** The pointer: the highlight goes when the pointer leaves its row */
	Hover
};

/** One fade a template runs: a widget's render opacity from From to To over Duration, after Delay */
struct FStoryFlowTemplateFade
{
	TWeakObjectPtr<UWidget> Widget;
	float From = 0.f;
	float To = 1.f;
	float Duration = 0.f;
	float Delay = 0.f;
	float Elapsed = 0.f;
	EStoryFlowTemplateEase Ease = EStoryFlowTemplateEase::Linear;
};

/**
 * The base of StoryFlow Editor's dialogue UI templates. It does what every template shares, so a template's own class
 * lays out its parts and shows a line in them through ShowState:
 * - Back shows only while the base enables it, and Leave ends the dialogue;
 * - from its construction until the dialogue ends it holds the player's input, reading the keys, a gamepad's D-pad, left
 *   stick and south button, the mouse wheel and the clicks no button takes: Space goes on from a line, Enter and the
 *   south button choose the highlighted option and otherwise go on as Space does, F and the digits only choose, Up and
 *   Down move the highlight and Escape leaves;
 * - it keeps a highlight over the shown options, which the keys, the wheel and the pointer move;
 * - it makes a row per shown option from OptionRowClass in GetOptionsPanel and keeps the rows for later lines;
 * - it fades the frame in as a dialogue starts, and the Line and its options in on each new line.
 * Parts go by the names StoryFlow Editor's templates give them, which FindPart finds.
 */
UCLASS(Abstract)
class STORYFLOWRUNTIME_API UStoryFlowTemplateWidget : public UStoryFlowDialogueWidget
{
	GENERATED_BODY()

public:
	UStoryFlowTemplateWidget(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	/** Goes back a line: the base's BackButton, shown only while the base enables it and hidden in its place otherwise */
	UPROPERTY(BlueprintReadOnly, Category = "StoryFlow|Template", meta = (BindWidget))
	TObjectPtr<UButton> Back;

	/** Ends the dialogue */
	UPROPERTY(BlueprintReadOnly, Category = "StoryFlow|Template", meta = (BindWidget))
	TObjectPtr<UButton> Leave;

	/** How long the frame stays clear as a dialogue starts, in seconds */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "StoryFlow|Template")
	float FadeInDelay = 0.22f;

	/** How long the frame then takes to fade in, in seconds */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "StoryFlow|Template")
	float FadeInDuration = 0.22f;

	/** How long a new line takes to fade in, in seconds */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "StoryFlow|Template")
	float LineFadeDuration = 0.12f;

	/** How long a new line's options take to fade in, in seconds; they take no input meanwhile */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "StoryFlow|Template")
	float OptionsFadeDuration = 0.18f;

	/** The row each shown option gets in GetOptionsPanel, named by RowName */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "StoryFlow|Template")
	TSubclassOf<UStoryFlowTemplateOptionRow> OptionRowClass;

	/**
	 * Whether the template holds the player's input: from its construction until the dialogue ends, it goes or a newer
	 * template constructed for the same player takes the claim over
	 */
	UPROPERTY(BlueprintReadOnly, Category = "StoryFlow|Template")
	bool bOwnsInput = false;

	/** Ends every fade where it was going, and the template's own motion */
	UFUNCTION(BlueprintCallable, Category = "StoryFlow|Template")
	void FinishReveal();

	/** True while nothing fades or moves */
	UFUNCTION(BlueprintPure, Category = "StoryFlow|Template")
	bool IsSettled() const;

	/** Moves every fade on by DeltaSeconds, as the tick does */
	void StepFades(float DeltaSeconds);

	/** Acts on a press of Key with the platform's KeyCode, as the key handler does. Returns whether the key is the template's */
	bool PressKey(const FKey& Key, uint32 KeyCode = 0);

	/** Moves the highlight as the mouse wheel turned by WheelDelta does. Returns whether the template takes the turn */
	bool ScrollHighlight(float WheelDelta);

	/** Acts on a click no button took, advancing a line that can advance. Returns whether the template takes it */
	bool ClickStage();

	/** The part named Name: a widget of the template's tree or one of its option rows */
	virtual UWidget* FindPart(FName Name) const;

	/** The line the template shows */
	const FStoryFlowDialogueState& GetShownState() const { return ShownState; }

	/** The highlighted option's index among the shown options, -1 for none */
	int32 GetHighlight() const { return HighlightIndex; }

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply NativeOnAnalogValueChanged(const FGeometry& InGeometry, const FAnalogInputEvent& InAnalogEvent) override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseButtonDoubleClick(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseWheel(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

	virtual void OnDialogueStarted_Implementation() override;
	virtual void OnDialogueUpdated_Implementation(const FStoryFlowDialogueState& DialogueState) override;
	virtual void OnDialogueRestored_Implementation(const FStoryFlowDialogueState& DialogueState) override;
	virtual void OnDialogueEnded_Implementation() override;
	virtual void OnRollbackAvailabilityChanged_Implementation(const FStoryFlowRollbackAvailability& Availability) override;
	virtual void OnDialogueLogChanged_Implementation() override;

	// ========================================================================
	// For templates
	// ========================================================================

	/** Shows State in the template's parts: New for a line entered anew or brought back by Back, Update for the same line */
	virtual void ShowState(const FStoryFlowDialogueState& State, EStoryFlowTemplateShow How) {}

	/** The panel ShowRows fills with option rows; none makes no rows */
	virtual UPanelWidget* GetOptionsPanel() const { return nullptr; }

	/**
	 * Whether Next's options take the place of the ones shown with no fade, asked before Next shows. The base fades a new
	 * line's options in; the wheel holds a wheel up from one line to the next.
	 */
	virtual bool KeepsOptionsUp(const FStoryFlowDialogueState& Next) const { return false; }

	/** The name of the row for the option at Index: Option1, Option2 and so on */
	virtual FName RowName(int32 Index) const;

	/** Draws the highlight on the option at Index, -1 for none. The base lights the matching row and unlights the rest */
	virtual void OnHighlightChanged(int32 Index);

	/** The dialogue log changed. It is read as it stands; the component raises this between walks, never inside one */
	virtual void OnLogChanged() {}

	/** Whether the line's audio plays */
	virtual bool IsLineAudioPlaying() const;

	/** Whether the template's own motion runs, which IsSettled waits for */
	virtual bool IsBusy() const { return false; }

	/** Ends the template's own motion where it was going, as FinishReveal does the fades */
	virtual void FinishOwnMotion() {}

	/** Shows a row per option in GetOptionsPanel, making the rows it lacks, and hides the rest */
	void ShowRows(const TArray<FStoryFlowDialogueOption>& Options);

	/** Puts Gap du between each row in a vertical GetOptionsPanel and the one above it */
	void SpaceRows(float Gap);

	/** The row showing the option at Index, null when none shows it */
	UStoryFlowTemplateOptionRow* GetRow(int32 Index) const;

	/** Whether a press advances the line: it shows no options, it can advance and no audio it waits for plays */
	bool CanAdvanceNow() const;

	/** Whether the options take input: not while they fade in, nor while the frame does as the dialogue starts */
	bool OptionsAcceptInput() const;

	/** Chooses the shown option at Index once the options take input */
	void Choose(int32 Index);

	/** Advances the line when it can advance now */
	void Advance();

	/** Ends the dialogue */
	void LeaveDialogue();

	/** Highlights the shown option at Index, none for any other index */
	void Highlight(int32 Index, EStoryFlowHighlightSource Source);

	/** The pointer came onto the shown option at Index: it takes the highlight, as a row the pointer moves onto does */
	void HoverOption(int32 Index);

	/** The pointer left the option at Index: a highlight the pointer gave it goes, one the keys gave stays */
	void UnhoverOption(int32 Index);

	/** Fades Widget's render opacity from From to To over Duration seconds, after Delay, replacing a fade it runs */
	void Fade(UWidget* Widget, float From, float To, float Duration, EStoryFlowTemplateEase Ease, float Delay = 0.f);

	/** Text with each run of white space made one space and none at either end, as CSS shows it */
	static FString CollapseWhiteSpace(const FString& Text);

	/** The line as StoryFlow Editor's subtitle shows it: "Speaker: text", the text alone for narration, nothing without text */
	static FString SubtitleOf(const FStoryFlowDialogueState& State);

private:
	UPROPERTY(Transient)
	FStoryFlowDialogueState ShownState;

	/** The rows made so far, in option order; the first ShownRowCount show */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStoryFlowTemplateOptionRow>> Rows;

	int32 ShownRowCount = 0;
	int32 HighlightIndex = INDEX_NONE;
	EStoryFlowHighlightSource HighlightSource = EStoryFlowHighlightSource::Keys;
	/** The row the pointer last moved over, until it leaves the row or a new line shows */
	TWeakObjectPtr<UStoryFlowTemplateOptionRow> PointerRow;
	/** The component and entry serial of the line last shown */
	TWeakObjectPtr<UStoryFlowComponent> ShownComponent;
	TOptional<uint64> ShownSerial;
	TArray<FStoryFlowTemplateFade> Fades;
	bool bCursorWasShown = false;
	bool bReportedNoRowClass = false;

	/** Whether the template follows a running dialogue: bound to a component that has one */
	bool IsFollowing() const;
	void Present(const FStoryFlowDialogueState& State);
	void UpdateBack();
	bool HandleKey(const FKey& Key, uint32 KeyCode, bool bRepeat);
	void MoveHighlight(int32 Step);
	int32 ShownIndexOf(const UStoryFlowTemplateOptionRow* Row) const;
	UWidget* OptionsGroup() const;
	bool IsFading(const UWidget* Widget) const;
	void FinishFade(UWidget* Widget);
	void ClaimInput();
	void HandInputBack();
	void HandleRowHovered(UStoryFlowTemplateOptionRow* Row);
	void HandleRowUnhovered(UStoryFlowTemplateOptionRow* Row);
	void HandleRowClicked(UStoryFlowTemplateOptionRow* Row);

	UFUNCTION()
	void HandleLeaveClicked();
};
