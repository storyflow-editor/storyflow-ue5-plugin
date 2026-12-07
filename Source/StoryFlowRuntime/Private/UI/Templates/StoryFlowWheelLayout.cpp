// Copyright 2026 StoryFlow. All Rights Reserved.

#include "UI/Templates/StoryFlowWheelLayout.h"

namespace StoryFlowWheelLayoutPrivate
{
	using FWheel = FStoryFlowWheelLayout::FWheel;

	/** A section's angles in degrees, 0 pointing right and y down, before the gap is taken off both ends */
	struct FAngles
	{
		const TCHAR* Name;
		double From;
		double To;
	};

	/** Each slot's angles */
	constexpr FAngles SlotAngles[] = {
		{TEXT("right-top"), -75, -25}, {TEXT("right-middle"), -25, 25}, {TEXT("right-bottom"), 25, 75},
		{TEXT("left-top"), 205, 255}, {TEXT("left-middle"), 155, 205}, {TEXT("left-bottom"), 105, 155},
	};

	/** The two stretches that close the ring between the sides, in the same terms. They are never options. */
	constexpr FAngles StretchAngles[] = {{TEXT("top"), 255, 285}, {TEXT("bottom"), 75, 105}};

	const FAngles* AnglesOf(const FString& Slot)
	{
		for (const FAngles& Angles : SlotAngles)
		{
			if (Slot.Equals(Angles.Name, ESearchCase::CaseSensitive))
			{
				return &Angles;
			}
		}
		return nullptr;
	}

	/** A side's slots for the options it holds: one uses its middle, two the top and bottom, three all */
	TArray<const TCHAR*> SideOf(const int32 Options)
	{
		switch (Options)
		{
		case 1:
			return {TEXT("middle")};
		case 2:
			return {TEXT("top"), TEXT("bottom")};
		case 3:
			return {TEXT("top"), TEXT("middle"), TEXT("bottom")};
		default:
			return {};
		}
	}

	/** To a thousandth, half up as JavaScript's Math.round rounds, where rounding away from zero would take -0.5 to -1 */
	double Px3(const double V)
	{
		return FMath::FloorToDouble(V * 1000 + 0.5) / 1000;
	}

	/** A shape on the wheel from its outline's points on the widget: their bounding box and the outline in that box */
	FStoryFlowWheelShape Shape(const TArray<FVector2D>& Abs)
	{
		double Left = Abs[0].X, Top = Abs[0].Y, Right = Left, Bottom = Top;
		for (const FVector2D& P : Abs)
		{
			Left = FMath::Min(Left, P.X);
			Top = FMath::Min(Top, P.Y);
			Right = FMath::Max(Right, P.X);
			Bottom = FMath::Max(Bottom, P.Y);
		}
		FStoryFlowWheelShape Result;
		Result.Box = {Left, Top, Px3(Right - Left), Px3(Bottom - Top)};
		for (const FVector2D& P : Abs)
		{
			Result.Points.Add(FVector2D(Px3(P.X - Left), Px3(P.Y - Top)));
		}
		return Result;
	}

	/**
	 * FWheel::ArcPoints points along a circle of radius R about (Cx, Y), squashed to Tilt, over Angles less half the gap at
	 * both ends: from its first angle to its last, or bBack from its last to its first
	 */
	TArray<FVector2D> Arc(const double Cx, const double Y, const double R, const FAngles& Angles, const bool bBack)
	{
		const double A0 = Angles.From + FWheel::GapDeg / 2, A1 = Angles.To - FWheel::GapDeg / 2;
		const double From = bBack ? A1 : A0, To = bBack ? A0 : A1;
		const int32 N = FWheel::ArcPoints;
		TArray<FVector2D> Abs;
		for (int32 Index = 0; Index < N; Index++)
		{
			const double Rad = (From + (To - From) * Index / (N - 1)) * UE_DOUBLE_PI / 180;
			Abs.Add(FVector2D(Px3(Cx + R * FMath::Cos(Rad)), Px3(Y + FWheel::Tilt * R * FMath::Sin(Rad))));
		}
		return Abs;
	}

	/**
	 * A section of the ring, a slot's segment or a stretch, over its Angles less half the gap at both ends: along the
	 * outer arc about the ring's centre (Cx, Cy) and back along the inner one about the hub's (Cx, Hy), each squashed to
	 * Tilt.
	 */
	FStoryFlowWheelShape Section(const double Cx, const double Cy, const double Hy, const double Outer, const double Inner, const FAngles& Angles)
	{
		TArray<FVector2D> Abs = Arc(Cx, Cy, Outer, Angles, false);
		Abs.Append(Arc(Cx, Hy, Inner, Angles, true));
		return Shape(Abs);
	}

	/**
	 * A slot's share of the hub: a slice from the hub's centre (Cx, Hy) out along the inner arc about it over Angles less
	 * half the gap at both ends, the arc its segment ends on
	 */
	FStoryFlowWheelShape HubSlice(const double Cx, const double Hy, const double Inner, const FAngles& Angles)
	{
		TArray<FVector2D> Abs = {FVector2D(Px3(Cx), Px3(Hy))};
		Abs.Append(Arc(Cx, Hy, Inner, Angles, false));
		return Shape(Abs);
	}

	/** The unit direction from point A to point B, or along Side (1 right, -1 left) where they meet */
	FVector2D Direction(const FVector2D& A, const FVector2D& B, const double Side)
	{
		const double Dx = B.X - A.X, Dy = B.Y - A.Y, Len = FMath::Sqrt(Dx * Dx + Dy * Dy);
		return Len == 0 ? FVector2D(Side, 0) : FVector2D(Dx / Len, Dy / Len);
	}

	/**
	 * A leader line on the Side (1 right, -1 left) from S to its bend B and on to its end E. It is the outline of a line
	 * 2 H wide: H along each step's normal N at its ends, mitred at the bend by H (N1 + N2) / (1 + N1 . N2). A leader
	 * never turns back on itself, so that never divides by 0.
	 */
	FStoryFlowWheelShape Leader(const FVector2D& S, const FVector2D& B, const FVector2D& E, const double Side, const double H)
	{
		const FVector2D D1 = Direction(S, B, Side), D2 = Direction(B, E, Side);
		const FVector2D N1(-D1.Y, D1.X), N2(-D2.Y, D2.X);
		const double K = H / (1 + N1.X * N2.X + N1.Y * N2.Y);
		const FVector2D M(K * (N1.X + N2.X), K * (N1.Y + N2.Y));
		TArray<FVector2D> Abs = {
			FVector2D(S.X + H * N1.X, S.Y + H * N1.Y),
			FVector2D(B.X + M.X, B.Y + M.Y),
			FVector2D(E.X + H * N2.X, E.Y + H * N2.Y),
			FVector2D(E.X - H * N2.X, E.Y - H * N2.Y),
			FVector2D(B.X - M.X, B.Y - M.Y),
			FVector2D(S.X - H * N1.X, S.Y - H * N1.Y),
		};
		for (FVector2D& P : Abs)
		{
			P = FVector2D(Px3(P.X), Px3(P.Y));
		}
		return Shape(Abs);
	}
}

TOptional<TArray<FString>> FStoryFlowWheelLayout::Slots(const int32 Count)
{
	using namespace StoryFlowWheelLayoutPrivate;
	if (Count > 6)
	{
		return NullOpt;
	}
	TArray<FString> Taken;
	for (const TCHAR* Side : SideOf(FMath::Min(Count, 3)))
	{
		Taken.Add(FString(TEXT("right-")) + Side);
	}
	for (const TCHAR* Side : SideOf(Count - 3))
	{
		Taken.Add(FString(TEXT("left-")) + Side);
	}
	return Taken;
}

FStoryFlowWheelGeometry FStoryFlowWheelLayout::Compute(const double Width, const double Height, const double Gap)
{
	using namespace StoryFlowWheelLayoutPrivate;
	const double Cx = Width / 2, Cy = Height / 2;
	const double Outer = FMath::Min(FWheel::Outer * Height, FWheel::OuterW * Width), Inner = FWheel::Inner * Outer;
	const double Hy = Cy - FWheel::Rise * Outer;
	FStoryFlowWheelGeometry G;
	const TArray<FString> SixSlots = Slots(6).GetValue();
	for (const FString& Slot : SixSlots)
	{
		const FAngles& Angles = *AnglesOf(Slot);
		FStoryFlowWheelSlot Part{Section(Cx, Cy, Hy, Outer, Inner, Angles)};
		const double Mid = (Angles.From + Angles.To) / 2 * UE_DOUBLE_PI / 180;
		// The label stands upright at its segment's mid-ring height before the tilt.
		const double LabelY = Px3(Cy + (Outer + Inner) / 2 * FMath::Sin(Mid));
		const double Side = Slot.StartsWith(TEXT("right-"), ESearchCase::CaseSensitive) ? 1 : -1;
		// The leader starts on the tilted ring's outer edge at the segment's middle (FLeader::Gap outside it), bends at
		// the label's height beyond the ring's side and ends level.
		const FVector2D Start(Cx + (1 + FWheel::FLeader::Gap) * Outer * FMath::Cos(Mid), Cy + FWheel::Tilt * (1 + FWheel::FLeader::Gap) * Outer * FMath::Sin(Mid));
		const FVector2D Bend(Cx + Side * (1 + FWheel::FLeader::Reach) * Outer, LabelY);
		const FVector2D End(Bend.X + Side * FWheel::FLeader::Tail * Outer, LabelY);
		const double Edge = End.X + Side * Gap;
		Part.Label = Side == 1
			? FStoryFlowWheelLabel{Px3(Edge), LabelY, Px3(FMath::Max(0.0, Width - Edge)), TEXT("left")}
			: FStoryFlowWheelLabel{0, LabelY, Px3(FMath::Max(0.0, Edge)), TEXT("right")};
		Part.Leader = Leader(Start, Bend, End, Side, FWheel::FLeader::Width / 2);
		Part.Edge = Leader(Start, Bend, FVector2D(End.X + Side * FWheel::FEdge::Width, End.Y), Side, FWheel::FLeader::Width / 2 + FWheel::FEdge::Width);
		Part.HubHit = HubSlice(Cx, Hy, Inner, Angles);
		Part.LeaderHit = Leader(Start, Bend, FVector2D(Edge, End.Y), Side, FWheel::FLeader::Hit / 2);
		G.Slots.Add(Slot, MoveTemp(Part));
	}
	for (const FAngles& Stretch : StretchAngles)
	{
		G.Stretches.Add(Stretch.Name, Section(Cx, Cy, Hy, Outer, Inner, Stretch));
	}
	G.Cx = Px3(Cx);
	G.Cy = Px3(Cy);
	G.Hy = Px3(Hy);
	G.Outer = Px3(Outer);
	G.Inner = Px3(Inner);
	return G;
}

double FStoryFlowWheelLayout::SlotAngle(const FString& Slot)
{
	using namespace StoryFlowWheelLayoutPrivate;
	const FAngles* Angles = AnglesOf(Slot);
	if (!ensureMsgf(Angles, TEXT("The dialogue wheel has no slot named %s"), *Slot))
	{
		return 0;
	}
	return (Angles->From + Angles->To) / 2;
}

double FStoryFlowWheelLayout::PointerTurn(const double From, const double To)
{
	return From + FMath::Fmod(FMath::Fmod(To - From, 360.0) + 540, 360.0) - 180;
}

FColor FStoryFlowWheelLayout::LeaderColor(const FColor Fill)
{
	return FColor(Fill.R, Fill.G, Fill.B, 255);
}

TPair<FColor, FColor> FStoryFlowWheelLayout::HubFill(const FColor Fill)
{
	const FColor Hub = FColor::FromHex(FWheel::FHub::Color);
	return TPair<FColor, FColor>(
		FColor(Hub.R, Hub.G, Hub.B, static_cast<uint8>(FMath::RoundToInt(FWheel::FHub::Far * 255))),
		FColor(Fill.R, Fill.G, Fill.B, static_cast<uint8>(FMath::RoundToInt(FWheel::FHub::Near * 255))));
}

FStoryFlowWheelRect FStoryFlowWheelLayout::BackRect(const FStoryFlowWheelGeometry& G)
{
	using namespace StoryFlowWheelLayoutPrivate;
	const double W = FWheel::FEdge::Width, R = G.Outer;
	return {Px3(G.Cx - R - W), Px3(G.Cy - FWheel::Tilt * R - W), Px3(2 * (R + W)), Px3(2 * (FWheel::Tilt * R + W))};
}

FStoryFlowWheelRimLine FStoryFlowWheelLayout::BackLine(const FStoryFlowWheelGeometry& G)
{
	const FStoryFlowWheelRect Box = BackRect(G);
	const FVector2D Outer(Box.W / 2, Box.H / 2);
	return {FVector2D(Box.X + Box.W / 2, Box.Y + Box.H / 2), Outer, Outer - FVector2D(FWheel::FEdge::Width, FWheel::FEdge::Width)};
}

FColor FStoryFlowWheelLayout::BackColor()
{
	return FColor(0, 0, 0, static_cast<uint8>(FMath::RoundToInt(FWheel::FBack::Alpha * 255)));
}

FColor FStoryFlowWheelLayout::EdgeColor()
{
	return FColor(0, 0, 0, static_cast<uint8>(FMath::RoundToInt(FWheel::FEdge::Alpha * 255)));
}

FStoryFlowWheelRect FStoryFlowWheelLayout::HubRect(const FStoryFlowWheelGeometry& G)
{
	using namespace StoryFlowWheelLayoutPrivate;
	const double R = G.Inner;
	return {Px3(G.Cx - R), Px3(G.Hy - FWheel::Tilt * R), Px3(2 * R), Px3(2 * FWheel::Tilt * R)};
}

FStoryFlowWheelRect FStoryFlowWheelLayout::RimRect(const FStoryFlowWheelGeometry& G, const bool bOuter)
{
	using namespace StoryFlowWheelLayoutPrivate;
	const double R = bOuter ? G.Outer : G.Inner, Y = bOuter ? G.Cy : G.Hy;
	return {Px3(G.Cx - R), Px3(Y - FWheel::Tilt * R), Px3(2 * R), Px3(2 * FWheel::Tilt * R)};
}

FStoryFlowWheelRect FStoryFlowWheelLayout::PointerBox(const FStoryFlowWheelGeometry& G)
{
	using namespace StoryFlowWheelLayoutPrivate;
	const double R = G.Outer, H = FWheelPointer::Box * R;
	return {Px3(G.Cx - H), Px3(G.Hy - H), Px3(2 * H), Px3(2 * H)};
}

TArray<FVector2D> FStoryFlowWheelLayout::PointerPoints(const FStoryFlowWheelGeometry& G)
{
	using namespace StoryFlowWheelLayoutPrivate;
	const double R = G.Outer, H = FWheelPointer::Box * R;
	TArray<FVector2D> Outline;
	for (const auto& P : FWheelPointer::Points)
	{
		Outline.Add(FVector2D(Px3(H + P[0] * R), Px3(H + P[1] * R)));
	}
	return Outline;
}

double FStoryFlowWheelLayout::PointerOut(const FStoryFlowWheelGeometry& G)
{
	using namespace StoryFlowWheelLayoutPrivate;
	// The runtime's translateX: a percent of the arrow's box
	return Px3(FWheelPointer::Out / (2 * FWheelPointer::Box) * 100) / 100 * PointerBox(G).W;
}

FStoryFlowWheelRect FStoryFlowWheelLayout::PointerCircleRect(const FStoryFlowWheelGeometry& G)
{
	using namespace StoryFlowWheelLayoutPrivate;
	const double C = FWheelPointer::Circle * G.Outer;
	return {Px3(G.Cx - C), Px3(G.Hy - FWheel::Tilt * C), Px3(2 * C), Px3(2 * FWheel::Tilt * C)};
}

FStoryFlowWheelShade FStoryFlowWheelLayout::Shade(const FStoryFlowWheelGeometry& G, const FStoryFlowWheelRect& ShapeBox)
{
	using namespace StoryFlowWheelLayoutPrivate;
	const double D = FWheel::FShade::DarkTo * G.Inner;
	const double X = Px3(G.Cx - ShapeBox.X), By = ShapeBox.Y;
	FStoryFlowWheelShade Result;
	Result.Dark.Radii = FVector2D(Px3(D), Px3(FWheel::Tilt * D));
	Result.Dark.At = FVector2D(X, Px3(G.Hy - By));
	Result.Dark.Stops = {{Px3(100 / FWheel::FShade::DarkTo) / 100, Px3(FWheel::FShade::Dark)}, {1, 0}};
	Result.Light.Radii = FVector2D(Px3(G.Outer), Px3(FWheel::Tilt * G.Outer));
	Result.Light.At = FVector2D(X, Px3(G.Cy - By));
	Result.Light.Stops = {{Px3(FWheel::FShade::LightFrom * 100) / 100, 0}, {1, Px3(FWheel::FShade::Light)}};
	return Result;
}

TArray<FVector2D> FStoryFlowWheelLayout::Placed(const FStoryFlowWheelShape& Shape)
{
	TArray<FVector2D> Outline;
	Outline.Reserve(Shape.Points.Num());
	for (const FVector2D& Point : Shape.Points)
	{
		Outline.Add(FVector2D(Shape.Box.X + Point.X, Shape.Box.Y + Point.Y));
	}
	return Outline;
}

FStoryFlowWheelRect FStoryFlowWheelLayout::LabelRect(const FStoryFlowWheelLabel& Label, const double Height)
{
	return {Label.X, Label.Y - Height / 2, Label.Width, Height};
}

FStoryFlowWheelRimLine FStoryFlowWheelLayout::RimLine(const FStoryFlowWheelGeometry& G, const bool bOuter)
{
	const FStoryFlowWheelRect Box = RimRect(G, bOuter);
	const FVector2D Outer(Box.W / 2, Box.H / 2);
	return {FVector2D(Box.X + Box.W / 2, Box.Y + Box.H / 2), Outer, Outer - FVector2D(FWheel::Rim, FWheel::Rim)};
}

FStoryFlowWheelPose FStoryFlowWheelLayout::PointerArrow(const FStoryFlowWheelGeometry& G, const bool bActive)
{
	return bActive ? FStoryFlowWheelPose{PointerOut(G), 1, 1} : FStoryFlowWheelPose{0, FWheelPointer::InScale, 0};
}

FStoryFlowWheelPose FStoryFlowWheelLayout::PointerCircle(const bool bActive)
{
	return bActive ? FStoryFlowWheelPose{0, FWheelPointer::InScale, 0} : FStoryFlowWheelPose{0, 1, FWheelPointer::RestOpacity};
}

FVector2D FStoryFlowWheelLayout::PointerChain(const FStoryFlowWheelGeometry& G, const FVector2D& Point, const double Angle, const double Distance,
	const double Scale)
{
	const FStoryFlowWheelRect Box = PointerBox(G);
	const double X = (Point.X - Box.W / 2) * Scale + Distance;
	const double Y = (Point.Y - Box.H / 2) * Scale;
	const double Rad = FMath::DegreesToRadians(Angle);
	const double Cos = FMath::Cos(Rad), Sin = FMath::Sin(Rad);
	return FVector2D(Box.X + Box.W / 2 + X * Cos - Y * Sin, Box.Y + Box.H / 2 + FWheel::Tilt * (X * Sin + Y * Cos));
}
