// Copyright 2026 StoryFlow. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "StoryFlowDialogueLogTypes.generated.h"

/** What a dialogue log entry records: a line as it was shown, or the option chosen on one */
UENUM(BlueprintType)
enum class EStoryFlowDialogueLogEntryKind : uint8
{
	Line,
	Reply
};

/**
 * One entry of the dialogue log, as StoryFlow Editor's Play keeps it. A line has its node, its speaker (none for
 * narration), its text and its text blocks as they were shown; a reply has only the chosen option's text.
 */
USTRUCT(BlueprintType)
struct STORYFLOWRUNTIME_API FStoryFlowDialogueLogEntry
{
	GENERATED_BODY()

	/**
	 * From 1 at the start, higher than every entry before it. A Back never takes a sequence back, so a line shown again
	 * gets a new one.
	 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	int32 Sequence = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	EStoryFlowDialogueLogEntryKind Kind = EStoryFlowDialogueLogEntryKind::Line;

	/** The line's dialogue node, empty on a reply */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString NodeId;

	/** The speaker's name as shown, empty for narration and on a reply */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Speaker;

	/** The line's text or the chosen option's text, as shown */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Text;

	/** The text blocks the line showed, in order, empty on a reply */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	TArray<FString> TextBlocks;
};
