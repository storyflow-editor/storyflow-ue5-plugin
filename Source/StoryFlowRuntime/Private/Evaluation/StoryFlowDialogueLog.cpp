// Copyright 2026 StoryFlow. All Rights Reserved.

#include "Evaluation/StoryFlowDialogueLog.h"

namespace StoryFlowDialogueLogContent
{
	/** What a line shows: its speaker, text and blocks, compared case-sensitively as StoryFlow Editor compares them */
	bool ShowsTheSame(const FStoryFlowDialogueLogEntry& Entry, const FString& Speaker, const FString& Text, const TArray<FString>& Blocks)
	{
		if (!Entry.Speaker.Equals(Speaker, ESearchCase::CaseSensitive) || !Entry.Text.Equals(Text, ESearchCase::CaseSensitive) || Entry.TextBlocks.Num() != Blocks.Num())
		{
			return false;
		}
		for (int32 Index = 0; Index < Blocks.Num(); ++Index)
		{
			if (!Entry.TextBlocks[Index].Equals(Blocks[Index], ESearchCase::CaseSensitive))
			{
				return false;
			}
		}
		return true;
	}
}

FStoryFlowDialogueLog::FStoryFlowDialogueLog(const int32 Limit)
	: MaxEntries(Limit > 0 ? Limit : 200)
{
}

void FStoryFlowDialogueLog::Enter()
{
	Live.Reset();
	bArmed = true;
}

bool FStoryFlowDialogueLog::Present(const FString& NodeId, const FString& Speaker, const FString& Text, const TArray<FString>& Blocks)
{
	if (bArmed)
	{
		bArmed = false;
		if (Text.IsEmpty() && Blocks.Num() == 0)
		{
			return false;
		}
		FStoryFlowDialogueLogEntry Entry;
		Entry.Sequence = ++LastSequence;
		Entry.Kind = EStoryFlowDialogueLogEntryKind::Line;
		Entry.NodeId = NodeId;
		Entry.Speaker = Speaker;
		Entry.Text = Text;
		Entry.TextBlocks = Blocks;
		Live = Entry.Sequence;
		Add(MoveTemp(Entry));
		return true;
	}

	// An entry follows only its own line
	FStoryFlowDialogueLogEntry* Entry = Find(Live);
	if (!Entry || !Entry->NodeId.Equals(NodeId, ESearchCase::CaseSensitive) || StoryFlowDialogueLogContent::ShowsTheSame(*Entry, Speaker, Text, Blocks))
	{
		return false;
	}
	Entry->Speaker = Speaker;
	Entry->Text = Text;
	Entry->TextBlocks = Blocks;
	return true;
}

void FStoryFlowDialogueLog::Leave()
{
	Live.Reset();
	bArmed = false;
}

bool FStoryFlowDialogueLog::Reply(const FString& Text)
{
	if (Text.IsEmpty())
	{
		return false;
	}
	FStoryFlowDialogueLogEntry Entry;
	Entry.Sequence = ++LastSequence;
	Entry.Kind = EStoryFlowDialogueLogEntryKind::Reply;
	Entry.Text = Text;
	Add(MoveTemp(Entry));
	return true;
}

bool FStoryFlowDialogueLog::Clear()
{
	const bool bHad = LoggedEntries.Num() > 0;
	LoggedEntries.Reset();
	LastSequence = 0;
	Live.Reset();
	bArmed = false;
	return bHad;
}

FStoryFlowDialogueLogMark FStoryFlowDialogueLog::Mark() const
{
	FStoryFlowDialogueLogMark Result;
	Result.Sequence = LastSequence;
	Result.Live = Live;
	return Result;
}

bool FStoryFlowDialogueLog::Restore(const FStoryFlowDialogueLogMark& Target)
{
	const int32 Before = LoggedEntries.Num();
	LoggedEntries.RemoveAll([&Target](const FStoryFlowDialogueLogEntry& Entry) { return Entry.Sequence > Target.Sequence; });
	Live = Find(Target.Live) ? Target.Live : TOptional<int32>();
	// A restored line whose entry the limit dropped enters anew; one that showed nothing had none to lose
	bArmed = !Live.IsSet() && Target.Live.IsSet();
	return LoggedEntries.Num() < Before;
}

bool FStoryFlowDialogueLog::FollowsLine() const
{
	return Live.IsSet();
}

void FStoryFlowDialogueLog::Add(FStoryFlowDialogueLogEntry&& Entry)
{
	LoggedEntries.Add(MoveTemp(Entry));
	if (LoggedEntries.Num() > MaxEntries)
	{
		LoggedEntries.RemoveAt(0);
	}
}

FStoryFlowDialogueLogEntry* FStoryFlowDialogueLog::Find(const TOptional<int32>& Sequence)
{
	if (!Sequence.IsSet())
	{
		return nullptr;
	}
	for (int32 Index = LoggedEntries.Num() - 1; Index >= 0; --Index)
	{
		if (LoggedEntries[Index].Sequence == Sequence.GetValue())
		{
			return &LoggedEntries[Index];
		}
	}
	return nullptr;
}
