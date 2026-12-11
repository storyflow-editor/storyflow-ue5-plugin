// Copyright 2026 StoryFlow. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Data/StoryFlowTypes.h"

struct FStoryFlowExecutionContext;
struct FStoryFlowNode;
class UStoryFlowScriptAsset;

/**
 * Terminal storage for a resolved map input. Ordinary script/global maps stay live and alias
 * through SetMap. Character, RunScript, Data Asset, and completed detached outputs are copied
 * by mutators: execution retains the produced map for downstream reads, without implicitly
 * writing back to the source. Explicit SetDataAssetVariable/SetCharacterVar performs writeback.
 */
enum class EMapSourceKind : uint8
{
	Unresolved,
	ScriptVariable,
	GlobalVariable,
	CharacterVariable,
	RunScriptOutput,
	DataAsset,
	ExecutionOutput
};

/**
 * Evaluator for StoryFlow node graph expressions
 *
 * Evaluators retrieve data from nodes WITHOUT executing them.
 * They recursively resolve input connections to compute values.
 */
struct STORYFLOWRUNTIME_API FStoryFlowEvaluator
{
public:
	FStoryFlowEvaluator(FStoryFlowExecutionContext* InContext);

	// === Boolean Evaluation ===

	/** Evaluate boolean from a connected input */
	bool EvaluateBooleanInput(FStoryFlowNode* Node, const FString& HandleSuffix, bool Fallback = false);

	/** Evaluate boolean from a specific node */
	bool EvaluateBooleanFromNode(FStoryFlowNode* Node, const FString& TargetNodeId, const FString& SourceHandle);

	// === Integer Evaluation ===

	/** Evaluate integer from a connected input */
	int32 EvaluateIntegerInput(FStoryFlowNode* Node, const FString& HandleSuffix, int32 Fallback = 0);

	/** Evaluate integer from a specific node */
	int32 EvaluateIntegerFromNode(FStoryFlowNode* Node, const FString& TargetNodeId, const FString& SourceHandle);

	// === Float Evaluation ===

	/** Evaluate float from a connected input */
	float EvaluateFloatInput(FStoryFlowNode* Node, const FString& HandleSuffix, float Fallback = 0.0f);

	/** Evaluate float from a specific node */
	float EvaluateFloatFromNode(FStoryFlowNode* Node, const FString& TargetNodeId, const FString& SourceHandle);

	// === String Evaluation ===

	/** Evaluate string from a connected input */
	FString EvaluateStringInput(FStoryFlowNode* Node, const FString& HandleSuffix, const FString& Fallback = TEXT(""));

	/** Evaluate string from a specific node */
	FString EvaluateStringFromNode(FStoryFlowNode* Node, const FString& TargetNodeId, const FString& SourceHandle);

	// === Enum Evaluation ===

	/** Evaluate enum value from a connected input */
	FString EvaluateEnumInput(FStoryFlowNode* Node, const FString& HandleSuffix, const FString& Fallback = TEXT(""));

	// === Array Evaluation ===

	/** Evaluate boolean array from a connected input */
	TArray<FStoryFlowVariant> EvaluateBoolArrayInput(FStoryFlowNode* Node, const FString& HandleSuffix);

	/** Evaluate integer array from a connected input */
	TArray<FStoryFlowVariant> EvaluateIntArrayInput(FStoryFlowNode* Node, const FString& HandleSuffix);

	/** Evaluate float array from a connected input */
	TArray<FStoryFlowVariant> EvaluateFloatArrayInput(FStoryFlowNode* Node, const FString& HandleSuffix);

	/** Evaluate string array from a connected input */
	TArray<FStoryFlowVariant> EvaluateStringArrayInput(FStoryFlowNode* Node, const FString& HandleSuffix);

	/** Evaluate image array from a connected input */
	TArray<FStoryFlowVariant> EvaluateImageArrayInput(FStoryFlowNode* Node, const FString& HandleSuffix);

	/** Evaluate character array from a connected input */
	TArray<FStoryFlowVariant> EvaluateDataAssetArrayInput(FStoryFlowNode* Node, const FString& HandleSuffix);
	FString EvaluateDataAssetFromNode(FStoryFlowNode* Node, const FString& TargetNodeId = FString(), const FString& SourceHandle = FString());
	TArray<FStoryFlowVariant> EvaluateCharacterArrayInput(FStoryFlowNode* Node, const FString& HandleSuffix);

	/** Evaluate audio array from a connected input */
	TArray<FStoryFlowVariant> EvaluateAudioArrayInput(FStoryFlowNode* Node, const FString& HandleSuffix);

	// === Map Evaluation ===

	/**
	 * Resolve the map wired into one of Node's map inputs and return a pointer
	 * to the LIVE entry storage (nullptr = unresolved). Maps alias: mutators
	 * (setMapValue/removeMapKey/clearMap) write through this pointer and every
	 * later read must observe the change, so this never returns a copy.
	 *
	 * The full target handle is "target-{nodeId}-map-{keyType}-{valueType}-{optionId}";
	 * K/V come from Node's own Data.KeyType/Data.ValueType (catalog map op nodes carry
	 * them in node data), the caller passes only the OptionId ("1" pure reads,
	 * "2" mutators, "map" forEachMap).
	 *
	 * Resolution walks upstream through chained mutators to the origin variable
	 * (see ResolveMapInputVariable), so the returned storage always lives behind
	 * a variable's shared map allocation. Still: resolve all other inputs FIRST,
	 * then resolve the map and consume it immediately — never hold the pointer
	 * across another evaluation.
	 *
	 * Read-only-source rule: chains terminating at getCharacterVar/
	 * setCharacterVar or at a runScript map output may be READ through this
	 * pointer but never written — the HTML runtime mutates a throwaway/converted
	 * Map for those sources (use setCharacterVar to write charvars); see
	 * ResolveMapInputVariable's source-kind out-param.
	 */
	TArray<FStoryFlowMapEntry>* EvaluateMapInput(FStoryFlowNode* Node, const FString& OptionId);

	/**
	 * Resolve the ORIGIN variable behind one of Node's map inputs: follow the
	 * input edge, walk upstream through chained mutators (each mutator's map
	 * output is the SAME live storage as its own map input "2" — mirrors the
	 * HTML runtime's evaluateMapFromNode chain arm), and resolve the terminal
	 * getMap/setMap node's bound variable. Returns nullptr when the chain does
	 * not terminate at a resolvable map variable (HTML falls back to a throwaway
	 * empty Map, i.e. mutations no-op and reads return defaults).
	 *
	 * On success the variable's map storage is established (Type + allocation)
	 * and OutSourceKind (optional) reports where the chain terminated:
	 * ScriptVariable/GlobalVariable carry the terminal getMap/setMap node's
	 * scope flag; CharacterVariable and RunScriptOutput are READ-ONLY sources
	 * per the cross-runtime contract — the HTML runtime hands mutators a
	 * throwaway snapshot (charvars) or a Map converted fresh at the read site
	 * (runScript _outputValues), so mutations never persist and setMap
	 * SNAPSHOTS rather than aliases. Callers that mutate or alias MUST check
	 * the kind; pure reads may ignore it (live vs copy is observably identical
	 * for reads, so returning the live variable stays zero-copy).
	 */
	FStoryFlowVariable* ResolveMapInputVariable(FStoryFlowNode* Node, const FString& OptionId, EMapSourceKind* OutSourceKind = nullptr);

	/**
	 * Same resolution as ResolveMapInputVariable but for an explicit input
	 * handle suffix instead of one built from Node's own KeyType/ValueType.
	 * Needed for runScript map parameters, whose handle is
	 * "map-param-{id}" — the editor bakes no key/value types into it (and the
	 * runScript node's data carries none).
	 */
	FStoryFlowVariable* ResolveMapInputVariableByHandle(FStoryFlowNode* Node, const FString& HandleSuffix, EMapSourceKind* OutSourceKind = nullptr);

	/**
	 * Resolve a map op's key: wired key input first ("target-{nodeId}-{keyType}-{optionId}"),
	 * else the inline Data.MapKey fallback. The returned variant is normalized per the
	 * node's KeyType string (Int32 for integer keys, string otherwise).
	 */
	FStoryFlowVariant EvaluateMapOpKeyInput(FStoryFlowNode* Node, const FString& OptionId);

	/**
	 * Resolve a map op's value: wired value input first ("target-{nodeId}-{valueType}-{optionId}"),
	 * else the inline Data.MapInlineValue fallback (typed off the declared valueType at
	 * import — NOT Data.Value, see the MapInlineValue doc). The returned variant is
	 * typed per the node's ValueType string; image/character/audio values flow through
	 * the string evaluator like the scalar Set* handlers.
	 */
	FStoryFlowVariant EvaluateMapOpValueInput(FStoryFlowNode* Node, const FString& OptionId);

	/**
	 * Find a map entry's index by key (INDEX_NONE on miss). Integer keys compare
	 * as Int32; string/enum keys as exact (case-sensitive) strings. KeyType is
	 * the node/variable's key type string ("integer", "string", "enum").
	 * Returns an index (not a pointer) so mutators can write entries in place.
	 */
	static int32 FindMapEntryByKey(const TArray<FStoryFlowMapEntry>& Entries, const FString& KeyType, const FStoryFlowVariant& Key);

	// === Boolean Chain Processing ===

	/** Pre-process boolean chain to cache results */
	void ProcessBooleanChain(FStoryFlowNode* Node);

	// === Option Visibility ===

	/** Evaluate visibility of a dialogue option */
	bool EvaluateOptionVisibility(FStoryFlowNode* DialogueNode, const FString& OptionId);

	// === Cache Management ===

	/** Clear all evaluation caches */
	void ClearCache();

	// === Data Asset (.sfd) Reads ===

	/** Is this one of the two bound `.sfd` accessors (contract §2.2)? */
	static bool IsDataAssetAccessor(EStoryFlowNodeType Type)
	{
		return Type == EStoryFlowNodeType::GetDataAssetVariable || Type == EStoryFlowNodeType::SetDataAssetVariable;
	}

	/**
	 * Read the `.sfd` variable a bound accessor points at (contract §4), or false for EVERY
	 * degraded case — the ladder on the context warns once per node and this returns false, so
	 * each typed caller substitutes its OWN type default (§6). OutValue is untouched on false.
	 *
	 * The value arrives COPIED (the store copies on read), so graph code that mutates an array
	 * or entry list it read cannot corrupt the seed for the rest of the session.
	 *
	 * The Set accessor reads through here too: its pass-through output is the same value its Get
	 * twin would answer, which is why every typed evaluator below carries ONE arm listing both
	 * node types. Those arms are deliberately three lines each and point back here rather than
	 * restating this: four copies of a paragraph drift, and the arms have nothing of their own to
	 * say beyond which type default they leave Result at when this returns false (contract §6).
	 */
	bool TryReadDataAssetVariable(FStoryFlowNode* Node, FStoryFlowVariant& OutValue);

	// === Character Variable Reads ===

	/**
	 * The character string a char-var node's read or write targets — ONE resolution for every
	 * typed arm (P4). A WIRED character input still overrides the embedded binding, exactly as
	 * before P4; the wire carries a string that may be a path or a character id, and either
	 * resolves inside the character accessors through ResolveCharacterKey. Unwired nodes pick
	 * id-first with the contract §3 path-field fall-back (ResolveCharacterRef).
	 */
	FString ResolveCharacterTarget(FStoryFlowNode* Node);

	/**
	 * A Dialogue node's Image, Audio and Character evaluated now: each wired pin's value, else the one picked
	 * in the node. The character comes back as the record key it resolves to (a wired id or path through
	 * ResolveCharacterKey, a picked one id-first through ResolveCharacterRef).
	 */
	void EvaluateDialogueInputs(FStoryFlowNode* DialogueNode, FString& OutImage, FString& OutAudio, FString& OutCharacter);

private:
	/** Evaluate an integer comparison (GT, GTE, LT, LTE, EQ) */
	bool EvaluateIntegerComparison(FStoryFlowNode* Node, EStoryFlowNodeType ComparisonType);

	/** Evaluate a float comparison (GT, GTE, LT, LTE, EQ with NearlyEqual) */
	bool EvaluateFloatComparison(FStoryFlowNode* Node, EStoryFlowNodeType ComparisonType);

	/** Evaluate an intToEnum conversion (integer input clamped into the enum value list as an index, empty when unwired) */
	FString EvaluateIntToEnum(FStoryFlowNode* Node);

	/** Evaluate a stringToEnum conversion (exact match passes through, else falls back to the first value, empty when unwired) */
	FString EvaluateStringToEnum(FStoryFlowNode* Node);

	/** Resolve the enum value list an intToEnum/stringToEnum node converts into */
	TArray<FString> ResolveConversionEnumValues(FStoryFlowNode* Node);

	/** Generic array input evaluator — all typed array evaluators delegate to this */
	TArray<FStoryFlowVariant> EvaluateArrayInputGeneric(FStoryFlowNode* Node, const FString& HandleSuffix, EStoryFlowNodeType ExpectedGetArrayType);

	/**
	 * Compute a getMapValue lookup: resolve the map (input "1") and key (input "2"
	 * / inline fallback) and report whether the key was found. OutValue receives
	 * the stored value on a hit and is left untouched on a miss — callers return
	 * their own type defaults.
	 */
	bool ComputeGetMapValue(FStoryFlowNode* Node, FStoryFlowVariant& OutValue);

	/**
	 * Log a one-time warning when a map node is missing its keyType/valueType
	 * node data (the map input handle cannot be built without them). Same
	 * dedup pattern as MaybeWarnUnknownNode, via Context->WarnedMapNodes.
	 */
	void MaybeWarnMissingMapTypes(const FStoryFlowNode* Node);

	/**
	 * Log a one-time warning if the source node's type is Unknown. The default
	 * return value (false/0/empty) is preserved by the caller; this only
	 * surfaces visibility when the plugin encounters a node type from a newer
	 * editor version that it does not understand. Deduplicated per dialogue
	 * run via Context->WarnedUnknownNodes.
	 */
	void MaybeWarnUnknownNode(const FStoryFlowNode* Node);

	/** Execution context */
	FStoryFlowExecutionContext* Context;

	/** RAII depth tracker for recursion protection */
	struct FDepthGuard
	{
		FDepthGuard(int32& InDepth, int32 MaxDepth, bool& OutValid);
		~FDepthGuard();

		bool IsValid() const { return bValid; }

	private:
		int32& Depth;
		bool bValid;
	};
};
