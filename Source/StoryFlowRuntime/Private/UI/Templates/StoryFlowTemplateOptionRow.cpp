// Copyright 2026 StoryFlow. All Rights Reserved.

#include "UI/Templates/StoryFlowTemplateOptionRow.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"

void UStoryFlowTemplateOptionRow::SetOption(const int32 InNumber, const FString& Text)
{
	if (Number) Number->SetText(FText::FromString(FString::FromInt(InNumber)));
	if (Label) Label->SetText(FText::FromString(Text));
}

void UStoryFlowTemplateOptionRow::SetHighlighted(const bool bInHighlighted)
{
	bHighlighted = bInHighlighted;
	ApplyLook();
}

void UStoryFlowTemplateOptionRow::ApplyLook()
{
	const bool bEnabled = GetIsEnabled();
	// Held down under the pointer: a press dragged off the row, its Button still holding the mouse, shows no press
	const bool bPressed = Button && Button->IsPressed() && IsHovered();
	const FLinearColor& FillColor = !bEnabled ? DisabledFill : bPressed ? PressedFill : bHighlighted ? HighlightFill : NormalFill;
	const FLinearColor& TextColor = !bEnabled ? DisabledText : bPressed ? PressedText : bHighlighted ? HighlightText : NormalText;
	// A tint, never a new brush, so an image brush set in the designer keeps working
	if (Fill) Fill->SetBrushColor(FillColor);
	if (Label) Label->SetColorAndOpacity(FSlateColor(TextColor));
	if (Number) Number->SetColorAndOpacity(FSlateColor(TextColor));
}

void UStoryFlowTemplateOptionRow::NativePreConstruct()
{
	Super::NativePreConstruct();
	if (Button)
	{
		// The Button draws nothing in any state, so only the row's own look lights it. A press keeps the row's padding.
		FButtonStyle Style = Button->GetStyle();
		Style.Normal.DrawAs = ESlateBrushDrawType::NoDrawType;
		Style.Hovered.DrawAs = ESlateBrushDrawType::NoDrawType;
		Style.Pressed.DrawAs = ESlateBrushDrawType::NoDrawType;
		Style.Disabled.DrawAs = ESlateBrushDrawType::NoDrawType;
		Style.PressedPadding = Style.NormalPadding;
		Button->SetStyle(Style);
	}
	ApplyLook();
}

void UStoryFlowTemplateOptionRow::NativeConstruct()
{
	Super::NativeConstruct();
	if (Button)
	{
		Button->OnClicked.AddUniqueDynamic(this, &UStoryFlowTemplateOptionRow::HandleClicked);
		Button->OnPressed.AddUniqueDynamic(this, &UStoryFlowTemplateOptionRow::HandlePressChanged);
		Button->OnReleased.AddUniqueDynamic(this, &UStoryFlowTemplateOptionRow::HandlePressChanged);
	}
}

void UStoryFlowTemplateOptionRow::NativeOnMouseEnter(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	Super::NativeOnMouseEnter(InGeometry, InMouseEvent);
	// A press dragged back over the row shows again
	ApplyLook();
	// Slate enters a row that arrives under a still pointer with no motion; that row stays unlit until the pointer moves
	if (!InMouseEvent.GetCursorDelta().IsNearlyZero()) OnRowHovered.Broadcast(this);
}

FReply UStoryFlowTemplateOptionRow::NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	const FReply Reply = Super::NativeOnMouseMove(InGeometry, InMouseEvent);
	// Slate's synthetic moves, sent when the layout changes under a still pointer, carry no motion
	if (!InMouseEvent.GetCursorDelta().IsNearlyZero()) OnRowHovered.Broadcast(this);
	return Reply;
}

void UStoryFlowTemplateOptionRow::NativeOnMouseLeave(const FPointerEvent& InMouseEvent)
{
	Super::NativeOnMouseLeave(InMouseEvent);
	ApplyLook();
	OnRowUnhovered.Broadcast(this);
}

void UStoryFlowTemplateOptionRow::HandleClicked()
{
	OnRowClicked.Broadcast(this);
}

void UStoryFlowTemplateOptionRow::HandlePressChanged()
{
	ApplyLook();
}
