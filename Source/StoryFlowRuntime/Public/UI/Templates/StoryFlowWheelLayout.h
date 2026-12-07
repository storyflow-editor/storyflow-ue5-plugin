// Copyright 2026 StoryFlow. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/** A box on the wheel, in du from the widget's top left with y down */
struct FStoryFlowWheelRect
{
	double X = 0, Y = 0, W = 0, H = 0;
};

/**
 * A shape on the wheel, a section of the ring, a leader line or a leader's edge: its bounding box and its outline in that
 * box
 */
struct FStoryFlowWheelShape
{
	FStoryFlowWheelRect Box;
	TArray<FVector2D> Points;
};

/**
 * A slot's label: from X, its left edge, across Width, its text aligned as Align says ("left" or "right"). Y is its
 * vertical centre.
 */
struct FStoryFlowWheelLabel
{
	double X = 0;
	double Y = 0;
	double Width = 0;
	FString Align;
};

/**
 * A slot's segment of the ring with its label, the leader line from the segment to the label and that line's dark Edge,
 * the same line FEdge::Width wider on each side and longer at its end. HubHit and LeaderHit draw nothing and take the
 * pointer for the slot's option: its share of the hub, a slice from the hub's centre out along the inner arc its segment
 * ends on, so the slice and the segment make one wedge; and a band FLeader::Hit wide along the leader line and on across
 * the gap to the label.
 */
struct FStoryFlowWheelSlot : FStoryFlowWheelShape
{
	FStoryFlowWheelLabel Label;
	FStoryFlowWheelShape Leader;
	FStoryFlowWheelShape Edge;
	FStoryFlowWheelShape HubHit;
	FStoryFlowWheelShape LeaderHit;
};

/** The wheel FStoryFlowWheelLayout::Compute gives for one size */
struct FStoryFlowWheelGeometry
{
	/** The ring's centre */
	double Cx = 0, Cy = 0;
	/** The raised hub's centre's y */
	double Hy = 0;
	/** The ring's two radii */
	double Outer = 0, Inner = 0;
	/** Each of the six slots by name: right-top, right-middle, right-bottom, left-top, left-middle and left-bottom */
	TMap<FString, FStoryFlowWheelSlot> Slots;
	/** The top and bottom stretches that close the ring between the sides. They are never options. */
	TMap<FString, FStoryFlowWheelShape> Stretches;
};

/** A gradient's stop: an Offset from 0 at the centre to 1 on the ellipse with its Alpha */
struct FStoryFlowWheelStop
{
	double Offset = 0;
	double Alpha = 0;
};

/**
 * One layer of a section's shade, a radial gradient: centred At from the section's box's corner over an ellipse of
 * these Radii. Inside its first stop it keeps that stop's alpha; past its last stop it keeps the last one's.
 */
struct FStoryFlowWheelGradient
{
	FVector2D At = FVector2D::ZeroVector;
	FVector2D Radii = FVector2D::ZeroVector;
	TArray<FStoryFlowWheelStop> Stops;
};

/**
 * A section's shade: the Dark shadow, black and centred on the hub's centre, painted over the Light, white and centred
 * on the ring's
 */
struct FStoryFlowWheelShade
{
	FStoryFlowWheelGradient Dark;
	FStoryFlowWheelGradient Light;
};

/**
 * A rim's line, or the line round the back: the ring about Centre between the ellipse of radii Outer and the one of
 * radii Inner inside it
 */
struct FStoryFlowWheelRimLine
{
	FVector2D Centre = FVector2D::ZeroVector;
	FVector2D Outer = FVector2D::ZeroVector;
	FVector2D Inner = FVector2D::ZeroVector;
};

/**
 * Where a part of the pointer is at one end of its motion: slid Out du along its angle (the arrow only), drawn at Scale
 * about its centre and at Opacity
 */
struct FStoryFlowWheelPose
{
	double Out = 0;
	double Scale = 1;
	double Opacity = 1;
};

/**
 * The Dialogue Wheel's geometry: a port of the wheel helpers of StoryFlow Editor's runtime-layout.js, the one home of
 * the wheel's proportions, so the templates draw the ring the editor draws. StoryFlow.Templates.WheelLayout holds it to
 * the golden the editor writes from that file (TestContent/wheel-golden.json).
 *
 * The wheel is a thin ring of six segments around a hub, lying tilted back, each option's label outside its segment at
 * the end of a leader line. Lengths are in the units of the size Compute is given, du, from the widget's top left with y
 * down. Angles are in degrees, 0 pointing right and y down. Numbers are rounded to a thousandth where the runtime rounds
 * them, the way JavaScript's Math.round rounds.
 */
struct STORYFLOWRUNTIME_API FStoryFlowWheelLayout
{
	/**
	 * The wheel's proportions, runtime-layout.js's WHEEL, each named as Unreal names a constant: OUT is an Unreal macro
	 * and FAR and NEAR are Windows ones.
	 *
	 * The ring's size follows the widget's height, or its width where that is narrower: the outer radius is the smaller
	 * of Outer of the height and OuterW of the width. Inner is the inner radius over the outer one. Everything on the
	 * ring lies in its plane, squashed to Tilt of its height; the labels stay upright. The hub is raised: its centre sits
	 * Rise outer radii above the ring's, so the ring's far side is thinner than its near side. The inner edge, its rim,
	 * the hub, the pointer and the shadow centre on the hub's centre; the outer edge, its rim, the leaders' starts, the
	 * labels' heights and the light on the ring's.
	 *
	 * GapDeg is the gap between neighbouring sections, ArcPoints the points along each of a section's two arcs and Rim
	 * the width of the lines along the ring's two edges. Width by Height is the templates' wheel in the 1080 design frame.
	 */
	struct FWheel
	{
		static constexpr double Outer = 0.48;
		static constexpr double OuterW = 0.14;
		static constexpr double Inner = 0.82;
		static constexpr double Tilt = 0.5;
		static constexpr double Rise = 0.04;
		static constexpr double GapDeg = 1.5;
		static constexpr int32 ArcPoints = 8;
		static constexpr double Rim = 1;
		static constexpr double Width = 1100;
		static constexpr double Height = 320;

		/**
		 * WHEEL.LEADER. A leader line is Width wide. It starts Gap outer radii outside its segment's middle, slants to its
		 * label's height Reach outer radii beyond the ring's side, then runs level for Tail outer radii. A band Hit wide
		 * along it, on across the gap to its label, takes the pointer for its option: the line is too thin to aim at.
		 */
		struct FLeader
		{
			static constexpr double Width = 2;
			static constexpr double Gap = 0;
			static constexpr double Reach = 0.4;
			static constexpr double Tail = 0.12;
			static constexpr double Hit = 16;
		};

		/**
		 * WHEEL.HUB, which fills the hub top to bottom, from Color at alpha Far to the rows' normal fill at alpha Near
		 * (HubFill)
		 */
		struct FHub
		{
			static constexpr const TCHAR* Color = TEXT("#07090c");
			static constexpr double Far = 0.78;
			static constexpr double Near = 0.26;
		};

		/**
		 * WHEEL.SHADE, which lies over every section in every state (Shade). Its light is white, from nothing at LightFrom
		 * of the outer edge's ellipse to Light at the edge. Over the light, its shadow is black, from Dark at the hub's
		 * edge to nothing at DarkTo times the hub's ellipse.
		 */
		struct FShade
		{
			static constexpr double Light = 0.22;
			static constexpr double LightFrom = 0.86;
			static constexpr double Dark = 0.45;
			static constexpr double DarkTo = 1.16;
		};

		/**
		 * WHEEL.BACK and WHEEL.EDGE, which keep the wheel readable over a light scene and leave it as it is over a dark
		 * one. The back lies under the whole ring and its hub, black at FBack::Alpha inside the outer edge's ellipse
		 * (BackRect, BackColor). The edge is a line, black at FEdge::Alpha and FEdge::Width wide (EdgeColor): round the
		 * back, just outside the ring's outer edge, and along both sides of each leader line and past its end.
		 */
		struct FBack
		{
			static constexpr double Alpha = 0.55;
		};

		struct FEdge
		{
			static constexpr double Width = 1.5;
			static constexpr double Alpha = 0.8;
		};
	};

	/**
	 * The wheel's pointer, runtime-layout.js's WHEEL_POINTER: at rest a circle in the hub, dimmed to RestOpacity; with an
	 * option highlighted an arrowhead out of the hub, pointing to the middle of that option's segment at full strength.
	 * Both lie in the ring's plane, squashed to Tilt about the hub's centre.
	 *
	 * Points is the arrow's outline pointing right, in outer radii about its own middle with y down: the tip, a back
	 * corner, the notch and the other back corner. Its box is a square on the hub, Box outer radii from the middle to each
	 * side (PointerBox). Out, the arrow sits Out outer radii from the hub (PointerOut). It slides there growing from
	 * InScale while the circle, its radius Circle outer radii, shrinks to InScale and fades. A turn or a slide takes
	 * TurnMs. The pointer goes back to rest RestDelayMs after the highlight goes.
	 */
	struct FWheelPointer
	{
		static constexpr double Points[4][2] = {{0.084, 0}, {-0.084, -0.096}, {-0.036, 0}, {-0.084, 0.096}};
		static constexpr double Box = 0.1;
		static constexpr double Out = 0.621;
		static constexpr double InScale = 0.35;
		static constexpr double Circle = 0.07;
		static constexpr double RestOpacity = 0.4;
		static constexpr int32 TurnMs = 150;
		static constexpr int32 RestDelayMs = 450;
	};

	/**
	 * The slots Count options take, in option order: options 1 to 3 on the right and 4 to 6 on the left, each side top
	 * to bottom. More than six fit no wheel: unset, and the template lists them instead.
	 */
	static TOptional<TArray<FString>> Slots(int32 Count);

	/**
	 * The wheel in a widget of Width by Height, its labels Gap after their leader lines. Cx and Cy are the ring's centre,
	 * Hy the raised hub's centre's y and Outer and Inner the two radii. Slots holds each slot's segment with its label,
	 * leader line, that line's edge and the two shapes that take the pointer for it by slot name; a segment's outline runs
	 * along the outer arc about the ring's centre and back along the inner one about the hub's. Stretches holds the top
	 * and bottom stretches the same way.
	 */
	static FStoryFlowWheelGeometry Compute(double Width, double Height, double Gap);

	/** The angle the pointer takes for a Slot's option: the middle of its segment */
	static double SlotAngle(const FString& Slot);

	/**
	 * The angle that reaches To from From the short way round, at most half a turn away, a half turn going the negative
	 * way. It is left unwrapped (350 to 0 gives 360), so a turn from From to it takes that way.
	 */
	static double PointerTurn(double From, double To);

	/**
	 * A leader line's colour from its segment's Fill for the state: the fill at full strength. The runtime drops an
	 * 8-digit hex fill's alpha and keeps any other fill as it is given; every FColor here has an alpha to drop.
	 */
	static FColor LeaderColor(FColor Fill);

	/**
	 * The hub's fill top to bottom, as (far, near): FHub::Color at alpha FHub::Far at its far (top) edge to the rows'
	 * normal Fill, its own alpha dropped, at alpha FHub::Near at its near (bottom) edge, each alpha to the nearest 255th.
	 * The runtime falls back to FHub::Color at both ends for a fill that isn't a hex colour; every FColor here counts.
	 */
	static TPair<FColor, FColor> HubFill(FColor Fill);

	/**
	 * The back on G, as wheelBackCss places it: the box of the outer edge's ellipse about the ring's centre (Cx, Cy),
	 * squashed to Tilt and grown by FEdge::Width on every side. The runtime fills it within the outer edge's ellipse and
	 * draws the edge's line inside the box round that fill (BackLine), so the line lies just outside the ring and the
	 * two never overlap.
	 */
	static FStoryFlowWheelRect BackRect(const FStoryFlowWheelGeometry& G);

	/**
	 * The line round the back on G: the ring between the ellipse of BackRect and the outer edge's ellipse FEdge::Width
	 * inside it, as the runtime's border drawn inward in its box lies. The back's fill is the ellipse of its Inner radii.
	 */
	static FStoryFlowWheelRimLine BackLine(const FStoryFlowWheelGeometry& G);

	/** The back's fill: black at FBack::Alpha, to the nearest 255th */
	static FColor BackColor();

	/**
	 * The line round the back and each leader's edge: black at FEdge::Alpha, to the nearest 255th, the same in every
	 * state
	 */
	static FColor EdgeColor();

	/**
	 * The hub on G: the box of the inner edge's ellipse about the hub's centre (Cx, Hy), squashed to Tilt, which
	 * HubFill fills
	 */
	static FStoryFlowWheelRect HubRect(const FStoryFlowWheelGeometry& G);

	/**
	 * One of the ring's two rims on G, the outer one when bOuter: the box of that edge's ellipse, the outer about the
	 * ring's centre (Cx, Cy) and the inner about the hub's (Cx, Hy), squashed to Tilt. The runtime draws its Rim wide line
	 * inside the box, so the line lies just inside the edge, never centred on it.
	 */
	static FStoryFlowWheelRect RimRect(const FStoryFlowWheelGeometry& G, bool bOuter);

	/** The pointer's arrow on G: its square box, centred on the hub's centre (Cx, Hy) */
	static FStoryFlowWheelRect PointerBox(const FStoryFlowWheelGeometry& G);

	/**
	 * The pointer's arrowhead on G, pointing right: its outline in PointerBox, the tip, a back corner, the notch and the
	 * other back corner
	 */
	static TArray<FVector2D> PointerPoints(const FStoryFlowWheelGeometry& G);

	/**
	 * How far the arrow slides out of the hub on G along its angle, in du in the ring's plane before the tilt squashes
	 * it. The runtime writes it as a percent of the arrow's box, so it is given through PointerBox's width; it comes to
	 * about Out outer radii.
	 */
	static double PointerOut(const FStoryFlowWheelGeometry& G);

	/**
	 * The pointer's rest circle on G: the box of its ellipse round the hub's centre (Cx, Hy), squashed to Tilt as the
	 * ring is
	 */
	static FStoryFlowWheelRect PointerCircleRect(const FStoryFlowWheelGeometry& G);

	/**
	 * A section's shade on G, over the whole of ShapeBox, a slot's segment's or a stretch's box. It is the same in every
	 * state. Each layer's At is its centre from the box's corner, so every section shades as one ring.
	 */
	static FStoryFlowWheelShade Shade(const FStoryFlowWheelGeometry& G, const FStoryFlowWheelRect& ShapeBox);

	/**
	 * Shape's outline on the widget, a slot's segment, a stretch, a leader line or a leader's edge: its points moved to its
	 * box's place, as wheelSegmentCss places the shape at its box and clips it to its outline
	 */
	static TArray<FVector2D> Placed(const FStoryFlowWheelShape& Shape);

	/**
	 * A slot's Label's box for a text Height tall: from its X across its Width, centred on its Y, as wheelLabelCss's
	 * translateY(-50%) centres it
	 */
	static FStoryFlowWheelRect LabelRect(const FStoryFlowWheelLabel& Label, double Height);

	/**
	 * One of the ring's two rims' line on G, the outer one when bOuter: the ring between the ellipse of RimRect and the
	 * one FWheel::Rim inside it, as the runtime's border drawn inward in its box lies
	 */
	static FStoryFlowWheelRimLine RimLine(const FStoryFlowWheelGeometry& G, bool bOuter);

	/**
	 * The arrow out (bActive) or at rest on G, as wheelPointerTurnCss gives it: slid PointerOut along its angle at full
	 * size and strength, or in the hub at FWheelPointer::InScale and gone
	 */
	static FStoryFlowWheelPose PointerArrow(const FStoryFlowWheelGeometry& G, bool bActive);

	/**
	 * The rest circle while the arrow is out (bActive) or at rest, as wheelPointerCircleTurnCss gives it: shrunk to
	 * FWheelPointer::InScale about the hub's centre and gone, or whole at FWheelPointer::RestOpacity
	 */
	static FStoryFlowWheelPose PointerCircle(bool bActive);

	/**
	 * Point, a point in PointerBox such as one of PointerPoints, on the widget once the runtime's chain turns the box
	 * about its centre: scaleY(Tilt) rotate(Angle) translateX(Distance) scale(Scale), the last applied first
	 */
	static FVector2D PointerChain(const FStoryFlowWheelGeometry& G, const FVector2D& Point, double Angle, double Distance, double Scale);
};
