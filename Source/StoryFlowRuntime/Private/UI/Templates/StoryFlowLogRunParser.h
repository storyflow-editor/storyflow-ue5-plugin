// Copyright 2026 StoryFlow. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Framework/Text/IRichTextMarkupParser.h"
#include "Framework/Text/ITextDecorator.h"

/** One run of a log entry: Text in the style named Style. A Gap run holds no text. */
struct FStoryFlowLogRun
{
	FString Style;
	FString Text;

	bool operator==(const FStoryFlowLogRun& Other) const { return Style == Other.Style && Text == Other.Text; }
};

/**
 * Gives a rich text block the runs set in code and never reads tags from its text: Process lays the runs out line by
 * line, splitting them at "\n", whatever text it is given.
 */
class FStoryFlowLogRunParser : public IRichTextMarkupParser
{
public:
	static const FString GapStyle;

	/** The runs shown, in order */
	TArray<FStoryFlowLogRun> Runs;

	virtual void Process(TArray<FTextLineParseResults>& Results, const FString& Input, FString& Output) override;
};

/** Draws a Gap run as Width du of empty space on the line, with no break opportunity of its own */
class FStoryFlowLogGapDecorator : public ITextDecorator
{
public:
	/** The gap's width, in du */
	float Width = 0.f;

	virtual bool Supports(const FTextRunParseResults& RunParseResult, const FString& Text) const override;
	virtual TSharedRef<ISlateRun> Create(const TSharedRef<FTextLayout>& TextLayout, const FTextRunParseResults& RunParseResult, const FString& OriginalText,
		const TSharedRef<FString>& InOutModelText, const ISlateStyle* Style) override;
};
