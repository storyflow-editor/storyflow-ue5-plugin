// Copyright 2026 StoryFlow. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/Widget.h"
#include "UI/Templates/StoryFlowWheelLayout.h"
#include "StoryFlowWheel.generated.h"

class SStoryFlowWheel;

DECLARE_MULTICAST_DELEGATE_OneParam(FStoryFlowWheelSegmentEvent, int32 /* Index */);

/**
 * The colours a wheel draws in, as UStoryFlowWheel's properties give them: the segments' fills by state, the shade's
 * light and dark, the hub's far and near ends, the leaders by state, the pointer, the back's fill and the edge, the line
 * round the back and along each leader
 */
struct FStoryFlowWheelLook
{
	FLinearColor NormalFill = FLinearColor::White;
	FLinearColor HighlightFill = FLinearColor::White;
	FLinearColor DisabledFill = FLinearColor::White;
	FLinearColor ShadeLight = FLinearColor::White;
	FLinearColor ShadeDark = FLinearColor::Black;
	FLinearColor HubFar = FLinearColor::Black;
	FLinearColor HubNear = FLinearColor::Black;
	FLinearColor NormalLeader = FLinearColor::White;
	FLinearColor HighlightLeader = FLinearColor::White;
	FLinearColor Pointer = FLinearColor::White;
	FLinearColor BackFill = FLinearColor::Black;
	FLinearColor EdgeColor = FLinearColor::Black;
};

/** A wheel as triangles: Positions in du from the wheel's top left, a Color per position in sRGB and Indices by threes */
struct FStoryFlowWheelMesh
{
	TArray<FVector2f> Positions;
	TArray<FColor> Colors;
	TArray<uint32> Indices;
};

/**
 * The wheel G draws in Look with Count options, the one at Highlight lit (-1 for none), in the order of the Wheel build
 * sheet's section 4.2 as its changes of 2026-12-07 amend it: the back's fill, then the line round it; each option's
 * segment, its shade, its leader's edge and its leader; the unused slots and the two stretches in the disabled fill with
 * their shade and no edge; the hub; the outer rim, then the inner one, in the normal fill; then the pointer, its rest
 * circle and its arrow, turned to PointerTurn degrees. PointerOpacity is how far the arrow is out, 0 at rest to 1
 * out at full strength, as the arrow's opacity runs with it. No options or more than six draw nothing.
 */
STORYFLOWRUNTIME_API FStoryFlowWheelMesh BuildWheelMesh(const FStoryFlowWheelGeometry& G, const FStoryFlowWheelLook& Look, int32 Count,
	int32 Highlight, double PointerTurn, double PointerOpacity);

/**
 * The Dialogue Wheel's ring: up to six options' segments with their leaders round a hub holding the pointer, tilted
 * back, as FStoryFlowWheelLayout lays it out for the widget's size. The labels are the template's; the wheel takes the
 * pointer for them over the boxes SetLabelBoxes gives.
 *
 * The pointer follows the highlight. From rest it slides out of the hub to the highlighted option; out already, it
 * turns the short way round to it. From rest facing another angle it faces the option at once, with no sweep. It goes
 * back to rest FWheelPointer::RestDelayMs after the highlight goes, unless an option is highlighted first. SetOptions
 * puts it at rest at angle 0, as each new wheel starts. Its motion runs as StepMotion steps it.
 *
 * Every colour is a property but the rims' and the pointer's: the rims draw in NormalFill and the pointer in
 * HighlightText, as StoryFlow Editor's Play draws them (ruling UP7). The class's own colours are distinct neutral
 * greys, so an uncoloured wheel still shows its highlight; WBP_Dialogue_Wheel sets the sheet's sRGB as authored. Only
 * BackFill and EdgeColor are the editor's own by default, its black at FBack::Alpha and FEdge::Alpha, so every wheel
 * reads over a light scene. An option chooses on a click: a press over it takes the mouse, and a release over the same
 * option clicks it.
 */
UCLASS()
class STORYFLOWRUNTIME_API UStoryFlowWheel : public UWidget
{
	GENERATED_BODY()

public:
	UStoryFlowWheel(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	/** An option's segment with no highlight */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "StoryFlow|Wheel")
	FLinearColor NormalFill;

	/** The highlighted option's segment */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "StoryFlow|Wheel")
	FLinearColor HighlightFill;

	/** The slots no option takes and the two stretches */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "StoryFlow|Wheel")
	FLinearColor DisabledFill;

	/** The light of the shade over every section, at the shade's alpha */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "StoryFlow|Wheel")
	FLinearColor ShadeLight;

	/** The shadow of the shade over every section, at the shade's alpha */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "StoryFlow|Wheel")
	FLinearColor ShadeDark;

	/** The hub's far (top) edge */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "StoryFlow|Wheel")
	FLinearColor HubFar;

	/** The hub's near (bottom) edge */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "StoryFlow|Wheel")
	FLinearColor HubNear;

	/** An option's leader line with no highlight */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "StoryFlow|Wheel")
	FLinearColor NormalLeader;

	/** The highlighted option's leader line */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "StoryFlow|Wheel")
	FLinearColor HighlightLeader;

	/** The back under the whole ring and its hub, which keeps the wheel readable over a light scene */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "StoryFlow|Wheel")
	FLinearColor BackFill;

	/** The line round the back and along each leader line, the same in every state */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "StoryFlow|Wheel")
	FLinearColor EdgeColor;

	/** An option's label with no highlight */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "StoryFlow|Wheel")
	FLinearColor NormalText;

	/** The highlighted option's label, and the pointer */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "StoryFlow|Wheel")
	FLinearColor HighlightText;

	/** The space between a leader line's end and its label, in du */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "StoryFlow|Wheel")
	float LabelGap = 16.f;

	/**
	 * Shows Count options on the slots FStoryFlowWheelLayout::Slots gives, none past six, with no highlight: a new
	 * wheel, its pointer at rest at angle 0, the pointer's segment forgotten until it moves again
	 */
	void SetOptions(int32 Count);

	/**
	 * The same wheel showing Count options now, as when a line is shown again with another count: the pointer and its
	 * motion stay, and the option the pointer is over stays its own while still shown, else it is left (OnSegmentUnhovered)
	 */
	void ChangeOptionCount(int32 Count);

	/** Lights the option at Index and turns the pointer to it; any other index lights none and rests the pointer */
	void SetHighlight(int32 Index);

	/** Whether the pointer moves or a rest is still to come */
	bool IsMoving() const;

	/** Ends the pointer's motion where it was going: at rest if a rest was due */
	void FinishMotion();

	/** Moves the pointer's motion on by DeltaSeconds */
	void StepMotion(float DeltaSeconds);

	/** The option whose segment or label box holds LocalDu, a point from the wheel's top left; -1 for none */
	int32 SegmentAt(FVector2D LocalDu) const;

	/** The options' label boxes, in option order from the wheel's top left, which take the pointer for their options */
	void SetLabelBoxes(const TArray<FStoryFlowWheelRect>& Boxes);

	/** The wheel's layout for its size as last painted, or for FWheel::Width by FWheel::Height before a paint */
	FStoryFlowWheelGeometry GetWheelGeometry() const;

	/** The colours BuildWheelMesh draws the wheel in */
	FStoryFlowWheelLook GetLook() const;

	int32 GetOptionCount() const { return OptionCount; }
	int32 GetHighlight() const { return HighlightIndex; }
	/** The pointer's angle as drawn, in degrees, 0 pointing right and y down, left unwrapped */
	double GetPointerAngle() const { return Angle; }
	/** How far the pointer is out of the hub as drawn: 0 at rest, 1 out at its option */
	double GetPointerSlide() const { return Slide; }

	/** The pointer moved onto the option at Index's segment or label */
	FStoryFlowWheelSegmentEvent OnSegmentHovered;
	/** The pointer left the option at Index's segment and label */
	FStoryFlowWheelSegmentEvent OnSegmentUnhovered;
	/** A click on the option at Index's segment or label: pressed there and released over the same option */
	FStoryFlowWheelSegmentEvent OnSegmentClicked;

	// For SStoryFlowWheel
	FStoryFlowWheelMesh BuildMesh(FVector2D Size) const;
	void HandlePointerMove(FVector2D LocalDu, bool bMoved);
	void HandlePointerLeave();
	/** Takes a press over an option, remembering it until the release; false for a press on no option */
	bool HandlePress(FVector2D LocalDu);
	/** Ends a press: a release over the option pressed clicks it. False when no press was taken. */
	bool HandleRelease(FVector2D LocalDu);
	/** Forgets a press whose mouse capture went elsewhere, so its release clicks nothing */
	void HandlePressLost();

	virtual void ReleaseSlateResources(bool bReleaseChildren) override;
#if WITH_EDITOR
	virtual const FText GetPaletteCategory() override;
#endif

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	TSharedPtr<SStoryFlowWheel> MyWheel;
	int32 OptionCount = 0;
	int32 HighlightIndex = INDEX_NONE;
	/** The option the pointer is over, -1 for none */
	int32 HoveredIndex = INDEX_NONE;
	/** The option a press took, until its release; -1 for none */
	int32 PressedIndex = INDEX_NONE;
	TArray<FStoryFlowWheelRect> LabelBoxes;

	// The pointer: the angle its next turn starts from, left unwrapped, and whether it is out; then as drawn, its angle
	// and how far it is out; its motion, from and to, with the seconds it has run (negative for none); and the seconds
	// until a rest is due (negative for none)
	double PointerTarget = 0;
	bool bPointerOut = false;
	double Angle = 0;
	double Slide = 0;
	double FromAngle = 0, FromSlide = 0, ToAngle = 0, ToSlide = 0;
	double MotionElapsed = -1;
	double RestIn = -1;

	// The mesh last built, kept until the wheel's state, its size, its gap or its look changes
	mutable FStoryFlowWheelMesh CachedMesh;
	mutable FVector2D CachedSize = FVector2D::ZeroVector;
	mutable float CachedGap = -1.f;
	mutable FStoryFlowWheelLook CachedLook;
	mutable bool bMeshDirty = true;

	FVector2D WheelSize() const;
	void PointAt(double Target);
	void RestLater();
	void RestNow();
	void Move(double Toward, double Outward);
	void Repaint();
};
