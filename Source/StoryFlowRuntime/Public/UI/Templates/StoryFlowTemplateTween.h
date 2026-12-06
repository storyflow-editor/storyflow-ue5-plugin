// Copyright 2026 StoryFlow. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/** The curves a dialogue template's fades follow */
enum class EStoryFlowTemplateEase : uint8
{
	/** Time itself */
	Linear,
	/** 1 - (1 - t)^2, the editor's Line In */
	QuadOut,
	/** CSS's ease-out, cubic-bezier(0, 0, 0.58, 1), as browsers solve it */
	CssEaseOut
};

/** T eased by Ease, T clamped to [0, 1] first */
STORYFLOWRUNTIME_API float StoryFlowTemplateEase(EStoryFlowTemplateEase Ease, float T);
