// Copyright 2026 StoryFlow. All Rights Reserved.

#include "UI/Templates/StoryFlowWheel.h"
#include "UI/Templates/SStoryFlowWheel.h"
#include "UI/Templates/StoryFlowTemplateTween.h"

namespace StoryFlowWheelPrivate
{
	using FWheel = FStoryFlowWheelLayout::FWheel;
	using FWheelPointer = FStoryFlowWheelLayout::FWheelPointer;

	/** The slots in the order the unused ones draw (section 4.2, row 2) */
	const TCHAR* const AllSlots[] = { TEXT("right-top"), TEXT("right-middle"), TEXT("right-bottom"), TEXT("left-top"), TEXT("left-middle"), TEXT("left-bottom") };

	/** The cuts of a shade layer's ramp along each spoke between its stops */
	constexpr int32 ShadeSteps = 4;
	/** The hub's slices top to bottom */
	constexpr int32 HubSteps = 32;
	/** The points round an ellipse: a rim or the rest circle */
	constexpr int32 EllipsePoints = 96;

	/** Color, its alpha scaled by Alpha, as sRGB with straight alpha */
	FColor Ink(const FLinearColor& Color, const double Alpha = 1.0)
	{
		FLinearColor Scaled = Color;
		Scaled.A = static_cast<float>(FMath::Clamp(Color.A * Alpha, 0.0, 1.0));
		return Scaled.ToFColor(true);
	}

	FVector2f F(const FVector2D& Point)
	{
		return FVector2f(static_cast<float>(Point.X), static_cast<float>(Point.Y));
	}

	bool SameLook(const FStoryFlowWheelLook& A, const FStoryFlowWheelLook& B)
	{
		return A.NormalFill == B.NormalFill && A.HighlightFill == B.HighlightFill && A.DisabledFill == B.DisabledFill && A.ShadeLight == B.ShadeLight
			&& A.ShadeDark == B.ShadeDark && A.HubFar == B.HubFar && A.HubNear == B.HubNear && A.NormalLeader == B.NormalLeader
			&& A.HighlightLeader == B.HighlightLeader && A.Pointer == B.Pointer && A.BackFill == B.BackFill && A.EdgeColor == B.EdgeColor;
	}

	/** Adds triangles to a mesh */
	struct FMesher
	{
		FStoryFlowWheelMesh& Mesh;

		void Quad(const FVector2D& A, const FVector2D& B, const FVector2D& C, const FVector2D& D, const FColor CA, const FColor CB, const FColor CC, const FColor CD)
		{
			const uint32 First = static_cast<uint32>(Mesh.Positions.Num());
			Mesh.Positions.Append({ F(A), F(B), F(C), F(D) });
			Mesh.Colors.Append({ CA, CB, CC, CD });
			Mesh.Indices.Append({ First, First + 1, First + 2, First, First + 2, First + 3 });
		}

		void Quad(const FVector2D& A, const FVector2D& B, const FVector2D& C, const FVector2D& D, const FColor Color)
		{
			Quad(A, B, C, D, Color, Color, Color, Color);
		}

		void Triangle(const FVector2D& A, const FVector2D& B, const FVector2D& C, const FColor Color)
		{
			const uint32 First = static_cast<uint32>(Mesh.Positions.Num());
			Mesh.Positions.Append({ F(A), F(B), F(C) });
			Mesh.Colors.Append({ Color, Color, Color });
			Mesh.Indices.Append({ First, First + 1, First + 2 });
		}
	};

	/** How far Point lies towards the ellipse of Radii about Centre: 1 on it */
	double Reach(const FVector2D& Point, const FVector2D& Centre, const FVector2D& Radii)
	{
		return FVector2D((Point.X - Centre.X) / Radii.X, (Point.Y - Centre.Y) / Radii.Y).Size();
	}

	/** Where along the line from A to B the reach first equals Offset, 0 or 1 when it never does between them */
	double Crossing(const FVector2D& A, const FVector2D& B, const FVector2D& Centre, const FVector2D& Radii, const double Offset)
	{
		const FVector2D P((A.X - Centre.X) / Radii.X, (A.Y - Centre.Y) / Radii.Y);
		const FVector2D D((B.X - A.X) / Radii.X, (B.Y - A.Y) / Radii.Y);
		const double Qa = D.Dot(D), Qb = 2 * P.Dot(D), Qc = P.Dot(P) - Offset * Offset;
		const double Disc = Qb * Qb - 4 * Qa * Qc;
		if (Qa > 0 && Disc >= 0)
		{
			const double Root = FMath::Sqrt(Disc);
			const double Near = (-Qb - Root) / (2 * Qa), Far = (-Qb + Root) / (2 * Qa);
			if (Near >= 0 && Near <= 1) return Near;
			if (Far >= 0 && Far <= 1) return Far;
		}
		return Qc >= 0 ? 0 : 1;
	}

	/** The layer's alpha at Reach: its first stop's inside the first stop, its last one's past the last, straight between */
	double Ramp(const FStoryFlowWheelGradient& Layer, const double At)
	{
		const TArray<FStoryFlowWheelStop>& Stops = Layer.Stops;
		if (At <= Stops[0].Offset) return Stops[0].Alpha;
		for (int32 Index = 1; Index < Stops.Num(); ++Index)
		{
			if (At <= Stops[Index].Offset)
			{
				const FStoryFlowWheelStop& From = Stops[Index - 1];
				return FMath::Lerp(From.Alpha, Stops[Index].Alpha, (At - From.Offset) / (Stops[Index].Offset - From.Offset));
			}
		}
		return Stops.Last().Alpha;
	}

	/**
	 * One layer of a section's shade: Ink at the alpha the layer's radial gradient has at each point of a mesh over the
	 * section. A section's outline runs along the outer arc and back along the inner one, so its points pair off into
	 * spokes across it. Each spoke, from the inner arc to the outer one, is cut where the gradient crosses its stops and
	 * ShadeSteps times between, so the vertex colours follow the ramp.
	 */
	void Shade(FMesher& Mesher, const TArray<FVector2D>& Outline, const FVector2D& Corner, const FStoryFlowWheelGradient& Layer, const FLinearColor& Color)
	{
		if (Layer.Stops.Num() == 0) return;
		const int32 Spokes = Outline.Num() / 2;
		const FVector2D Centre = Corner + Layer.At;
		TArray<double> Cuts;
		const int32 Rows = (Layer.Stops.Num() + 1) * ShadeSteps + 1;
		TArray<FVector2D> Points;
		TArray<FColor> Colors;
		Points.SetNum(Spokes * Rows);
		Colors.SetNum(Spokes * Rows);
		for (int32 Spoke = 0; Spoke < Spokes; ++Spoke)
		{
			const FVector2D& Outer = Outline[Spoke];
			const FVector2D& Inner = Outline[Outline.Num() - 1 - Spoke];
			Cuts.Reset();
			Cuts.Add(0);
			for (const FStoryFlowWheelStop& Stop : Layer.Stops) Cuts.Add(Crossing(Inner, Outer, Centre, Layer.Radii, Stop.Offset));
			Cuts.Add(1);
			Cuts.Sort();
			for (int32 Row = 0; Row < Rows; ++Row)
			{
				const int32 Cut = FMath::Min(Row / ShadeSteps, Cuts.Num() - 2);
				const double T = FMath::Lerp(Cuts[Cut], Cuts[Cut + 1], static_cast<double>(Row - Cut * ShadeSteps) / ShadeSteps);
				const FVector2D Point = FMath::Lerp(Inner, Outer, T);
				Points[Spoke * Rows + Row] = Point;
				Colors[Spoke * Rows + Row] = Ink(Color, Ramp(Layer, Reach(Point, Centre, Layer.Radii)));
			}
		}
		for (int32 Spoke = 0; Spoke + 1 < Spokes; ++Spoke)
		{
			for (int32 Row = 0; Row + 1 < Rows; ++Row)
			{
				const int32 A = Spoke * Rows + Row, B = A + 1, C = (Spoke + 1) * Rows + Row + 1, D = (Spoke + 1) * Rows + Row;
				Mesher.Quad(Points[A], Points[B], Points[C], Points[D], Colors[A], Colors[B], Colors[C], Colors[D]);
			}
		}
	}

	/** A segment or a stretch in Fill, its shade over it: the light, then the shadow */
	void Section(FMesher& Mesher, const FStoryFlowWheelGeometry& G, const FStoryFlowWheelShape& Shape, const FLinearColor& Fill, const FStoryFlowWheelLook& Look)
	{
		const TArray<FVector2D> Outline = FStoryFlowWheelLayout::Placed(Shape);
		const int32 Count = Outline.Num();
		const FColor Color = Ink(Fill);
		for (int32 Spoke = 0; Spoke + 1 < Count / 2; ++Spoke)
		{
			Mesher.Quad(Outline[Spoke], Outline[Spoke + 1], Outline[Count - 2 - Spoke], Outline[Count - 1 - Spoke], Color);
		}
		const FStoryFlowWheelShade ShadeOf = FStoryFlowWheelLayout::Shade(G, Shape.Box);
		const FVector2D Corner(Shape.Box.X, Shape.Box.Y);
		Shade(Mesher, Outline, Corner, ShadeOf.Light, Look.ShadeLight);
		Shade(Mesher, Outline, Corner, ShadeOf.Dark, Look.ShadeDark);
	}

	/** A leader line or its edge: its outline is the two sides of a line bent once, start, bend and end, then back */
	void Leader(FMesher& Mesher, const FStoryFlowWheelShape& Shape, const FLinearColor& Color)
	{
		const TArray<FVector2D> Outline = FStoryFlowWheelLayout::Placed(Shape);
		if (Outline.Num() != 6) return;
		const FColor Stroke = Ink(Color);
		Mesher.Quad(Outline[0], Outline[1], Outline[4], Outline[5], Stroke);
		Mesher.Quad(Outline[1], Outline[2], Outline[3], Outline[4], Stroke);
	}

	/** The colour T of the way from A to B, sRGB with straight alpha, mixed premultiplied as a CSS gradient mixes */
	FColor Mix(const FColor A, const FColor B, const double T)
	{
		const double Alpha = FMath::Lerp(A.A / 255.0, B.A / 255.0, T);
		if (Alpha <= 0) return FColor(0, 0, 0, 0);
		const auto Channel = [&](const uint8 From, const uint8 To, const uint8 FromA, const uint8 ToA)
		{
			return static_cast<uint8>(FMath::Clamp(FMath::RoundToInt32(FMath::Lerp(From * (FromA / 255.0), To * (ToA / 255.0), T) / Alpha), 0, 255));
		};
		return FColor(Channel(A.R, B.R, A.A, B.A), Channel(A.G, B.G, A.A, B.A), Channel(A.B, B.B, A.A, B.A),
			static_cast<uint8>(FMath::RoundToInt32(Alpha * 255.0)));
	}

	/** The hub's ellipse in Box, filled top to bottom from Far to Near */
	void Hub(FMesher& Mesher, const FStoryFlowWheelRect& Box, const FLinearColor& Far, const FLinearColor& Near)
	{
		const FColor Top = Ink(Far), Bottom = Ink(Near);
		const FVector2D Centre(Box.X + Box.W / 2, Box.Y + Box.H / 2);
		const FVector2D Radii(Box.W / 2, Box.H / 2);
		FVector2D Left = FVector2D::ZeroVector, Right = FVector2D::ZeroVector;
		FColor Previous = FColor::Transparent;
		for (int32 Step = 0; Step <= HubSteps; ++Step)
		{
			const double Turn = PI * Step / HubSteps;
			const double Y = Centre.Y - Radii.Y * FMath::Cos(Turn);
			const double Half = Radii.X * FMath::Sin(Turn);
			const FVector2D NextLeft(Centre.X - Half, Y), NextRight(Centre.X + Half, Y);
			const FColor Color = Mix(Top, Bottom, (Y - Box.Y) / Box.H);
			if (Step > 0) Mesher.Quad(Left, Right, NextRight, NextLeft, Previous, Previous, Color, Color);
			Left = NextLeft;
			Right = NextRight;
			Previous = Color;
		}
	}

	FVector2D Around(const int32 Point)
	{
		const double Turn = 2 * PI * Point / EllipsePoints;
		return FVector2D(FMath::Cos(Turn), FMath::Sin(Turn));
	}

	/** A rim: the ring between its two ellipses */
	void Rim(FMesher& Mesher, const FStoryFlowWheelRimLine& Line, const FLinearColor& Color)
	{
		const FColor Stroke = Ink(Color);
		for (int32 Point = 0; Point < EllipsePoints; ++Point)
		{
			const FVector2D A = Around(Point), B = Around(Point + 1);
			Mesher.Quad(Line.Centre + A * Line.Outer, Line.Centre + B * Line.Outer, Line.Centre + B * Line.Inner, Line.Centre + A * Line.Inner, Stroke);
		}
	}

	/**
	 * The back under everything else: the fill, a fan within the line's inner ellipse, then the line, the ring between
	 * that ellipse and its outer one. Both go round the same points, so the fill ends where the line starts and no pixel
	 * is darkened twice.
	 */
	void Back(FMesher& Mesher, const FStoryFlowWheelRimLine& Line, const FLinearColor& Fill, const FLinearColor& Edge)
	{
		const FColor Inside = Ink(Fill);
		for (int32 Point = 0; Point < EllipsePoints; ++Point)
		{
			Mesher.Triangle(Line.Centre, Line.Centre + Around(Point) * Line.Inner, Line.Centre + Around(Point + 1) * Line.Inner, Inside);
		}
		Rim(Mesher, Line, Edge);
	}

	/**
	 * The pointer in Color: the rest circle, shrinking and fading as the arrow comes out, then the arrow, turned to Turn
	 * and slid out along it in the ring's tilted plane, Slide of the way out
	 */
	void Pointer(FMesher& Mesher, const FStoryFlowWheelGeometry& G, const FLinearColor& Color, const double Turn, const double Slide)
	{
		const FStoryFlowWheelPose CircleRest = FStoryFlowWheelLayout::PointerCircle(false);
		const FStoryFlowWheelPose CircleOut = FStoryFlowWheelLayout::PointerCircle(true);
		const double CircleAlpha = FMath::Lerp(CircleRest.Opacity, CircleOut.Opacity, Slide);
		if (CircleAlpha > 0)
		{
			const FStoryFlowWheelRect Box = FStoryFlowWheelLayout::PointerCircleRect(G);
			const FVector2D Centre(Box.X + Box.W / 2, Box.Y + Box.H / 2);
			const FVector2D Radii = FVector2D(Box.W / 2, Box.H / 2) * FMath::Lerp(CircleRest.Scale, CircleOut.Scale, Slide);
			const FColor Fill = Ink(Color, CircleAlpha);
			for (int32 Point = 0; Point < EllipsePoints; ++Point)
			{
				Mesher.Triangle(Centre, Centre + Around(Point) * Radii, Centre + Around(Point + 1) * Radii, Fill);
			}
		}
		if (Slide <= 0) return;
		const FStoryFlowWheelPose Home = FStoryFlowWheelLayout::PointerArrow(G, false);
		const FStoryFlowWheelPose Away = FStoryFlowWheelLayout::PointerArrow(G, true);
		const double Distance = FMath::Lerp(Home.Out, Away.Out, Slide);
		const double Scale = FMath::Lerp(Home.Scale, Away.Scale, Slide);
		const FColor Arrow = Ink(Color, FMath::Lerp(Home.Opacity, Away.Opacity, Slide));
		const TArray<FVector2D> Points = FStoryFlowWheelLayout::PointerPoints(G);
		const FVector2D Tip = FStoryFlowWheelLayout::PointerChain(G, Points[0], Turn, Distance, Scale);
		const FVector2D Back = FStoryFlowWheelLayout::PointerChain(G, Points[1], Turn, Distance, Scale);
		const FVector2D Notch = FStoryFlowWheelLayout::PointerChain(G, Points[2], Turn, Distance, Scale);
		const FVector2D Other = FStoryFlowWheelLayout::PointerChain(G, Points[3], Turn, Distance, Scale);
		Mesher.Triangle(Tip, Back, Notch, Arrow);
		Mesher.Triangle(Tip, Notch, Other, Arrow);
	}

	/** Whether Point lies inside Outline, by the even-odd rule */
	bool Inside(const TArray<FVector2D>& Outline, const FVector2D& Point)
	{
		bool bInside = false;
		for (int32 Index = 0, Previous = Outline.Num() - 1; Index < Outline.Num(); Previous = Index++)
		{
			const FVector2D& A = Outline[Index];
			const FVector2D& B = Outline[Previous];
			if ((A.Y > Point.Y) != (B.Y > Point.Y) && Point.X < (B.X - A.X) * (Point.Y - A.Y) / (B.Y - A.Y) + A.X) bInside = !bInside;
		}
		return bInside;
	}
}

FStoryFlowWheelMesh BuildWheelMesh(const FStoryFlowWheelGeometry& G, const FStoryFlowWheelLook& Look, const int32 Count, const int32 Highlight,
	const double PointerTurn, const double PointerOpacity)
{
	using namespace StoryFlowWheelPrivate;
	FStoryFlowWheelMesh Mesh;
	const TOptional<TArray<FString>> Taken = FStoryFlowWheelLayout::Slots(Count);
	if (Count <= 0 || !Taken.IsSet()) return Mesh;
	FMesher Mesher{ Mesh };
	Back(Mesher, FStoryFlowWheelLayout::BackLine(G), Look.BackFill, Look.EdgeColor);
	for (int32 Index = 0; Index < Taken->Num(); ++Index)
	{
		const FStoryFlowWheelSlot* Place = G.Slots.Find((*Taken)[Index]);
		if (!Place) continue;
		const bool bLit = Index == Highlight;
		Section(Mesher, G, *Place, bLit ? Look.HighlightFill : Look.NormalFill, Look);
		Leader(Mesher, Place->Edge, Look.EdgeColor);
		Leader(Mesher, Place->Leader, bLit ? Look.HighlightLeader : Look.NormalLeader);
	}
	for (const TCHAR* Name : AllSlots)
	{
		const FStoryFlowWheelSlot* Place = G.Slots.Find(Name);
		if (Place && !Taken->Contains(Name)) Section(Mesher, G, *Place, Look.DisabledFill, Look);
	}
	for (const TCHAR* Name : { TEXT("top"), TEXT("bottom") })
	{
		if (const FStoryFlowWheelShape* Stretch = G.Stretches.Find(Name)) Section(Mesher, G, *Stretch, Look.DisabledFill, Look);
	}
	Hub(Mesher, FStoryFlowWheelLayout::HubRect(G), Look.HubFar, Look.HubNear);
	Rim(Mesher, FStoryFlowWheelLayout::RimLine(G, true), Look.NormalFill);
	Rim(Mesher, FStoryFlowWheelLayout::RimLine(G, false), Look.NormalFill);
	Pointer(Mesher, G, Look.Pointer, PointerTurn, FMath::Clamp(PointerOpacity, 0.0, 1.0));
	return Mesh;
}

// ============================================================================
// The widget
// ============================================================================

UStoryFlowWheel::UStoryFlowWheel(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// Distinct neutral greys, so a wheel a game drops into its own Widget Blueprint shows its highlight before it is
	// coloured. The Widget Blueprint sets each colour (WBP_Dialogue_Wheel the Wheel sheet's, none of them one of these),
	// so a colour changed here restyles no wheel that sets its own
	NormalFill = FLinearColor(0.15f, 0.15f, 0.15f, 0.85f);
	HighlightFill = FLinearColor(0.55f, 0.55f, 0.55f, 0.9f);
	DisabledFill = FLinearColor(0.08f, 0.08f, 0.08f, 0.6f);
	ShadeLight = FLinearColor(0.9f, 0.9f, 0.9f);
	ShadeDark = FLinearColor(0.02f, 0.02f, 0.02f);
	HubFar = FLinearColor(0.1f, 0.1f, 0.1f);
	HubNear = FLinearColor(0.05f, 0.05f, 0.05f);
	NormalLeader = FLinearColor(0.4f, 0.4f, 0.4f);
	HighlightLeader = FLinearColor::White;
	NormalText = FLinearColor(0.75f, 0.75f, 0.75f);
	HighlightText = FLinearColor::White;
	// The editor's own dark, which no Widget Blueprint needs to set, so every wheel reads over a light scene with no
	// resave
	BackFill = FLinearColor::FromSRGBColor(FStoryFlowWheelLayout::BackColor());
	EdgeColor = FLinearColor::FromSRGBColor(FStoryFlowWheelLayout::EdgeColor());
}

TSharedRef<SWidget> UStoryFlowWheel::RebuildWidget()
{
	MyWheel = SNew(SStoryFlowWheel, this);
	return MyWheel.ToSharedRef();
}

void UStoryFlowWheel::ReleaseSlateResources(const bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	MyWheel.Reset();
}

#if WITH_EDITOR
const FText UStoryFlowWheel::GetPaletteCategory()
{
	return NSLOCTEXT("StoryFlowWheel", "Palette", "StoryFlow");
}
#endif

FStoryFlowWheelLook UStoryFlowWheel::GetLook() const
{
	FStoryFlowWheelLook Look;
	Look.NormalFill = NormalFill;
	Look.HighlightFill = HighlightFill;
	Look.DisabledFill = DisabledFill;
	Look.ShadeLight = ShadeLight;
	Look.ShadeDark = ShadeDark;
	Look.HubFar = HubFar;
	Look.HubNear = HubNear;
	Look.NormalLeader = NormalLeader;
	Look.HighlightLeader = HighlightLeader;
	// UP7: the pointer wears the hover text colour
	Look.Pointer = HighlightText;
	Look.BackFill = BackFill;
	Look.EdgeColor = EdgeColor;
	return Look;
}

FVector2D UStoryFlowWheel::WheelSize() const
{
	const FVector2f Size = GetCachedGeometry().GetLocalSize();
	if (Size.X > 0.f && Size.Y > 0.f) return FVector2D(Size.X, Size.Y);
	return FVector2D(FStoryFlowWheelLayout::FWheel::Width, FStoryFlowWheelLayout::FWheel::Height);
}

FStoryFlowWheelGeometry UStoryFlowWheel::GetWheelGeometry() const
{
	const FVector2D Size = WheelSize();
	return FStoryFlowWheelLayout::Compute(Size.X, Size.Y, LabelGap);
}

FStoryFlowWheelMesh UStoryFlowWheel::BuildMesh(const FVector2D Size) const
{
	const FStoryFlowWheelLook Look = GetLook();
	if (bMeshDirty || Size != CachedSize || LabelGap != CachedGap || !StoryFlowWheelPrivate::SameLook(Look, CachedLook))
	{
		CachedMesh = BuildWheelMesh(FStoryFlowWheelLayout::Compute(Size.X, Size.Y, LabelGap), Look, OptionCount, HighlightIndex, Angle, Slide);
		CachedSize = Size;
		CachedGap = LabelGap;
		CachedLook = Look;
		bMeshDirty = false;
	}
	return CachedMesh;
}

void UStoryFlowWheel::SetOptions(const int32 Count)
{
	OptionCount = Count > 0 && FStoryFlowWheelLayout::Slots(Count).IsSet() ? Count : 0;
	HighlightIndex = INDEX_NONE;
	HoveredIndex = INDEX_NONE;
	PressedIndex = INDEX_NONE;
	LabelBoxes.Reset();
	RestNow();
}

void UStoryFlowWheel::ChangeOptionCount(const int32 Count)
{
	OptionCount = Count > 0 && FStoryFlowWheelLayout::Slots(Count).IsSet() ? Count : 0;
	if (HighlightIndex >= OptionCount) HighlightIndex = INDEX_NONE;
	if (PressedIndex >= OptionCount) PressedIndex = INDEX_NONE;
	if (LabelBoxes.Num() > OptionCount) LabelBoxes.SetNum(OptionCount);
	Repaint();
	if (HoveredIndex >= OptionCount)
	{
		const int32 Left = HoveredIndex;
		HoveredIndex = INDEX_NONE;
		OnSegmentUnhovered.Broadcast(Left);
	}
}

void UStoryFlowWheel::SetHighlight(const int32 Index)
{
	const TOptional<TArray<FString>> Taken = FStoryFlowWheelLayout::Slots(OptionCount);
	HighlightIndex = OptionCount > 0 && Taken.IsSet() && Taken->IsValidIndex(Index) ? Index : INDEX_NONE;
	if (HighlightIndex == INDEX_NONE) RestLater();
	else PointAt(FStoryFlowWheelLayout::SlotAngle((*Taken)[HighlightIndex]));
	Repaint();
}

int32 UStoryFlowWheel::SegmentAt(const FVector2D LocalDu) const
{
	const TOptional<TArray<FString>> Taken = FStoryFlowWheelLayout::Slots(OptionCount);
	if (OptionCount <= 0 || !Taken.IsSet()) return INDEX_NONE;
	const FStoryFlowWheelGeometry G = GetWheelGeometry();
	for (int32 Index = 0; Index < Taken->Num(); ++Index)
	{
		const FStoryFlowWheelSlot* Place = G.Slots.Find((*Taken)[Index]);
		if (!Place) continue;
		// Its segment, its share of the hub and the band along its leader line all take the pointer for it
		for (const FStoryFlowWheelShape* Shape : {static_cast<const FStoryFlowWheelShape*>(Place), &Place->HubHit, &Place->LeaderHit})
		{
			if (StoryFlowWheelPrivate::Inside(FStoryFlowWheelLayout::Placed(*Shape), LocalDu)) return Index;
		}
	}
	for (int32 Index = 0; Index < FMath::Min(LabelBoxes.Num(), OptionCount); ++Index)
	{
		const FStoryFlowWheelRect& Box = LabelBoxes[Index];
		if (LocalDu.X >= Box.X && LocalDu.X < Box.X + Box.W && LocalDu.Y >= Box.Y && LocalDu.Y < Box.Y + Box.H) return Index;
	}
	return INDEX_NONE;
}

void UStoryFlowWheel::SetLabelBoxes(const TArray<FStoryFlowWheelRect>& Boxes)
{
	LabelBoxes = Boxes;
}

void UStoryFlowWheel::HandlePointerMove(const FVector2D LocalDu, const bool bMoved)
{
	if (!bMoved) return;
	const int32 Index = SegmentAt(LocalDu);
	if (Index == HoveredIndex) return;
	const int32 Left = HoveredIndex;
	HoveredIndex = Index;
	// Left first, so moving from one option straight to another hands the highlight over
	if (Left != INDEX_NONE) OnSegmentUnhovered.Broadcast(Left);
	if (Index != INDEX_NONE) OnSegmentHovered.Broadcast(Index);
}

void UStoryFlowWheel::HandlePointerLeave()
{
	if (HoveredIndex == INDEX_NONE) return;
	const int32 Left = HoveredIndex;
	HoveredIndex = INDEX_NONE;
	OnSegmentUnhovered.Broadcast(Left);
}

bool UStoryFlowWheel::HandlePress(const FVector2D LocalDu)
{
	PressedIndex = SegmentAt(LocalDu);
	return PressedIndex != INDEX_NONE;
}

bool UStoryFlowWheel::HandleRelease(const FVector2D LocalDu)
{
	const int32 Pressed = PressedIndex;
	if (Pressed == INDEX_NONE) return false;
	PressedIndex = INDEX_NONE;
	if (SegmentAt(LocalDu) == Pressed) OnSegmentClicked.Broadcast(Pressed);
	return true;
}

void UStoryFlowWheel::HandlePressLost()
{
	PressedIndex = INDEX_NONE;
}

// ============================================================================
// The pointer
// ============================================================================

bool UStoryFlowWheel::IsMoving() const
{
	return RestIn >= 0 || MotionElapsed >= 0;
}

void UStoryFlowWheel::FinishMotion()
{
	if (RestIn >= 0)
	{
		bPointerOut = false;
		Angle = PointerTarget;
		Slide = 0;
	}
	else if (MotionElapsed >= 0)
	{
		Angle = ToAngle;
		Slide = ToSlide;
	}
	RestIn = -1;
	MotionElapsed = -1;
	Repaint();
}

void UStoryFlowWheel::StepMotion(const float DeltaSeconds)
{
	double Step = FMath::Max(static_cast<double>(DeltaSeconds), 0.0);
	if (RestIn >= 0)
	{
		if (Step < RestIn)
		{
			RestIn -= Step;
			return;
		}
		// The rest starts when it was due, so a late frame doesn't hold the pointer out longer
		Step -= RestIn;
		RestIn = -1;
		bPointerOut = false;
		Move(PointerTarget, 0);
	}
	if (MotionElapsed < 0) return;
	MotionElapsed += Step;
	const double Progress = MotionElapsed / (FStoryFlowWheelLayout::FWheelPointer::TurnMs / 1000.0);
	if (Progress >= 1)
	{
		Angle = ToAngle;
		Slide = ToSlide;
		MotionElapsed = -1;
	}
	else
	{
		const double Eased = StoryFlowTemplateEase(EStoryFlowTemplateEase::CssEaseOut, static_cast<float>(Progress));
		Angle = FMath::Lerp(FromAngle, ToAngle, Eased);
		Slide = FMath::Lerp(FromSlide, ToSlide, Eased);
	}
	Repaint();
}

void UStoryFlowWheel::PointAt(const double Target)
{
	// Out already, it turns the short way round; at rest facing the option, it slides out; at rest facing another
	// angle, it faces the option at once and slides out
	RestIn = -1;
	const double Turn = FStoryFlowWheelLayout::PointerTurn(PointerTarget, Target);
	const bool bFacing = FMath::IsNearlyEqual(Turn, PointerTarget);
	if (bPointerOut && bFacing) return;
	if (bPointerOut || bFacing)
	{
		PointerTarget = Turn;
	}
	else
	{
		PointerTarget = Target;
		Angle = Target;
		Slide = 0;
	}
	bPointerOut = true;
	Move(PointerTarget, 1);
}

void UStoryFlowWheel::RestLater()
{
	RestIn = bPointerOut ? FStoryFlowWheelLayout::FWheelPointer::RestDelayMs / 1000.0 : -1;
}

void UStoryFlowWheel::RestNow()
{
	RestIn = -1;
	MotionElapsed = -1;
	PointerTarget = 0;
	bPointerOut = false;
	Angle = 0;
	Slide = 0;
	Repaint();
}

void UStoryFlowWheel::Move(const double Toward, const double Outward)
{
	FromAngle = Angle;
	FromSlide = Slide;
	ToAngle = Toward;
	ToSlide = Outward;
	MotionElapsed = 0;
	Repaint();
}

void UStoryFlowWheel::Repaint()
{
	bMeshDirty = true;
	if (MyWheel.IsValid()) MyWheel->Invalidate(EInvalidateWidgetReason::Paint);
}
