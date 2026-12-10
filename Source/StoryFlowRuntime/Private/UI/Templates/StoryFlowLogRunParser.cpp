// Copyright 2026 StoryFlow. All Rights Reserved.

#include "StoryFlowLogRunParser.h"
#include "Framework/Text/SlateWidgetRun.h"
#include "Widgets/Layout/SSpacer.h"

const FString FStoryFlowLogRunParser::GapStyle = TEXT("Gap");

void FStoryFlowLogRunParser::Process(TArray<FTextLineParseResults>& Results, const FString& Input, FString& Output)
{
	// The input is ignored: the runs set in code are the whole truth, so no tag in the text is ever read
	Results.Reset();
	Output.Reset();
	FTextLineParseResults Line(FTextRange(0, 0));
	FString Style = Runs.Num() > 0 ? Runs[0].Style : FString();

	const auto AddRun = [&Line, &Output](const FString& Name, const int32 Begin)
	{
		const FTextRange Range(Begin, Output.Len());
		Line.Runs.Emplace(Name, Range, Range);
	};
	const auto EndLine = [&Results, &Line, &Output, &Style, &AddRun]()
	{
		// A line with no text keeps the height of the style it would have shown
		if (Line.Runs.Num() == 0) AddRun(Style, Output.Len());
		Line.Range.EndIndex = Output.Len();
		Results.Add(MoveTemp(Line));
		Output.AppendChar(TEXT('\n'));
		Line = FTextLineParseResults(FTextRange(Output.Len(), Output.Len()));
	};

	for (const FStoryFlowLogRun& Run : Runs)
	{
		if (Run.Style == GapStyle)
		{
			AddRun(Run.Style, Output.Len());
			continue;
		}
		Style = Run.Style;
		int32 From = 0;
		for (int32 Index = 0; Index <= Run.Text.Len(); ++Index)
		{
			if (Index < Run.Text.Len() && Run.Text[Index] != TEXT('\n')) continue;
			if (Index > From)
			{
				const int32 Begin = Output.Len();
				Output.AppendChars(*Run.Text + From, Index - From);
				AddRun(Run.Style, Begin);
			}
			if (Index < Run.Text.Len()) EndLine();
			From = Index + 1;
		}
	}
	EndLine();
	// The last line ends the text, with no break after it
	Output.LeftChopInline(1);
}

bool FStoryFlowLogGapDecorator::Supports(const FTextRunParseResults& RunParseResult, const FString& Text) const
{
	return RunParseResult.Name == FStoryFlowLogRunParser::GapStyle;
}

TSharedRef<ISlateRun> FStoryFlowLogGapDecorator::Create(const TSharedRef<FTextLayout>& TextLayout, const FTextRunParseResults& RunParseResult,
	const FString& OriginalText, const TSharedRef<FString>& InOutModelText, const ISlateStyle* Style)
{
	// One word joiner stands for the gap in the model, so the line never breaks between the name and the text
	FTextRange ModelRange;
	ModelRange.BeginIndex = InOutModelText->Len();
	InOutModelText->AppendChar(TCHAR(0x2060));
	ModelRange.EndIndex = InOutModelText->Len();
	const FSlateWidgetRun::FWidgetRunInfo Info(SNew(SSpacer).Size(FVector2D(Width, 0.0)), 0, FVector2D(Width, 0.0));
	return FSlateWidgetRun::Create(TextLayout, FRunInfo(RunParseResult.Name), InOutModelText, Info, ModelRange);
}
