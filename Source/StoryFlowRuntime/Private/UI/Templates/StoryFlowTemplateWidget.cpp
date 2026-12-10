// Copyright 2026 StoryFlow. All Rights Reserved.

#include "UI/Templates/StoryFlowTemplateWidget.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Components/Button.h"
#include "Components/PanelWidget.h"
#include "Components/StoryFlowComponent.h"
#include "Components/VerticalBoxSlot.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Misc/EngineVersionComparison.h"
#include "StoryFlowRuntime.h"
#include "UI/Templates/StoryFlowTemplateOptionRow.h"
#include "UObject/UObjectIterator.h"

namespace StoryFlowTemplateWidgetPrivate
{
	/**
	 * The option 1 to 9 a key chooses, 0 for none. The number row goes by its place: on Windows its virtual key codes
	 * are '1' to '9' whatever the layout labels it, as AZERTY's Ampersand, E_AccentAigu and the rest. Elsewhere it goes
	 * by its digit labels. The keypad goes by its label, which reads Left, Home and the like while NumLock is off; those
	 * keys' codes are never '1' to '9'.
	 */
	int32 DigitOf(const FKey& Key, const uint32 KeyCode)
	{
#if PLATFORM_WINDOWS
		if (KeyCode >= '1' && KeyCode <= '9') return static_cast<int32>(KeyCode - '0');
#endif
		static const FKey Row[] = {
			EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine };
		static const FKey Pad[] = {
			EKeys::NumPadOne, EKeys::NumPadTwo, EKeys::NumPadThree, EKeys::NumPadFour, EKeys::NumPadFive, EKeys::NumPadSix,
			EKeys::NumPadSeven, EKeys::NumPadEight, EKeys::NumPadNine };
		for (int32 Index = 0; Index < 9; ++Index)
		{
			if (Key == Row[Index] || Key == Pad[Index]) return Index + 1;
		}
		return 0;
	}

	/** Up, and the gamepad's D-pad and left stick pushed up */
	bool IsUpKey(const FKey& Key)
	{
		return Key == EKeys::Up || Key == EKeys::Gamepad_DPad_Up || Key == EKeys::Gamepad_LeftStick_Up;
	}

	bool IsDownKey(const FKey& Key)
	{
		return Key == EKeys::Down || Key == EKeys::Gamepad_DPad_Down || Key == EKeys::Gamepad_LeftStick_Down;
	}

	/** The gamepad's sideways directions, which Slate would turn into navigation away from the template */
	bool IsSidewaysKey(const FKey& Key)
	{
		return Key == EKeys::Gamepad_DPad_Left || Key == EKeys::Gamepad_DPad_Right || Key == EKeys::Gamepad_LeftStick_Left
			|| Key == EKeys::Gamepad_LeftStick_Right;
	}

	/**
	 * A gamepad's accept button: its south face button on every platform the plugin ships for
	 * (FGenericPlatformInput::GetGamepadAcceptKey). From 5.7 the engine names it through a virtual key and deprecates
	 * the constant the engines before it have.
	 */
	bool IsAcceptKey(const FKey& Key)
	{
#if UE_VERSION_OLDER_THAN(5, 7, 0)
		return Key == EKeys::Virtual_Accept;
#else
		return Key == EKeys::Virtual_Gamepad_Accept.GetVirtualKey();
#endif
	}

	/** The keys the dialogue uses. A gamepad's back button is left to the game. */
	bool IsDialogueKey(const FKey& Key)
	{
		return IsUpKey(Key) || IsDownKey(Key) || IsSidewaysKey(Key) || Key == EKeys::Enter || Key == EKeys::F || Key == EKeys::SpaceBar
			|| Key == EKeys::Escape || IsAcceptKey(Key);
	}
}

UStoryFlowTemplateWidget::UStoryFlowTemplateWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// Keys reach only a widget that holds the focus, which the template takes with the player's input
	SetIsFocusable(true);
}

// ============================================================================
// Lifecycle
// ============================================================================

void UStoryFlowTemplateWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	// Inside CreateWidget, before the component binds the template, so the base binds Back's click and enables it
	BackButton = Back;
	if (Leave) Leave->OnClicked.AddUniqueDynamic(this, &UStoryFlowTemplateWidget::HandleLeaveClicked);
}

void UStoryFlowTemplateWidget::NativeConstruct()
{
	Super::NativeConstruct();
	ClaimInput();
}

void UStoryFlowTemplateWidget::NativeDestruct()
{
	HandInputBack();
	Super::NativeDestruct();
}

void UStoryFlowTemplateWidget::NativeTick(const FGeometry& MyGeometry, const float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	StepFades(InDeltaTime);
}

void UStoryFlowTemplateWidget::ClaimInput()
{
	APlayerController* Player = GetOwningPlayer();
	if (!Player) return;
	if (!bOwnsInput)
	{
		bCursorWasShown = Player->bShowMouseCursor != 0;
		// A template that a restart let go of may still hold this player's input. It hands the claim over, so it gives
		// nothing back when it goes, and this one puts the cursor back as it was before that one took it
		for (TObjectIterator<UStoryFlowTemplateWidget> Other; Other; ++Other)
		{
			if (*Other == this || !Other->bOwnsInput || Other->GetOwningPlayer() != Player) continue;
			Other->bOwnsInput = false;
			bCursorWasShown = Other->bCursorWasShown;
		}
	}
	bOwnsInput = true;
	UWidgetBlueprintLibrary::SetInputMode_UIOnlyEx(Player, this);
	Player->SetShowMouseCursor(true);
}

void UStoryFlowTemplateWidget::HandInputBack()
{
	if (!bOwnsInput) return;
	bOwnsInput = false;
	// The player may already be gone, as when Play in Editor stops first
	if (APlayerController* Player = GetOwningPlayer())
	{
		UWidgetBlueprintLibrary::SetInputMode_GameOnly(Player);
		Player->SetShowMouseCursor(bCursorWasShown);
	}
}

bool UStoryFlowTemplateWidget::IsFollowing() const
{
	return IsValid(StoryFlowComponent) && StoryFlowComponent->IsDialogueActive();
}

// ============================================================================
// The component's events
// ============================================================================

void UStoryFlowTemplateWidget::OnDialogueStarted_Implementation()
{
	Super::OnDialogueStarted_Implementation();
	// A listener ahead of this one may have ended the dialogue already
	if (!IsFollowing()) return;
	// The dialogue's first line shows as a new one, whatever this template showed before
	ShownSerial.Reset();
	Highlight(INDEX_NONE, EStoryFlowHighlightSource::Keys);
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	UpdateBack();
	Fade(GetRootWidget(), 0.f, 1.f, FadeInDuration, EStoryFlowTemplateEase::Linear, FadeInDelay);
}

void UStoryFlowTemplateWidget::OnDialogueUpdated_Implementation(const FStoryFlowDialogueState& DialogueState)
{
	Super::OnDialogueUpdated_Implementation(DialogueState);
	Present(DialogueState);
}

void UStoryFlowTemplateWidget::OnDialogueRestored_Implementation(const FStoryFlowDialogueState& DialogueState)
{
	Super::OnDialogueRestored_Implementation(DialogueState);
	// Back brought the line back under a serial of its own, so it shows whole and fades in as a new line does
	Present(DialogueState);
}

void UStoryFlowTemplateWidget::OnDialogueEnded_Implementation()
{
	Super::OnDialogueEnded_Implementation();
	// No fade out: the template hides at once, at rest
	Highlight(INDEX_NONE, EStoryFlowHighlightSource::Keys);
	PointerRow = nullptr;
	FinishReveal();
	SetVisibility(ESlateVisibility::Collapsed);
	UpdateBack();
	HandInputBack();
}

void UStoryFlowTemplateWidget::OnRollbackAvailabilityChanged_Implementation(const FStoryFlowRollbackAvailability& Availability)
{
	Super::OnRollbackAvailabilityChanged_Implementation(Availability);
	// The base enabled Back or not just before
	UpdateBack();
}

void UStoryFlowTemplateWidget::OnDialogueLogChanged_Implementation()
{
	Super::OnDialogueLogChanged_Implementation();
	OnLogChanged();
}

void UStoryFlowTemplateWidget::Present(const FStoryFlowDialogueState& State)
{
	// A listener ahead of this one may have moved the dialogue on or ended it: only the line on screen shows
	if (!IsFollowing() || State.NodeId != StoryFlowComponent->GetCurrentDialogue().NodeId) return;
	const uint64 Serial = StoryFlowComponent->GetDialogueEntrySerial();
	const bool bNew = !ShownSerial.IsSet() || ShownSerial.GetValue() != Serial || ShownComponent.Get() != StoryFlowComponent;
	ShownSerial = Serial;
	ShownComponent = StoryFlowComponent;
	ShownState = State;
	if (!bNew)
	{
		ShowState(State, EStoryFlowTemplateShow::Update);
		// The same line may show fewer options now, and its highlight is drawn again over what ShowState drew
		Highlight(HighlightIndex, HighlightSource);
		UpdateBack();
		return;
	}
	// A keyboard highlight does not carry into the next line, and a row now under the still pointer waits for it to move
	Highlight(INDEX_NONE, EStoryFlowHighlightSource::Keys);
	PointerRow = nullptr;
	// Asked before the line shows, while the template still shows the last one's options
	const bool bHeld = State.Options.Num() > 0 && KeepsOptionsUp(State);
	ShowState(State, EStoryFlowTemplateShow::New);
	Fade(FindPart(TEXT("Line")), 0.f, 1.f, LineFadeDuration, EStoryFlowTemplateEase::QuadOut);
	if (State.Options.Num() > 0 && !bHeld) Fade(OptionsGroup(), 0.f, 1.f, OptionsFadeDuration, EStoryFlowTemplateEase::CssEaseOut);
	else FinishFade(OptionsGroup());
	UpdateBack();
}

void UStoryFlowTemplateWidget::UpdateBack()
{
	if (!Back) return;
	// Shown only while the base enables it, and Hidden otherwise so it keeps its place
	Back->SetVisibility(IsFollowing() && Back->GetIsEnabled() ? ESlateVisibility::Visible : ESlateVisibility::Hidden);
}

void UStoryFlowTemplateWidget::HandleLeaveClicked()
{
	LeaveDialogue();
}

// ============================================================================
// Input
// ============================================================================

FReply UStoryFlowTemplateWidget::NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	// A key pressed with Ctrl, Alt or Command held is the game's
	const bool bModified = InKeyEvent.IsControlDown() || InKeyEvent.IsAltDown() || InKeyEvent.IsCommandDown();
	if (!bModified && HandleKey(InKeyEvent.GetKey(), InKeyEvent.GetKeyCode(), InKeyEvent.IsRepeat())) return FReply::Handled();
	return Super::NativeOnPreviewKeyDown(InGeometry, InKeyEvent);
}

FReply UStoryFlowTemplateWidget::NativeOnAnalogValueChanged(const FGeometry& InGeometry, const FAnalogInputEvent& InAnalogEvent)
{
	// The left stick moves the highlight through its Up and Down keys. Its axes are taken too, else Slate turns them into
	// navigation that can move the focus away from the template
	const FKey Axis = InAnalogEvent.GetKey();
	const bool bModified = InAnalogEvent.IsControlDown() || InAnalogEvent.IsAltDown() || InAnalogEvent.IsCommandDown();
	if (!bModified && IsFollowing() && (Axis == EKeys::Gamepad_LeftX || Axis == EKeys::Gamepad_LeftY)) return FReply::Handled();
	return Super::NativeOnAnalogValueChanged(InGeometry, InAnalogEvent);
}

FReply UStoryFlowTemplateWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	// Only a press no button took reaches the template
	if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton && ClickStage()) return FReply::Handled();
	return Super::NativeOnMouseButtonDown(InGeometry, InMouseEvent);
}

FReply UStoryFlowTemplateWidget::NativeOnMouseButtonDoubleClick(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	// Slate sends the second press of a double click as a double click in place of a press
	if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton && ClickStage()) return FReply::Handled();
	return Super::NativeOnMouseButtonDoubleClick(InGeometry, InMouseEvent);
}

FReply UStoryFlowTemplateWidget::NativeOnMouseWheel(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	// The wheel turned with Ctrl, Alt or Command held is the game's
	const bool bModified = InMouseEvent.IsControlDown() || InMouseEvent.IsAltDown() || InMouseEvent.IsCommandDown();
	if (!bModified && ScrollHighlight(InMouseEvent.GetWheelDelta())) return FReply::Handled();
	return Super::NativeOnMouseWheel(InGeometry, InMouseEvent);
}

bool UStoryFlowTemplateWidget::PressKey(const FKey& Key, const uint32 KeyCode)
{
	return HandleKey(Key, KeyCode, false);
}

bool UStoryFlowTemplateWidget::HandleKey(const FKey& Key, const uint32 KeyCode, const bool bRepeat)
{
	using namespace StoryFlowTemplateWidgetPrivate;
	if (!IsFollowing()) return false;
	const int32 Digit = DigitOf(Key, KeyCode);
	if (Digit == 0 && !IsDialogueKey(Key)) return false;
	const bool bDown = IsDownKey(Key);
	const bool bMove = bDown || IsUpKey(Key);
	// A held key repeats only Up and Down
	if (bRepeat && !bMove) return true;
	if (Key == EKeys::Escape) LeaveDialogue();
	else if (Key == EKeys::SpaceBar) Advance();
	// A gamepad's accept advances as Space does, and otherwise chooses the highlighted option
	else if (IsAcceptKey(Key) && CanAdvanceNow()) Advance();
	// Enter (the keypad's too, which Unreal gives the same key) chooses the highlighted option once the options take
	// input, and otherwise does as Space does. F only ever chooses
	else if (Key == EKeys::Enter && (HighlightIndex == INDEX_NONE || !OptionsAcceptInput())) Advance();
	// Taken and left alone, so the focus stays with the template
	else if (IsSidewaysKey(Key)) return true;
	// The options take no input while they fade in, nor while the frame does as the dialogue starts
	else if (!OptionsAcceptInput()) return true;
	else if (Digit > 0) Choose(Digit - 1);
	else if (bMove) MoveHighlight(bDown ? 1 : -1);
	else if (HighlightIndex != INDEX_NONE) Choose(HighlightIndex);
	return true;
}

bool UStoryFlowTemplateWidget::ScrollHighlight(const float WheelDelta)
{
	if (!IsFollowing() || ShownState.Options.Num() == 0 || WheelDelta == 0.f) return false;
	// Turned up, it moves the highlight up
	if (OptionsAcceptInput()) MoveHighlight(WheelDelta > 0.f ? -1 : 1);
	return true;
}

bool UStoryFlowTemplateWidget::ClickStage()
{
	if (!IsFollowing()) return false;
	Advance();
	return true;
}

void UStoryFlowTemplateWidget::MoveHighlight(const int32 Step)
{
	const int32 Count = ShownState.Options.Num();
	if (Count == 0) return;
	// With none, Down highlights the first option and Up the last; moves stop at the ends
	const int32 Index = HighlightIndex == INDEX_NONE ? (Step > 0 ? 0 : Count - 1) : FMath::Clamp(HighlightIndex + Step, 0, Count - 1);
	Highlight(Index, EStoryFlowHighlightSource::Keys);
}

// ============================================================================
// For templates
// ============================================================================

FName UStoryFlowTemplateWidget::RowName(const int32 Index) const
{
	return FName(*FString::Printf(TEXT("Option%d"), Index + 1));
}

void UStoryFlowTemplateWidget::OnHighlightChanged(const int32 Index)
{
	for (int32 Each = 0; Each < Rows.Num(); ++Each)
	{
		if (Rows[Each]) Rows[Each]->SetHighlighted(Each == Index && Each < ShownRowCount);
	}
}

bool UStoryFlowTemplateWidget::IsLineAudioPlaying() const
{
	return IsValid(StoryFlowComponent) && StoryFlowComponent->IsDialogueAudioPlaying();
}

void UStoryFlowTemplateWidget::ShowRows(const TArray<FStoryFlowDialogueOption>& Options)
{
	UPanelWidget* Panel = GetOptionsPanel();
	int32 Count = Panel ? Options.Num() : 0;
	if (Count > 0 && !OptionRowClass)
	{
		// Said once, and the options still choose by key
		if (!bReportedNoRowClass)
		{
			bReportedNoRowClass = true;
			UE_LOG(LogStoryFlow, Error, TEXT("The dialogue template %s has no OptionRowClass, so its options show no rows."), *GetClass()->GetName());
		}
		Count = 0;
	}
	// Rows are made as more options show and kept for later lines: making one again under its name would clash
	while (Rows.Num() < Count)
	{
		UStoryFlowTemplateOptionRow* Row = CreateWidget<UStoryFlowTemplateOptionRow>(this, OptionRowClass, RowName(Rows.Num()));
		if (!Row) break;
		Row->OnRowHovered.AddUObject(this, &UStoryFlowTemplateWidget::HandleRowHovered);
		Row->OnRowUnhovered.AddUObject(this, &UStoryFlowTemplateWidget::HandleRowUnhovered);
		Row->OnRowClicked.AddUObject(this, &UStoryFlowTemplateWidget::HandleRowClicked);
		Panel->AddChild(Row);
		Rows.Add(Row);
	}
	ShownRowCount = FMath::Min(Count, Rows.Num());
	for (int32 Index = 0; Index < Rows.Num(); ++Index)
	{
		UStoryFlowTemplateOptionRow* Row = Rows[Index];
		if (!Row) continue;
		const bool bShown = Index < ShownRowCount;
		if (bShown) Row->SetOption(Index + 1, Options[Index].Text);
		Row->SetHighlighted(bShown && Index == HighlightIndex);
		Row->SetVisibility(bShown ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}
}

void UStoryFlowTemplateWidget::SpaceRows(const float Gap)
{
	UPanelWidget* Panel = GetOptionsPanel();
	if (!Panel) return;
	// Rows are added in option order, so a row's place in the panel is its index
	for (int32 Index = 0; Index < Panel->GetChildrenCount(); ++Index)
	{
		if (UVerticalBoxSlot* RowSlot = Cast<UVerticalBoxSlot>(Panel->GetChildAt(Index)->Slot))
		{
			RowSlot->SetPadding(FMargin(0.f, Index > 0 ? Gap : 0.f, 0.f, 0.f));
		}
	}
}

UStoryFlowTemplateOptionRow* UStoryFlowTemplateWidget::GetRow(const int32 Index) const
{
	return Index >= 0 && Index < ShownRowCount ? Rows[Index].Get() : nullptr;
}

int32 UStoryFlowTemplateWidget::ShownIndexOf(const UStoryFlowTemplateOptionRow* Row) const
{
	const int32 Index = Row ? Rows.IndexOfByPredicate([Row](const TObjectPtr<UStoryFlowTemplateOptionRow>& Each) { return Each.Get() == Row; }) : INDEX_NONE;
	return Index < ShownRowCount ? Index : INDEX_NONE;
}

void UStoryFlowTemplateWidget::HandleRowHovered(UStoryFlowTemplateOptionRow* Row)
{
	// Each motion over a row reports it: only the first since the pointer came onto it, or since a new line showed, counts
	const int32 Index = ShownIndexOf(Row);
	if (Index == INDEX_NONE || !IsFollowing() || PointerRow.Get() == Row) return;
	PointerRow = Row;
	HoverOption(Index);
}

void UStoryFlowTemplateWidget::HandleRowUnhovered(UStoryFlowTemplateOptionRow* Row)
{
	if (PointerRow.Get() == Row) PointerRow = nullptr;
	UnhoverOption(ShownIndexOf(Row));
}

void UStoryFlowTemplateWidget::HandleRowClicked(UStoryFlowTemplateOptionRow* Row)
{
	const int32 Index = ShownIndexOf(Row);
	if (Index != INDEX_NONE) Choose(Index);
}

bool UStoryFlowTemplateWidget::CanAdvanceNow() const
{
	if (!IsFollowing() || ShownState.Options.Num() > 0 || !ShownState.bCanAdvance) return false;
	// A line that advances when its audio ends waits for it unless the player may skip; audio that failed or ended no
	// longer plays
	return !(ShownState.bAudioAdvanceOnEnd && !ShownState.bAudioAllowSkip && IsLineAudioPlaying());
}

bool UStoryFlowTemplateWidget::OptionsAcceptInput() const
{
	return IsFollowing() && !IsFading(GetRootWidget()) && !IsFading(OptionsGroup());
}

void UStoryFlowTemplateWidget::Choose(const int32 Index)
{
	if (!OptionsAcceptInput() || !ShownState.Options.IsValidIndex(Index)) return;
	// A copy: the line this choice leads to replaces the shown state while the component still reads the id
	const FString OptionId = ShownState.Options[Index].Id;
	SelectOption(OptionId);
}

void UStoryFlowTemplateWidget::Advance()
{
	if (CanAdvanceNow()) AdvanceDialogue();
}

void UStoryFlowTemplateWidget::LeaveDialogue()
{
	if (IsFollowing()) StoryFlowComponent->StopDialogue();
}

void UStoryFlowTemplateWidget::Highlight(const int32 Index, const EStoryFlowHighlightSource Source)
{
	HighlightIndex = ShownState.Options.IsValidIndex(Index) ? Index : INDEX_NONE;
	HighlightSource = Source;
	OnHighlightChanged(HighlightIndex);
}

void UStoryFlowTemplateWidget::HoverOption(const int32 Index)
{
	if (IsFollowing() && ShownState.Options.IsValidIndex(Index)) Highlight(Index, EStoryFlowHighlightSource::Hover);
}

void UStoryFlowTemplateWidget::UnhoverOption(const int32 Index)
{
	// A highlight the pointer gave goes with it; one the keys gave stays
	if (Index != INDEX_NONE && Index == HighlightIndex && HighlightSource == EStoryFlowHighlightSource::Hover)
	{
		Highlight(INDEX_NONE, EStoryFlowHighlightSource::Hover);
	}
}

UWidget* UStoryFlowTemplateWidget::FindPart(const FName Name) const
{
	if (UWidget* Part = GetWidgetFromName(Name)) return Part;
	for (const TObjectPtr<UStoryFlowTemplateOptionRow>& Row : Rows)
	{
		if (Row && Row->GetFName() == Name) return Row;
	}
	return nullptr;
}

UWidget* UStoryFlowTemplateWidget::OptionsGroup() const
{
	// The options fade as one group: the Options of a template that lists them, else the Wheel
	if (UWidget* Options = FindPart(TEXT("Options"))) return Options;
	return FindPart(TEXT("Wheel"));
}

FString UStoryFlowTemplateWidget::SubtitleOf(const FStoryFlowDialogueState& State)
{
	if (State.Text.IsEmpty()) return FString();
	return State.Character.Name.IsEmpty() ? State.Text : State.Character.Name + TEXT(": ") + State.Text;
}

FString UStoryFlowTemplateWidget::CollapseWhiteSpace(const FString& Text)
{
	FString Collapsed;
	Collapsed.Reserve(Text.Len());
	bool bSpace = false;
	for (const TCHAR Character : Text)
	{
		if (Character == TEXT(' ') || Character == TEXT('\t') || Character == TEXT('\n') || Character == TEXT('\r') || Character == TEXT('\f'))
		{
			bSpace = !Collapsed.IsEmpty();
			continue;
		}
		if (bSpace) Collapsed.AppendChar(TEXT(' '));
		bSpace = false;
		Collapsed.AppendChar(Character);
	}
	return Collapsed;
}

// ============================================================================
// Fades
// ============================================================================

void UStoryFlowTemplateWidget::Fade(UWidget* Widget, const float From, const float To, const float Duration, const EStoryFlowTemplateEase Ease, const float Delay)
{
	if (!Widget) return;
	Fades.RemoveAll([Widget](const FStoryFlowTemplateFade& Each) { return Each.Widget.Get() == Widget; });
	if (Duration <= 0.f && Delay <= 0.f)
	{
		Widget->SetRenderOpacity(To);
		return;
	}
	Widget->SetRenderOpacity(From);
	FStoryFlowTemplateFade& Added = Fades.AddDefaulted_GetRef();
	Added.Widget = Widget;
	Added.From = From;
	Added.To = To;
	Added.Duration = Duration;
	Added.Delay = Delay;
	Added.Ease = Ease;
}

void UStoryFlowTemplateWidget::StepFades(const float DeltaSeconds)
{
	const float Step = FMath::Max(DeltaSeconds, 0.f);
	for (int32 Index = 0; Index < Fades.Num();)
	{
		FStoryFlowTemplateFade& Each = Fades[Index];
		UWidget* Widget = Each.Widget.Get();
		if (!Widget)
		{
			Fades.RemoveAt(Index);
			continue;
		}
		Each.Elapsed += Step;
		const float Time = Each.Elapsed - Each.Delay;
		if (Time >= Each.Duration)
		{
			Widget->SetRenderOpacity(Each.To);
			Fades.RemoveAt(Index);
			continue;
		}
		const float Progress = Time <= 0.f ? 0.f : Time / Each.Duration;
		Widget->SetRenderOpacity(FMath::Lerp(Each.From, Each.To, StoryFlowTemplateEase(Each.Ease, Progress)));
		++Index;
	}
}

void UStoryFlowTemplateWidget::FinishReveal()
{
	for (const FStoryFlowTemplateFade& Each : Fades)
	{
		if (UWidget* Widget = Each.Widget.Get()) Widget->SetRenderOpacity(Each.To);
	}
	Fades.Reset();
	FinishOwnMotion();
}

bool UStoryFlowTemplateWidget::IsSettled() const
{
	for (const FStoryFlowTemplateFade& Each : Fades)
	{
		if (Each.Widget.IsValid()) return false;
	}
	return !IsBusy();
}

bool UStoryFlowTemplateWidget::IsFading(const UWidget* Widget) const
{
	return Widget && Fades.ContainsByPredicate([Widget](const FStoryFlowTemplateFade& Each) { return Each.Widget.Get() == Widget; });
}

void UStoryFlowTemplateWidget::FinishFade(UWidget* Widget)
{
	if (!Widget) return;
	const int32 Index = Fades.IndexOfByPredicate([Widget](const FStoryFlowTemplateFade& Each) { return Each.Widget.Get() == Widget; });
	if (Index == INDEX_NONE) return;
	Widget->SetRenderOpacity(Fades[Index].To);
	Fades.RemoveAt(Index);
}
