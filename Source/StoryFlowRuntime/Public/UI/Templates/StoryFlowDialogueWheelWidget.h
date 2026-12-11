// Copyright 2026 StoryFlow. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UI/Templates/StoryFlowTemplateWidget.h"
#include "StoryFlowDialogueWheelWidget.generated.h"

class UPanelWidget;
class UStoryFlowWheel;
class UTextBlock;

/**
 * The Dialogue Wheel dialogue template of StoryFlow Editor's Library: the line as one centred subtitle above a ring of
 * up to six options lying tilted back near the bottom of the screen, Back at the bottom left and Leave at the bottom
 * right, drawn over the game with no background.
 *
 * Its Widget Blueprint, WBP_Dialogue_Wheel, holds the look and this class the behaviour. LineText shows the line as
 * "Speaker: text", or the text alone for narration, with each run of white space made one space. The Wheel, a canvas,
 * holds WheelArt, the ring, with Option1 to Option6, its segments' boxes, and OptionLabel1 to OptionLabel6 over it,
 * placed from FStoryFlowWheelLayout whenever WheelArt's size changes. With no options the Wheel hides, keeping its
 * place; from seven it collapses and List shows a row per option, ListGap apart. The wheel's hover and click reach the
 * base's highlight and choice; the highlight turns the pointer and lights its label in WheelArt's HighlightText.
 */
UCLASS()
class STORYFLOWRUNTIME_API UStoryFlowDialogueWheelWidget : public UStoryFlowTemplateWidget
{
	GENERATED_BODY()

public:
	/** The ring with its hub and pointer, which takes the pointer for the options' segments and labels */
	UPROPERTY(BlueprintReadOnly, Category = "StoryFlow|Template", meta = (BindWidget))
	TObjectPtr<UStoryFlowWheel> WheelArt;

	/** The line's text, inside the Line */
	UPROPERTY(BlueprintReadOnly, Category = "StoryFlow|Template", meta = (BindWidget))
	TObjectPtr<UTextBlock> LineText;

	/** Holds the option rows past six options */
	UPROPERTY(BlueprintReadOnly, Category = "StoryFlow|Template", meta = (BindWidget))
	TObjectPtr<UPanelWidget> List;

	/** The space between two rows of the list, in du */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "StoryFlow|Template")
	float ListGap = 16.f;

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	virtual void ShowState(const FStoryFlowDialogueState& State, EStoryFlowTemplateShow How) override;
	virtual UPanelWidget* GetOptionsPanel() const override { return List.Get(); }
	virtual bool KeepsOptionsUp(const FStoryFlowDialogueState& Next) const override;
	virtual FName RowName(int32 Index) const override;
	virtual void OnHighlightChanged(int32 Index) override;
	virtual bool IsBusy() const override;
	virtual void FinishOwnMotion() override;

private:
	/** The options the wheel shows, 0 when it shows none or the list shows them */
	int32 WheelCount = 0;
	/** WheelArt's size the parts were last placed for */
	FVector2D PlacedSize = FVector2D::ZeroVector;

	/** Places Option<k> and OptionLabel<k> for WheelCount options on WheelArt as it is laid out now, and gives it the labels' boxes */
	void PlaceParts();
	/** Gives WheelArt the shown labels' boxes, each as tall as its text */
	void UpdateLabelBoxes();
	UTextBlock* LabelOf(int32 Index) const;

	void HandleSegmentHovered(int32 Index);
	void HandleSegmentUnhovered(int32 Index);
	void HandleSegmentClicked(int32 Index);
};
