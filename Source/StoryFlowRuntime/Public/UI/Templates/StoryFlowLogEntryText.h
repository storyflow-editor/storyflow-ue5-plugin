// Copyright 2026 StoryFlow. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/Widget.h"
#include "Styling/SlateTypes.h"
#include "StoryFlowLogEntryText.generated.h"

class FSlateStyleSet;
class FStoryFlowLogGapDecorator;
class FStoryFlowLogRunParser;
class SRichTextBlock;
struct FStoryFlowDialogueLogEntry;

/**
 * One entry of a dialogue log, or one numbered option, as rich text whose runs are set in code: a line shows its
 * speaker's name upper-cased in NameStyle, NameGap du of space, then its text in TextStyle with each text block on a
 * line of its own; narration shows its text alone; a reply shows its text in ReplyStyle. SetNumbered shows "N. " in
 * NumberStyle, then the text in TextStyle.
 *
 * The text is shown exactly as written, line breaks kept: the runs are never read from tags in the text, so story text
 * that looks like markup stays as it is. Long lines wrap inside the widget's width.
 */
UCLASS()
class STORYFLOWRUNTIME_API UStoryFlowLogEntryText : public UWidget
{
	GENERATED_BODY()

public:
	UStoryFlowLogEntryText(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	/** A line's speaker name */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "StoryFlow|Template")
	FTextBlockStyle NameStyle;

	/** A line's text and blocks, and a numbered option's text */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "StoryFlow|Template")
	FTextBlockStyle TextStyle;

	/** A reply's text */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "StoryFlow|Template")
	FTextBlockStyle ReplyStyle;

	/** A numbered option's number */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "StoryFlow|Template")
	FTextBlockStyle NumberStyle;

	/** The space between a speaker's name and the text, in du */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "StoryFlow|Template")
	float NameGap = 11.33f;

	/** Shows Entry: a line with its speaker and blocks, narration or a reply */
	void SetEntry(const FStoryFlowDialogueLogEntry& Entry);

	/** Shows option Text as number Number: "N. " then the text */
	void SetNumbered(int32 Number, const FString& Text);

	/** Copies the styles and the gap of Model */
	void CopyLook(const UStoryFlowLogEntryText& Model);

	/** The text shown, the runs joined: the gap adds nothing and line breaks are "\n" */
	FString GetShownText() const;

	/** The style of each run shown, in order: Name, Gap, Text, Reply or Number */
	TArray<FString> GetRunStyles() const;

	virtual void SynchronizeProperties() override;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	TSharedPtr<SRichTextBlock> MyRichText;
	TSharedPtr<FStoryFlowLogRunParser> Parser;
	TSharedPtr<FStoryFlowLogGapDecorator> Gap;
	TSharedPtr<FSlateStyleSet> Styles;

	/** Puts the styles where the runs find them */
	void UpdateStyles();
	/** Lays the runs out again when they changed */
	void ShowRuns(bool bChanged);
};
