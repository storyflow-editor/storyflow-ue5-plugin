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
	const FLinearColor& FillColor = !bEnabled ? DisabledFill : bHighlighted ? HighlightFill : NormalFill;
	const FLinearColor& TextColor = !bEnabled ? DisabledText : bHighlighted ? HighlightText : NormalText;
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
		// The Button draws nothing in any state, so only the highlight lights the row and a pressed row looks as the
		// highlighted one it is, the pointer being over it. A press keeps the row's padding.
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
	if (Button) Button->OnClicked.AddUniqueDynamic(this, &UStoryFlowTemplateOptionRow::HandleClicked);
}

void UStoryFlowTemplateOptionRow::NativeOnMouseEnter(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	Super::NativeOnMouseEnter(InGeometry, InMouseEvent);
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
	OnRowUnhovered.Broadcast(this);
}

void UStoryFlowTemplateOptionRow::HandleClicked()
{
	OnRowClicked.Broadcast(this);
}
