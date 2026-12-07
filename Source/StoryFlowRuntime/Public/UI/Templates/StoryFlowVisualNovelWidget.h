// Copyright 2026 StoryFlow. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UI/Templates/StoryFlowTemplateWidget.h"
#include "StoryFlowVisualNovelWidget.generated.h"

class UImage;
class UPanelWidget;
class UTextBlock;
class UTexture2D;

/**
 * The Visual Novel dialogue template of StoryFlow Editor's Library: the line's picture covering the stage, the
 * speaker's portrait standing on the text box, a dark text box across the bottom with the speaker's name plate on its
 * top edge, the options inside the box under the line, and Back, Leave and a Continue chevron at the box's right. The
 * box grows upward when the line and its options need more than its height.
 *
 * Its Widget Blueprint, WBP_Dialogue_VisualNovel, holds the look and this class the behaviour. Background shows the
 * line's image, centred and cropped to cover the stage, and hides without one. Portrait shows the speaker's image, fitted
 * into its square and standing on its bottom edge, and hides for narration or a speaker without one. Speaker shows the
 * name, with each run of white space made one space, and hides for narration. Line shows the text and the text blocks,
 * each on a line of its own, as written: line breaks stay and nothing reads markup from it. The line shows whole at once
 * (no typewriter); its options fade in. Continue is an image that shows on a line a click advances; a click on it falls
 * through to the template.
 */
UCLASS()
class STORYFLOWRUNTIME_API UStoryFlowVisualNovelWidget : public UStoryFlowTemplateWidget
{
	GENERATED_BODY()

public:
	/** The line's picture, covering the stage */
	UPROPERTY(BlueprintReadOnly, Category = "StoryFlow|Template", meta = (BindWidget))
	TObjectPtr<UImage> Background;

	/** The square the speaker's portrait stands in */
	UPROPERTY(BlueprintReadOnly, Category = "StoryFlow|Template", meta = (BindWidget))
	TObjectPtr<UWidget> Portrait;

	/** The speaker's portrait, inside Portrait */
	UPROPERTY(BlueprintReadOnly, Category = "StoryFlow|Template", meta = (BindWidget))
	TObjectPtr<UImage> PortraitImage;

	/** The name plate */
	UPROPERTY(BlueprintReadOnly, Category = "StoryFlow|Template", meta = (BindWidget))
	TObjectPtr<UWidget> Speaker;

	/** The speaker's name, inside Speaker */
	UPROPERTY(BlueprintReadOnly, Category = "StoryFlow|Template", meta = (BindWidget))
	TObjectPtr<UTextBlock> SpeakerName;

	/** The line's text */
	UPROPERTY(BlueprintReadOnly, Category = "StoryFlow|Template", meta = (BindWidget))
	TObjectPtr<UTextBlock> Line;

	/** Holds the option rows */
	UPROPERTY(BlueprintReadOnly, Category = "StoryFlow|Template", meta = (BindWidget))
	TObjectPtr<UPanelWidget> Options;

	/** Shows on a line a click advances */
	UPROPERTY(BlueprintReadOnly, Category = "StoryFlow|Template", meta = (BindWidget))
	TObjectPtr<UWidget> Continue;

	/** The space between two option rows, in du */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "StoryFlow|Template")
	float RowGap = 5.f;

	/** The line as the template shows it: the text, then each text block with text, on lines of their own, breaks kept */
	static FString LineTextOf(const FStoryFlowDialogueState& State);

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	virtual void ShowState(const FStoryFlowDialogueState& State, EStoryFlowTemplateShow How) override;
	virtual UPanelWidget* GetOptionsPanel() const override { return Options.Get(); }

private:
	/** Shows Continue on a line a click advances */
	void UpdateContinue();
	/** Crops Background's picture to cover a stage of Size, centred */
	void CoverStage(const FVector2D& Size);
	/** Shows Texture whole in Image at its own size, or collapses Image without one. Returns whether it shows */
	static bool ShowPicture(UImage* Image, UTexture2D* Texture);
};
