// Copyright 2026 StoryFlow. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UI/Templates/StoryFlowTemplateOptionRow.h"
#include "UI/Templates/StoryFlowTemplateWidget.h"
#include "StoryFlowSideLogWidget.generated.h"

class UPanelWidget;
class UScrollBox;
class UStoryFlowLogEntryText;

/**
 * The Side Log's option row: Text shows "N. " then the option, in the row's Text styles. Its Fill wears the row's look.
 */
UCLASS()
class STORYFLOWRUNTIME_API UStoryFlowSideLogOptionRow : public UStoryFlowTemplateOptionRow
{
	GENERATED_BODY()

public:
	/** The option's number and text */
	UPROPERTY(BlueprintReadOnly, Category = "StoryFlow|Template", meta = (BindWidget))
	TObjectPtr<UStoryFlowLogEntryText> Text;

	virtual void SetOption(int32 InNumber, const FString& InText) override;
};

/**
 * The Side Log dialogue template of StoryFlow Editor's Library: the conversation so far in a dark column at the right
 * edge, the newest entry at the bottom with the line's options or a Continue chevron under it, and Back and Leave in
 * the column's header.
 *
 * Its Widget Blueprint, WBP_Dialogue_SideLog, holds the look and this class the behaviour. LogScroll scrolls the
 * column: Log, a log entry per entry of the dialogue log (pooled entries named Entry1 and so on, wearing LogEntry's
 * look, EntryGap apart), then Options, then Continue, ColumnGap apart. Continue is an image that shows on a line a click
 * advances; a click on it falls through to the template. After each change the column scrolls to its end once the
 * layout has taken the change in, so the newest entry and what follows it show; a highlighted row scrolls into view.
 *
 * While the log can scroll, the mouse wheel over it only scrolls it, at its ends too; elsewhere it moves the highlight.
 */
UCLASS()
class STORYFLOWRUNTIME_API UStoryFlowSideLogWidget : public UStoryFlowTemplateWidget
{
	GENERATED_BODY()

public:
	/** Scrolls the column holding Log, Options and Continue */
	UPROPERTY(BlueprintReadOnly, Category = "StoryFlow|Template", meta = (BindWidget))
	TObjectPtr<UScrollBox> LogScroll;

	/** Holds the log's entries */
	UPROPERTY(BlueprintReadOnly, Category = "StoryFlow|Template", meta = (BindWidget))
	TObjectPtr<UPanelWidget> Log;

	/** The look each entry wears; it shows nothing itself */
	UPROPERTY(BlueprintReadOnly, Category = "StoryFlow|Template", meta = (BindWidget))
	TObjectPtr<UStoryFlowLogEntryText> LogEntry;

	/** Holds the option rows */
	UPROPERTY(BlueprintReadOnly, Category = "StoryFlow|Template", meta = (BindWidget))
	TObjectPtr<UPanelWidget> Options;

	/** Shows on a line a click advances */
	UPROPERTY(BlueprintReadOnly, Category = "StoryFlow|Template", meta = (BindWidget))
	TObjectPtr<UWidget> Continue;

	/** The space between two log entries, in du */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "StoryFlow|Template")
	float EntryGap = 14.f;

	/** The space between the Log, Options and Continue, when shown, in du */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "StoryFlow|Template")
	float ColumnGap = 14.f;

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual FReply NativeOnMouseWheel(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

	virtual void ShowState(const FStoryFlowDialogueState& State, EStoryFlowTemplateShow How) override;
	virtual UPanelWidget* GetOptionsPanel() const override { return Options.Get(); }
	virtual void OnHighlightChanged(int32 Index) override;
	virtual void OnLogChanged() override;
	virtual bool IsBusy() const override { return EndFrames > 0; }
	virtual void FinishOwnMotion() override;

private:
	/** The pooled entries, made on demand and never destroyed */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStoryFlowLogEntryText>> Entries;

	/** How many more ticks scroll the column to its end, while the layout takes a change in */
	int32 EndFrames = 0;

	/** Shows Continue on a line a click advances. Returns whether it changed */
	bool UpdateContinue();
	/** Puts ColumnGap above each shown part of the column but the first */
	void SpaceColumn();
	/** Scrolls the column to its end over the next ticks */
	void ShowEnd();
};
