// Copyright 2026 StoryFlow. All Rights Reserved.

#include "Data/StoryFlowScriptAsset.h"
#include "Data/StoryFlowHandles.h"

namespace
{
	void PackNodeDataArrays(TMap<FString, FStoryFlowNode>& Nodes)
	{
		for (auto& NodePair : Nodes)
		{
			NodePair.Value.Data.Value.PackArrayForSerialization();
			NodePair.Value.Data.Value1.PackArrayForSerialization();
			NodePair.Value.Data.Value2.PackArrayForSerialization();
		}
	}

	void UnpackNodeDataArrays(TMap<FString, FStoryFlowNode>& Nodes)
	{
		for (auto& NodePair : Nodes)
		{
			NodePair.Value.Data.Value.UnpackArrayFromSerialization();
			NodePair.Value.Data.Value1.UnpackArrayFromSerialization();
			NodePair.Value.Data.Value2.UnpackArrayFromSerialization();
		}
	}
}

void UStoryFlowScriptAsset::PostLoad()
{
	Super::PostLoad();
	BuildConnectionIndices();

	// Restore array data from serialized blob (ArrayValue is non-UPROPERTY)
	UnpackVariablesFromSerialization(Variables);
	UnpackNodeDataArrays(Nodes);
}

void UStoryFlowScriptAsset::PreSave(FObjectPreSaveContext SaveContext)
{
	Super::PreSave(SaveContext);

	// Persist array data into serialized blob before saving
	PackVariablesForSerialization(Variables);
	PackNodeDataArrays(Nodes);
}

void UStoryFlowScriptAsset::BuildConnectionIndices()
{
	SourceHandleIndex.Empty(Connections.Num());
	SourceNodeIndex.Empty();
	TargetNodeIndex.Empty();

	for (int32 i = 0; i < Connections.Num(); ++i)
	{
		const FStoryFlowConnection& Conn = Connections[i];

		// SourceHandle -> first index only (handles are unique)
		if (!SourceHandleIndex.Contains(Conn.SourceHandle))
		{
			SourceHandleIndex.Add(Conn.SourceHandle, i);
		}

		// Source node -> all indices
		SourceNodeIndex.FindOrAdd(Conn.Source).Add(i);

		// Target node -> all indices
		TargetNodeIndex.FindOrAdd(Conn.Target).Add(i);
	}
}

FStoryFlowNode UStoryFlowScriptAsset::GetNode(const FString& NodeId) const
{
	if (const FStoryFlowNode* Node = Nodes.Find(NodeId))
	{
		return *Node;
	}
	return FStoryFlowNode();
}

bool UStoryFlowScriptAsset::HasNode(const FString& NodeId) const
{
	return Nodes.Contains(NodeId);
}

FString UStoryFlowScriptAsset::GetString(const FString& Key, const FString& LanguageCode) const
{
	// Lookup with language prefix
	const FString FullKey = FString::Printf(TEXT("%s.%s"), *LanguageCode, *Key);
	if (const FString* Value = Strings.Find(FullKey))
	{
		return *Value;
	}

	// Fallback to key without language prefix (for backwards compatibility)
	if (const FString* Value = Strings.Find(Key))
	{
		return *Value;
	}

	// Return key itself as fallback
	return Key;
}

FStoryFlowVariable UStoryFlowScriptAsset::GetVariable(const FString& VariableName) const
{
	for (const auto& Pair : Variables)
	{
		if (Pair.Value.Name == VariableName)
		{
			return Pair.Value;
		}
	}
	return FStoryFlowVariable();
}

const FStoryFlowConnection* UStoryFlowScriptAsset::FindEdgeBySourceHandle(const FString& SourceHandle) const
{
	if (const int32* IndexPtr = SourceHandleIndex.Find(SourceHandle))
	{
		return &Connections[*IndexPtr];
	}
	return nullptr;
}

const FStoryFlowConnection* UStoryFlowScriptAsset::FindEdgeBySource(const FString& SourceNodeId) const
{
	if (const TArray<int32>* Indices = SourceNodeIndex.Find(SourceNodeId))
	{
		if (Indices->Num() > 0)
		{
			return &Connections[(*Indices)[0]];
		}
	}
	return nullptr;
}

const FStoryFlowConnection* UStoryFlowScriptAsset::FindInputEdge(const FString& NodeId, const FString& HandleSuffix) const
{
	const FString Pattern = StoryFlowHandles::Target(NodeId, HandleSuffix);

	if (const TArray<int32>* Indices = TargetNodeIndex.Find(NodeId))
	{
		// Try exact match first. Handles match case-sensitively, as in the editor: FString's ==
		// and StartsWith ignore case unless told otherwise.
		for (int32 Idx : *Indices)
		{
			const FStoryFlowConnection& Conn = Connections[Idx];
			if (Conn.TargetHandle.Equals(Pattern, ESearchCase::CaseSensitive))
			{
				return &Conn;
			}
		}

		// Fallback: prefix match for handles with trailing option ID.
		// The editor appends a numbered suffix to handles (e.g., "string-2", "string-array-1")
		// while the runtime constants omit it (e.g., "string", "string-array").
		// A scalar suffix ("string") must not swallow its array sibling
		// ("string-array-1") on nodes carrying both inputs (e.g. arrayContains,
		// getArrayElement) — the HTML runtime is immune because it queries with
		// fully numbered handles.
		const FString Prefix = Pattern + TEXT("-");
		const FString ArrayPrefix = Prefix + TEXT("array-");
		for (int32 Idx : *Indices)
		{
			const FStoryFlowConnection& Conn = Connections[Idx];
			if (Conn.TargetHandle.StartsWith(Prefix, ESearchCase::CaseSensitive) && !Conn.TargetHandle.StartsWith(ArrayPrefix, ESearchCase::CaseSensitive))
			{
				return &Conn;
			}
		}
	}
	return nullptr;
}

TArray<const FStoryFlowConnection*> UStoryFlowScriptAsset::GetEdgesFromSource(const FString& SourceNodeId) const
{
	TArray<const FStoryFlowConnection*> Result;

	if (const TArray<int32>* Indices = SourceNodeIndex.Find(SourceNodeId))
	{
		Result.Reserve(Indices->Num());
		for (int32 Idx : *Indices)
		{
			Result.Add(&Connections[Idx]);
		}
	}

	return Result;
}

const FStoryFlowConnection* UStoryFlowScriptAsset::FindEdgeByTarget(const FString& TargetNodeId) const
{
	if (const TArray<int32>* Indices = TargetNodeIndex.Find(TargetNodeId))
	{
		if (Indices->Num() > 0)
		{
			return &Connections[(*Indices)[0]];
		}
	}
	return nullptr;
}

TArray<const FStoryFlowConnection*> UStoryFlowScriptAsset::GetEdgesByTarget(const FString& TargetNodeId) const
{
	TArray<const FStoryFlowConnection*> Result;

	if (const TArray<int32>* Indices = TargetNodeIndex.Find(TargetNodeId))
	{
		Result.Reserve(Indices->Num());
		for (int32 Idx : *Indices)
		{
			Result.Add(&Connections[Idx]);
		}
	}

	return Result;
}
