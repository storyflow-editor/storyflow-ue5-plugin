// Copyright 2026 StoryFlow. All Rights Reserved.

#include "UI/Templates/StoryFlowTemplateTween.h"

namespace StoryFlowTemplateTweenPrivate
{
	// CSS's ease-out is the cubic Bezier through (0, 0), (0, 0), (0.58, 1) and (1, 1). Each of its coordinates is a cubic
	// in the curve's own parameter S, written in the power basis as WebKit's UnitBezier writes it.
	constexpr double X1 = 0.0, Y1 = 0.0, X2 = 0.58, Y2 = 1.0;
	constexpr double Cx = 3.0 * X1, Bx = 3.0 * (X2 - X1) - Cx, Ax = 1.0 - Cx - Bx;
	constexpr double Cy = 3.0 * Y1, By = 3.0 * (Y2 - Y1) - Cy, Ay = 1.0 - Cy - By;
	constexpr double Epsilon = 1e-9;

	double CurveX(const double S) { return ((Ax * S + Bx) * S + Cx) * S; }
	double CurveY(const double S) { return ((Ay * S + By) * S + Cy) * S; }
	double CurveSlopeX(const double S) { return (3.0 * Ax * S + 2.0 * Bx) * S + Cx; }

	/** The parameter in [0, 1] where the curve's x is X: Newton's steps from X, else halving [0, 1] until it is found */
	double SolveForX(const double X)
	{
		double S = X;
		for (int32 Step = 0; Step < 8; ++Step)
		{
			const double Error = CurveX(S) - X;
			if (FMath::Abs(Error) < Epsilon) return S;
			const double Slope = CurveSlopeX(S);
			if (FMath::Abs(Slope) < 1e-6) break;
			S -= Error / Slope;
			// The curve's x meets X again below 0, so a step out of [0, 1] gives way to halving
			if (S < 0.0 || S > 1.0) break;
		}
		double Low = 0.0;
		double High = 1.0;
		S = X;
		for (int32 Step = 0; Step < 64; ++Step)
		{
			const double Error = CurveX(S) - X;
			if (FMath::Abs(Error) < Epsilon) break;
			if (Error < 0.0) Low = S;
			else High = S;
			S = (Low + High) * 0.5;
		}
		return S;
	}
}

float StoryFlowTemplateEase(const EStoryFlowTemplateEase Ease, const float T)
{
	using namespace StoryFlowTemplateTweenPrivate;
	const double Time = FMath::Clamp(double(T), 0.0, 1.0);
	switch (Ease)
	{
	case EStoryFlowTemplateEase::QuadOut:
		return float(1.0 - (1.0 - Time) * (1.0 - Time));
	case EStoryFlowTemplateEase::CssEaseOut:
		return float(CurveY(SolveForX(Time)));
	default:
		return float(Time);
	}
}
