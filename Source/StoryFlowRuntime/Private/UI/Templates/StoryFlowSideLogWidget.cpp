// Copyright 2026 StoryFlow. All Rights Reserved.

#include "UI/Templates/StoryFlowSideLogWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/PanelWidget.h"
#include "Components/ScrollBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UI/Templates/StoryFlowLogEntryText.h"

namespace StoryFlowSideLogWidgetPrivate
{
	/** The ticks a change keeps scrolling to the end: one lays a new entry out, the next wraps it at the column's width */
	constexpr int32 EndTicks = 2;

	/** Puts Top du above Widget in its vertical box */
	void SetTopGap(UWidget* Widget, const float Top)
	{
		if (UVerticalBoxSlot* Slot = Widget ? Cast<UVerticalBoxSlot>(Widget->Slot) : nullptr)
		{
			FMargin Padding = Slot->GetPadding();
			if (Padding.Top != Top)
			{
				Padding.Top = Top;
				Slot->SetPadding(Padding);
			}
		}
	}
}

void UStoryFlowSideLogOptionRow::SetOption(const int32 InNumber, const FString& InText)
{
	Super::SetOption(InNumber, InText);
	if (Text) Text->SetNumbered(InNumber, InText);
}

void UStoryFlowSideLogWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	// The model entry only lends its look to the entries
	if (LogEntry) LogEntry->SetVisibility(ESlateVisibility::Collapsed);
	if (Log) Log->SetVisibility(ESlateVisibility::Collapsed);
	if (Continue) Continue->SetVisibility(ESlateVisibility::Collapsed);
}

void UStoryFlowSideLogWidget::NativeTick(const FGeometry& MyGeometry, const float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	// A line waiting for its audio shows Continue once the audio ends
	if (UpdateContinue())
	{
		SpaceColumn();
		ShowEnd();
	}
	// The template ticks before the scroll box, which scrolls to its end this frame from the layout's new size
	if (EndFrames > 0)
	{
		if (LogScroll) LogScroll->ScrollToEnd();
		--EndFrames;
	}
}

FReply UStoryFlowSideLogWidget::NativeOnMouseWheel(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	// While the log can scroll, the wheel over it is the log's alone: the scroll box leaves it unhandled at its ends
	const bool bModified = InMouseEvent.IsControlDown() || InMouseEvent.IsAltDown() || InMouseEvent.IsCommandDown();
	if (!bModified && LogScroll && LogScroll->GetScrollOffsetOfEnd() > 0.f
		&& LogScroll->GetCachedGeometry().IsUnderLocation(InMouseEvent.GetScreenSpacePosition()))
	{
		return FReply::Handled();
	}
	return Super::NativeOnMouseWheel(InGeometry, InMouseEvent);
}

void UStoryFlowSideLogWidget::ShowState(const FStoryFlowDialogueState& State, const EStoryFlowTemplateShow How)
{
	TArray<FStoryFlowDialogueOption> Shown = State.Options;
	for (FStoryFlowDialogueOption& Option : Shown)
	{
		Option.Text = CollapseWhiteSpace(Option.Text);
	}
	ShowRows(Shown);
	// With no rows Options takes no space and no gap
	if (Options) Options->SetVisibility(Shown.Num() > 0 ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	UpdateContinue();
	SpaceColumn();
	ShowEnd();
}

void UStoryFlowSideLogWidget::OnHighlightChanged(const int32 Index)
{
	Super::OnHighlightChanged(Index);
	if (UStoryFlowTemplateOptionRow* Row = GetRow(Index))
	{
		if (LogScroll) LogScroll->ScrollWidgetIntoView(Row, false, EDescendantScrollDestination::IntoView);
	}
}

void UStoryFlowSideLogWidget::OnLogChanged()
{
	using namespace StoryFlowSideLogWidgetPrivate;
	if (!Log || !WidgetTree) return;
	const TArray<FStoryFlowDialogueLogEntry> Logged = GetDialogueLog();
	int32 Shown = 0;
	for (const FStoryFlowDialogueLogEntry& Each : Logged)
	{
		if (!Entries.IsValidIndex(Shown))
		{
			UStoryFlowLogEntryText* Made = WidgetTree->ConstructWidget<UStoryFlowLogEntryText>(UStoryFlowLogEntryText::StaticClass(),
				*FString::Printf(TEXT("Entry%d"), Shown + 1));
			if (LogEntry) Made->CopyLook(*LogEntry);
			Log->AddChild(Made);
			Entries.Add(Made);
		}
		UStoryFlowLogEntryText* Entry = Entries[Shown];
		Entry->SetEntry(Each);
		Entry->SetVisibility(ESlateVisibility::HitTestInvisible);
		SetTopGap(Entry, Shown > 0 ? EntryGap : 0.f);
		++Shown;
	}
	for (int32 Index = Shown; Index < Entries.Num(); ++Index)
	{
		Entries[Index]->SetVisibility(ESlateVisibility::Collapsed);
	}
	Log->SetVisibility(Shown > 0 ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	SpaceColumn();
	ShowEnd();
}

void UStoryFlowSideLogWidget::FinishOwnMotion()
{
	if (EndFrames == 0) return;
	EndFrames = 0;
	// The end the last layout knows now, and the end the next layout finds
	if (!LogScroll) return;
	LogScroll->SetScrollOffset(LogScroll->GetScrollOffsetOfEnd());
	LogScroll->ScrollToEnd();
}

bool UStoryFlowSideLogWidget::UpdateContinue()
{
	if (!Continue) return false;
	const ESlateVisibility Shown = CanAdvanceNow() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
	if (Continue->GetVisibility() == Shown) return false;
	Continue->SetVisibility(Shown);
	return true;
}

void UStoryFlowSideLogWidget::SpaceColumn()
{
	using namespace StoryFlowSideLogWidgetPrivate;
	bool bFirst = true;
	for (UWidget* Part : { static_cast<UWidget*>(Log.Get()), static_cast<UWidget*>(Options.Get()), Continue.Get() })
	{
		if (!Part || !Part->IsVisible()) continue;
		SetTopGap(Part, bFirst ? 0.f : ColumnGap);
		bFirst = false;
	}
}

void UStoryFlowSideLogWidget::ShowEnd()
{
	EndFrames = StoryFlowSideLogWidgetPrivate::EndTicks;
	if (LogScroll) LogScroll->ScrollToEnd();
}
