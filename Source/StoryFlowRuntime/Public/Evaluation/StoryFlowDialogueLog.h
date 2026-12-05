// Copyright 2026 StoryFlow. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Data/StoryFlowDialogueLogTypes.h"

/** Where a dialogue log stood: the last sequence it gave out, and the entry following the line on screen if one did */
struct FStoryFlowDialogueLogMark
{
	int32 Sequence = 0;
	TOptional<int32> Live;
};

/**
 * The dialogue log, ported from StoryFlow Editor's runtime-dialogue-log.js without its save and load: the lines shown
 * and the options chosen, oldest first, keeping the newest up to its limit. The entry of the line on screen follows
 * that line while it stays there and freezes once the story leaves it. Each bool says whether the entries changed.
 */
class STORYFLOWRUNTIME_API FStoryFlowDialogueLog
{
public:
	explicit FStoryFlowDialogueLog(int32 Limit = 200);

	/** The next line presented gets an entry of its own; the entry following the line before it freezes. */
	void Enter();

	/** Presents the line on screen: a line just entered is added unless it shows nothing, else its entry follows it. */
	bool Present(const FString& NodeId, const FString& Speaker, const FString& Text, const TArray<FString>& Blocks);

	/** The story leaves the line on screen: its entry keeps what it showed. */
	void Leave();

	/** Adds the chosen option's text, unless it is empty. */
	bool Reply(const FString& Text);

	/** Drops every entry and starts the sequence again. */
	bool Clear();

	FStoryFlowDialogueLogMark Mark() const;

	/**
	 * Goes back to a mark: drops the entries added since and follows the mark's line again, without taking a sequence
	 * back. When the limit dropped that line's entry, the line is entered anew.
	 */
	bool Restore(const FStoryFlowDialogueLogMark& Target);

	/** True while an entry follows the line on screen. */
	bool FollowsLine() const;

	const TArray<FStoryFlowDialogueLogEntry>& Entries() const { return LoggedEntries; }

private:
	void Add(FStoryFlowDialogueLogEntry&& Entry);
	FStoryFlowDialogueLogEntry* Find(const TOptional<int32>& Sequence);

	int32 MaxEntries;
	TArray<FStoryFlowDialogueLogEntry> LoggedEntries;
	/** The newest sequence given out */
	int32 LastSequence = 0;
	/** The sequence of the entry following the line on screen */
	TOptional<int32> Live;
	/** The next Present enters a line */
	bool bArmed = false;
};
