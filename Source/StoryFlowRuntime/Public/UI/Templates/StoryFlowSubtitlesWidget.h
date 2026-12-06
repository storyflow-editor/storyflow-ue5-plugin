// Copyright 2026 StoryFlow. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UI/Templates/StoryFlowTemplateWidget.h"
#include "StoryFlowSubtitlesWidget.generated.h"

class UButton;
class UPanelWidget;
class UTextBlock;

/**
 * The Subtitles dialogue template of StoryFlow Editor's Library: the line at the bottom centre, the replies above it and
 * a footer at the bottom right holding ShowReplies, Leave and Back, drawn over the game with no background.
 *
 * Its Widget Blueprint, WBP_Dialogue_Subtitles, holds the look and this class the behaviour. LineText shows the line as
 * "Speaker: text", or the text alone for narration, with each run of white space made one space. Options holds a row
 * per shown option, RowGap apart. ShowReplies reads SkipLineText on a line a click advances, ShowRepliesText while a
 * line's options fade in and hides otherwise, keeping its place; its click advances the line, or ends the fade.
 */
UCLASS()
class STORYFLOWRUNTIME_API UStoryFlowSubtitlesWidget : public UStoryFlowTemplateWidget
{
	GENERATED_BODY()

public:
	/** Holds the option rows */
	UPROPERTY(BlueprintReadOnly, Category = "StoryFlow|Template", meta = (BindWidget))
	TObjectPtr<UPanelWidget> Options;

	/** The line's text, inside the Line */
	UPROPERTY(BlueprintReadOnly, Category = "StoryFlow|Template", meta = (BindWidget))
	TObjectPtr<UTextBlock> LineText;

	/** Advances a line that can advance, or shows a line's options at once while they fade in */
	UPROPERTY(BlueprintReadOnly, Category = "StoryFlow|Template", meta = (BindWidget))
	TObjectPtr<UButton> ShowReplies;

	/** ShowReplies' text */
	UPROPERTY(BlueprintReadOnly, Category = "StoryFlow|Template", meta = (BindWidget))
	TObjectPtr<UTextBlock> ShowRepliesLabel;

	/** What ShowReplies reads on a line it advances */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "StoryFlow|Template")
	FText SkipLineText = NSLOCTEXT("StoryFlowSubtitles", "SkipLine", "Skip line");

	/** What ShowReplies reads while a line's options fade in */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "StoryFlow|Template")
	FText ShowRepliesText = NSLOCTEXT("StoryFlowSubtitles", "ShowReplies", "Show replies");

	/** The space between two option rows, in du */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "StoryFlow|Template")
	float RowGap = 0.f;

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual void OnDialogueUpdated_Implementation(const FStoryFlowDialogueState& DialogueState) override;
	virtual void OnDialogueRestored_Implementation(const FStoryFlowDialogueState& DialogueState) override;

	virtual void ShowState(const FStoryFlowDialogueState& State, EStoryFlowTemplateShow How) override;
	virtual UPanelWidget* GetOptionsPanel() const override { return Options.Get(); }

private:
	/** Shows ShowReplies as ruling R37 says for the line on screen: it changes as the options' fade ends or audio stops */
	void UpdateShowReplies();

	UFUNCTION()
	void HandleShowRepliesClicked();
};
