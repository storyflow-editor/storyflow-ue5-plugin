// Copyright 2026 StoryFlow. All Rights Reserved.

#include "UI/Templates/StoryFlowDialogueWheelWidget.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/PanelWidget.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "UI/Templates/StoryFlowWheel.h"

namespace StoryFlowDialogueWheelWidgetPrivate
{
	/** The wheel's most options */
	constexpr int32 MaxWheelOptions = 6;

	FName Numbered(const TCHAR* Name, const int32 Index)
	{
		return FName(*FString::Printf(TEXT("%s%d"), Name, Index + 1));
	}
}

void UStoryFlowDialogueWheelWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (WheelArt)
	{
		WheelArt->OnSegmentHovered.AddUObject(this, &UStoryFlowDialogueWheelWidget::HandleSegmentHovered);
		WheelArt->OnSegmentUnhovered.AddUObject(this, &UStoryFlowDialogueWheelWidget::HandleSegmentUnhovered);
		WheelArt->OnSegmentClicked.AddUObject(this, &UStoryFlowDialogueWheelWidget::HandleSegmentClicked);
	}
}

void UStoryFlowDialogueWheelWidget::NativeTick(const FGeometry& MyGeometry, const float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (!WheelArt) return;
	WheelArt->StepMotion(InDeltaTime);
	// Play places the wheel's parts again whenever its size changes
	const FVector2f Size = WheelArt->GetCachedGeometry().GetLocalSize();
	if (Size.X > 0.f && Size.Y > 0.f && FVector2D(Size.X, Size.Y) != PlacedSize) PlaceParts();
	else UpdateLabelBoxes();
}

void UStoryFlowDialogueWheelWidget::ShowState(const FStoryFlowDialogueState& State, const EStoryFlowTemplateShow How)
{
	using namespace StoryFlowDialogueWheelWidgetPrivate;
	if (LineText)
	{
		const FString Subtitle = CollapseWhiteSpace(SubtitleOf(State));
		LineText->SetText(FText::FromString(Subtitle));
		// An empty line shows no text, so the Line takes no size
		LineText->SetVisibility(Subtitle.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}

	// One to six options take the wheel; more fit no wheel and list in its place (section 4.8)
	const int32 Count = State.Options.Num();
	const bool bList = Count > 0 && !FStoryFlowWheelLayout::Slots(Count).IsSet();
	const int32 OnWheel = bList ? 0 : Count;
	// A new line's wheel is a new one, its pointer at rest; the same line shown again keeps it, its pointer and hover
	// too, with its new count
	if (WheelArt && How == EStoryFlowTemplateShow::New) WheelArt->SetOptions(OnWheel);
	else if (WheelArt && OnWheel != WheelCount) WheelArt->ChangeOptionCount(OnWheel);
	WheelCount = OnWheel;
	for (int32 Index = 0; Index < MaxWheelOptions; ++Index)
	{
		if (UTextBlock* Label = LabelOf(Index))
		{
			Label->SetText(Index < WheelCount ? FText::FromString(CollapseWhiteSpace(State.Options[Index].Text)) : FText::GetEmpty());
		}
	}
	PlaceParts();
	// With no options the Wheel hides and keeps its place, so the Line never moves; for the list it takes no space
	if (UWidget* Wheel = FindPart(TEXT("Wheel")))
	{
		Wheel->SetVisibility(bList ? ESlateVisibility::Collapsed : Count > 0 ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Hidden);
	}

	TArray<FStoryFlowDialogueOption> Listed;
	if (bList)
	{
		Listed = State.Options;
		for (FStoryFlowDialogueOption& Option : Listed)
		{
			Option.Text = CollapseWhiteSpace(Option.Text);
		}
	}
	ShowRows(Listed);
	SpaceRows(ListGap);
	if (List)
	{
		List->SetVisibility(bList ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
		// The base fades the Wheel in as the options' group; the list fades with it, and takes input as it does
		if (bList && How == EStoryFlowTemplateShow::New) Fade(List, 0.f, 1.f, OptionsFadeDuration, EStoryFlowTemplateEase::CssEaseOut);
	}
}

bool UStoryFlowDialogueWheelWidget::KeepsOptionsUp(const FStoryFlowDialogueState& Next) const
{
	// A wheel whose options show when the next line's come is held: the next line's wheel takes its place at once, with
	// no fade, so the wheel never blinks out and back between two lines. A wheel coming up fades in, and the list past
	// six fades on every line
	const UWidget* Wheel = FindPart(TEXT("Wheel"));
	return WheelCount > 0 && Wheel && Wheel->GetVisibility() == ESlateVisibility::SelfHitTestInvisible
		&& FStoryFlowWheelLayout::Slots(Next.Options.Num()).IsSet();
}

FName UStoryFlowDialogueWheelWidget::RowName(const int32 Index) const
{
	return StoryFlowDialogueWheelWidgetPrivate::Numbered(TEXT("ListOption"), Index);
}

void UStoryFlowDialogueWheelWidget::OnHighlightChanged(const int32 Index)
{
	Super::OnHighlightChanged(Index);
	if (!WheelArt) return;
	const int32 Lit = Index >= 0 && Index < WheelCount ? Index : INDEX_NONE;
	WheelArt->SetHighlight(Lit);
	for (int32 Each = 0; Each < StoryFlowDialogueWheelWidgetPrivate::MaxWheelOptions; ++Each)
	{
		if (UTextBlock* Label = LabelOf(Each)) Label->SetColorAndOpacity(FSlateColor(Each == Lit ? WheelArt->HighlightText : WheelArt->NormalText));
	}
}

bool UStoryFlowDialogueWheelWidget::IsBusy() const
{
	return WheelArt && WheelArt->IsMoving();
}

void UStoryFlowDialogueWheelWidget::FinishOwnMotion()
{
	if (WheelArt) WheelArt->FinishMotion();
}

UTextBlock* UStoryFlowDialogueWheelWidget::LabelOf(const int32 Index) const
{
	return Cast<UTextBlock>(FindPart(StoryFlowDialogueWheelWidgetPrivate::Numbered(TEXT("OptionLabel"), Index)));
}

void UStoryFlowDialogueWheelWidget::PlaceParts()
{
	using namespace StoryFlowDialogueWheelWidgetPrivate;
	if (!WheelArt) return;
	const FVector2f Size = WheelArt->GetCachedGeometry().GetLocalSize();
	PlacedSize = FVector2D(Size.X, Size.Y);
	const FStoryFlowWheelGeometry G = WheelArt->GetWheelGeometry();
	const TOptional<TArray<FString>> Taken = FStoryFlowWheelLayout::Slots(WheelCount);
	for (int32 Index = 0; Index < MaxWheelOptions; ++Index)
	{
		const FStoryFlowWheelSlot* Place = WheelCount > 0 && Taken.IsSet() && Taken->IsValidIndex(Index) ? G.Slots.Find((*Taken)[Index]) : nullptr;
		// Option<k> is its segment's box (section 6), never the label or the slot
		if (UWidget* Box = FindPart(Numbered(TEXT("Option"), Index)))
		{
			if (UCanvasPanelSlot* At = Place ? Cast<UCanvasPanelSlot>(Box->Slot) : nullptr)
			{
				At->SetAutoSize(false);
				At->SetAlignment(FVector2D::ZeroVector);
				At->SetPosition(FVector2D(Place->Box.X, Place->Box.Y));
				At->SetSize(FVector2D(Place->Box.W, Place->Box.H));
			}
			Box->SetVisibility(Place ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		}
		// The label's box runs from its X across its Width, centred on its Y; right labels read left aligned and left
		// labels right aligned (section 4.4)
		UTextBlock* Label = LabelOf(Index);
		USizeBox* LabelBox = Label ? Cast<USizeBox>(Label->GetParent()) : nullptr;
		if (!LabelBox) continue;
		if (UCanvasPanelSlot* At = Place ? Cast<UCanvasPanelSlot>(LabelBox->Slot) : nullptr)
		{
			LabelBox->SetWidthOverride(static_cast<float>(Place->Label.Width));
			At->SetAutoSize(true);
			At->SetAlignment(FVector2D(0.0, 0.5));
			At->SetPosition(FVector2D(Place->Label.X, Place->Label.Y));
			Label->SetJustification(Place->Label.Align == TEXT("right") ? ETextJustify::Right : ETextJustify::Left);
		}
		LabelBox->SetVisibility(Place ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}
	UpdateLabelBoxes();
}

void UStoryFlowDialogueWheelWidget::UpdateLabelBoxes()
{
	if (!WheelArt) return;
	const FStoryFlowWheelGeometry G = WheelArt->GetWheelGeometry();
	const TOptional<TArray<FString>> Taken = FStoryFlowWheelLayout::Slots(WheelCount);
	TArray<FStoryFlowWheelRect> Boxes;
	for (int32 Index = 0; WheelCount > 0 && Taken.IsSet() && Index < Taken->Num(); ++Index)
	{
		const FStoryFlowWheelSlot* Place = G.Slots.Find((*Taken)[Index]);
		const UTextBlock* Label = LabelOf(Index);
		Boxes.Add(Place && Label ? FStoryFlowWheelLayout::LabelRect(Place->Label, Label->GetDesiredSize().Y) : FStoryFlowWheelRect());
	}
	WheelArt->SetLabelBoxes(Boxes);
}

void UStoryFlowDialogueWheelWidget::HandleSegmentHovered(const int32 Index)
{
	HoverOption(Index);
}

void UStoryFlowDialogueWheelWidget::HandleSegmentUnhovered(const int32 Index)
{
	UnhoverOption(Index);
}

void UStoryFlowDialogueWheelWidget::HandleSegmentClicked(const int32 Index)
{
	Choose(Index);
}
