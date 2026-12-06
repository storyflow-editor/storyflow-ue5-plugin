// Copyright 2026 StoryFlow. All Rights Reserved.

#include "UI/Templates/StoryFlowSubtitlesWidget.h"
#include "Components/Button.h"
#include "Components/PanelWidget.h"
#include "Components/StoryFlowComponent.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBoxSlot.h"

namespace StoryFlowSubtitlesWidgetPrivate
{
	/** The line as StoryFlow Editor's subtitle shows it: "Speaker: text", the text alone for narration, nothing without text */
	FString SubtitleOf(const FStoryFlowDialogueState& State)
	{
		if (State.Text.IsEmpty()) return FString();
		return State.Character.Name.IsEmpty() ? State.Text : State.Character.Name + TEXT(": ") + State.Text;
	}
}

void UStoryFlowSubtitlesWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (ShowReplies) ShowReplies->OnClicked.AddUniqueDynamic(this, &UStoryFlowSubtitlesWidget::HandleShowRepliesClicked);
}

void UStoryFlowSubtitlesWidget::NativeTick(const FGeometry& MyGeometry, const float InDeltaTime)
{
	// The base steps the fades first, so an options fade that ends here hides ShowReplies this frame
	Super::NativeTick(MyGeometry, InDeltaTime);
	UpdateShowReplies();
}

void UStoryFlowSubtitlesWidget::OnDialogueUpdated_Implementation(const FStoryFlowDialogueState& DialogueState)
{
	// ShowReplies follows once the base showed the line and started its fades
	Super::OnDialogueUpdated_Implementation(DialogueState);
	UpdateShowReplies();
}

void UStoryFlowSubtitlesWidget::OnDialogueRestored_Implementation(const FStoryFlowDialogueState& DialogueState)
{
	Super::OnDialogueRestored_Implementation(DialogueState);
	UpdateShowReplies();
}

void UStoryFlowSubtitlesWidget::ShowState(const FStoryFlowDialogueState& State, const EStoryFlowTemplateShow How)
{
	if (LineText)
	{
		const FString Subtitle = CollapseWhiteSpace(StoryFlowSubtitlesWidgetPrivate::SubtitleOf(State));
		LineText->SetText(FText::FromString(Subtitle));
		// An empty line shows no text, so the Line shrinks to its padding
		LineText->SetVisibility(Subtitle.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}

	TArray<FStoryFlowDialogueOption> Shown = State.Options;
	for (FStoryFlowDialogueOption& Option : Shown)
	{
		Option.Text = CollapseWhiteSpace(Option.Text);
	}
	ShowRows(Shown);
	if (Options)
	{
		// Rows are added in option order, so a row's place in Options is its index
		for (int32 Index = 0; Index < Options->GetChildrenCount(); ++Index)
		{
			if (UVerticalBoxSlot* RowSlot = Cast<UVerticalBoxSlot>(Options->GetChildAt(Index)->Slot))
			{
				RowSlot->SetPadding(FMargin(0.f, Index > 0 ? RowGap : 0.f, 0.f, 0.f));
			}
		}
		// With no rows Options takes no space, and Replies keeps the space under it, so the Line never moves
		Options->SetVisibility(Shown.Num() > 0 ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}
}

void UStoryFlowSubtitlesWidget::UpdateShowReplies()
{
	if (!ShowReplies) return;
	const FText* Label = nullptr;
	if (IsValid(StoryFlowComponent) && StoryFlowComponent->IsDialogueActive())
	{
		// R37: "Skip line" on a line without options a click advances, "Show replies" on a line with options until they
		// show, hidden once they show
		if (GetShownState().Options.Num() > 0)
		{
			if (!OptionsAcceptInput()) Label = &ShowRepliesText;
		}
		else if (CanAdvanceNow())
		{
			Label = &SkipLineText;
		}
	}
	if (Label && ShowRepliesLabel && !ShowRepliesLabel->GetText().EqualTo(*Label)) ShowRepliesLabel->SetText(*Label);
	// Hidden keeps its place, so Leave and Back never move
	const ESlateVisibility Shown = Label ? ESlateVisibility::Visible : ESlateVisibility::Hidden;
	if (ShowReplies->GetVisibility() != Shown) ShowReplies->SetVisibility(Shown);
}

void UStoryFlowSubtitlesWidget::HandleShowRepliesClicked()
{
	// While the options fade in, the click shows them at once; otherwise it advances a line that can advance
	if (GetShownState().Options.Num() > 0) FinishReveal();
	else Advance();
	UpdateShowReplies();
}
