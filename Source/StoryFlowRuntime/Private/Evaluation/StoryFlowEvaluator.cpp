// Copyright 2026 StoryFlow. All Rights Reserved.

#include "Evaluation/StoryFlowEvaluator.h"
#include "StoryFlowRuntime.h"
#include "Evaluation/StoryFlowExecutionContext.h"
#include "Data/StoryFlowScriptAsset.h"
#include "Data/StoryFlowHandles.h"
#include "Data/StoryFlowDataAssetStore.h"

#define SF_EVAL_TRACE(Format, ...) \
	do { if (Context && Context->bTraceEnabled) { UE_LOG(LogStoryFlow, Log, TEXT("[SF-TRACE] " Format), ##__VA_ARGS__); } } while(0)

static EStoryFlowVariableType ArrayModifyElementType(EStoryFlowNodeType Type)
{
	switch (Type)
	{
	case EStoryFlowNodeType::AddToBoolArray:
	case EStoryFlowNodeType::RemoveFromBoolArray:
	case EStoryFlowNodeType::ClearBoolArray:
		return EStoryFlowVariableType::Boolean;
	case EStoryFlowNodeType::AddToIntArray:
	case EStoryFlowNodeType::RemoveFromIntArray:
	case EStoryFlowNodeType::ClearIntArray:
		return EStoryFlowVariableType::Integer;
	case EStoryFlowNodeType::AddToFloatArray:
	case EStoryFlowNodeType::RemoveFromFloatArray:
	case EStoryFlowNodeType::ClearFloatArray:
		return EStoryFlowVariableType::Float;
	case EStoryFlowNodeType::AddToStringArray:
	case EStoryFlowNodeType::RemoveFromStringArray:
	case EStoryFlowNodeType::ClearStringArray:
		return EStoryFlowVariableType::String;
	case EStoryFlowNodeType::AddToImageArray:
	case EStoryFlowNodeType::RemoveFromImageArray:
	case EStoryFlowNodeType::ClearImageArray:
		return EStoryFlowVariableType::Image;
	case EStoryFlowNodeType::AddToDataAssetArray:
	case EStoryFlowNodeType::RemoveFromDataAssetArray:
	case EStoryFlowNodeType::ClearDataAssetArray:
		return EStoryFlowVariableType::DataAsset;
	case EStoryFlowNodeType::AddToCharacterArray:
	case EStoryFlowNodeType::RemoveFromCharacterArray:
	case EStoryFlowNodeType::ClearCharacterArray:
		return EStoryFlowVariableType::Character;
	case EStoryFlowNodeType::AddToAudioArray:
	case EStoryFlowNodeType::RemoveFromAudioArray:
	case EStoryFlowNodeType::ClearAudioArray:
		return EStoryFlowVariableType::Audio;
	default:
		return EStoryFlowVariableType::None;
	}
}

// Set*Array nodes expose the variable they set on their array output port,
// exactly like their Get*Array twin (HTML pairs 'getBoolArray'/'setBoolArray', etc.)
static EStoryFlowNodeType SetArrayTwinOf(EStoryFlowNodeType GetArrayType)
{
	switch (GetArrayType)
	{
	case EStoryFlowNodeType::GetBoolArray:      return EStoryFlowNodeType::SetBoolArray;
	case EStoryFlowNodeType::GetIntArray:       return EStoryFlowNodeType::SetIntArray;
	case EStoryFlowNodeType::GetFloatArray:     return EStoryFlowNodeType::SetFloatArray;
	case EStoryFlowNodeType::GetStringArray:    return EStoryFlowNodeType::SetStringArray;
	case EStoryFlowNodeType::GetImageArray:     return EStoryFlowNodeType::SetImageArray;
	case EStoryFlowNodeType::GetDataAssetRefArray: return EStoryFlowNodeType::SetDataAssetRefArray;
	case EStoryFlowNodeType::GetCharacterArray: return EStoryFlowNodeType::SetCharacterArray;
	case EStoryFlowNodeType::GetAudioArray:     return EStoryFlowNodeType::SetAudioArray;
	default:                                    return GetArrayType;
	}
}

FStoryFlowEvaluator::FStoryFlowEvaluator(FStoryFlowExecutionContext* InContext)
	: Context(InContext)
{
}

FStoryFlowEvaluator::FDepthGuard::FDepthGuard(int32& InDepth, int32 MaxDepth, bool& OutValid)
	: Depth(InDepth)
	, bValid(InDepth < MaxDepth)
{
	if (bValid)
	{
		++Depth;
	}
	else
	{
		UE_LOG(LogStoryFlow, Error, TEXT("StoryFlow: Max evaluation depth exceeded"));
	}
	OutValid = bValid;
}

FStoryFlowEvaluator::FDepthGuard::~FDepthGuard()
{
	if (bValid)
	{
		--Depth;
	}
}

void FStoryFlowEvaluator::MaybeWarnUnknownNode(const FStoryFlowNode* Node)
{
	if (!Node || !Context)
	{
		return;
	}
	if (Node->Type != EStoryFlowNodeType::Unknown)
	{
		return;
	}
	if (Context->WarnedUnknownNodes.Contains(Node->Id))
	{
		return;
	}
	Context->WarnedUnknownNodes.Add(Node->Id);
	UE_LOG(LogStoryFlow, Warning, TEXT("StoryFlow: Unsupported node type '%s' at node %s, returning default value"), *Node->TypeString, *Node->Id);
}

void FStoryFlowEvaluator::MaybeWarnMissingMapTypes(const FStoryFlowNode* Node)
{
	if (!Node || !Context)
	{
		return;
	}
	if (Context->WarnedMapNodes.Contains(Node->Id))
	{
		return;
	}
	Context->WarnedMapNodes.Add(Node->Id);
	UE_LOG(LogStoryFlow, Warning, TEXT("StoryFlow: Map node '%s' at node %s is missing keyType/valueType data, returning default value"), *Node->TypeString, *Node->Id);
}

// ============================================================================
// Boolean Evaluation
// ============================================================================

bool FStoryFlowEvaluator::TryReadDataAssetVariable(FStoryFlowNode* Node, FStoryFlowVariant& OutValue)
{
	if (!Context || !Node)
	{
		return false;
	}

	// The ladder owns every degraded reason AND the warn latch (contract §6), so the typed arms
	// below stay one line each and cannot each grow their own subtly different idea of what a
	// broken binding is. Note there is no character-style "path from an input pin, else the
	// inline field" fallback here: the accessors persist NO assetId, so the wire is the only
	// binding there is.
	FString AssetId;
	if (!Context->TryResolveDataAssetBinding(*Node, AssetId))
	{
		Context->MarkReadFailure();
		return false;
	}
	return Context->TryResolveDataAsset(AssetId, Node->Data.VariableId, OutValue);
}

FString FStoryFlowEvaluator::ResolveCharacterTarget(FStoryFlowNode* Node)
{
	// The wire wins, exactly as before P4 — and it is checked FIRST so a wired-over embedded
	// binding never resolves (or warns) at all.
	if (const FStoryFlowConnection* CharEdge = Context->FindInputEdge(Node->Id, StoryFlowHandles::In_CharacterInput))
	{
		if (FStoryFlowNode* CharNode = Context->GetNode(CharEdge->Source))
		{
			return EvaluateStringFromNode(CharNode, Node->Id, CharEdge->SourceHandle);
		}
	}
	// Unwired: the additive characterId first, the untouched path field as the contract §3
	// fall-back (P4). Pre-migration nodes carry no id and flow through the path verbatim.
	return Context->ResolveCharacterRef(Node->Data.CharacterId, Node->Data.CharacterPath);
}

void FStoryFlowEvaluator::EvaluateDialogueInputs(FStoryFlowNode* DialogueNode, FString& OutImage, FString& OutAudio, FString& OutCharacter)
{
	// The HTML runtime's dialogue handler: getImageInput / getAudioInput / getCharacterInput on the
	// *-ref pins, each falling back to what the node picked
	OutImage = EvaluateStringInput(DialogueNode, StoryFlowHandles::In_DialogueImage, DialogueNode->Data.Image);
	OutAudio = EvaluateStringInput(DialogueNode, StoryFlowHandles::In_DialogueAudio, DialogueNode->Data.Audio);
	const FStoryFlowConnection* CharEdge = Context->FindInputEdge(DialogueNode->Id, StoryFlowHandles::In_DialogueCharacter);
	FStoryFlowNode* CharNode = CharEdge ? Context->GetNode(CharEdge->Source) : nullptr;
	// A wire carries a path or a character id, as it does into a char-var node; either names its record key here,
	// so the speaker path lipsync matches on is the same whichever way the line got its speaker
	OutCharacter = CharNode
		? Context->ResolveCharacterKey(EvaluateStringFromNode(CharNode, DialogueNode->Id, CharEdge->SourceHandle))
		: Context->ResolveCharacterRef(DialogueNode->Data.CharacterRefId, DialogueNode->Data.Character);
}

bool FStoryFlowEvaluator::EvaluateBooleanInput(FStoryFlowNode* Node, const FString& HandleSuffix, bool Fallback)
{
	if (!Context || !Node)
	{
		return Fallback;
	}

	const FStoryFlowConnection* Edge = Context->FindInputEdge(Node->Id, HandleSuffix);
	if (!Edge)
	{
		return Fallback;
	}

	FStoryFlowNode* SourceNode = Context->GetNode(Edge->Source);
	if (!SourceNode)
	{
		return Fallback;
	}

	return EvaluateBooleanFromNode(SourceNode, Node->Id, Edge->SourceHandle);
}

bool FStoryFlowEvaluator::EvaluateBooleanFromNode(FStoryFlowNode* Node, const FString& TargetNodeId, const FString& SourceHandle)
{
	if (!Node || !Context)
	{
		return false;
	}

	bool bDepthValid;
	FDepthGuard Guard(Context->EvaluationDepth, STORYFLOW_MAX_EVALUATION_DEPTH, bDepthValid);
	if (!bDepthValid)
	{
		Context->MarkReadFailure();
		return false;
	}

	Context->RefreshSharedState();

	// Forward-compat: warn (once) and fall through to default if the source
	// node is a type the plugin does not understand.
	MaybeWarnUnknownNode(Node);

	// Map reads are never memoized: maps resolve to LIVE variable storage and
	// in-place mutations (setMapValue/removeMapKey/clearMap) must be observable
	// on the next read. The HTML runtime recomputes map reads inline the same way.
	const bool bIsMapRead = (Node->Type == EStoryFlowNodeType::GetMapValue || Node->Type == EStoryFlowNodeType::HasMapKey);

	// Data Asset reads are LIVE for the same reason map reads are, and follow the same
	// never-memoize precedent (contract §5): a Set writes the session overlay, and an ancestor's
	// overlay entry cascades to every descendant, so the value behind one accessor can move
	// without that accessor's own node ever executing. Never caching satisfies
	// invalidate-on-write BY CONSTRUCTION — there is no cache left to go stale, which is why
	// this and not a write-side sweep of every accessor node is the whole story.
	const bool bIsDataAssetRead = IsDataAssetAccessor(Node->Type);
	const bool bNeverCache = bIsMapRead || bIsDataAssetRead;

	// Check cache first
	FNodeRuntimeState& NodeState = Context->GetNodeState(Node->Id);
	if (!Context->bCaptureReadFailures && !bNeverCache && NodeState.bHasCachedOutput && NodeState.CachedOutput.GetType() == EStoryFlowVariableType::Boolean)
	{
		return NodeState.CachedOutput.GetBool();
	}

	bool Result = false;

	switch (Node->Type)
	{
	case EStoryFlowNodeType::GetBool:
	case EStoryFlowNodeType::SetBool:
	{
		FStoryFlowVariable* Var = Context->FindVariable(Node->Data.Variable, Node->Data.bIsGlobal);
		if (!Var || Var->bIsArray || Var->Type != EStoryFlowVariableType::Boolean) { Context->MarkReadFailure(); }
		Result = Var ? Var->Value.GetBool() : false;
		// HTML parity: the evaluator's get/set arm emits VAR GET on every data
		// pull (runtime-evaluators.js), before the EVAL line below.
		if (Var)
		{
			SF_EVAL_TRACE("VAR GET \"%s\" global=%s value=%s", *Var->Name, Node->Data.bIsGlobal ? TEXT("true") : TEXT("false"), *Var->Value.ToString());
		}
		break;
	}

	case EStoryFlowNodeType::NotBool:
	{
		bool Input = EvaluateBooleanInput(Node, StoryFlowHandles::In_Boolean, Node->Data.Value.GetBool(false));
		Result = !Input;
		break;
	}

	case EStoryFlowNodeType::AndBool:
	{
		bool Input1 = EvaluateBooleanInput(Node, StoryFlowHandles::In_Boolean1, Node->Data.Value1.GetBool(false));
		bool Input2 = EvaluateBooleanInput(Node, StoryFlowHandles::In_Boolean2, Node->Data.Value2.GetBool(false));
		Result = Input1 && Input2;
		break;
	}

	case EStoryFlowNodeType::OrBool:
	{
		bool Input1 = EvaluateBooleanInput(Node, StoryFlowHandles::In_Boolean1, Node->Data.Value1.GetBool(false));
		bool Input2 = EvaluateBooleanInput(Node, StoryFlowHandles::In_Boolean2, Node->Data.Value2.GetBool(false));
		Result = Input1 || Input2;
		break;
	}

	case EStoryFlowNodeType::EqualBool:
	{
		bool Input1 = EvaluateBooleanInput(Node, StoryFlowHandles::In_Boolean1, Node->Data.Value1.GetBool(false));
		bool Input2 = EvaluateBooleanInput(Node, StoryFlowHandles::In_Boolean2, Node->Data.Value2.GetBool(false));
		Result = (Input1 == Input2);
		break;
	}

	case EStoryFlowNodeType::GreaterThan:
	case EStoryFlowNodeType::GreaterThanOrEqual:
	case EStoryFlowNodeType::LessThan:
	case EStoryFlowNodeType::LessThanOrEqual:
	case EStoryFlowNodeType::EqualInt:
		Result = EvaluateIntegerComparison(Node, Node->Type);
		break;

	case EStoryFlowNodeType::GreaterThanFloat:
	case EStoryFlowNodeType::GreaterThanOrEqualFloat:
	case EStoryFlowNodeType::LessThanFloat:
	case EStoryFlowNodeType::LessThanOrEqualFloat:
	case EStoryFlowNodeType::EqualFloat:
		Result = EvaluateFloatComparison(Node, Node->Type);
		break;

	case EStoryFlowNodeType::EqualString:
	{
		FString Input1 = EvaluateStringInput(Node, StoryFlowHandles::In_String1, Context->GetString(Node->Data.Value1.GetString()));
		FString Input2 = EvaluateStringInput(Node, StoryFlowHandles::In_String2, Context->GetString(Node->Data.Value2.GetString()));
		Result = Input1.Equals(Input2);
		break;
	}

	case EStoryFlowNodeType::ContainsString:
	{
		FString Haystack = EvaluateStringInput(Node, StoryFlowHandles::In_String1, Context->GetString(Node->Data.Value1.GetString()));
		FString Needle = EvaluateStringInput(Node, StoryFlowHandles::In_String2, Context->GetString(Node->Data.Value2.GetString()));
		// Exact, as String.includes is in the editor: FString::Contains ignores case unless told otherwise
		Result = Haystack.Contains(Needle, ESearchCase::CaseSensitive);
		break;
	}

	case EStoryFlowNodeType::EqualEnum:
	{
		FString Input1 = EvaluateEnumInput(Node, StoryFlowHandles::In_Enum1, Node->Data.Value1.GetString());
		FString Input2 = EvaluateEnumInput(Node, StoryFlowHandles::In_Enum2, Node->Data.Value2.GetString());
		Result = Input1.Equals(Input2);
		break;
	}

	case EStoryFlowNodeType::IntToBoolean:
	{
		int32 Input = EvaluateIntegerInput(Node, StoryFlowHandles::In_Integer, Node->Data.Value.GetInt(0));
		Result = Input != 0;
		break;
	}

	case EStoryFlowNodeType::FloatToBoolean:
	{
		float Input = EvaluateFloatInput(Node, StoryFlowHandles::In_Float, Node->Data.Value.GetFloat(0.0f));
		Result = !FMath::IsNearlyZero(Input);
		break;
	}

	case EStoryFlowNodeType::ArrayContainsBool:
	{
		TArray<FStoryFlowVariant> Array = EvaluateBoolArrayInput(Node, StoryFlowHandles::In_BoolArray);
		bool Value = EvaluateBooleanInput(Node, StoryFlowHandles::In_Boolean, Node->Data.Value.GetBool(false));
		Result = Array.ContainsByPredicate([Value](const FStoryFlowVariant& V) { return V.GetBool() == Value; });
		break;
	}

	case EStoryFlowNodeType::ArrayContainsInt:
	{
		TArray<FStoryFlowVariant> Array = EvaluateIntArrayInput(Node, StoryFlowHandles::In_IntArray);
		int32 Value = EvaluateIntegerInput(Node, StoryFlowHandles::In_Integer, Node->Data.Value.GetInt(0));
		Result = Array.ContainsByPredicate([Value](const FStoryFlowVariant& V) { return V.GetInt() == Value; });
		break;
	}

	case EStoryFlowNodeType::ArrayContainsFloat:
	{
		TArray<FStoryFlowVariant> Array = EvaluateFloatArrayInput(Node, StoryFlowHandles::In_FloatArray);
		float Value = EvaluateFloatInput(Node, StoryFlowHandles::In_Float, Node->Data.Value.GetFloat(0.0f));
		Result = Array.ContainsByPredicate([Value](const FStoryFlowVariant& V) { return FMath::IsNearlyEqual(V.GetFloat(), Value); });
		break;
	}

	case EStoryFlowNodeType::ArrayContainsString:
	{
		TArray<FStoryFlowVariant> Array = EvaluateStringArrayInput(Node, StoryFlowHandles::In_StringArray);
		FString Value = EvaluateStringInput(Node, StoryFlowHandles::In_String, Context->GetString(Node->Data.Value.GetString()));
		Result = Array.ContainsByPredicate([&Value](const FStoryFlowVariant& V) { return V.GetString().Equals(Value); });
		break;
	}

	case EStoryFlowNodeType::ArrayContainsImage:
	{
		TArray<FStoryFlowVariant> Array = EvaluateImageArrayInput(Node, StoryFlowHandles::In_ImageArray);
		FString Value = EvaluateStringInput(Node, StoryFlowHandles::In_Image, Node->Data.Value.GetString());
		Result = Array.ContainsByPredicate([&Value](const FStoryFlowVariant& V) { return V.GetString().Equals(Value); });
		break;
	}

	case EStoryFlowNodeType::ArrayContainsDataAsset:
	{
		TArray<FStoryFlowVariant> Array = EvaluateDataAssetArrayInput(Node, StoryFlowHandles::In_DataAssetArray);
		FString Value = EvaluateStringInput(Node, StoryFlowHandles::In_DataAsset, Node->Data.Value.GetString());
		Result = Array.ContainsByPredicate([&Value](const FStoryFlowVariant& V) { return V.GetString().Equals(Value); });
		break;
	}

	case EStoryFlowNodeType::ArrayContainsCharacter:
	{
		TArray<FStoryFlowVariant> Array = EvaluateCharacterArrayInput(Node, StoryFlowHandles::In_CharacterArray);
		FString Value = EvaluateStringInput(Node, StoryFlowHandles::In_Character, Node->Data.Value.GetString());
		Result = Array.ContainsByPredicate([&Value](const FStoryFlowVariant& V) { return V.GetString().Equals(Value); });
		break;
	}

	case EStoryFlowNodeType::ArrayContainsAudio:
	{
		TArray<FStoryFlowVariant> Array = EvaluateAudioArrayInput(Node, StoryFlowHandles::In_AudioArray);
		FString Value = EvaluateStringInput(Node, StoryFlowHandles::In_Audio, Node->Data.Value.GetString());
		Result = Array.ContainsByPredicate([&Value](const FStoryFlowVariant& V) { return V.GetString().Equals(Value); });
		break;
	}

	case EStoryFlowNodeType::GetBoolArrayElement:
	{
		TArray<FStoryFlowVariant> Array = EvaluateBoolArrayInput(Node, StoryFlowHandles::In_BoolArray);
		int32 Index = EvaluateIntegerInput(Node, StoryFlowHandles::In_Integer, Node->Data.Value.GetInt(0));
		if (Index >= 0 && Index < Array.Num())
		{
			Result = Array[Index].GetBool();
		}
		break;
	}

	case EStoryFlowNodeType::GetRandomBoolArrayElement:
	{
		TArray<FStoryFlowVariant> Array = EvaluateBoolArrayInput(Node, StoryFlowHandles::In_BoolArray);
		if (Array.Num() > 0)
		{
			Result = Array[Context->RandomInt(0, Array.Num() - 1)].GetBool();
		}
		break;
	}

	// Map op arms branch on the node's OWN Data.KeyType/Data.ValueType strings —
	// a NEW pattern for this evaluator: catalog map ops carry K/V in node data,
	// unlike array ops which encode the element type in the node type itself.
	case EStoryFlowNodeType::GetMapValue:
	{
		// getMapValue exposes two outputs sharing one node:
		//   "source-{id}-{valueType}-value" and "source-{id}-boolean-isValid".
		// Discriminate by SourceHandle suffix (precedent: runScript "-out-" parsing).
		FStoryFlowVariant Value;
		const bool bFound = ComputeGetMapValue(Node, Value);
		if (SourceHandle.EndsWith(TEXT("-isValid")))
		{
			// IsValid is always boolean, regardless of the node's ValueType
			Result = bFound;
		}
		else if (Node->Data.ValueType == TEXT("boolean"))
		{
			Result = Value.GetBool(false);
		}
		break;
	}

	case EStoryFlowNodeType::HasMapKey:
	{
		// Key FIRST: the map pointer may alias node-state storage that any
		// further evaluation (GetNodeState/FindOrAdd) can relocate, so resolve
		// the map last and consume it immediately.
		const FStoryFlowVariant Key = EvaluateMapOpKeyInput(Node, TEXT("2"));
		if (const TArray<FStoryFlowMapEntry>* Map = EvaluateMapInput(Node, TEXT("1")))
		{
			Result = FindMapEntryByKey(*Map, Node->Data.KeyType, Key) != INDEX_NONE;
		}
		break;
	}

	// ForEach loop element access (boolean). Reads the PERSISTENT loop fields, not
	// the cache: this arm did not exist and element reads resolved purely through
	// the cache hit above — HandleDialogue's ClearEvaluationCache runs right before
	// option state is built, so a loop element wired into an option condition
	// silently evaluated false and the option was always hidden.
	case EStoryFlowNodeType::ForEachBoolLoop:
	{
		FStoryFlowVariant Element;
		if (NodeState.TryGetLoopElement(Element))
		{
			Result = Element.GetBool();
		}
		break;
	}

	// forEachMap Key/Value — two outputs share one node:
	//   "source-{id}-{keyType}-key" and "source-{id}-{valueType}-value".
	// Discriminate by SourceHandle suffix (precedent: getMapValue "-isValid").
	// Reads come from the iteration SNAPSHOT (LoopKey/LoopValue), not the live
	// map, so this is NOT a map read for the bIsMapRead cache bypass: within an
	// iteration the value is constant (caching correct), and the per-iteration
	// ClearEvaluationCache drops it before the next entry — exactly the array
	// loop element precedent. keyType can't be "boolean" per spec — the key
	// branch is unreachable, included for symmetry with the HTML evaluators.
	case EStoryFlowNodeType::ForEachMap:
	{
		if (SourceHandle.EndsWith(TEXT("-key")) && Node->Data.KeyType == TEXT("boolean"))
		{
			Result = NodeState.LoopKey.GetBool(false);
		}
		else if (SourceHandle.EndsWith(TEXT("-value")) && Node->Data.ValueType == TEXT("boolean"))
		{
			Result = NodeState.LoopValue.GetBool(false);
		}
		break;
	}

	case EStoryFlowNodeType::RunScript:
	{
		bool bResolvedOutput = false;
		if (NodeState.bHasOutputValues && !SourceHandle.IsEmpty())
		{
			int32 OutIdx = SourceHandle.Find(TEXT("-out-"));
			if (OutIdx != INDEX_NONE)
			{
				FString VarId = SourceHandle.Mid(OutIdx + 5); // UUID from handle
				// Map UUID to variable Name via ScriptOutputs (OutputValues is keyed by Name)
				FString VarName;
				for (const auto& Output : Node->Data.ScriptOutputs)
				{
					if (Output.Id == VarId)
					{
						if (!Output.bIsArray) { VarName = Output.Name; }
						break;
					}
				}
				if (!VarName.IsEmpty())
				{
					if (const FStoryFlowVariant* Val = NodeState.OutputValues.Find(VarName))
					{
						bResolvedOutput = !Val->IsArray() && Val->GetType() == EStoryFlowVariableType::Boolean;
						Result = Val->GetBool();
					}
				}
			}
		}
		if (!bResolvedOutput) { Context->MarkReadFailure(); }
		break;
	}

	case EStoryFlowNodeType::GetCharacterVar:
	case EStoryFlowNodeType::SetCharacterVar:
	{
		FString CharPath = ResolveCharacterTarget(Node);
		FStoryFlowVariant CharVal = Context->GetCharacterVariableValue(CharPath, Node->Data.VariableName);
		if (!CharVal.IsValid() || CharVal.IsArray() || CharVal.GetType() != EStoryFlowVariableType::Boolean) { Context->MarkReadFailure(); }
		Result = CharVal.GetBool();
		break;
	}

	// The two `.sfd` accessors — see TryReadDataAssetVariable.
	case EStoryFlowNodeType::GetDataAssetVariable:
	case EStoryFlowNodeType::SetDataAssetVariable:
	{
		FStoryFlowVariant DataAssetValue;
		if (TryReadDataAssetVariable(Node, DataAssetValue))
		{
			if (DataAssetValue.IsArray() || DataAssetValue.GetType() != EStoryFlowVariableType::Boolean) { Context->MarkReadFailure(); }
			Result = DataAssetValue.GetBool();
		}
		break;
	}

	default:
		Context->MarkReadFailure();
		Result = false;
		break;
	}

	SF_EVAL_TRACE("EVAL %s %s result=%s", *Node->Id, *Node->TypeString, Result ? TEXT("true") : TEXT("false"));

	// Cache result (map and data-asset reads excluded — see bNeverCache above).
	//
	// RE-TAKEN, not the NodeState above: every arm of the switch can recurse into another
	// evaluation, and GetNodeState is a TMap FindOrAdd — one first-time node state anywhere down
	// that recursion rehashes the table and moves every element, leaving the reference taken
	// before the switch pointing into a freed block. Writing through it is not a dropped cache
	// entry, it is a write into freed memory. The cache read above is safe as it stands: it
	// happens before anything can grow the table.
	if (!bNeverCache)
	{
		FNodeRuntimeState& CacheState = Context->GetNodeState(Node->Id);
		if (!CacheState.bIsExecutionOutput)
		{
			CacheState.CachedOutput.SetBool(Result);
			CacheState.bHasCachedOutput = true;
		}
	}

	return Result;
}

// ============================================================================
// Comparison Helpers
// ============================================================================

bool FStoryFlowEvaluator::EvaluateIntegerComparison(FStoryFlowNode* Node, EStoryFlowNodeType ComparisonType)
{
	int32 Input1 = EvaluateIntegerInput(Node, StoryFlowHandles::In_Integer1, Node->Data.Value1.GetInt(0));
	int32 Input2 = EvaluateIntegerInput(Node, StoryFlowHandles::In_Integer2, Node->Data.Value2.GetInt(0));

	switch (ComparisonType)
	{
	case EStoryFlowNodeType::GreaterThan:        return Input1 > Input2;
	case EStoryFlowNodeType::GreaterThanOrEqual: return Input1 >= Input2;
	case EStoryFlowNodeType::LessThan:           return Input1 < Input2;
	case EStoryFlowNodeType::LessThanOrEqual:    return Input1 <= Input2;
	case EStoryFlowNodeType::EqualInt:           return Input1 == Input2;
	default:                                     return false;
	}
}

bool FStoryFlowEvaluator::EvaluateFloatComparison(FStoryFlowNode* Node, EStoryFlowNodeType ComparisonType)
{
	float Input1 = EvaluateFloatInput(Node, StoryFlowHandles::In_Float1, Node->Data.Value1.GetFloat(0.0f));
	float Input2 = EvaluateFloatInput(Node, StoryFlowHandles::In_Float2, Node->Data.Value2.GetFloat(0.0f));

	switch (ComparisonType)
	{
	case EStoryFlowNodeType::GreaterThanFloat:        return Input1 > Input2;
	case EStoryFlowNodeType::GreaterThanOrEqualFloat: return Input1 >= Input2;
	case EStoryFlowNodeType::LessThanFloat:           return Input1 < Input2;
	case EStoryFlowNodeType::LessThanOrEqualFloat:    return Input1 <= Input2;
	case EStoryFlowNodeType::EqualFloat:              return FMath::IsNearlyEqual(Input1, Input2);
	default:                                          return false;
	}
}

// ============================================================================
// Integer Evaluation
// ============================================================================

int32 FStoryFlowEvaluator::EvaluateIntegerInput(FStoryFlowNode* Node, const FString& HandleSuffix, int32 Fallback)
{
	if (!Context || !Node)
	{
		return Fallback;
	}

	const FStoryFlowConnection* Edge = Context->FindInputEdge(Node->Id, HandleSuffix);
	if (!Edge)
	{
		return Fallback;
	}

	FStoryFlowNode* SourceNode = Context->GetNode(Edge->Source);
	if (!SourceNode)
	{
		return Fallback;
	}

	return EvaluateIntegerFromNode(SourceNode, Node->Id, Edge->SourceHandle);
}

int32 FStoryFlowEvaluator::EvaluateIntegerFromNode(FStoryFlowNode* Node, const FString& TargetNodeId, const FString& SourceHandle)
{
	if (!Node || !Context)
	{
		return 0;
	}

	bool bDepthValid;
	FDepthGuard Guard(Context->EvaluationDepth, STORYFLOW_MAX_EVALUATION_DEPTH, bDepthValid);
	if (!bDepthValid)
	{
		Context->MarkReadFailure();
		return 0;
	}

	Context->RefreshSharedState();

	// Forward-compat: warn (once) and fall through to default if the source
	// node is a type the plugin does not understand.
	MaybeWarnUnknownNode(Node);

	int32 Result = 0;

	switch (Node->Type)
	{
	case EStoryFlowNodeType::GetInt:
	case EStoryFlowNodeType::SetInt:
	{
		FStoryFlowVariable* Var = Context->FindVariable(Node->Data.Variable, Node->Data.bIsGlobal);
		if (!Var || Var->bIsArray || Var->Type != EStoryFlowVariableType::Integer) { Context->MarkReadFailure(); }
		Result = Var ? Var->Value.GetInt() : 0;
		// HTML parity: VAR GET on every data pull, before the EVAL line (see the
		// boolean evaluator's arm). Pinned by the map-trace-fixture snapshot
		// (getInt "looted" inside the forEachMap body).
		if (Var)
		{
			SF_EVAL_TRACE("VAR GET \"%s\" global=%s value=%s", *Var->Name, Node->Data.bIsGlobal ? TEXT("true") : TEXT("false"), *Var->Value.ToString());
		}
		break;
	}

	case EStoryFlowNodeType::Plus:
	{
		int32 Input1 = EvaluateIntegerInput(Node, StoryFlowHandles::In_Integer1, Node->Data.Value1.GetInt(0));
		int32 Input2 = EvaluateIntegerInput(Node, StoryFlowHandles::In_Integer2, Node->Data.Value2.GetInt(0));
		Result = Input1 + Input2;
		break;
	}

	case EStoryFlowNodeType::Minus:
	{
		int32 Input1 = EvaluateIntegerInput(Node, StoryFlowHandles::In_Integer1, Node->Data.Value1.GetInt(0));
		int32 Input2 = EvaluateIntegerInput(Node, StoryFlowHandles::In_Integer2, Node->Data.Value2.GetInt(0));
		Result = Input1 - Input2;
		break;
	}

	case EStoryFlowNodeType::Multiply:
	{
		int32 Input1 = EvaluateIntegerInput(Node, StoryFlowHandles::In_Integer1, Node->Data.Value1.GetInt(0));
		int32 Input2 = EvaluateIntegerInput(Node, StoryFlowHandles::In_Integer2, Node->Data.Value2.GetInt(0));
		Result = Input1 * Input2;
		break;
	}

	case EStoryFlowNodeType::Divide:
	{
		int32 Input1 = EvaluateIntegerInput(Node, StoryFlowHandles::In_Integer1, Node->Data.Value1.GetInt(0));
		int32 Input2 = EvaluateIntegerInput(Node, StoryFlowHandles::In_Integer2, Node->Data.Value2.GetInt(1));
		Result = (Input2 != 0) ? (Input1 / Input2) : 0;
		break;
	}

	case EStoryFlowNodeType::Modulo:
	{
		int32 Input1 = EvaluateIntegerInput(Node, StoryFlowHandles::In_Integer1, Node->Data.Value1.GetInt(0));
		int32 Input2 = EvaluateIntegerInput(Node, StoryFlowHandles::In_Integer2, Node->Data.Value2.GetInt(0));
		Result = (Input2 != 0) ? (Input1 % Input2) : 0;
		break;
	}

	case EStoryFlowNodeType::Random:
	{
		int32 Min = EvaluateIntegerInput(Node, StoryFlowHandles::In_Integer1, Node->Data.Value1.GetInt(0));
		int32 Max = EvaluateIntegerInput(Node, StoryFlowHandles::In_Integer2, Node->Data.Value2.GetInt(100));
		if (Min > Max)
		{
			Swap(Min, Max);
		}
		Result = Context->RandomInt(Min, Max);
		break;
	}

	case EStoryFlowNodeType::BooleanToInt:
	{
		bool Input = EvaluateBooleanInput(Node, StoryFlowHandles::In_Boolean, Node->Data.Value.GetBool(false));
		Result = Input ? 1 : 0;
		break;
	}

	case EStoryFlowNodeType::FloatToInt:
	{
		// Math.round, as the editor converts: the nearest integer, an exact half toward +infinity (2.5 -> 3,
		// -2.5 -> -2). floor(x) plus the fraction's carry rather than floor(x + 0.5), which rounds the float
		// just below a half up to 1; in double, where x - floor(x) is exact for every float x
		const double Input = EvaluateFloatInput(Node, StoryFlowHandles::In_Float, Node->Data.Value.GetFloat(0.0f));
		const double Floor = FMath::FloorToDouble(Input);
		Result = FMath::FloorToInt32(Floor) + (Input - Floor >= 0.5 ? 1 : 0);
		break;
	}

	case EStoryFlowNodeType::StringToInt:
	{
		FString Input = EvaluateStringInput(Node, StoryFlowHandles::In_String, Node->Data.Value.GetString());
		Result = FCString::Atoi(*Input);
		break;
	}

	case EStoryFlowNodeType::ArrayLengthBool:
	{
		TArray<FStoryFlowVariant> Array = EvaluateBoolArrayInput(Node, StoryFlowHandles::In_BoolArray);
		Result = Array.Num();
		break;
	}

	case EStoryFlowNodeType::ArrayLengthInt:
	{
		TArray<FStoryFlowVariant> Array = EvaluateIntArrayInput(Node, StoryFlowHandles::In_IntArray);
		Result = Array.Num();
		break;
	}

	case EStoryFlowNodeType::ArrayLengthFloat:
	{
		TArray<FStoryFlowVariant> Array = EvaluateFloatArrayInput(Node, StoryFlowHandles::In_FloatArray);
		Result = Array.Num();
		break;
	}

	case EStoryFlowNodeType::ArrayLengthString:
	{
		TArray<FStoryFlowVariant> Array = EvaluateStringArrayInput(Node, StoryFlowHandles::In_StringArray);
		Result = Array.Num();
		break;
	}

	case EStoryFlowNodeType::FindInBoolArray:
	{
		TArray<FStoryFlowVariant> Array = EvaluateBoolArrayInput(Node, StoryFlowHandles::In_BoolArray);
		bool Value = EvaluateBooleanInput(Node, StoryFlowHandles::In_Boolean, Node->Data.Value.GetBool(false));
		Result = Array.IndexOfByPredicate([Value](const FStoryFlowVariant& V) { return V.GetBool() == Value; });
		break;
	}

	case EStoryFlowNodeType::FindInIntArray:
	{
		TArray<FStoryFlowVariant> Array = EvaluateIntArrayInput(Node, StoryFlowHandles::In_IntArray);
		int32 Value = EvaluateIntegerInput(Node, StoryFlowHandles::In_Integer, Node->Data.Value.GetInt(0));
		Result = Array.IndexOfByPredicate([Value](const FStoryFlowVariant& V) { return V.GetInt() == Value; });
		break;
	}

	case EStoryFlowNodeType::FindInFloatArray:
	{
		TArray<FStoryFlowVariant> Array = EvaluateFloatArrayInput(Node, StoryFlowHandles::In_FloatArray);
		float Value = EvaluateFloatInput(Node, StoryFlowHandles::In_Float, Node->Data.Value.GetFloat(0.0f));
		Result = Array.IndexOfByPredicate([Value](const FStoryFlowVariant& V) { return FMath::IsNearlyEqual(V.GetFloat(), Value); });
		break;
	}

	case EStoryFlowNodeType::FindInStringArray:
	{
		TArray<FStoryFlowVariant> Array = EvaluateStringArrayInput(Node, StoryFlowHandles::In_StringArray);
		FString Value = EvaluateStringInput(Node, StoryFlowHandles::In_String, Context->GetString(Node->Data.Value.GetString()));
		Result = Array.IndexOfByPredicate([&Value](const FStoryFlowVariant& V) { return V.GetString().Equals(Value); });
		break;
	}

	case EStoryFlowNodeType::ForEachIntLoop:
	case EStoryFlowNodeType::ForEachBoolLoop:
	case EStoryFlowNodeType::ForEachFloatLoop:
	case EStoryFlowNodeType::ForEachStringLoop:
	case EStoryFlowNodeType::ForEachImageLoop:
	case EStoryFlowNodeType::ForEachDataAssetLoop:
	case EStoryFlowNodeType::ForEachCharacterLoop:
	case EStoryFlowNodeType::ForEachAudioLoop:
	{
		FNodeRuntimeState& LoopState = Context->GetNodeState(Node->Id);
		if (SourceHandle.Contains(StoryFlowHandles::In_IntegerIndex))
		{
			Result = LoopState.LoopIndex;
		}
		else if (Node->Type == EStoryFlowNodeType::ForEachIntLoop)
		{
			// Current element from the PERSISTENT loop fields, not the cache — the
			// dialogue handler's ClearEvaluationCache used to blank this read when a
			// comparison on the element fed an option condition.
			FStoryFlowVariant Element;
			if (LoopState.TryGetLoopElement(Element))
			{
				Result = Element.GetInt();
			}
		}
		break;
	}

	// forEachMap Key/Value (integer) — discriminate by SourceHandle suffix
	// ("-key"/"-value"); reads come from the iteration snapshot, see the
	// boolean evaluator's ForEachMap arm for the full pattern note
	case EStoryFlowNodeType::ForEachMap:
	{
		FNodeRuntimeState& LoopState = Context->GetNodeState(Node->Id);
		if (SourceHandle.EndsWith(TEXT("-key")) && Node->Data.KeyType == TEXT("integer"))
		{
			Result = LoopState.LoopKey.GetInt(0);
		}
		else if (SourceHandle.EndsWith(TEXT("-value")) && Node->Data.ValueType == TEXT("integer"))
		{
			Result = LoopState.LoopValue.GetInt(0);
		}
		break;
	}

	case EStoryFlowNodeType::GetIntArrayElement:
	{
		TArray<FStoryFlowVariant> Array = EvaluateIntArrayInput(Node, StoryFlowHandles::In_IntArray);
		int32 Index = EvaluateIntegerInput(Node, StoryFlowHandles::In_Integer, Node->Data.Value.GetInt(0));
		if (Index >= 0 && Index < Array.Num())
		{
			Result = Array[Index].GetInt();
		}
		break;
	}

	case EStoryFlowNodeType::GetRandomIntArrayElement:
	{
		TArray<FStoryFlowVariant> Array = EvaluateIntArrayInput(Node, StoryFlowHandles::In_IntArray);
		if (Array.Num() > 0)
		{
			Result = Array[Context->RandomInt(0, Array.Num() - 1)].GetInt();
		}
		break;
	}

	// Map ops branch on the node's Data.KeyType/Data.ValueType (K/V in node data
	// — see the boolean evaluator's map arms for the pattern note)
	case EStoryFlowNodeType::MapSize:
	{
		// Unresolved/missing-K-V map input falls through to 0 (HTML runtime parity)
		const TArray<FStoryFlowMapEntry>* Map = EvaluateMapInput(Node, TEXT("1"));
		Result = Map ? Map->Num() : 0;
		break;
	}

	case EStoryFlowNodeType::GetMapValue:
	{
		if (Node->Data.ValueType == TEXT("integer"))
		{
			FStoryFlowVariant Value;
			ComputeGetMapValue(Node, Value);
			Result = Value.GetInt(0);
		}
		break;
	}

	case EStoryFlowNodeType::LengthString:
	{
		FString Input = EvaluateStringInput(Node, StoryFlowHandles::In_String, Node->Data.Value.GetString());
		Result = Input.Len();
		break;
	}

	case EStoryFlowNodeType::ArrayLengthImage:
	{
		TArray<FStoryFlowVariant> Array = EvaluateImageArrayInput(Node, StoryFlowHandles::In_ImageArray);
		Result = Array.Num();
		break;
	}

	case EStoryFlowNodeType::ArrayLengthDataAsset:
	{
		TArray<FStoryFlowVariant> Array = EvaluateDataAssetArrayInput(Node, StoryFlowHandles::In_DataAssetArray);
		Result = Array.Num();
		break;
	}

	case EStoryFlowNodeType::ArrayLengthCharacter:
	{
		TArray<FStoryFlowVariant> Array = EvaluateCharacterArrayInput(Node, StoryFlowHandles::In_CharacterArray);
		Result = Array.Num();
		break;
	}

	case EStoryFlowNodeType::ArrayLengthAudio:
	{
		TArray<FStoryFlowVariant> Array = EvaluateAudioArrayInput(Node, StoryFlowHandles::In_AudioArray);
		Result = Array.Num();
		break;
	}

	case EStoryFlowNodeType::FindInImageArray:
	{
		TArray<FStoryFlowVariant> Array = EvaluateImageArrayInput(Node, StoryFlowHandles::In_ImageArray);
		FString Value = EvaluateStringInput(Node, StoryFlowHandles::In_Image, Node->Data.Value.GetString());
		Result = Array.IndexOfByPredicate([&Value](const FStoryFlowVariant& V) { return V.GetString().Equals(Value); });
		break;
	}

	case EStoryFlowNodeType::FindInDataAssetArray:
	{
		TArray<FStoryFlowVariant> Array = EvaluateDataAssetArrayInput(Node, StoryFlowHandles::In_DataAssetArray);
		FString Value = EvaluateStringInput(Node, StoryFlowHandles::In_DataAsset, Node->Data.Value.GetString());
		Result = Array.IndexOfByPredicate([&Value](const FStoryFlowVariant& V) { return V.GetString().Equals(Value); });
		break;
	}

	case EStoryFlowNodeType::FindInCharacterArray:
	{
		TArray<FStoryFlowVariant> Array = EvaluateCharacterArrayInput(Node, StoryFlowHandles::In_CharacterArray);
		FString Value = EvaluateStringInput(Node, StoryFlowHandles::In_Character, Node->Data.Value.GetString());
		Result = Array.IndexOfByPredicate([&Value](const FStoryFlowVariant& V) { return V.GetString().Equals(Value); });
		break;
	}

	case EStoryFlowNodeType::FindInAudioArray:
	{
		TArray<FStoryFlowVariant> Array = EvaluateAudioArrayInput(Node, StoryFlowHandles::In_AudioArray);
		FString Value = EvaluateStringInput(Node, StoryFlowHandles::In_Audio, Node->Data.Value.GetString());
		Result = Array.IndexOfByPredicate([&Value](const FStoryFlowVariant& V) { return V.GetString().Equals(Value); });
		break;
	}

	case EStoryFlowNodeType::RunScript:
	{
		bool bResolvedOutput = false;
		FNodeRuntimeState& RSState = Context->GetNodeState(Node->Id);
		if (RSState.bHasOutputValues && !SourceHandle.IsEmpty())
		{
			int32 OutIdx = SourceHandle.Find(TEXT("-out-"));
			if (OutIdx != INDEX_NONE)
			{
				FString VarId = SourceHandle.Mid(OutIdx + 5);
				FString VarName;
				for (const auto& Output : Node->Data.ScriptOutputs)
				{
					if (Output.Id == VarId)
					{
						if (!Output.bIsArray) { VarName = Output.Name; }
						break;
					}
				}
				if (!VarName.IsEmpty())
				{
					if (const FStoryFlowVariant* Val = RSState.OutputValues.Find(VarName))
					{
						bResolvedOutput = !Val->IsArray() && Val->GetType() == EStoryFlowVariableType::Integer;
						Result = Val->GetInt();
					}
				}
			}
		}
		if (!bResolvedOutput) { Context->MarkReadFailure(); }
		break;
	}

	case EStoryFlowNodeType::GetCharacterVar:
	case EStoryFlowNodeType::SetCharacterVar:
	{
		FString CharPath = ResolveCharacterTarget(Node);
		FStoryFlowVariant CharVal = Context->GetCharacterVariableValue(CharPath, Node->Data.VariableName);
		if (!CharVal.IsValid() || CharVal.IsArray() || CharVal.GetType() != EStoryFlowVariableType::Integer) { Context->MarkReadFailure(); }
		Result = CharVal.GetInt();
		break;
	}

	// The two `.sfd` accessors — see TryReadDataAssetVariable.
	case EStoryFlowNodeType::GetDataAssetVariable:
	case EStoryFlowNodeType::SetDataAssetVariable:
	{
		FStoryFlowVariant DataAssetValue;
		if (TryReadDataAssetVariable(Node, DataAssetValue))
		{
			if (DataAssetValue.IsArray() || DataAssetValue.GetType() != EStoryFlowVariableType::Integer) { Context->MarkReadFailure(); }
			Result = DataAssetValue.GetInt();
		}
		break;
	}

	default:
		Context->MarkReadFailure();
		Result = 0;
		break;
	}

	SF_EVAL_TRACE("EVAL %s %s result=%d", *Node->Id, *Node->TypeString, Result);

	return Result;
}

// ============================================================================
// Float Evaluation
// ============================================================================

float FStoryFlowEvaluator::EvaluateFloatInput(FStoryFlowNode* Node, const FString& HandleSuffix, float Fallback)
{
	if (!Context || !Node)
	{
		return Fallback;
	}

	const FStoryFlowConnection* Edge = Context->FindInputEdge(Node->Id, HandleSuffix);
	if (!Edge)
	{
		return Fallback;
	}

	FStoryFlowNode* SourceNode = Context->GetNode(Edge->Source);
	if (!SourceNode)
	{
		return Fallback;
	}

	return EvaluateFloatFromNode(SourceNode, Node->Id, Edge->SourceHandle);
}

float FStoryFlowEvaluator::EvaluateFloatFromNode(FStoryFlowNode* Node, const FString& TargetNodeId, const FString& SourceHandle)
{
	if (!Node || !Context)
	{
		return 0.0f;
	}

	bool bDepthValid;
	FDepthGuard Guard(Context->EvaluationDepth, STORYFLOW_MAX_EVALUATION_DEPTH, bDepthValid);
	if (!bDepthValid)
	{
		Context->MarkReadFailure();
		return 0.0f;
	}

	Context->RefreshSharedState();

	// Forward-compat: warn (once) and fall through to default if the source
	// node is a type the plugin does not understand.
	MaybeWarnUnknownNode(Node);

	float Result = 0.0f;

	switch (Node->Type)
	{
	case EStoryFlowNodeType::GetFloat:
	case EStoryFlowNodeType::SetFloat:
	{
		FStoryFlowVariable* Var = Context->FindVariable(Node->Data.Variable, Node->Data.bIsGlobal);
		if (!Var || Var->bIsArray || Var->Type != EStoryFlowVariableType::Float) { Context->MarkReadFailure(); }
		Result = Var ? Var->Value.GetFloat() : 0.0f;
		// HTML parity: VAR GET on every data pull (see the boolean evaluator's arm)
		if (Var)
		{
			SF_EVAL_TRACE("VAR GET \"%s\" global=%s value=%s", *Var->Name, Node->Data.bIsGlobal ? TEXT("true") : TEXT("false"), *Var->Value.ToString());
		}
		break;
	}

	case EStoryFlowNodeType::PlusFloat:
	{
		float Input1 = EvaluateFloatInput(Node, StoryFlowHandles::In_Float1, Node->Data.Value1.GetFloat(0.0f));
		float Input2 = EvaluateFloatInput(Node, StoryFlowHandles::In_Float2, Node->Data.Value2.GetFloat(0.0f));
		Result = Input1 + Input2;
		break;
	}

	case EStoryFlowNodeType::MinusFloat:
	{
		float Input1 = EvaluateFloatInput(Node, StoryFlowHandles::In_Float1, Node->Data.Value1.GetFloat(0.0f));
		float Input2 = EvaluateFloatInput(Node, StoryFlowHandles::In_Float2, Node->Data.Value2.GetFloat(0.0f));
		Result = Input1 - Input2;
		break;
	}

	case EStoryFlowNodeType::MultiplyFloat:
	{
		float Input1 = EvaluateFloatInput(Node, StoryFlowHandles::In_Float1, Node->Data.Value1.GetFloat(0.0f));
		float Input2 = EvaluateFloatInput(Node, StoryFlowHandles::In_Float2, Node->Data.Value2.GetFloat(0.0f));
		Result = Input1 * Input2;
		break;
	}

	case EStoryFlowNodeType::DivideFloat:
	{
		float Input1 = EvaluateFloatInput(Node, StoryFlowHandles::In_Float1, Node->Data.Value1.GetFloat(0.0f));
		float Input2 = EvaluateFloatInput(Node, StoryFlowHandles::In_Float2, Node->Data.Value2.GetFloat(1.0f));
		Result = !FMath::IsNearlyZero(Input2) ? (Input1 / Input2) : 0.0f;
		break;
	}

	case EStoryFlowNodeType::ModuloFloat:
	{
		float Input1 = EvaluateFloatInput(Node, StoryFlowHandles::In_Float1, Node->Data.Value1.GetFloat(0.0f));
		float Input2 = EvaluateFloatInput(Node, StoryFlowHandles::In_Float2, Node->Data.Value2.GetFloat(0.0f));
		Result = !FMath::IsNearlyZero(Input2) ? FMath::Fmod(Input1, Input2) : 0.0f;
		break;
	}

	case EStoryFlowNodeType::RandomFloat:
	{
		float Min = EvaluateFloatInput(Node, StoryFlowHandles::In_Float1, Node->Data.Value1.GetFloat(0.0f));
		float Max = EvaluateFloatInput(Node, StoryFlowHandles::In_Float2, Node->Data.Value2.GetFloat(1.0f));
		if (Min > Max)
		{
			Swap(Min, Max);
		}
		Result = Context->RandomFloat(Min, Max);
		break;
	}

	case EStoryFlowNodeType::BooleanToFloat:
	{
		bool Input = EvaluateBooleanInput(Node, StoryFlowHandles::In_Boolean, Node->Data.Value.GetBool(false));
		Result = Input ? 1.0f : 0.0f;
		break;
	}

	case EStoryFlowNodeType::IntToFloat:
	{
		int32 Input = EvaluateIntegerInput(Node, StoryFlowHandles::In_Integer, Node->Data.Value.GetInt(0));
		Result = static_cast<float>(Input);
		break;
	}

	case EStoryFlowNodeType::StringToFloat:
	{
		FString Input = EvaluateStringInput(Node, StoryFlowHandles::In_String, Node->Data.Value.GetString());
		Result = FCString::Atof(*Input);
		break;
	}

	case EStoryFlowNodeType::GetFloatArrayElement:
	{
		TArray<FStoryFlowVariant> Array = EvaluateFloatArrayInput(Node, StoryFlowHandles::In_FloatArray);
		int32 Index = EvaluateIntegerInput(Node, StoryFlowHandles::In_Integer, Node->Data.Value.GetInt(0));
		if (Index >= 0 && Index < Array.Num())
		{
			Result = Array[Index].GetFloat();
		}
		break;
	}

	case EStoryFlowNodeType::GetRandomFloatArrayElement:
	{
		TArray<FStoryFlowVariant> Array = EvaluateFloatArrayInput(Node, StoryFlowHandles::In_FloatArray);
		if (Array.Num() > 0)
		{
			Result = Array[Context->RandomInt(0, Array.Num() - 1)].GetFloat();
		}
		break;
	}

	// Map op branches on the node's Data.ValueType (K/V in node data — see the
	// boolean evaluator's map arms for the pattern note)
	case EStoryFlowNodeType::GetMapValue:
	{
		if (Node->Data.ValueType == TEXT("float"))
		{
			FStoryFlowVariant Value;
			ComputeGetMapValue(Node, Value);
			Result = Value.GetFloat(0.0f);
		}
		break;
	}

	case EStoryFlowNodeType::ForEachFloatLoop:
	{
		// Current element from the PERSISTENT loop fields, not the cache (survives
		// the dialogue handler's ClearEvaluationCache — see the integer arm).
		FNodeRuntimeState& LoopState = Context->GetNodeState(Node->Id);
		FStoryFlowVariant Element;
		if (LoopState.TryGetLoopElement(Element))
		{
			Result = Element.GetFloat();
		}
		break;
	}

	// forEachMap Key/Value (float) — discriminate by SourceHandle suffix
	// ("-key"/"-value"); reads come from the iteration snapshot, see the
	// boolean evaluator's ForEachMap arm for the full pattern note. keyType
	// can't be "float" per spec — key branch included for symmetry.
	case EStoryFlowNodeType::ForEachMap:
	{
		FNodeRuntimeState& LoopState = Context->GetNodeState(Node->Id);
		if (SourceHandle.EndsWith(TEXT("-key")) && Node->Data.KeyType == TEXT("float"))
		{
			Result = LoopState.LoopKey.GetFloat(0.0f);
		}
		else if (SourceHandle.EndsWith(TEXT("-value")) && Node->Data.ValueType == TEXT("float"))
		{
			Result = LoopState.LoopValue.GetFloat(0.0f);
		}
		break;
	}

	case EStoryFlowNodeType::RunScript:
	{
		bool bResolvedOutput = false;
		FNodeRuntimeState& RSState = Context->GetNodeState(Node->Id);
		if (RSState.bHasOutputValues && !SourceHandle.IsEmpty())
		{
			int32 OutIdx = SourceHandle.Find(TEXT("-out-"));
			if (OutIdx != INDEX_NONE)
			{
				FString VarId = SourceHandle.Mid(OutIdx + 5);
				FString VarName;
				for (const auto& Output : Node->Data.ScriptOutputs)
				{
					if (Output.Id == VarId)
					{
						if (!Output.bIsArray) { VarName = Output.Name; }
						break;
					}
				}
				if (!VarName.IsEmpty())
				{
					if (const FStoryFlowVariant* Val = RSState.OutputValues.Find(VarName))
					{
						bResolvedOutput = !Val->IsArray() && Val->GetType() == EStoryFlowVariableType::Float;
						Result = Val->GetFloat();
					}
				}
			}
		}
		if (!bResolvedOutput) { Context->MarkReadFailure(); }
		break;
	}

	case EStoryFlowNodeType::GetCharacterVar:
	case EStoryFlowNodeType::SetCharacterVar:
	{
		FString CharPath = ResolveCharacterTarget(Node);
		FStoryFlowVariant CharVal = Context->GetCharacterVariableValue(CharPath, Node->Data.VariableName);
		if (!CharVal.IsValid() || CharVal.IsArray() || CharVal.GetType() != EStoryFlowVariableType::Float) { Context->MarkReadFailure(); }
		Result = CharVal.GetFloat();
		break;
	}

	// The two `.sfd` accessors — see TryReadDataAssetVariable.
	case EStoryFlowNodeType::GetDataAssetVariable:
	case EStoryFlowNodeType::SetDataAssetVariable:
	{
		FStoryFlowVariant DataAssetValue;
		if (TryReadDataAssetVariable(Node, DataAssetValue))
		{
			if (DataAssetValue.IsArray() || DataAssetValue.GetType() != EStoryFlowVariableType::Float) { Context->MarkReadFailure(); }
			Result = DataAssetValue.GetFloat();
		}
		break;
	}

	default:
		Context->MarkReadFailure();
		Result = 0.0f;
		break;
	}

	SF_EVAL_TRACE("EVAL %s %s result=%s", *Node->Id, *Node->TypeString, *FString::SanitizeFloat(Result));

	return Result;
}

// ============================================================================
// String Evaluation
// ============================================================================

FString FStoryFlowEvaluator::EvaluateDataAssetFromNode(FStoryFlowNode* Node, const FString& TargetNodeId, const FString& SourceHandle)
{
	if (!Node || !Context) { return FString(); }
	bool bDepthValid;
	FDepthGuard Guard(Context->EvaluationDepth, STORYFLOW_MAX_EVALUATION_DEPTH, bDepthValid);
	if (!bDepthValid) { Context->MarkReadFailure(); return FString(); }
	Context->RefreshSharedState();
	switch (Node->Type) {
	case EStoryFlowNodeType::GetDataAsset: return Node->Data.AssetId;
	case EStoryFlowNodeType::GetDataAssetRef: case EStoryFlowNodeType::SetDataAssetRef: {
		const auto* V = Context->FindVariable(Node->Data.Variable, Node->Data.bIsGlobal);
		if (V && V->Type == EStoryFlowVariableType::DataAsset && !V->bIsArray) { return V->Value.GetString(); } break;
	}
	case EStoryFlowNodeType::GetCharacterVar: case EStoryFlowNodeType::SetCharacterVar: {
		const FString Ref = ResolveCharacterTarget(Node);
		const auto* V = Context->FindCharacterVariable(Ref, Node->Data.VariableName);
		if (Node->Data.VariableType == TEXT("dataAsset") && V && V->Type == EStoryFlowVariableType::DataAsset && !V->bIsArray) { return V->Value.GetString(); } break;
	}
	case EStoryFlowNodeType::GetDataAssetVariable: case EStoryFlowNodeType::SetDataAssetVariable: {
		FStoryFlowVariant Value;
		if (Node->Data.VariableType == TEXT("dataAsset") && !Node->Data.bIsArray && TryReadDataAssetVariable(Node, Value)) { return Value.GetString(); } break;
	}
	case EStoryFlowNodeType::GetDataAssetArrayElement: case EStoryFlowNodeType::GetRandomDataAssetArrayElement: {
		const auto Array = EvaluateDataAssetArrayInput(Node, StoryFlowHandles::In_DataAssetArray);
		const int32 Index = Node->Type == EStoryFlowNodeType::GetDataAssetArrayElement ? EvaluateIntegerInput(Node, StoryFlowHandles::In_Integer, Node->Data.Value.GetInt(0)) : (Array.IsEmpty() ? -1 : Context->RandomInt(0, Array.Num() - 1));
		return Array.IsValidIndex(Index) ? Array[Index].GetString() : FString();
	}
	case EStoryFlowNodeType::GetMapValue: {
		FStoryFlowVariant Value;
		if (Node->Data.ValueType == TEXT("dataAsset") && ComputeGetMapValue(Node, Value)) { return Value.GetString(); } break;
	}
	case EStoryFlowNodeType::ForEachDataAssetLoop: {
		FStoryFlowVariant Value;
		return Context->GetNodeState(Node->Id).TryGetLoopElement(Value) ? Value.GetString() : FString();
	}
	case EStoryFlowNodeType::ForEachMap:
		if (Node->Data.ValueType == TEXT("dataAsset") && SourceHandle.EndsWith(TEXT("-value"))) { return Context->GetNodeState(Node->Id).LoopValue.GetString(); } break;
	case EStoryFlowNodeType::RunScript: {
		const int32 At = SourceHandle.Find(TEXT("-out-"));
		if (At != INDEX_NONE) {
			for (const auto& Output : Node->Data.ScriptOutputs) {
				if (Output.Id == SourceHandle.Mid(At + 5) && Output.Type == TEXT("dataAsset") && !Output.bIsArray) {
					const auto& State = Context->GetNodeState(Node->Id);
					const auto* Actual = State.OutputDeclarations.Find(Output.Name);
					const auto* Value = State.OutputValues.Find(Output.Name);
					if ((!Actual || (Actual->Key == EStoryFlowVariableType::DataAsset && !Actual->Value)) && State.bHasOutputValues && Value && !Value->IsArray() && Value->GetType() == EStoryFlowVariableType::DataAsset) { return Value->GetString(); }
				}
			}
		} break;
	}
	default: break;
	}
	Context->MarkReadFailure(); return FString();
}


FString FStoryFlowEvaluator::EvaluateStringInput(FStoryFlowNode* Node, const FString& HandleSuffix, const FString& Fallback)
{
	if (!Context || !Node)
	{
		return Fallback;
	}

	const FStoryFlowConnection* Edge = Context->FindInputEdge(Node->Id, HandleSuffix);
	if (!Edge)
	{
		return Fallback;
	}

	FStoryFlowNode* SourceNode = Context->GetNode(Edge->Source);
	if (!SourceNode)
	{
		return Fallback;
	}

	return HandleSuffix.StartsWith(TEXT("dataAsset")) ? EvaluateDataAssetFromNode(SourceNode, Node->Id, Edge->SourceHandle) : EvaluateStringFromNode(SourceNode, Node->Id, Edge->SourceHandle);
}

FString FStoryFlowEvaluator::EvaluateStringFromNode(FStoryFlowNode* Node, const FString& TargetNodeId, const FString& SourceHandle)
{
	if (!Node || !Context)
	{
		return TEXT("");
	}

	bool bDepthValid;
	FDepthGuard Guard(Context->EvaluationDepth, STORYFLOW_MAX_EVALUATION_DEPTH, bDepthValid);
	if (!bDepthValid)
	{
		Context->MarkReadFailure();
		return TEXT("");
	}

	Context->RefreshSharedState();

	// Forward-compat: warn (once) and fall through to default if the source
	// node is a type the plugin does not understand.
	MaybeWarnUnknownNode(Node);

	FString Result;

	switch (Node->Type)
	{
	case EStoryFlowNodeType::GetString:
	case EStoryFlowNodeType::SetString:
	{
		FStoryFlowVariable* Var = Context->FindVariable(Node->Data.Variable, Node->Data.bIsGlobal);
		if (!Var || Var->bIsArray || Var->Type != EStoryFlowVariableType::String) { Context->MarkReadFailure(); }
		Result = Var ? Var->Value.GetString() : TEXT("");
		// HTML parity: VAR GET on every data pull (see the boolean evaluator's arm)
		if (Var)
		{
			SF_EVAL_TRACE("VAR GET \"%s\" global=%s value=%s", *Var->Name, Node->Data.bIsGlobal ? TEXT("true") : TEXT("false"), *Var->Value.ToString());
		}
		break;
	}

	case EStoryFlowNodeType::ConcatenateString:
	{
		FString Input1 = EvaluateStringInput(Node, StoryFlowHandles::In_String1, Context->GetString(Node->Data.Value1.GetString()));
		FString Input2 = EvaluateStringInput(Node, StoryFlowHandles::In_String2, Context->GetString(Node->Data.Value2.GetString()));
		Result = Input1 + Input2;
		break;
	}

	case EStoryFlowNodeType::ToUpperCase:
	{
		FString Input = EvaluateStringInput(Node, StoryFlowHandles::In_String, Node->Data.Value.GetString());
		Result = Input.ToUpper();
		break;
	}

	case EStoryFlowNodeType::ToLowerCase:
	{
		FString Input = EvaluateStringInput(Node, StoryFlowHandles::In_String, Node->Data.Value.GetString());
		Result = Input.ToLower();
		break;
	}

	case EStoryFlowNodeType::IntToString:
	{
		int32 Input = EvaluateIntegerInput(Node, StoryFlowHandles::In_Integer, Node->Data.Value.GetInt(0));
		Result = FString::FromInt(Input);
		break;
	}

	case EStoryFlowNodeType::FloatToString:
	{
		float Input = EvaluateFloatInput(Node, StoryFlowHandles::In_Float, Node->Data.Value.GetFloat(0.0f));
		Result = FString::SanitizeFloat(Input);
		break;
	}

	case EStoryFlowNodeType::GetEnum:
	case EStoryFlowNodeType::SetEnum:
	{
		FStoryFlowVariable* Var = Context->FindVariable(Node->Data.Variable, Node->Data.bIsGlobal);
		if (!Var || Var->bIsArray || Var->Type != EStoryFlowVariableType::Enum) { Context->MarkReadFailure(); }
		Result = Var ? Var->Value.GetString() : TEXT("");
		// HTML parity: VAR GET on every data pull (see the boolean evaluator's arm)
		if (Var)
		{
			SF_EVAL_TRACE("VAR GET \"%s\" global=%s value=%s", *Var->Name, Node->Data.bIsGlobal ? TEXT("true") : TEXT("false"), *Var->Value.ToString());
		}
		break;
	}

	case EStoryFlowNodeType::EnumToString:
	{
		FString Input = EvaluateEnumInput(Node, StoryFlowHandles::In_Enum, Node->Data.Value.GetString());
		Result = Input;
		break;
	}

	case EStoryFlowNodeType::IntToEnum:
	{
		Result = EvaluateIntToEnum(Node);
		break;
	}

	case EStoryFlowNodeType::StringToEnum:
	{
		Result = EvaluateStringToEnum(Node);
		break;
	}

	// Asset variable getters return paths as strings
	case EStoryFlowNodeType::GetImage:
	case EStoryFlowNodeType::SetImage:
	{
		FStoryFlowVariable* Var = Context->FindVariable(Node->Data.Variable, Node->Data.bIsGlobal);
		if (!Var || Var->bIsArray || Var->Type != EStoryFlowVariableType::Image) { Context->MarkReadFailure(); }
		Result = Var ? Var->Value.GetString() : TEXT("");
		// HTML parity: VAR GET on every data pull (see the boolean evaluator's arm)
		if (Var)
		{
			SF_EVAL_TRACE("VAR GET \"%s\" global=%s value=%s", *Var->Name, Node->Data.bIsGlobal ? TEXT("true") : TEXT("false"), *Var->Value.ToString());
		}
		break;
	}

	case EStoryFlowNodeType::SetBackgroundImage:
	{
		// As an image source the node exposes the image it sets: connected
		// image input first, then the dropdown value (matches HTML runtime).
		Result = EvaluateStringInput(Node, StoryFlowHandles::In_ImageInput, Node->Data.Value.GetString());
		break;
	}

	case EStoryFlowNodeType::PlayAudio:
	{
		// Likewise the audio Play Audio plays: its wired audio input first, then the dropdown value
		Result = EvaluateStringInput(Node, StoryFlowHandles::In_AudioInput, Node->Data.Value.GetString());
		break;
	}

	case EStoryFlowNodeType::Dialogue:
	{
		// The Image, Audio and Character outputs give what the line showed, or, for a line not shown yet,
		// its pins evaluated now (HTML runtime: _cachedImage etc., then a fresh getXInput)
		FString Image, Audio, Character;
		const FNodeRuntimeState* Shown = Context->NodeRuntimeStates.Find(Node->Id);
		if (Shown && Shown->bHasDialogueInputs)
		{
			Image = Shown->DialogueImage;
			Audio = Shown->DialogueAudio;
			Character = Shown->DialogueCharacter;
		}
		else
		{
			EvaluateDialogueInputs(Node, Image, Audio, Character);
		}
		if (SourceHandle.EndsWith(StoryFlowHandles::Out_DialogueImage)) { Result = Image; }
		else if (SourceHandle.EndsWith(StoryFlowHandles::Out_DialogueAudio)) { Result = Audio; }
		else if (SourceHandle.EndsWith(StoryFlowHandles::Out_DialogueCharacter)) { Result = Character; }
		else { Context->MarkReadFailure(); }
		break;
	}

	case EStoryFlowNodeType::GetAudio:
	case EStoryFlowNodeType::SetAudio:
	{
		FStoryFlowVariable* Var = Context->FindVariable(Node->Data.Variable, Node->Data.bIsGlobal);
		if (!Var || Var->bIsArray || Var->Type != EStoryFlowVariableType::Audio) { Context->MarkReadFailure(); }
		Result = Var ? Var->Value.GetString() : TEXT("");
		// HTML parity: VAR GET on every data pull (see the boolean evaluator's arm)
		if (Var)
		{
			SF_EVAL_TRACE("VAR GET \"%s\" global=%s value=%s", *Var->Name, Node->Data.bIsGlobal ? TEXT("true") : TEXT("false"), *Var->Value.ToString());
		}
		break;
	}

	case EStoryFlowNodeType::GetCharacter:
	case EStoryFlowNodeType::SetCharacter:
	{
		FStoryFlowVariable* Var = Context->FindVariable(Node->Data.Variable, Node->Data.bIsGlobal);
		if (!Var || Var->bIsArray || Var->Type != EStoryFlowVariableType::Character) { Context->MarkReadFailure(); }
		Result = Var ? Var->Value.GetString() : TEXT("");
		// HTML parity: VAR GET on every data pull (see the boolean evaluator's arm)
		if (Var)
		{
			SF_EVAL_TRACE("VAR GET \"%s\" global=%s value=%s", *Var->Name, Node->Data.bIsGlobal ? TEXT("true") : TEXT("false"), *Var->Value.ToString());
		}
		break;
	}

	case EStoryFlowNodeType::GetStringArrayElement:
	{
		TArray<FStoryFlowVariant> Array = EvaluateStringArrayInput(Node, StoryFlowHandles::In_StringArray);
		int32 Index = EvaluateIntegerInput(Node, StoryFlowHandles::In_Integer, Node->Data.Value.GetInt(0));
		if (Index >= 0 && Index < Array.Num())
		{
			Result = Array[Index].GetString();
		}
		break;
	}

	case EStoryFlowNodeType::GetRandomStringArrayElement:
	{
		TArray<FStoryFlowVariant> Array = EvaluateStringArrayInput(Node, StoryFlowHandles::In_StringArray);
		if (Array.Num() > 0)
		{
			Result = Array[Context->RandomInt(0, Array.Num() - 1)].GetString();
		}
		break;
	}

	// Map op branches on the node's Data.ValueType (K/V in node data — see the
	// boolean evaluator's map arms for the pattern note). All string-family value
	// types (string/enum/image/character/audio) read through this evaluator —
	// enums included, mirroring scalar enum reads (EvaluateEnumInput delegates
	// here). Stored strings are returned VERBATIM; strings-table resolution for
	// string-typed map values is Task 7.
	case EStoryFlowNodeType::GetMapValue:
	{
		const FString& MapValueType = Node->Data.ValueType;
		if (MapValueType == TEXT("string") || MapValueType == TEXT("enum") || MapValueType == TEXT("image") ||
			MapValueType == TEXT("character") || MapValueType == TEXT("audio"))
		{
			FStoryFlowVariant Value;
			ComputeGetMapValue(Node, Value);
			Result = Value.GetString();
		}
		break;
	}

	case EStoryFlowNodeType::GetImageArrayElement:
	{
		TArray<FStoryFlowVariant> Array = EvaluateImageArrayInput(Node, StoryFlowHandles::In_ImageArray);
		int32 Index = EvaluateIntegerInput(Node, StoryFlowHandles::In_Integer, Node->Data.Value.GetInt(0));
		if (Index >= 0 && Index < Array.Num())
		{
			Result = Array[Index].GetString();
		}
		break;
	}

	case EStoryFlowNodeType::GetRandomImageArrayElement:
	{
		TArray<FStoryFlowVariant> Array = EvaluateImageArrayInput(Node, StoryFlowHandles::In_ImageArray);
		if (Array.Num() > 0)
		{
			Result = Array[Context->RandomInt(0, Array.Num() - 1)].GetString();
		}
		break;
	}

	case EStoryFlowNodeType::GetCharacterArrayElement:
	{
		TArray<FStoryFlowVariant> Array = EvaluateCharacterArrayInput(Node, StoryFlowHandles::In_CharacterArray);
		int32 Index = EvaluateIntegerInput(Node, StoryFlowHandles::In_Integer, Node->Data.Value.GetInt(0));
		if (Index >= 0 && Index < Array.Num())
		{
			Result = Array[Index].GetString();
		}
		break;
	}

	case EStoryFlowNodeType::GetRandomCharacterArrayElement:
	{
		TArray<FStoryFlowVariant> Array = EvaluateCharacterArrayInput(Node, StoryFlowHandles::In_CharacterArray);
		if (Array.Num() > 0)
		{
			Result = Array[Context->RandomInt(0, Array.Num() - 1)].GetString();
		}
		break;
	}

	case EStoryFlowNodeType::GetAudioArrayElement:
	{
		TArray<FStoryFlowVariant> Array = EvaluateAudioArrayInput(Node, StoryFlowHandles::In_AudioArray);
		int32 Index = EvaluateIntegerInput(Node, StoryFlowHandles::In_Integer, Node->Data.Value.GetInt(0));
		if (Index >= 0 && Index < Array.Num())
		{
			Result = Array[Index].GetString();
		}
		break;
	}

	case EStoryFlowNodeType::GetRandomAudioArrayElement:
	{
		TArray<FStoryFlowVariant> Array = EvaluateAudioArrayInput(Node, StoryFlowHandles::In_AudioArray);
		if (Array.Num() > 0)
		{
			Result = Array[Context->RandomInt(0, Array.Num() - 1)].GetString();
		}
		break;
	}

	// ForEach loop element access (string-valued). Current element from the
	// PERSISTENT loop fields, not the cache (survives the dialogue handler's
	// ClearEvaluationCache — see the integer arm).
	case EStoryFlowNodeType::ForEachStringLoop:
	case EStoryFlowNodeType::ForEachImageLoop:
	case EStoryFlowNodeType::ForEachCharacterLoop:
	case EStoryFlowNodeType::ForEachAudioLoop:
	{
		FNodeRuntimeState& LoopState = Context->GetNodeState(Node->Id);
		FStoryFlowVariant Element;
		if (LoopState.TryGetLoopElement(Element))
		{
			Result = Element.GetString();
		}
		break;
	}

	// forEachMap Key/Value (string-family) — discriminate by SourceHandle suffix
	// ("-key"/"-value"); reads come from the iteration snapshot, see the boolean
	// evaluator's ForEachMap arm for the full pattern note. All string-family
	// types read through this evaluator (enums delegate here via
	// EvaluateEnumInput, like the GetMapValue string arm above): keys cover
	// string/enum, values the full string/enum/image/character/audio family.
	// Stored strings returned VERBATIM here too — strings-table resolution for
	// string-typed map values is Task 7 (same treatment as the GetMapValue
	// string arm).
	case EStoryFlowNodeType::ForEachMap:
	{
		FNodeRuntimeState& LoopState = Context->GetNodeState(Node->Id);
		const FString& MapKeyType = Node->Data.KeyType;
		const FString& MapValueType = Node->Data.ValueType;
		if (SourceHandle.EndsWith(TEXT("-key")) &&
			(MapKeyType == TEXT("string") || MapKeyType == TEXT("enum")))
		{
			Result = LoopState.LoopKey.GetString();
		}
		else if (SourceHandle.EndsWith(TEXT("-value")) &&
			(MapValueType == TEXT("string") || MapValueType == TEXT("enum") || MapValueType == TEXT("image") ||
			 MapValueType == TEXT("character") || MapValueType == TEXT("audio")))
		{
			Result = LoopState.LoopValue.GetString();
		}
		break;
	}

	case EStoryFlowNodeType::RunScript:
	{
		bool bResolvedOutput = false;
		FNodeRuntimeState& RSState = Context->GetNodeState(Node->Id);
		if (RSState.bHasOutputValues && !SourceHandle.IsEmpty())
		{
			int32 OutIdx = SourceHandle.Find(TEXT("-out-"));
			if (OutIdx != INDEX_NONE)
			{
				FString VarId = SourceHandle.Mid(OutIdx + 5);
				FString VarName;
				for (const auto& Output : Node->Data.ScriptOutputs)
				{
					if (Output.Id == VarId)
					{
						if (!Output.bIsArray) { VarName = Output.Name; }
						break;
					}
				}
				if (!VarName.IsEmpty())
				{
					if (const FStoryFlowVariant* Val = RSState.OutputValues.Find(VarName))
					{
						bResolvedOutput = !Val->IsArray() && (Val->GetType() == EStoryFlowVariableType::String || Val->GetType() == EStoryFlowVariableType::Enum);
						Result = Val->GetString();
					}
				}
			}
		}
		if (!bResolvedOutput) { Context->MarkReadFailure(); }
		break;
	}

	case EStoryFlowNodeType::GetCharacterVar:
	case EStoryFlowNodeType::SetCharacterVar:
	{
		FString CharPath = ResolveCharacterTarget(Node);
		FStoryFlowVariant CharVal = Context->GetCharacterVariableValue(CharPath, Node->Data.VariableName);
		if (!CharVal.IsValid() || CharVal.IsArray() || (CharVal.GetType() != EStoryFlowVariableType::String && CharVal.GetType() != EStoryFlowVariableType::Enum)) { Context->MarkReadFailure(); }
		Result = CharVal.GetString();
		break;
	}

	// The two `.sfd` accessors — see TryReadDataAssetVariable.
	case EStoryFlowNodeType::GetDataAssetVariable:
	case EStoryFlowNodeType::SetDataAssetVariable:
	{
		FStoryFlowVariant DataAssetValue;
		if (TryReadDataAssetVariable(Node, DataAssetValue))
		{
			if (DataAssetValue.IsArray() || (DataAssetValue.GetType() != EStoryFlowVariableType::String && DataAssetValue.GetType() != EStoryFlowVariableType::Enum)) { Context->MarkReadFailure(); }
			Result = DataAssetValue.GetString();
		}
		break;
	}

	default:
		Context->MarkReadFailure();
		Result = TEXT("");
		break;
	}

	SF_EVAL_TRACE("EVAL %s %s result=%s", *Node->Id, *Node->TypeString, *Result);

	return Result;
}

// ============================================================================
// Enum Evaluation
// ============================================================================

FString FStoryFlowEvaluator::EvaluateEnumInput(FStoryFlowNode* Node, const FString& HandleSuffix, const FString& Fallback)
{
	// Enums are stored as strings
	return EvaluateStringInput(Node, HandleSuffix, Fallback);
}

FString FStoryFlowEvaluator::EvaluateIntToEnum(FStoryFlowNode* Node)
{
	// Unwired: the empty value, not the list's first one. The HTML runtime answers '' before it looks for a list
	if (!Context->FindInputEdge(Node->Id, StoryFlowHandles::In_Integer))
	{
		return TEXT("");
	}
	int32 Input = EvaluateIntegerInput(Node, StoryFlowHandles::In_Integer, Node->Data.Value.GetInt(0));
	TArray<FString> EnumValues = ResolveConversionEnumValues(Node);
	if (EnumValues.Num() == 0)
	{
		return TEXT("");
	}
	int32 ClampedIndex = FMath::Clamp(Input, 0, EnumValues.Num() - 1);
	return EnumValues[ClampedIndex];
}

FString FStoryFlowEvaluator::EvaluateStringToEnum(FStoryFlowNode* Node)
{
	// Unwired: the empty value, not the list's first one. The HTML runtime answers '' before it looks for a list
	if (!Context->FindInputEdge(Node->Id, StoryFlowHandles::In_String))
	{
		return TEXT("");
	}
	FString Input = EvaluateStringInput(Node, StoryFlowHandles::In_String, Node->Data.Value.GetString());
	TArray<FString> EnumValues = ResolveConversionEnumValues(Node);
	// An exact match, as enumValues.includes is. TArray::Contains compares FStrings ignoring case
	if (EnumValues.ContainsByPredicate([&Input](const FString& Value) { return Value.Equals(Input, ESearchCase::CaseSensitive); }))
	{
		return Input;
	}
	return EnumValues.Num() > 0 ? EnumValues[0] : TEXT("");
}

TArray<FString> FStoryFlowEvaluator::ResolveConversionEnumValues(FStoryFlowNode* Node)
{
	// Values stored on the conversion node itself win when present.
	if (Node->Data.EnumValues.Num() > 0)
	{
		return Node->Data.EnumValues;
	}

	// Editor exports store no data on conversion nodes - mirror the HTML
	// runtime and resolve the values from the node the enum output feeds:
	// the target's variable for getEnum/setEnum, otherwise the target node's
	// own enumValues.
	UStoryFlowScriptAsset* Script = Context ? Context->CurrentScript.Get() : nullptr;
	if (!Script)
	{
		return TArray<FString>();
	}

	// Only the first enum wire, in connection order, as the editor's edges.find takes it: the list comes from
	// that wire's target or from nowhere, never from a later wire
	const FString EnumOutPrefix = StoryFlowHandles::Source(Node->Id, StoryFlowHandles::Out_Enum);
	for (const FStoryFlowConnection* Conn : Script->GetEdgesFromSource(Node->Id))
	{
		if (!Conn || !Conn->SourceHandle.StartsWith(EnumOutPrefix, ESearchCase::CaseSensitive))
		{
			continue;
		}
		FStoryFlowNode* TargetNode = Context->GetNode(Conn->Target);
		if (!TargetNode)
		{
			break;
		}
		if (TargetNode->Type == EStoryFlowNodeType::GetEnum || TargetNode->Type == EStoryFlowNodeType::SetEnum)
		{
			FStoryFlowVariable* Variable = Context->FindVariable(TargetNode->Data.Variable, TargetNode->Data.bIsGlobal);
			if (Variable && Variable->EnumValues.Num() > 0)
			{
				return Variable->EnumValues;
			}
		}
		if (TargetNode->Data.EnumValues.Num() > 0)
		{
			return TargetNode->Data.EnumValues;
		}
		break;
	}

	return TArray<FString>();
}

// ============================================================================
// Array Evaluation
// ============================================================================

TArray<FStoryFlowVariant> FStoryFlowEvaluator::EvaluateArrayInputGeneric(FStoryFlowNode* Node, const FString& HandleSuffix, EStoryFlowNodeType ExpectedGetArrayType)
{
	if (!Context || !Node)
	{
		return TArray<FStoryFlowVariant>();
	}

	const FStoryFlowConnection* Edge = Context->FindInputEdge(Node->Id, HandleSuffix);
	if (!Edge)
	{
		return TArray<FStoryFlowVariant>();
	}

	const EStoryFlowVariableType ExpectedType = ParseVariableType(HandleSuffix.Left(HandleSuffix.Find(TEXT("-array"))));
	FStoryFlowNode* SourceNode = Context->GetNode(Edge->Source);
	if (!SourceNode)
	{
		Context->MarkReadFailure();
		return TArray<FStoryFlowVariant>();
	}

	Context->RefreshSharedState();

	// Forward-compat: warn (once) and fall through to empty-array default if
	// the source node is a type the plugin does not understand.
	MaybeWarnUnknownNode(SourceNode);

	// Handle array outputs returned by completed Run Script calls.
	if (SourceNode->Type == EStoryFlowNodeType::RunScript)
	{
		FNodeRuntimeState& RunScriptState = Context->GetNodeState(SourceNode->Id);

		if (!RunScriptState.bHasOutputValues)
		{
			Context->MarkReadFailure();
			return TArray<FStoryFlowVariant>();
		}

		const int32 OutIndex = Edge->SourceHandle.Find(TEXT("-out-"));
		if (OutIndex == INDEX_NONE)
		{
			Context->MarkReadFailure();
			return TArray<FStoryFlowVariant>();
		}

		const FString OutputId = Edge->SourceHandle.Mid(OutIndex + 5);
		FString OutputName;

		for (const auto& Output : SourceNode->Data.ScriptOutputs)
		{
			if (Output.Id == OutputId)
			{
				if (!Output.bIsArray || ParseVariableType(Output.Type) != ExpectedType) { Context->MarkReadFailure(); }
				OutputName = Output.Name;
				break;
			}
		}

		if (const FStoryFlowVariant* OutputValue = RunScriptState.OutputValues.Find(OutputName))
		{
			if (ExpectedType == EStoryFlowVariableType::DataAsset)
			{
				const auto* Actual = RunScriptState.OutputDeclarations.Find(OutputName);
				if ((Actual && (Actual->Key != ExpectedType || !Actual->Value)) || !OutputValue->IsArray() || OutputValue->GetType() != ExpectedType
					|| OutputValue->GetArray().ContainsByPredicate([](const FStoryFlowVariant& Element) { return Element.IsArray() || Element.GetType() != EStoryFlowVariableType::DataAsset; }))
				{
					Context->MarkReadFailure();
					return {};
				}
			}
			return OutputValue->GetArray();
		}

		Context->MarkReadFailure();
		return TArray<FStoryFlowVariant>();
	}

	// Handle getCharacterVar/setCharacterVar nodes that can return arrays
	if (SourceNode->Type == EStoryFlowNodeType::GetCharacterVar || SourceNode->Type == EStoryFlowNodeType::SetCharacterVar)
	{
		FString CharPath = ResolveCharacterTarget(SourceNode);
		FStoryFlowVariant CharVal = Context->GetCharacterVariableValue(CharPath, SourceNode->Data.VariableName);
		const FStoryFlowVariable* CharacterVariable = Context->FindCharacterVariable(CharPath, SourceNode->Data.VariableName);
		if (!CharVal.IsValid() || !CharVal.IsArray() || !CharacterVariable || !CharacterVariable->bIsArray || CharacterVariable->Type != ExpectedType) { Context->MarkReadFailure(); }
		return CharVal.GetArray();
	}

	// A `.sfd` accessor bound to an ARRAY variable. Placed BEFORE the ExpectedGetArrayType gate
	// and the name lookup at the tail: an accessor carries no isGlobal and its Data.Variable is
	// the `.sfd` variable's display NAME, so falling through would read a same-named LOCAL script
	// array instead. The value is already a copy (the store copies on read), so nothing
	// downstream can reach the seed through it. Degraded bindings answer the empty-array default
	// after warning once (contract §6).
	if (IsDataAssetAccessor(SourceNode->Type))
	{
		FStoryFlowVariant DataAssetValue;
		if (SourceNode->Data.bIsArray && ParseVariableType(SourceNode->Data.VariableType) == ExpectedType && TryReadDataAssetVariable(SourceNode, DataAssetValue))
		{
			return DataAssetValue.GetArray();
		}
		Context->MarkReadFailure();
		return TArray<FStoryFlowVariant>();
	}

	// Get Variable Names (contract §11.1): the names the wired asset's chain DECLARES, as a
	// string array. The asset arrives over the wire exactly as it does for the bound accessors
	// (ResolveDataAssetId — the wire is the binding), and the list itself is the store's
	// (StoryFlowDataAssets::VariableNames), derived from the SAME chain walk the resolver uses,
	// so the list can never disagree with what an accessor then reads. Every degraded shape —
	// an unwired pin, a dead ref, an unknown asset, an absent store — answers the empty array
	// SILENTLY: the node has no variableId to be degraded about, so the §6 ladder does not
	// apply, and the reference implementation warns nothing here either.
	if (SourceNode->Type == EStoryFlowNodeType::GetDataAssetVariableNames)
	{
		if (ExpectedType != EStoryFlowVariableType::String) { Context->MarkReadFailure(); return {}; }
		TArray<FStoryFlowVariant> Names;
		for (const FString& Name : Context->GetDataAssetVariableNames(Context->ResolveDataAssetId(*SourceNode)))
		{
			Names.Add(FStoryFlowVariant::FromString(Name));
		}
		return Names;
	}

	// mapKeys / mapValues: pure ops that project a map into an array. Recomputed
	// fresh on every pull — maps mutate in place, so a cached output would go
	// stale (the HTML runtime recomputes these inline too). Entries are already
	// typed variants (Int32 or string keys; per-ValueType values). Validate the
	// projected element type even when empty; enum projections expose strings.
	if (SourceNode->Type == EStoryFlowNodeType::MapKeys || SourceNode->Type == EStoryFlowNodeType::MapValues)
	{
		EStoryFlowVariableType ProjectedType = ParseVariableType(SourceNode->Type == EStoryFlowNodeType::MapKeys ? SourceNode->Data.KeyType : SourceNode->Data.ValueType);
		if (ProjectedType == EStoryFlowVariableType::Enum) { ProjectedType = EStoryFlowVariableType::String; }
		if (ProjectedType != ExpectedType)
		{
			Context->MarkReadFailure();
			return {};
		}
		TArray<FStoryFlowVariant> Result;
		if (const TArray<FStoryFlowMapEntry>* Map = EvaluateMapInput(SourceNode, TEXT("1")))
		{
			Result.Reserve(Map->Num());
			for (const FStoryFlowMapEntry& Entry : *Map)
			{
				const FStoryFlowVariant& Element = SourceNode->Type == EStoryFlowNodeType::MapKeys ? Entry.Key : Entry.Value;
				Result.Add(Element.GetType() == EStoryFlowVariableType::Enum ? FStoryFlowVariant::FromString(Element.GetString()) : Element);
			}
		}
		return Result;
	}

	// Handle array modify nodes (add/remove/clear) that output their result array.
	// These nodes store their result in CachedOutput rather than a variable field.
	if (ArrayModifyElementType(SourceNode->Type) != EStoryFlowVariableType::None)
	{
		FNodeRuntimeState& State = Context->GetNodeState(SourceNode->Id);
		if (State.bHasCachedOutput && State.CachedOutput.IsArray() && ArrayModifyElementType(SourceNode->Type) == ExpectedType)
		{
			return State.CachedOutput.GetArray();
		}
		Context->MarkReadFailure();
		return TArray<FStoryFlowVariant>();
	}

	if (SourceNode->Type != ExpectedGetArrayType && SourceNode->Type != SetArrayTwinOf(ExpectedGetArrayType))
	{
		Context->MarkReadFailure();
		return TArray<FStoryFlowVariant>();
	}

	FStoryFlowVariable* Var = Context->FindVariable(SourceNode->Data.Variable, SourceNode->Data.bIsGlobal);
	if (Var && Var->bIsArray && Var->Type == ExpectedType)
	{
		return Var->Value.GetArray();
	}

	Context->MarkReadFailure();
	return TArray<FStoryFlowVariant>();
}

TArray<FStoryFlowVariant> FStoryFlowEvaluator::EvaluateBoolArrayInput(FStoryFlowNode* Node, const FString& HandleSuffix)
{
	return EvaluateArrayInputGeneric(Node, HandleSuffix, EStoryFlowNodeType::GetBoolArray);
}

TArray<FStoryFlowVariant> FStoryFlowEvaluator::EvaluateIntArrayInput(FStoryFlowNode* Node, const FString& HandleSuffix)
{
	return EvaluateArrayInputGeneric(Node, HandleSuffix, EStoryFlowNodeType::GetIntArray);
}

TArray<FStoryFlowVariant> FStoryFlowEvaluator::EvaluateFloatArrayInput(FStoryFlowNode* Node, const FString& HandleSuffix)
{
	return EvaluateArrayInputGeneric(Node, HandleSuffix, EStoryFlowNodeType::GetFloatArray);
}

TArray<FStoryFlowVariant> FStoryFlowEvaluator::EvaluateStringArrayInput(FStoryFlowNode* Node, const FString& HandleSuffix)
{
	return EvaluateArrayInputGeneric(Node, HandleSuffix, EStoryFlowNodeType::GetStringArray);
}

TArray<FStoryFlowVariant> FStoryFlowEvaluator::EvaluateImageArrayInput(FStoryFlowNode* Node, const FString& HandleSuffix)
{
	return EvaluateArrayInputGeneric(Node, HandleSuffix, EStoryFlowNodeType::GetImageArray);
}

TArray<FStoryFlowVariant> FStoryFlowEvaluator::EvaluateDataAssetArrayInput(FStoryFlowNode* Node, const FString& HandleSuffix)
{
	return EvaluateArrayInputGeneric(Node, HandleSuffix, EStoryFlowNodeType::GetDataAssetRefArray);
}

TArray<FStoryFlowVariant> FStoryFlowEvaluator::EvaluateCharacterArrayInput(FStoryFlowNode* Node, const FString& HandleSuffix)
{
	return EvaluateArrayInputGeneric(Node, HandleSuffix, EStoryFlowNodeType::GetCharacterArray);
}

TArray<FStoryFlowVariant> FStoryFlowEvaluator::EvaluateAudioArrayInput(FStoryFlowNode* Node, const FString& HandleSuffix)
{
	return EvaluateArrayInputGeneric(Node, HandleSuffix, EStoryFlowNodeType::GetAudioArray);
}

// ============================================================================
// Map Evaluation
// ============================================================================

TArray<FStoryFlowMapEntry>* FStoryFlowEvaluator::EvaluateMapInput(FStoryFlowNode* Node, const FString& OptionId)
{
	FStoryFlowVariable* Var = ResolveMapInputVariable(Node, OptionId);
	if (Context && Context->bCaptureReadFailures && Var && Node
		&& (Var->KeyType != ParseVariableType(Node->Data.KeyType) || Var->ValueType != ParseVariableType(Node->Data.ValueType)))
	{
		Context->MarkReadFailure();
	}
	return Var ? &Var->Value.GetMapMutable() : nullptr;
}

FStoryFlowVariable* FStoryFlowEvaluator::ResolveMapInputVariable(FStoryFlowNode* Node, const FString& OptionId, EMapSourceKind* OutSourceKind)
{
	if (!Context || !Node)
	{
		if (OutSourceKind)
		{
			*OutSourceKind = EMapSourceKind::Unresolved;
		}
		return nullptr;
	}

	// Map handles bake the key/value types into the handle ID:
	// "target-{nodeId}-map-{keyType}-{valueType}-{optionId}". Catalog map op
	// nodes carry K/V in NODE DATA — without them the input handle cannot be
	// built, so resolution fails to defaults (warn once per node).
	if (Node->Data.KeyType.IsEmpty() || Node->Data.ValueType.IsEmpty())
	{
		MaybeWarnMissingMapTypes(Node);
		if (OutSourceKind)
		{
			*OutSourceKind = EMapSourceKind::Unresolved;
		}
		return nullptr;
	}

	return ResolveMapInputVariableByHandle(Node, StoryFlowHandles::In_Map(Node->Data.KeyType, Node->Data.ValueType, OptionId), OutSourceKind);
}

FStoryFlowVariable* FStoryFlowEvaluator::ResolveMapInputVariableByHandle(FStoryFlowNode* Node, const FString& HandleSuffix, EMapSourceKind* OutSourceKind)
{
	// Reset the out-kind up front so it is deterministic even on null return
	// (callers must not read a stale value).
	if (OutSourceKind)
	{
		*OutSourceKind = EMapSourceKind::Unresolved;
	}

	if (!Context || !Node)
	{
		return nullptr;
	}

	const FStoryFlowConnection* Edge = Context->FindInputEdge(Node->Id, HandleSuffix);
	if (!Edge)
	{
		return nullptr;
	}

	FStoryFlowNode* SourceNode = Context->GetNode(Edge->Source);

	// Walk upstream through chained mutators (mirrors the HTML runtime's
	// evaluateMapFromNode chain arm): a mutator mutates the origin variable's
	// live storage in place, so its map output follows its own map input ("2") unless
	// execution retained a detached result below —
	// follow that edge until a terminal variable-bound node. Bounded to defend
	// against cyclic graphs (HTML recursion has no guard; we fail to unresolved).
	int32 Hops = 0;
	while (SourceNode &&
		(SourceNode->Type == EStoryFlowNodeType::SetMapValue ||
		 SourceNode->Type == EStoryFlowNodeType::RemoveMapKey ||
		 SourceNode->Type == EStoryFlowNodeType::ClearMap))
	{
		FNodeRuntimeState& State = Context->GetNodeState(SourceNode->Id);
		if (State.bHasMapExecutionOutput)
		{
			if (OutSourceKind) { *OutSourceKind = EMapSourceKind::ExecutionOutput; }
			return &State.MapExecutionOutput;
		}
		if (++Hops > STORYFLOW_MAX_EVALUATION_DEPTH)
		{
			UE_LOG(LogStoryFlow, Warning, TEXT("StoryFlow: Map mutator chain too deep at node %s - possible cycle"), *SourceNode->Id);
			Context->MarkReadFailure();
			return nullptr;
		}
		if (SourceNode->Data.KeyType.IsEmpty() || SourceNode->Data.ValueType.IsEmpty())
		{
			MaybeWarnMissingMapTypes(SourceNode);
			Context->MarkReadFailure();
			return nullptr;
		}
		const FString UpstreamSuffix = StoryFlowHandles::In_Map(SourceNode->Data.KeyType, SourceNode->Data.ValueType, TEXT("2"));
		const FStoryFlowConnection* UpstreamEdge = Context->FindInputEdge(SourceNode->Id, UpstreamSuffix);
		if (!UpstreamEdge)
		{
			Context->MarkReadFailure();
			return nullptr;
		}
		Edge = UpstreamEdge; // keep the terminal edge — its SourceHandle carries the runScript "-out-" UUID
		SourceNode = Context->GetNode(UpstreamEdge->Source);
	}

	if (!SourceNode)
	{
		Context->MarkReadFailure();
		return nullptr;
	}

	Context->RefreshSharedState();

	// Forward-compat: warn (once) and fall through to unresolved if the terminal
	// node is a type the plugin does not understand.
	MaybeWarnUnknownNode(SourceNode);

	switch (SourceNode->Type)
	{
	case EStoryFlowNodeType::GetMap:
	case EStoryFlowNodeType::SetMap:
	{
		// Resolve the bound variable and return it with LIVE map storage
		// established. Maps alias: mutators write through this storage and every
		// later read must observe the change, so never hand out a copy here.
		FStoryFlowVariable* Var = Context->FindVariable(SourceNode->Data.Variable, SourceNode->Data.bIsGlobal);
		if (Var && Var->Type == EStoryFlowVariableType::Map)
		{
			if (!Var->Value.IsMap())
			{
				// Variable imported without an initial value — establish the map
				// type so the returned storage is correctly typed for mutation.
				Var->Value.SetMap(TArray<FStoryFlowMapEntry>());
			}
			if (OutSourceKind)
			{
				*OutSourceKind = SourceNode->Data.bIsGlobal ? EMapSourceKind::GlobalVariable : EMapSourceKind::ScriptVariable;
			}
			return Var;
		}
		Context->MarkReadFailure();
		return nullptr;
	}

	case EStoryFlowNodeType::GetCharacterVar:
	case EStoryFlowNodeType::SetCharacterVar:
	{
		// Map-typed character variables resolve to the character's LIVE runtime
		// variable (the subsystem's mutable copy) — fine for pure reads, which
		// are observably identical on live vs copy and stay zero-copy. But the
		// cross-runtime contract makes charvar-sourced chains READ-ONLY (the
		// HTML runtime hands mutators a throwaway snapshot; setMap snapshots
		// rather than aliases), so the CharacterVariable kind flags the arm and
		// mutating/aliasing callers must honor it. Same CharacterPath +
		// VariableName lookup the scalar charvar evaluators use: wired
		// character input wins over the inline dropdown path.
		if (SourceNode->Data.VariableType != TEXT("map"))
		{
			Context->MarkReadFailure();
			return nullptr;
		}
		FString CharPath = ResolveCharacterTarget(SourceNode);
		FStoryFlowVariable* Var = Context->FindCharacterVariable(CharPath, SourceNode->Data.VariableName);
		if (Var && Var->Type == EStoryFlowVariableType::Map)
		{
			if (!Var->Value.IsMap())
			{
				// Variable imported without an initial value — establish the map
				// type so the returned storage is correctly typed for reads
				// (charvar chains are read-only; see the CharacterVariable kind above).
				Var->Value.SetMap(TArray<FStoryFlowMapEntry>());
			}
			if (OutSourceKind)
			{
				*OutSourceKind = EMapSourceKind::CharacterVariable;
			}
			return Var;
		}
		Context->MarkReadFailure();
		return nullptr;
	}

	case EStoryFlowNodeType::GetDataAssetVariable:
	case EStoryFlowNodeType::SetDataAssetVariable:
	{
		// A map-typed `.sfd` accessor resolves to a DETACHED SNAPSHOT parked on the node's
		// runtime state, never to live store storage: the store copies on read by contract §3,
		// and handing a mutator a pointer into the seed is exactly what that rule forbids. HTML
		// parity is exact — evaluateMapFromNode builds a fresh Map from the `.sfd` entry list, so
		// the DataAsset kind makes mutators retain a detached execution result for explicit
		// writeback instead of modifying the source store.
		//
		// The snapshot is refreshed on EVERY resolution, which is the map twin of the boolean
		// arm's never-memoize rule: overlay writes and ancestor cascades must be visible on the
		// next read.
		FNodeRuntimeState& DataAssetState = Context->GetNodeState(SourceNode->Id);
		FStoryFlowVariant DataAssetValue;
		if (SourceNode->Data.VariableType != TEXT("map") || !TryReadDataAssetVariable(SourceNode, DataAssetValue))
		{
			Context->MarkReadFailure();
			return nullptr;
		}
		DataAssetState.DataAssetMapSnapshot.Id = SourceNode->Data.VariableId;
		DataAssetState.DataAssetMapSnapshot.Name = SourceNode->Data.VariableName;
		DataAssetState.DataAssetMapSnapshot.Type = EStoryFlowVariableType::Map;
		DataAssetState.DataAssetMapSnapshot.KeyType = ParseVariableType(SourceNode->Data.KeyType);
		DataAssetState.DataAssetMapSnapshot.ValueType = ParseVariableType(SourceNode->Data.ValueType);
		// SetMap, not assignment of the variant: an unresolved-but-declared read could be
		// non-map-typed, and every reader below expects established map storage.
		DataAssetState.DataAssetMapSnapshot.Value.SetMap(DataAssetValue.GetMap());
		if (OutSourceKind)
		{
			*OutSourceKind = EMapSourceKind::DataAsset;
		}
		return &DataAssetState.DataAssetMapSnapshot;
	}

	case EStoryFlowNodeType::RunScript:
	{
		// runScript map outputs: the HTML runtime's evaluateMapFromNode reads
		// _outputValues[uuid] and CONVERTS entry arrays to a fresh Map at the
		// read site — observable semantics are a DETACHED snapshot crossing the
		// boundary. HandleEnd stores map-typed outputs as DETACHED variables in
		// MapOutputVariables (keyed by Name), so this arm resolves against that
		// and flags the source READ-ONLY like charvar chains (mutating a dead
		// invocation's output requires explicit writeback; mutations retain a separate
		// execution result). Missing outputs resolve to nullptr,
		// which readers treat as empty and HandleSetMap wipes to a fresh empty
		// map — both match HTML's "missing _outputValues returns empty Map" pin.
		FNodeRuntimeState& RSState = Context->GetNodeState(SourceNode->Id);
		if (!RSState.bHasOutputValues || Edge->SourceHandle.IsEmpty())
		{
			Context->MarkReadFailure();
			return nullptr;
		}
		const int32 OutIdx = Edge->SourceHandle.Find(TEXT("-out-"));
		if (OutIdx == INDEX_NONE)
		{
			Context->MarkReadFailure();
			return nullptr;
		}
		const FString VarId = Edge->SourceHandle.Mid(OutIdx + 5); // UUID from handle
		// Map UUID to variable Name via ScriptOutputs (MapOutputVariables is keyed by Name)
		FString VarName;
		for (const auto& Output : SourceNode->Data.ScriptOutputs)
		{
			if (Output.Id == VarId)
			{
				VarName = Output.Name;
				break;
			}
		}
		if (VarName.IsEmpty())
		{
			Context->MarkReadFailure();
			return nullptr;
		}
		FStoryFlowVariable* Var = RSState.MapOutputVariables.Find(VarName);
		if (Var && Var->Type == EStoryFlowVariableType::Map)
		{
			if (!Var->Value.IsMap())
			{
				// Output captured without established storage — type it for reads
				// (runScript-output chains are read-only; see above).
				Var->Value.SetMap(TArray<FStoryFlowMapEntry>());
			}
			if (OutSourceKind)
			{
				*OutSourceKind = EMapSourceKind::RunScriptOutput;
			}
			return Var;
		}
		Context->MarkReadFailure();
		return nullptr;
	}

	default:
		Context->MarkReadFailure();
		return nullptr;
	}
}

FStoryFlowVariant FStoryFlowEvaluator::EvaluateMapOpKeyInput(FStoryFlowNode* Node, const FString& OptionId)
{
	// Key inputs are typed by the node's keyType: "target-{nodeId}-{keyType}-{optionId}".
	// Wired input wins; inline Data.MapKey (coerced off the declared keyType at
	// import) is the fallback.
	FStoryFlowVariant Key;
	if (!Context || !Node)
	{
		return Key;
	}

	const FString HandleSuffix = FString::Printf(TEXT("%s-%s"), *Node->Data.KeyType, *OptionId);
	if (Node->Data.KeyType == TEXT("integer"))
	{
		Key.SetInt(EvaluateIntegerInput(Node, HandleSuffix, Node->Data.MapKey.GetInt(0)));
	}
	else
	{
		// string and enum keys both flow through the string evaluator
		Key.SetString(EvaluateStringInput(Node, HandleSuffix, Node->Data.MapKey.GetString()));
	}
	return Key;
}

FStoryFlowVariant FStoryFlowEvaluator::EvaluateMapOpValueInput(FStoryFlowNode* Node, const FString& OptionId)
{
	// Value inputs are typed by the node's valueType: "target-{nodeId}-{valueType}-{optionId}".
	// Wired input wins; inline Data.MapInlineValue (typed off the declared valueType
	// at import) is the fallback. Mirrors the HTML runtime's getMapOpValueInput.
	FStoryFlowVariant Value;
	if (!Context || !Node)
	{
		return Value;
	}

	const FString& ValueType = Node->Data.ValueType;
	const FString HandleSuffix = FString::Printf(TEXT("%s-%s"), *ValueType, *OptionId);
	if (ValueType == TEXT("boolean"))
	{
		Value.SetBool(EvaluateBooleanInput(Node, HandleSuffix, Node->Data.MapInlineValue.GetBool(false)));
	}
	else if (ValueType == TEXT("integer"))
	{
		Value.SetInt(EvaluateIntegerInput(Node, HandleSuffix, Node->Data.MapInlineValue.GetInt(0)));
	}
	else if (ValueType == TEXT("float"))
	{
		Value.SetFloat(EvaluateFloatInput(Node, HandleSuffix, Node->Data.MapInlineValue.GetFloat(0.0f)));
	}
	else if (ValueType == TEXT("dataAsset"))
	{
		Value.SetDataAsset(EvaluateStringInput(Node, HandleSuffix, Node->Data.MapInlineValue.GetString()));
	}
	else if (ValueType == TEXT("enum"))
	{
		Value.SetEnum(EvaluateEnumInput(Node, HandleSuffix, Node->Data.MapInlineValue.GetString()));
	}
	else if (ValueType == TEXT("string"))
	{
		Value.SetString(EvaluateStringInput(Node, HandleSuffix, Context->GetString(Node->Data.MapInlineValue.GetString())));
	}
	else
	{
		// Asset identifiers remain raw; only authored string literals resolve through localization.
		Value.SetString(EvaluateStringInput(Node, HandleSuffix, Node->Data.MapInlineValue.GetString()));
	}
	return Value;
}

int32 FStoryFlowEvaluator::FindMapEntryByKey(const TArray<FStoryFlowMapEntry>& Entries, const FString& KeyType, const FStoryFlowVariant& Key)
{
	// Integer keys compare as Int32; string/enum keys as exact (case-sensitive) strings
	if (KeyType == TEXT("integer"))
	{
		const int32 KeyInt = Key.GetInt(0);
		return Entries.IndexOfByPredicate([KeyInt](const FStoryFlowMapEntry& Entry) { return Entry.Key.GetInt(0) == KeyInt; });
	}
	const FString KeyString = Key.GetString();
	return Entries.IndexOfByPredicate([&KeyString](const FStoryFlowMapEntry& Entry) { return Entry.Key.GetString().Equals(KeyString); });
}

bool FStoryFlowEvaluator::ComputeGetMapValue(FStoryFlowNode* Node, FStoryFlowVariant& OutValue)
{
	// Mirrors the HTML runtime's computeGetMapValue: resolve the key (input "2"
	// / inline fallback) FIRST — the map pointer may alias node-state storage
	// that any further evaluation can relocate — then resolve the map (input
	// "1") and consume it immediately. Miss/unresolved leaves OutValue
	// untouched and returns IsValid=false.
	const FStoryFlowVariant Key = EvaluateMapOpKeyInput(Node, TEXT("2"));
	const TArray<FStoryFlowMapEntry>* Map = EvaluateMapInput(Node, TEXT("1"));
	if (!Map)
	{
		return false;
	}
	const int32 EntryIndex = FindMapEntryByKey(*Map, Node->Data.KeyType, Key);
	if (EntryIndex != INDEX_NONE)
	{
		OutValue = (*Map)[EntryIndex].Value;
		return true;
	}
	return false;
}

// ============================================================================
// Boolean Chain Processing
// ============================================================================

void FStoryFlowEvaluator::ProcessBooleanChain(FStoryFlowNode* Node)
{
	if (!Node || !Context)
	{
		return;
	}

	// Use depth guard to prevent infinite recursion
	bool bDepthValid;
	FDepthGuard Guard(Context->EvaluationDepth, STORYFLOW_MAX_EVALUATION_DEPTH, bDepthValid);
	if (!bDepthValid)
	{
		return;
	}

	FNodeRuntimeState& NodeState = Context->GetNodeState(Node->Id);

	switch (Node->Type)
	{
	case EStoryFlowNodeType::NotBool:
	{
		// Process input first
		if (const FStoryFlowConnection* InputEdge = Context->FindInputEdge(Node->Id, StoryFlowHandles::In_Boolean))
		{
			if (FStoryFlowNode* SourceNode = Context->GetNode(InputEdge->Source))
			{
				ProcessBooleanChain(SourceNode);
			}
		}
		// Then evaluate
		bool Input = EvaluateBooleanInput(Node, StoryFlowHandles::In_Boolean, Node->Data.Value.GetBool(false));
		// Re-taken after the two calls above, for the reason EvaluateBooleanFromNode's tail
		// spells out: either can add a node state, and a TMap rehash turns the reference held
		// since the top of this function into a pointer at freed memory.
		FNodeRuntimeState& NotState = Context->GetNodeState(Node->Id);
		NotState.CachedOutput.SetBool(!Input);
		NotState.bHasCachedOutput = true;
		break;
	}

	case EStoryFlowNodeType::AndBool:
	case EStoryFlowNodeType::OrBool:
	case EStoryFlowNodeType::EqualBool:
	{
		// Process both inputs recursively
		if (const FStoryFlowConnection* Edge1 = Context->FindInputEdge(Node->Id, StoryFlowHandles::In_Boolean1))
		{
			if (FStoryFlowNode* Source1 = Context->GetNode(Edge1->Source))
			{
				ProcessBooleanChain(Source1);
			}
		}
		if (const FStoryFlowConnection* Edge2 = Context->FindInputEdge(Node->Id, StoryFlowHandles::In_Boolean2))
		{
			if (FStoryFlowNode* Source2 = Context->GetNode(Edge2->Source))
			{
				ProcessBooleanChain(Source2);
			}
		}
		break;
	}

	case EStoryFlowNodeType::Branch:
	{
		// Process condition input
		if (const FStoryFlowConnection* CondEdge = Context->FindInputEdge(Node->Id, StoryFlowHandles::In_BooleanCondition))
		{
			if (FStoryFlowNode* CondNode = Context->GetNode(CondEdge->Source))
			{
				ProcessBooleanChain(CondNode);
			}
		}
		break;
	}

	case EStoryFlowNodeType::RunScript:
	{
		// RunScript nodes need the real SourceHandle to extract the output variable ID.
		// Just clear the cache here so the subsequent EvaluateBooleanFromNode (called with
		// the correct SourceHandle from EvaluateBooleanInput) gets a fresh evaluation.
		NodeState.bHasCachedOutput = false;
		NodeState.CachedOutput.Reset();
		break;
	}

	case EStoryFlowNodeType::ForEachMap:
	{
		// ForEachMap needs the real SourceHandle to discriminate "-key"/"-value" —
		// the default arm's empty-handle evaluation would cache false and poison
		// the real read. No-op: the subsequent EvaluateBooleanFromNode (with the
		// correct SourceHandle) evaluates fresh — the loop handler clears the
		// evaluation cache at the start of every iteration.
		break;
	}

	case EStoryFlowNodeType::ForEachBoolLoop:
	{
		// The boolean evaluator's ForEachBoolLoop arm reads the element from the
		// PERSISTENT loop fields (TryGetLoopElement), so no pre-pass work is needed —
		// and the default arm below would still wipe the warm element cache the loop
		// handler set for this iteration. Leave the cache untouched.
		break;
	}

	default:
	{
		// For any other type that produces a boolean (comparisons, array contains, type conversions, etc.),
		// clear cached output first to force fresh evaluation (matches HTML runtime which always overwrites cache).
		NodeState.bHasCachedOutput = false;
		NodeState.CachedOutput.Reset();
		EvaluateBooleanFromNode(Node, TEXT(""), TEXT(""));
		break;
	}
	}
}

bool FStoryFlowEvaluator::EvaluateOptionVisibility(FStoryFlowNode* DialogueNode, const FString& OptionId)
{
	if (!DialogueNode || !Context)
	{
		return true; // Default to visible
	}

	// Check if there's a visibility connection for this option
	FString HandleSuffix = FString::Printf(TEXT("boolean-%s"), *OptionId);
	const FStoryFlowConnection* Edge = Context->FindInputEdge(DialogueNode->Id, HandleSuffix);

	if (!Edge)
	{
		return true; // No visibility connection means always visible
	}

	FStoryFlowNode* SourceNode = Context->GetNode(Edge->Source);
	if (!SourceNode)
	{
		return true;
	}

	// Process the boolean chain to ensure all values are cached
	ProcessBooleanChain(SourceNode);

	// Evaluate the visibility
	return EvaluateBooleanFromNode(SourceNode, DialogueNode->Id, Edge->SourceHandle);
}

void FStoryFlowEvaluator::ClearCache()
{
	if (Context)
	{
		Context->ClearEvaluationCache();
	}
}

