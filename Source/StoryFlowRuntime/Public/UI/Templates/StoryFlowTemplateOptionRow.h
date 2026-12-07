// Copyright 2026 StoryFlow. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "StoryFlowTemplateOptionRow.generated.h"

class UBorder;
class UButton;
class UTextBlock;
class UStoryFlowTemplateOptionRow;

DECLARE_MULTICAST_DELEGATE_OneParam(FStoryFlowTemplateRowEvent, UStoryFlowTemplateOptionRow* /* Row */);

/**
 * One option of a dialogue template: a Button holding the option's Label and Number, over a Fill that wears the row's
 * look. A template makes one per shown option from its OptionRowClass and keeps it for later lines.
 *
 * The Button draws nothing of its own, so only the template's highlight and a press change the look: a row held down
 * under the pointer wears the pressed look, over the highlight, until the release or until the pointer leaves it. The
 * look tints Fill's brush and the texts, so a brush set in the designer keeps its image.
 */
UCLASS()
class STORYFLOWRUNTIME_API UStoryFlowTemplateOptionRow : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Takes the pointer and the click */
	UPROPERTY(BlueprintReadOnly, Category = "StoryFlow|Template", meta = (BindWidget))
	TObjectPtr<UButton> Button;

	/** Wears the row's fill colour as the tint of its brush */
	UPROPERTY(BlueprintReadOnly, Category = "StoryFlow|Template", meta = (BindWidgetOptional))
	TObjectPtr<UBorder> Fill;

	/** The option's text */
	UPROPERTY(BlueprintReadOnly, Category = "StoryFlow|Template", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> Label;

	/** The option's number, the digit that chooses it */
	UPROPERTY(BlueprintReadOnly, Category = "StoryFlow|Template", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> Number;

	/** Fill's tint on a row with no highlight */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "StoryFlow|Template")
	FLinearColor NormalFill = FLinearColor::White;

	/** Fill's tint on the highlighted row */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "StoryFlow|Template")
	FLinearColor HighlightFill = FLinearColor::White;

	/** Fill's tint on a row held down under the pointer */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "StoryFlow|Template")
	FLinearColor PressedFill = FLinearColor::White;

	/** Fill's tint on a disabled row */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "StoryFlow|Template")
	FLinearColor DisabledFill = FLinearColor::White;

	/** The texts' colour on a row with no highlight */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "StoryFlow|Template")
	FLinearColor NormalText = FLinearColor::White;

	/** The texts' colour on the highlighted row */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "StoryFlow|Template")
	FLinearColor HighlightText = FLinearColor::White;

	/** The texts' colour on a row held down under the pointer */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "StoryFlow|Template")
	FLinearColor PressedText = FLinearColor::White;

	/** The texts' colour on a disabled row */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "StoryFlow|Template")
	FLinearColor DisabledText = FLinearColor::White;

	/** Shows option Text as number InNumber, both as written */
	virtual void SetOption(int32 InNumber, const FString& Text);

	/** Wears the highlighted look, or the normal one */
	void SetHighlighted(bool bInHighlighted);
	bool IsHighlighted() const { return bHighlighted; }

	/** The pointer moved over the row: on entering it with a motion, and on each motion inside it */
	FStoryFlowTemplateRowEvent OnRowHovered;
	/** The pointer left the row */
	FStoryFlowTemplateRowEvent OnRowUnhovered;
	/** The row's Button was clicked */
	FStoryFlowTemplateRowEvent OnRowClicked;

protected:
	virtual void NativePreConstruct() override;
	virtual void NativeConstruct() override;
	virtual void NativeOnMouseEnter(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual void NativeOnMouseLeave(const FPointerEvent& InMouseEvent) override;

private:
	bool bHighlighted = false;

	/** Tints Fill and the texts for the row's state: disabled, pressed, highlighted or normal */
	void ApplyLook();

	UFUNCTION()
	void HandleClicked();

	/** The Button was pressed or released */
	UFUNCTION()
	void HandlePressChanged();
};
