// Copyright 2026 StoryFlow. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SLeafWidget.h"

class UStoryFlowWheel;

/**
 * UStoryFlowWheel's Slate widget: it draws the wheel's mesh for the size it is given, FWheel::Width by FWheel::Height
 * when free to choose, and hands the pointer's moves and presses to the wheel, which hit-tests them through SegmentAt.
 * A press on an option takes the mouse until its release, which chooses the option when it comes over the same one;
 * any other press goes on to the widgets under it, the template's stage among them.
 */
class SStoryFlowWheel : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SStoryFlowWheel) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UStoryFlowWheel* InOwner);

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
		int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override;
	virtual void OnMouseEnter(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual void OnMouseLeave(const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonDoubleClick(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual void OnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent) override;

private:
	TWeakObjectPtr<UStoryFlowWheel> Owner;
	/** Whether a press asked for the mouse and no release or loss of the capture came since */
	bool bCapturing = false;

	/** Hands a move to the wheel at the pointer's place in MyGeometry, with whether the pointer itself moved */
	void PointerMoved(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) const;
	FReply Pressed(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent);
};
