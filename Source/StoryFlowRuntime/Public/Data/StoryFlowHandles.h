// Copyright 2026 StoryFlow. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/**
 * Handle format constants and helpers for StoryFlow node graph edges.
 *
 * These match the handle IDs assigned by the StoryFlow Editor's React Flow node graph.
 * When the editor exports a project to JSON, each edge preserves its sourceHandle and
 * targetHandle strings. The runtime uses these to resolve which port an edge connects to.
 *
 * Format:
 *   Source handles: "source-{nodeId}-{suffix}"  (output ports)
 *   Target handles: "target-{nodeId}-{suffix}"  (input ports)
 */
namespace StoryFlowHandles
{
	// ========================================================================
	// Handle Builders
	// ========================================================================

	/** Build a source handle: "source-{NodeId}-{Suffix}" */
	inline FString Source(const FString& NodeId, const FString& Suffix = TEXT(""))
	{
		return FString::Printf(TEXT("source-%s-%s"), *NodeId, *Suffix);
	}

	/** Build a target handle: "target-{NodeId}-{Suffix}" */
	inline FString Target(const FString& NodeId, const FString& Suffix = TEXT(""))
	{
		return FString::Printf(TEXT("target-%s-%s"), *NodeId, *Suffix);
	}

	// ========================================================================
	// Source Handle Output Suffixes
	// (appended after "source-{nodeId}-")
	// ========================================================================

	/** Default/header output — empty suffix (Start, End, EntryFlow, Get* data nodes) */
	inline constexpr const TCHAR* Out_Default = TEXT("");

	/** Branch true output */
	inline constexpr const TCHAR* Out_True = TEXT("true");

	/** Branch false output */
	inline constexpr const TCHAR* Out_False = TEXT("false");

	/** Set* node flow-through output (the "1" port below the node in the editor) */
	inline constexpr const TCHAR* Out_Flow = TEXT("1");

	/** RunScript / media node output */
	inline constexpr const TCHAR* Out_Output = TEXT("output");

	/** ForEach loop body output */
	inline constexpr const TCHAR* Out_LoopBody = TEXT("loopBody");

	/** ForEach loop completed output */
	inline constexpr const TCHAR* Out_LoopCompleted = TEXT("completed");

	// Typed data output suffixes (trailing dash is part of the editor's format)
	inline constexpr const TCHAR* Out_Boolean = TEXT("boolean-");
	inline constexpr const TCHAR* Out_Integer = TEXT("integer-");
	inline constexpr const TCHAR* Out_Float = TEXT("float-");
	inline constexpr const TCHAR* Out_String = TEXT("string-");
	inline constexpr const TCHAR* Out_Enum = TEXT("enum-");

	// ========================================================================
	// Target Handle Input Suffixes
	// (used with FindInputEdge to locate incoming data edges)
	// ========================================================================

	// Single typed inputs (used by conversion nodes and single-input operations)
	inline constexpr const TCHAR* In_Boolean = TEXT("boolean");
	inline constexpr const TCHAR* In_Integer = TEXT("integer");
	inline constexpr const TCHAR* In_Float = TEXT("float");
	inline constexpr const TCHAR* In_String = TEXT("string");
	inline constexpr const TCHAR* In_Enum = TEXT("enum");
	inline constexpr const TCHAR* In_Image = TEXT("image");
	inline constexpr const TCHAR* In_DataAsset = TEXT("dataAsset");
	inline constexpr const TCHAR* In_DataAssetArray = TEXT("dataAsset-array");
	inline constexpr const TCHAR* In_Character = TEXT("character");
	inline constexpr const TCHAR* In_Audio = TEXT("audio");

	// Numbered inputs (used by binary operations: and, or, equal, arithmetic, etc.)
	inline constexpr const TCHAR* In_Boolean1 = TEXT("boolean-1");
	inline constexpr const TCHAR* In_Boolean2 = TEXT("boolean-2");
	inline constexpr const TCHAR* In_BooleanCondition = TEXT("boolean-condition");
	inline constexpr const TCHAR* In_Integer1 = TEXT("integer-1");
	inline constexpr const TCHAR* In_Integer2 = TEXT("integer-2");
	inline constexpr const TCHAR* In_IntegerIndex = TEXT("integer-index");
	inline constexpr const TCHAR* In_IntegerValue = TEXT("integer-value");
	inline constexpr const TCHAR* In_Float1 = TEXT("float-1");
	inline constexpr const TCHAR* In_Float2 = TEXT("float-2");
	inline constexpr const TCHAR* In_String1 = TEXT("string-1");
	inline constexpr const TCHAR* In_String2 = TEXT("string-2");
	inline constexpr const TCHAR* In_Enum1 = TEXT("enum-1");
	inline constexpr const TCHAR* In_Enum2 = TEXT("enum-2");

	// Array inputs
	inline constexpr const TCHAR* In_BoolArray = TEXT("boolean-array");
	inline constexpr const TCHAR* In_IntArray = TEXT("integer-array");
	inline constexpr const TCHAR* In_FloatArray = TEXT("float-array");
	inline constexpr const TCHAR* In_StringArray = TEXT("string-array");
	inline constexpr const TCHAR* In_ImageArray = TEXT("image-array");
	inline constexpr const TCHAR* In_CharacterArray = TEXT("character-array");
	inline constexpr const TCHAR* In_AudioArray = TEXT("audio-array");

	// ========================================================================
	// Data Asset (.sfd) Handles
	// ========================================================================
	// The reference pill (getDataAsset) exposes ONE output, and the two accessors
	// (get/setDataAssetVariable) ONE target pin for it:
	//   Source: "source-{pillId}-dataAsset-"          (SecondaryHandle, empty optionId)
	//   Target: "target-{accessorId}-dataAsset-asset" (optionId "asset")
	// The optionId is "asset", not a digit — see the note on map optionIds above.
	// Following that ONE edge is the whole binding (contract §2.2): the accessors
	// persist no assetId, and reroute elbows are collapsed before export, so a
	// single hop always lands on the pill.
	//
	// The accessors' VALUE pins are ordinary typed pins built from the node's
	// snapshot, so they need no constants of their own — only their optionIds are
	// fixed (SetDataAssetVariableNode.tsx):
	//   Get  output   optionId ""  -> "{type}-" / "{type}-array-" / map source
	//   Set  value in optionId "2" -> "{type}-2" / "{type}-array-2" / In_Map(K,V,"2")
	//   Set  pass-thru optionId "3" (an output; the runtime never reads it)
	//   Set  exec in/out are the primary handles "0" / "1" (Out_Flow above).

	/** The accessor's Data Asset target pin: "dataAsset-asset" */
	inline constexpr const TCHAR* In_DataAssetRef = TEXT("dataAsset-asset");

	/** OptionId of a Set Data Asset Variable node's value INPUT pin */
	inline constexpr const TCHAR* DataAssetValueOptionId = TEXT("2");

	// Media node inputs
	inline constexpr const TCHAR* In_ImageInput = TEXT("image-image-input");
	inline constexpr const TCHAR* In_AudioInput = TEXT("audio-audio-input");
	inline constexpr const TCHAR* In_CharacterInput = TEXT("character-character-input");

	// Dialogue media and speaker pins: the wired value overrides the one picked in the node, and the
	// matching outputs give what the line showed
	inline constexpr const TCHAR* In_DialogueImage = TEXT("image-image-ref");
	inline constexpr const TCHAR* In_DialogueAudio = TEXT("audio-audio-ref");
	inline constexpr const TCHAR* In_DialogueCharacter = TEXT("character-character-ref");
	inline constexpr const TCHAR* Out_DialogueImage = TEXT("image-image-out");
	inline constexpr const TCHAR* Out_DialogueAudio = TEXT("audio-audio-out");
	inline constexpr const TCHAR* Out_DialogueCharacter = TEXT("character-character-out");

	// ========================================================================
	// Map Handles
	// ========================================================================
	// Map handles bake the key/value types into the handle ID itself:
	//   Source: "source-{nodeId}-map-{keyType}-{valueType}"             (no optionId)
	//   Target: "target-{nodeId}-map-{keyType}-{valueType}-{optionId}"
	// Target optionIds: "1" (pure map reads: getMapValue/hasMapKey/mapSize/
	// mapKeys/mapValues), "2" (setMap + mutators: setMapValue/removeMapKey/
	// clearMap), "map" (forEachMap), "input" (setCharacterVar's map input)
	// — optionIds are NOT always digits.

	/** Build a map input handle suffix: "map-{KeyType}-{ValueType}-{OptionId}" */
	inline FString In_Map(const FString& KeyType, const FString& ValueType, const FString& OptionId)
	{
		return FString::Printf(TEXT("map-%s-%s-%s"), *KeyType, *ValueType, *OptionId);
	}
}
