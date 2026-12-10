// Copyright 2026 StoryFlow. All Rights Reserved.

#include "UI/Templates/SStoryFlowWheel.h"
#include "Rendering/DrawElements.h"
#include "UI/Templates/StoryFlowWheel.h"

void SStoryFlowWheel::Construct(const FArguments& InArgs, UStoryFlowWheel* InOwner)
{
	Owner = InOwner;
}

int32 SStoryFlowWheel::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, const int32 LayerId, const FWidgetStyle& InWidgetStyle, const bool bParentEnabled) const
{
	const UStoryFlowWheel* Wheel = Owner.Get();
	if (!Wheel) return LayerId;
	const FVector2f Size = AllottedGeometry.GetLocalSize();
	const FStoryFlowWheelMesh Mesh = Wheel->BuildMesh(FVector2D(Size.X, Size.Y));
	if (Mesh.Indices.Num() == 0) return LayerId;

	// The mesh's colours are sRGB with straight alpha, as Slate's own elements pack theirs. Custom vertices skip the
	// widget style's tint, so the template's fades reach the wheel through it here.
	const float Opacity = InWidgetStyle.GetColorAndOpacityTint().A;
	const FSlateRenderTransform& Transform = AllottedGeometry.GetAccumulatedRenderTransform();
	TArray<FSlateVertex> Vertices;
	Vertices.Reserve(Mesh.Positions.Num());
	for (int32 Index = 0; Index < Mesh.Positions.Num(); ++Index)
	{
		FColor Color = Mesh.Colors[Index];
		Color.A = static_cast<uint8>(FMath::RoundToInt32(Color.A * FMath::Clamp(Opacity, 0.f, 1.f)));
		Vertices.Add(FSlateVertex::Make(Transform, Mesh.Positions[Index], FVector2f::ZeroVector, Color));
	}
	TArray<SlateIndex> Indices;
	Indices.Reserve(Mesh.Indices.Num());
	for (const uint32 Index : Mesh.Indices)
	{
		Indices.Add(static_cast<SlateIndex>(Index));
	}
	// No resource: Slate draws the vertices in their colours over its white texture
	FSlateDrawElement::MakeCustomVerts(OutDrawElements, LayerId, FSlateResourceHandle(), Vertices, Indices, nullptr, 0, 0);
	return LayerId;
}

FVector2D SStoryFlowWheel::ComputeDesiredSize(float) const
{
	return FVector2D(FStoryFlowWheelLayout::FWheel::Width, FStoryFlowWheelLayout::FWheel::Height);
}

void SStoryFlowWheel::OnMouseEnter(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	SLeafWidget::OnMouseEnter(MyGeometry, MouseEvent);
	PointerMoved(MyGeometry, MouseEvent);
}

void SStoryFlowWheel::OnMouseLeave(const FPointerEvent& MouseEvent)
{
	SLeafWidget::OnMouseLeave(MouseEvent);
	if (UStoryFlowWheel* Wheel = Owner.Get()) Wheel->HandlePointerLeave();
}

FReply SStoryFlowWheel::OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	PointerMoved(MyGeometry, MouseEvent);
	return FReply::Unhandled();
}

FReply SStoryFlowWheel::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	return Pressed(MyGeometry, MouseEvent);
}

FReply SStoryFlowWheel::OnMouseButtonDoubleClick(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	// Slate sends the second press of a double click as a double click in place of a press
	return Pressed(MyGeometry, MouseEvent);
}

void SStoryFlowWheel::PointerMoved(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) const
{
	UStoryFlowWheel* Wheel = Owner.Get();
	if (!Wheel) return;
	const FVector2f Local = MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition());
	// Slate's synthetic moves, sent when the layout changes under a still pointer, carry no motion
	Wheel->HandlePointerMove(FVector2D(Local.X, Local.Y), !MouseEvent.GetCursorDelta().IsNearlyZero());
}

FReply SStoryFlowWheel::OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton) return FReply::Unhandled();
	const FVector2f Local = MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition());
	// It chooses only when the wheel still remembers the press, over the same option
	UStoryFlowWheel* Wheel = Owner.Get();
	const bool bPressTaken = Wheel && Wheel->HandleRelease(FVector2D(Local.X, Local.Y));
	// The mouse goes on any release while the wheel holds it, even when a new line made the wheel forget its press, as
	// Slate keeps a captor until it lets go
	if (!bPressTaken && !bCapturing && !HasMouseCapture()) return FReply::Unhandled();
	bCapturing = false;
	return FReply::Handled().ReleaseMouseCapture();
}

void SStoryFlowWheel::OnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent)
{
	SLeafWidget::OnMouseCaptureLost(CaptureLostEvent);
	bCapturing = false;
	if (UStoryFlowWheel* Wheel = Owner.Get()) Wheel->HandlePressLost();
}

FReply SStoryFlowWheel::Pressed(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	UStoryFlowWheel* Wheel = Owner.Get();
	if (!Wheel || MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton) return FReply::Unhandled();
	const FVector2f Local = MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition());
	// A press on an option takes the mouse, so its release comes here even off the wheel
	if (!Wheel->HandlePress(FVector2D(Local.X, Local.Y))) return FReply::Unhandled();
	bCapturing = true;
	return FReply::Handled().CaptureMouse(SharedThis(this));
}
