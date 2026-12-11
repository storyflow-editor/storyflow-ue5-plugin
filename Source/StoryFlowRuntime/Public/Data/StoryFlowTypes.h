// Copyright 2026 StoryFlow. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/Texture2D.h"
#include "Sound/SoundBase.h"
#include "StoryFlowTypes.generated.h"

// Forward declarations
class UStoryFlowScriptAsset;

/**
 * TMap key functions that compare FString keys case-sensitively. FString's default hash and == ignore
 * case. The editor's handles, ids and names do not: "source-sw-Yes" and "source-sw-yes" are two outputs.
 */
template<typename ValueType>
struct TStoryFlowCaseSensitiveKeyFuncs : BaseKeyFuncs<TPair<FString, ValueType>, FString, /*bInAllowDuplicateKeys*/false>
{
	static FORCEINLINE const FString& GetSetKey(const TPair<FString, ValueType>& Element) { return Element.Key; }
	static FORCEINLINE bool Matches(const FString& A, const FString& B) { return A.Equals(B, ESearchCase::CaseSensitive); }
	static FORCEINLINE uint32 GetKeyHash(const FString& Key) { return FCrc::StrCrc32(*Key); }
};

// ============================================================================
// Enums
// ============================================================================

/**
 * Node type enumeration matching StoryFlow Editor node types
 */
UENUM(BlueprintType)
enum class EStoryFlowNodeType : uint8
{
	// Control Flow
	Start,
	End,
	Branch,
	RunScript,
	RunFlow,
	EntryFlow,

	// Dialogue
	Dialogue,

	// Boolean
	GetBool,
	SetBool,
	AndBool,
	OrBool,
	NotBool,
	EqualBool,

	// Integer
	GetInt,
	SetInt,
	Plus,
	Minus,
	Multiply,
	Divide,
	Modulo,
	Random,

	// Integer Comparison
	GreaterThan,
	GreaterThanOrEqual,
	LessThan,
	LessThanOrEqual,
	EqualInt,

	// Float
	GetFloat,
	SetFloat,
	PlusFloat,
	MinusFloat,
	MultiplyFloat,
	DivideFloat,
	ModuloFloat,
	RandomFloat,

	// Float Comparison
	GreaterThanFloat,
	GreaterThanOrEqualFloat,
	LessThanFloat,
	LessThanOrEqualFloat,
	EqualFloat,

	// String
	GetString,
	SetString,
	ConcatenateString,
	EqualString,
	ContainsString,
	ToUpperCase,
	ToLowerCase,

	// Enum
	GetEnum,
	SetEnum,
	EqualEnum,
	SwitchOnEnum,
	RandomBranch,

	// Type Conversion
	IntToBoolean,
	FloatToBoolean,
	BooleanToInt,
	BooleanToFloat,
	IntToString,
	FloatToString,
	StringToInt,
	StringToFloat,
	IntToEnum,
	StringToEnum,
	IntToFloat,
	FloatToInt,
	EnumToString,
	LengthString,

	// Boolean Arrays
	GetBoolArray,
	SetBoolArray,
	GetBoolArrayElement,
	SetBoolArrayElement,
	GetRandomBoolArrayElement,
	AddToBoolArray,
	RemoveFromBoolArray,
	ClearBoolArray,
	ArrayLengthBool,
	ArrayContainsBool,
	FindInBoolArray,

	// Integer Arrays
	GetIntArray,
	SetIntArray,
	GetIntArrayElement,
	SetIntArrayElement,
	GetRandomIntArrayElement,
	AddToIntArray,
	RemoveFromIntArray,
	ClearIntArray,
	ArrayLengthInt,
	ArrayContainsInt,
	FindInIntArray,

	// Float Arrays
	GetFloatArray,
	SetFloatArray,
	GetFloatArrayElement,
	SetFloatArrayElement,
	GetRandomFloatArrayElement,
	AddToFloatArray,
	RemoveFromFloatArray,
	ClearFloatArray,
	ArrayLengthFloat,
	ArrayContainsFloat,
	FindInFloatArray,

	// String Arrays
	GetStringArray,
	SetStringArray,
	GetStringArrayElement,
	SetStringArrayElement,
	GetRandomStringArrayElement,
	AddToStringArray,
	RemoveFromStringArray,
	ClearStringArray,
	ArrayLengthString,
	ArrayContainsString,
	FindInStringArray,

	// Image Arrays
	GetImageArray,
	SetImageArray,
	GetImageArrayElement,
	SetImageArrayElement,
	GetRandomImageArrayElement,
	AddToImageArray,
	RemoveFromImageArray,
	ClearImageArray,
	ArrayLengthImage,
	ArrayContainsImage,
	FindInImageArray,

	// Character Arrays
	GetCharacterArray,
	SetCharacterArray,
	GetCharacterArrayElement,
	SetCharacterArrayElement,
	GetRandomCharacterArrayElement,
	AddToCharacterArray,
	RemoveFromCharacterArray,
	ClearCharacterArray,
	ArrayLengthCharacter,
	ArrayContainsCharacter,
	FindInCharacterArray,

	// Audio Arrays
	GetAudioArray,
	SetAudioArray,
	GetAudioArrayElement,
	SetAudioArrayElement,
	GetRandomAudioArrayElement,
	AddToAudioArray,
	RemoveFromAudioArray,
	ClearAudioArray,
	ArrayLengthAudio,
	ArrayContainsAudio,
	FindInAudioArray,

	// Loops
	ForEachBoolLoop,
	ForEachIntLoop,
	ForEachFloatLoop,
	ForEachStringLoop,
	ForEachImageLoop,
	ForEachCharacterLoop,
	ForEachAudioLoop,

	// Media
	GetImage,
	SetImage,
	SetBackgroundImage,
	GetAudio,
	SetAudio,
	PlayAudio,
	GetCharacter,
	SetCharacter,

	// Character Variables (get/set properties on a character)
	GetCharacterVar,
	SetCharacterVar,

	// Data Assets (.sfd) — the reference pill plus its two bound accessors.
	// GetDataAsset carries the assetId; the accessors carry NO assetId of their
	// own, because THE WIRE IS THE BINDING (engine contract §2.2): each reaches
	// its asset by following its `dataAsset` input pin back to a pill.
	GetDataAsset,
	GetDataAssetVariable,
	SetDataAssetVariable,
	// Get Variable Names (contract §11.1): pure, NO fields of its own — it reaches
	// its asset over the same `dataAsset` pin the accessors use and answers the
	// names the chain DECLARES as a string array.
	GetDataAssetVariableNames,

	// Map Variables
	GetMap,
	SetMap,
	GetMapValue,
	SetMapValue,
	HasMapKey,
	MapSize,
	MapKeys,
	MapValues,
	RemoveMapKey,
	ClearMap,
	ForEachMap,

	// Unknown/Custom
	Unknown UMETA(Hidden),

	// Appended to preserve all existing serialized enum ordinals.
	GetDataAssetRef,
	SetDataAssetRef,
	GetDataAssetRefArray,
	SetDataAssetRefArray,
	GetDataAssetArrayElement,
	SetDataAssetArrayElement,
	GetRandomDataAssetArrayElement,
	AddToDataAssetArray,
	RemoveFromDataAssetArray,
	ClearDataAssetArray,
	ArrayLengthDataAsset,
	ArrayContainsDataAsset,
	FindInDataAssetArray,
	ForEachDataAssetLoop,
	BlockRollback,
	SwitchOnEnumValue
};

/**
 * Variable type enumeration
 */
UENUM(BlueprintType)
enum class EStoryFlowVariableType : uint8
{
	None,
	Boolean,
	Integer,
	Float,
	String,
	Enum,
	Image,
	Audio,
	Character,
	Map,
	DataAsset
};

/**
 * Asset type enumeration
 */
UENUM(BlueprintType)
enum class EStoryFlowAssetType : uint8
{
	Image,
	Audio,
	Video
};

/**
 * Loop type enumeration
 */
UENUM(BlueprintType)
enum class EStoryFlowLoopType : uint8
{
	ForEach
};

// ============================================================================
// Variant Type (Type-safe value container)
// ============================================================================

// Forward declaration — defined below FStoryFlowVariant (an entry holds variants by value,
// so the entry struct needs the complete variant type)
struct FStoryFlowMapEntry;

/**
 * Type-safe value container for StoryFlow Editor variables
 */
USTRUCT(BlueprintType)
struct STORYFLOWRUNTIME_API FStoryFlowVariant
{
	GENERATED_BODY()
	friend struct FStoryFlowRollbackCloner;

private:
	UPROPERTY()
	EStoryFlowVariableType Type = EStoryFlowVariableType::None;

	// Arrays carry their element type, so shape is tracked separately (including empty arrays).
	UPROPERTY()
	uint8 ValueShape = 0; // 0: legacy/unspecified, 1: scalar or map, 2: array

	UPROPERTY()
	bool bBoolValue = false;

	UPROPERTY()
	int32 IntValue = 0;

	UPROPERTY()
	float FloatValue = 0.0f;

	UPROPERTY()
	FString StringValue;

	// Note: Not a UPROPERTY because UHT doesn't support recursive struct arrays
	// Still usable in C++ code, just not reflected to Blueprint
	TArray<FStoryFlowVariant> ArrayValue;

	// Note: Not a UPROPERTY for the same reason as ArrayValue (entries hold variants
	// recursively). Ordered entry array, NOT a TMap — entry order is observable through
	// mapKeys/mapValues/forEachMap and must match the editor's serialized order.
	// Persisted through SerializedArrayData alongside ArrayValue.
	//
	// Stored behind a shared pointer so AliasMap can make two variables observe the
	// SAME live entry storage — the HTML runtime's setMap assigns the _runtimeMap
	// REFERENCE (runtime-variables.js updateMapVariable), so after setMap(b ← a)
	// a later clearMap(a) must also empty b. A plain variant copy shares storage
	// (matches HTML call-frame save/restore, which keeps live references);
	// DeepCopyMap detaches at asset→runtime copy boundaries where HTML re-inflates
	// fresh maps from script data.
	TSharedPtr<TArray<FStoryFlowMapEntry>> MapValue;

public:
	// Type checking
	bool IsValid() const { return Type != EStoryFlowVariableType::None; }
	bool IsArray() const { return ValueShape == 2; }
	/** Restore shape from a declaration when reading legacy assets without shape metadata. */
	void SetArrayShape(bool bIsArray) { ValueShape = bIsArray ? 2 : 1; }
	// Note: In Blueprint, use FStoryFlowVariable.Type instead (BlueprintReadOnly).
	// GetType() is C++ only — not a UFUNCTION, and FStoryFlowVariant's members are private.
	EStoryFlowVariableType GetType() const { return Type; }

	// Setters
	void SetBool(bool Value)
	{
		Type = EStoryFlowVariableType::Boolean;
		ValueShape = 1;
		bBoolValue = Value;
	}

	void SetInt(int32 Value)
	{
		Type = EStoryFlowVariableType::Integer;
		ValueShape = 1;
		IntValue = Value;
	}

	void SetFloat(float Value)
	{
		Type = EStoryFlowVariableType::Float;
		ValueShape = 1;
		FloatValue = Value;
	}

	void SetString(const FString& Value)
	{
		Type = EStoryFlowVariableType::String;
		ValueShape = 1;
		StringValue = Value;
	}

	void SetDataAsset(const FString& Value) { SetString(Value); Type = EStoryFlowVariableType::DataAsset; }

	void SetEnum(const FString& Value)
	{
		Type = EStoryFlowVariableType::Enum;
		ValueShape = 1;
		StringValue = Value;
	}

	void SetArray(const TArray<FStoryFlowVariant>& Value)
	{
		ValueShape = 2;
		ArrayValue = Value;
		MapValue.Reset(); // a variant holds either array or map data, never both
		// Infer type from first element, or keep current type
		if (Value.Num() > 0)
		{
			Type = Value[0].GetType();
		}
	}

	/**
	 * SetArray with the element type STATED rather than inferred. An empty array carries no
	 * element to infer from, so the overload above leaves the variant typed None — harmless for a
	 * script variable, whose FStoryFlowVariable carries the declared type in the field beside the
	 * value, but wrong for a value that travels on its own. A `.sfd` read resolves through a
	 * declaration the caller already holds, so it can state the type and must: otherwise the same
	 * variable reads back typed or untyped depending only on whether the last writer happened to
	 * leave the array empty.
	 */
	void SetArray(const TArray<FStoryFlowVariant>& Value, EStoryFlowVariableType ElementType)
	{
		SetArray(Value);
		Type = ElementType;
	}

	// Defined below FStoryFlowMapEntry (assigning the entry array needs the complete type)
	void SetMap(const TArray<FStoryFlowMapEntry>& Value);

	/**
	 * Share Source's live map storage (defined below FStoryFlowMapEntry).
	 * After aliasing, mutations through either variant are observed by both —
	 * mirrors the HTML runtime's updateMapVariable assigning the _runtimeMap
	 * reference. Non-const: establishes Source's storage if not yet allocated
	 * so the alias holds even when the source map is still empty.
	 */
	void AliasMap(FStoryFlowVariant& Source);

	/**
	 * Reallocate this variant's map storage so it no longer shares entries with
	 * any alias (defined below FStoryFlowMapEntry). Called at asset→runtime copy
	 * boundaries (script locals, subsystem globals/characters) where the HTML
	 * runtime re-inflates fresh maps from serialized data. Map values are scalar
	 * types (no nested maps), so one level is a full deep copy.
	 */
	void DeepCopyMap();

	// Getters with default fallbacks
	bool GetBool(bool Default = false) const
	{
		return Type == EStoryFlowVariableType::Boolean ? bBoolValue : Default;
	}

	int32 GetInt(int32 Default = 0) const
	{
		return Type == EStoryFlowVariableType::Integer ? IntValue : Default;
	}

	float GetFloat(float Default = 0.0f) const
	{
		// Whole-number JSON values ("value2": 2) carry no fractional hint and
		// parse as Integer variants, so coerce integers instead of falling
		// through to the default — float nodes must read 2 as 2.0f, not 0.
		if (Type == EStoryFlowVariableType::Integer)
		{
			return static_cast<float>(IntValue);
		}
		return Type == EStoryFlowVariableType::Float ? FloatValue : Default;
	}

	FString GetString(const FString& Default = TEXT("")) const
	{
		// Image, Audio, and Character types also store their values in StringValue
		if (Type == EStoryFlowVariableType::String || Type == EStoryFlowVariableType::Enum ||
			Type == EStoryFlowVariableType::Image || Type == EStoryFlowVariableType::Audio ||
			Type == EStoryFlowVariableType::Character || Type == EStoryFlowVariableType::DataAsset)
		{
			return StringValue;
		}
		return Default;
	}

	const TArray<FStoryFlowVariant>& GetArray() const
	{
		return ArrayValue;
	}

	TArray<FStoryFlowVariant>& GetArrayMutable()
	{
		ValueShape = 2;
		return ArrayValue;
	}

	bool IsMap() const
	{
		return Type == EStoryFlowVariableType::Map;
	}

	// Defined below FStoryFlowMapEntry (dereferencing the shared storage needs the
	// complete type). Returns a static empty array when storage is unallocated.
	const TArray<FStoryFlowMapEntry>& GetMap() const;

	// Caller must have established Type via SetMap first (mirrors GetArrayMutable's
	// contract). Lazily allocates the shared storage — a Type=Map variant can have
	// null storage after deserializing an empty map (Pack skips empty blobs).
	// Lazy allocation does not set Type — misuse on a non-map variant creates
	// orphan storage.
	TArray<FStoryFlowMapEntry>& GetMapMutable();

	// Conversion to string for display
	FString ToString() const
	{
		switch (Type)
		{
		case EStoryFlowVariableType::Boolean:
			return bBoolValue ? TEXT("true") : TEXT("false");
		case EStoryFlowVariableType::Integer:
			return FString::FromInt(IntValue);
		case EStoryFlowVariableType::Float:
			return FString::SanitizeFloat(FloatValue);
		case EStoryFlowVariableType::String:
		case EStoryFlowVariableType::Enum:
		case EStoryFlowVariableType::Image:
		case EStoryFlowVariableType::Audio:
		case EStoryFlowVariableType::DataAsset:
		case EStoryFlowVariableType::Character:
			return StringValue;
		case EStoryFlowVariableType::Map:
			// Map display formatting is deliberately deferred — interpolation of maps
			// is suppressed contract-wide, so maps render as empty string
			return TEXT("");
		default:
			return TEXT("");
		}
	}

	// Reset — defined below FStoryFlowMapEntry (clearing the entry array needs the complete type)
	void Reset();

	// Static factory methods
	static FStoryFlowVariant FromBool(bool Value)
	{
		FStoryFlowVariant Variant;
		Variant.SetBool(Value);
		return Variant;
	}

	static FStoryFlowVariant FromInt(int32 Value)
	{
		FStoryFlowVariant Variant;
		Variant.SetInt(Value);
		return Variant;
	}

	static FStoryFlowVariant FromFloat(float Value)
	{
		FStoryFlowVariant Variant;
		Variant.SetFloat(Value);
		return Variant;
	}

	static FStoryFlowVariant FromString(const FString& Value)
	{
		FStoryFlowVariant Variant;
		Variant.SetString(Value);
		return Variant;
	}

	/**
	 * Serialize the non-UPROPERTY ArrayValue and MapValue into/from SerializedArrayData.
	 * Must be called before saving (PreSave) and after loading (PostLoad).
	 */
	void PackArrayForSerialization();
	void UnpackArrayFromSerialization();

private:
	/**
	 * Flat binary blob that persists the recursive ArrayValue and MapValue through Unreal's
	 * serialization. Neither can be a UPROPERTY (UHT doesn't support recursive struct arrays),
	 * so we serialize them into this byte array before saving and restore them after loading.
	 */
	UPROPERTY()
	TArray<uint8> SerializedArrayData;
};

/** One map entry. Entry ORDER is observable through mapKeys/mapValues/forEachMap
 *  and must match the editor's serialized order — which is why map storage is an
 *  ordered array of entries, not a TMap (unspecified iteration order). */
struct FStoryFlowMapEntry
{
	FStoryFlowVariant Key;
	FStoryFlowVariant Value;
};

// FStoryFlowVariant members that need the complete FStoryFlowMapEntry type
// (declaring TArray<FStoryFlowMapEntry> only needs the forward declaration,
// but assigning/clearing the entry array does not)

inline void FStoryFlowVariant::SetMap(const TArray<FStoryFlowMapEntry>& Value)
{
	ValueShape = 1;
	Type = EStoryFlowVariableType::Map;
	MapValue = MakeShared<TArray<FStoryFlowMapEntry>>(Value); // fresh storage — never aliases
	ArrayValue.Empty(); // a variant holds either array or map data, never both
}

inline const TArray<FStoryFlowMapEntry>& FStoryFlowVariant::GetMap() const
{
	static const TArray<FStoryFlowMapEntry> EmptyEntries;
	return MapValue.IsValid() ? *MapValue : EmptyEntries;
}

inline TArray<FStoryFlowMapEntry>& FStoryFlowVariant::GetMapMutable()
{
	if (!MapValue.IsValid())
	{
		MapValue = MakeShared<TArray<FStoryFlowMapEntry>>();
	}
	return *MapValue;
}

inline void FStoryFlowVariant::AliasMap(FStoryFlowVariant& Source)
{
	Source.GetMapMutable(); // ensure Source has storage so the alias holds while empty
	ValueShape = 1;
	Type = EStoryFlowVariableType::Map;
	MapValue = Source.MapValue; // SHARE the live storage (see MapValue doc)
	ArrayValue.Empty(); // a variant holds either array or map data, never both
}

inline void FStoryFlowVariant::DeepCopyMap()
{
	if (MapValue.IsValid())
	{
		MapValue = MakeShared<TArray<FStoryFlowMapEntry>>(*MapValue);
	}
}

inline void FStoryFlowVariant::Reset()
{
	ValueShape = 1;
	Type = EStoryFlowVariableType::None;
	bBoolValue = false;
	IntValue = 0;
	FloatValue = 0.0f;
	StringValue.Empty();
	ArrayValue.Empty();
	MapValue.Reset();
	SerializedArrayData.Empty();
}

// ============================================================================
// Variable Definition
// ============================================================================

/**
 * Variable definition and value
 */
USTRUCT(BlueprintType)
struct STORYFLOWRUNTIME_API FStoryFlowVariable
{
	GENERATED_BODY()

	/** Generated hash ID (var_XXXXXXXX) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Id;

	/** Human-readable display name (used for lookup in Get/Set functions) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Name;

	/** Variable type */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	EStoryFlowVariableType Type = EStoryFlowVariableType::Boolean;

	/** Current value */
	UPROPERTY(VisibleAnywhere, BlueprintReadWrite, Category = "StoryFlow")
	FStoryFlowVariant Value;

	/** Array flag */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	bool bIsArray = false;

	/** Data Asset declaration setting, inherited by file overrides. Missing means translatable. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	bool bLocalizable = true;

	/** Enum values (for enum type) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	TArray<FString> EnumValues;

	/** Key type (for map type: String, Integer, or Enum) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	EStoryFlowVariableType KeyType = EStoryFlowVariableType::String;

	/** Value type (for map type) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	EStoryFlowVariableType ValueType = EStoryFlowVariableType::String;

	/** Key enum values (for map type with enum keys) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	TArray<FString> KeyEnumValues;

	/** Value enum values (for map type with enum values) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	TArray<FString> ValueEnumValues;

	/** When true, this variable is exposed as an input on Run Script nodes calling this script */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	bool bIsInput = false;

	/** When true, this variable is an output value returned from the script */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	bool bIsOutput = false;
};

/**
 * Pack/unpack all FStoryFlowVariant array values or map entries in a variable map.
 * Use these helpers in asset PreSave/PostLoad to persist array/map data that lives
 * in the non-UPROPERTY FStoryFlowVariant::ArrayValue and MapValue fields.
 */
STORYFLOWRUNTIME_API void PackVariablesForSerialization(TMap<FString, FStoryFlowVariable>& Variables);
STORYFLOWRUNTIME_API void UnpackVariablesFromSerialization(TMap<FString, FStoryFlowVariable>& Variables);

/**
 * Same pack/unpack contract for an ORDERED variable list. Data Asset declarations keep the
 * seed's authored order (contract §2.1 — map values are ordered entry lists and the editor's
 * declaration order is what the debugger and the details panel show), so they live in a
 * TArray rather than the TMap the character/global variable stores use.
 */
STORYFLOWRUNTIME_API void PackVariablesForSerialization(TArray<FStoryFlowVariable>& Variables);
STORYFLOWRUNTIME_API void UnpackVariablesFromSerialization(TArray<FStoryFlowVariable>& Variables);

/**
 * Same contract again for a bare variant table — the Data Asset OVERRIDE blob
 * ({ variableId: value }, contract §2.1), whose values carry no declaration of their own.
 * The variants themselves are ordinary UPROPERTYs; only their non-UPROPERTY ArrayValue /
 * MapValue internals need the blob treatment, exactly as the variable helpers above do.
 */
STORYFLOWRUNTIME_API void PackVariantsForSerialization(TMap<FString, FStoryFlowVariant>& Variants);
STORYFLOWRUNTIME_API void UnpackVariantsFromSerialization(TMap<FString, FStoryFlowVariant>& Variants);

/**
 * Detach every map variable's shared entry storage in a variable map (see
 * FStoryFlowVariant::DeepCopyMap). Call right after copying variables out of an
 * asset (script locals, subsystem globals, runtime characters) so runtime map
 * mutations never write into the asset and never alias a previous run — the HTML
 * runtime re-inflates fresh maps from script data at these boundaries
 * (runtime-state.js SWITCH_SCRIPT / LOAD_CONTENT).
 */
STORYFLOWRUNTIME_API void DeepCopyMapVariables(TMap<FString, FStoryFlowVariable>& Variables);

/** Ordered-list twin of DeepCopyMapVariables (see the TArray pack helpers above). */
STORYFLOWRUNTIME_API void DeepCopyMapVariables(TArray<FStoryFlowVariable>& Variables);

/** Bare-variant twin of DeepCopyMapVariables, for the Data Asset override blob. */
STORYFLOWRUNTIME_API void DeepCopyMapVariants(TMap<FString, FStoryFlowVariant>& Variants);

// ============================================================================
// Text Block
// ============================================================================

/**
 * Non-interactive text block displayed in dialogue
 */
USTRUCT(BlueprintType)
struct STORYFLOWRUNTIME_API FStoryFlowTextBlock
{
	GENERATED_BODY()

	/** Unique text block ID */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Id;

	/** String table key for display text */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Text;
};

// ============================================================================
// Choice / Dialogue Option
// ============================================================================

/**
 * Button option definition
 */
USTRUCT(BlueprintType)
struct STORYFLOWRUNTIME_API FStoryFlowChoice
{
	GENERATED_BODY()

	/** Unique option ID */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Id;

	/** String table key for display text */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Text;

	/** Hide after first selection */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	bool bOnceOnly = false;
};

// ============================================================================
// Weighted Option (for Random Branch nodes)
// ============================================================================

/**
 * A weighted output option for random branch nodes
 */
USTRUCT(BlueprintType)
struct STORYFLOWRUNTIME_API FStoryFlowWeightedOption
{
	GENERATED_BODY()

	/** Unique option ID (matches source handle suffix) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Id;

	/** Relative weight (higher = more likely) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	int32 Weight = 1;
};

// ============================================================================
// Flow Definition
// ============================================================================

/**
 * Flow definition (in-script subflow metadata)
 */
USTRUCT(BlueprintType)
struct STORYFLOWRUNTIME_API FStoryFlowFlowDef
{
	GENERATED_BODY()

	/** Flow ID */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Id;

	/** Flow name */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Name;

	/** When true, this flow is an exit route (script termination signal) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	bool bIsExit = false;
};

// ============================================================================
// Script Interface (for RunScript nodes)
// ============================================================================

/**
 * Parameter/output definition in a script interface
 */
USTRUCT(BlueprintType)
struct STORYFLOWRUNTIME_API FStoryFlowScriptInterfaceParam
{
	GENERATED_BODY()

	/** Variable ID in the target script */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Id;

	/** Display name */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Name;

	/** Variable type (boolean, integer, float, string, enum, image, character, audio) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Type;

	/** Whether this parameter is an array type */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	bool bIsArray = false;

	/** Map key type (string, integer, enum) - only set for map params, empty otherwise */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString KeyType;

	/** Map value type (string, integer, float, boolean, enum, image, character, audio) - only set for map params, empty otherwise */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString ValueType;
};

/**
 * Exit route definition in a script interface
 */
USTRUCT(BlueprintType)
struct STORYFLOWRUNTIME_API FStoryFlowScriptInterfaceExit
{
	GENERATED_BODY()

	/** Flow ID in the target script */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Id;

	/** Display name */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Name;
};

// ============================================================================
// Node Data
// ============================================================================

/**
 * Type-specific node data container
 */
USTRUCT(BlueprintType)
struct STORYFLOWRUNTIME_API FStoryFlowNodeData
{
	GENERATED_BODY()

	// === Common Fields ===

	/** Variable reference (for get/set nodes) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Variable;

	/** Scope flag */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	bool bIsGlobal = false;

	/** Fallback value (when no connection) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FStoryFlowVariant Value;

	/** First input fallback */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FStoryFlowVariant Value1;

	/** Second input fallback */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FStoryFlowVariant Value2;

	// === Dialogue Fields ===

	/** String table key for title */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Title;

	/** String table key for text */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Text;

	/** Asset key for image */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Image;

	/** Whether to reset/clear image when this dialogue has no image */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	bool bImageReset = false;

	/** Asset key for audio */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Audio;

	/** Whether audio should loop continuously */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	bool bAudioLoop = false;

	/** Whether to stop previous audio when this dialogue has no audio */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	bool bAudioReset = false;

	/** Whether to auto-advance when audio finishes playing (non-looped, no interactive options) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	bool bAudioAdvanceOnEnd = false;

	/** Whether to allow the player to skip audio and advance early (only when bAudioAdvanceOnEnd is true) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	bool bAudioAllowSkip = false;

	/** Character key */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Character;

	/**
	 * Character FILE id (`da_`) of this dialogue's speaker (editor 1.8+, additive — P4
	 * contract §1.3). Empty on pre-migration content; Character above remains the
	 * authoritative fallback whenever the id is empty or resolves nothing.
	 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString CharacterRefId;

	/** Text blocks (non-interactive text displayed in dialogue) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	TArray<FStoryFlowTextBlock> TextBlocks;

	/** Button options */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	TArray<FStoryFlowChoice> Options;

	/** Presentation tags (arbitrary strings) fired as events when this dialogue is entered */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	TArray<FString> Tags;

	/** Input source flags */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	bool bImageUseVarInput = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	bool bAudioUseVarInput = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	bool bCharacterUseVarInput = false;

	// === Script Execution Fields ===

	/** Script path for runScript nodes */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Script;

	/** Flow ID for flow nodes */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString FlowId;

	// === Enum Fields ===

	/** Target enum variable (for intToEnum, etc.) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString EnumVariable;

	/** Enum value list (for intToEnum/stringToEnum conversions and enum variable nodes) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	TArray<FString> EnumValues;

	// === Character Variable Fields (for getCharacterVar/setCharacterVar) ===

	/** Character path for character variable nodes */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString CharacterPath;

	/**
	 * Character FILE id (`da_`) bound to a character variable node (editor 1.8+, additive —
	 * P4 contract §1.3). NOT AssetId below: that vocabulary is scoped to data-asset nodes,
	 * and a character id never names a `.sfd` seed entry. Empty on pre-migration content;
	 * CharacterPath above remains the authoritative fallback whenever the id is empty or
	 * resolves nothing.
	 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString CharacterId;

	/** Variable name for character variable nodes */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString VariableName;

	/** Variable type for character variable nodes */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString VariableType;

	/** Array flag for character variable nodes */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	bool bIsArray = false;

	// === Data Asset Fields (.sfd — engine contract §2.2) ===
	// The accessors reuse VariableName / VariableType / bIsArray / KeyType /
	// ValueType above as their SPAWN-TIME SNAPSHOT (what the node's pins were
	// built from), which §6.1 compares against the chain's live declaration.
	// Only these two are new.

	/** The `.sfd` asset a getDataAsset reference pill is bound to. Empty = unbound pill. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString AssetId;

	/**
	 * The variable id a get/setDataAssetVariable accessor reads or writes. The
	 * STABLE id, not the name — renaming a `.sfd` variable must not break a node,
	 * so VariableName above is only a display snapshot.
	 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString VariableId;

	// === Map Fields (for map variable nodes) ===

	/** Key type for map nodes (string, integer, enum) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString KeyType;

	/** Value type for map nodes */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString ValueType;

	/** Inline key fallback (when the key input has no connection) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FStoryFlowVariant MapKey;

	/** Inline value fallback (when the value input has no connection).
	 *  For map op nodes read this, NOT Data.Value — Data.Value is parsed without
	 *  type context and mis-types integral floats and enums. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FStoryFlowVariant MapInlineValue;

	// === Random Branch Fields ===

	/** Weighted output options (for randomBranch nodes) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	TArray<FStoryFlowWeightedOption> RandomBranchOptions;

	// === Script Interface Fields (for runScript nodes) ===

	/** Input parameters from the called script's interface */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	TArray<FStoryFlowScriptInterfaceParam> ScriptParameters;

	/** Output variables from the called script's interface */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	TArray<FStoryFlowScriptInterfaceParam> ScriptOutputs;

	/** Exit routes from the called script's interface */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	TArray<FStoryFlowScriptInterfaceExit> ScriptExits;
};

// ============================================================================
// Node Definition
// ============================================================================

/**
 * Represents a single node in the graph
 */
USTRUCT(BlueprintType)
struct STORYFLOWRUNTIME_API FStoryFlowNode
{
	GENERATED_BODY()

	/** Node type */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	EStoryFlowNodeType Type = EStoryFlowNodeType::Unknown;

	/** Type as string (for extensibility) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString TypeString;

	/** Unique node ID */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Id;

	/** Type-specific data */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FStoryFlowNodeData Data;
};

// ============================================================================
// Connection / Edge
// ============================================================================

/**
 * Edge connecting two nodes.
 *
 * Handle format (matches StoryFlow Editor node graph conventions):
 *   Source: "source-{nodeId}-{suffix}"
 *     - Flow outputs:    "source-{nodeId}-"  (empty suffix for default output)
 *     - Branch:          "source-{nodeId}-true", "source-{nodeId}-false"
 *     - Typed outputs:   "source-{nodeId}-{type}-"  (boolean, integer, float, string, enum, image, character, audio)
 *     - Dialogue option: "source-{nodeId}-{optionId}"
 *   Target: "target-{nodeId}-{suffix}"
 *
 * Data edges (typed outputs) are distinguished from flow edges by containing a type segment
 * such as "-boolean-", "-integer-", etc. in the SourceHandle.
 */
USTRUCT(BlueprintType)
struct STORYFLOWRUNTIME_API FStoryFlowConnection
{
	GENERATED_BODY()

	/** Unique edge ID */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Id;

	/** Source node ID */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Source;

	/** Target node ID */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Target;

	/** Source handle (for multi-output nodes). See handle format above. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString SourceHandle;

	/** Target handle (for multi-input nodes). See handle format above. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString TargetHandle;
};

// ============================================================================
// Asset Reference
// ============================================================================

/**
 * Asset reference in registry
 */
USTRUCT(BlueprintType)
struct STORYFLOWRUNTIME_API FStoryFlowAsset
{
	GENERATED_BODY()

	/** Generated asset ID (asset_image_1, etc.) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Id;

	/** Asset type */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	EStoryFlowAssetType Type = EStoryFlowAssetType::Image;

	/** Relative path within project (normalized) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Path;

	/** Loaded Unreal asset reference */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	TSoftObjectPtr<UObject> LoadedAsset;
};

// ============================================================================
// String Table
// ============================================================================

/**
 * Localized string lookup table
 */
USTRUCT(BlueprintType)
struct STORYFLOWRUNTIME_API FStoryFlowStringTable
{
	GENERATED_BODY()

	/** String key -> localized value */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	TMap<FString, FString> Entries;

	/** Get string with fallback */
	FString Get(const FString& Key, const FString& Fallback = TEXT("")) const
	{
		if (const FString* Value = Entries.Find(Key))
		{
			return *Value;
		}
		return Fallback.IsEmpty() ? Key : Fallback;
	}
};

/**
 * One TARGET language of the localization sidecar (localization spec §9): the code its table is
 * keyed by, and the display label the author registered for it.
 *
 * The SOURCE language is not one of these. It is a code with no table at all — the artifacts
 * themselves carry the source text — so it appears in UStoryFlowSubsystem::GetLanguages as a row
 * whose Name is its Code, exactly as the HTML runtime's getLanguages builds it.
 */
USTRUCT(BlueprintType)
struct STORYFLOWRUNTIME_API FStoryFlowLanguage
{
	GENERATED_BODY()

	/** The language code, and the key of this language's table ("fr", "es") */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Code;

	/** The display label the author registered ("French"), for a game's own language picker */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Name;
};

// ============================================================================
// Character System
// ============================================================================

/** What a lookup by name reached on a character (FStoryFlowCharacterDef::FindHostField) */
enum class EStoryFlowCharacterField : uint8
{
	None,
	Name,
	Image,
	Variable
};

/**
 * Character definition
 */
USTRUCT(BlueprintType)
struct STORYFLOWRUNTIME_API FStoryFlowCharacterDef
{
	GENERATED_BODY()

	/** Authored string table key or runtime-written display name. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Name;

	/** Runtime writes stay literal even when their text equals an authored string key. */
	UPROPERTY()
	bool bNameIsLiteral = false;

	/** Asset key for default image */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Image;

	/** Cached resolved image texture (set when SetCharacterVar Image runs, used as cross-script fallback) */
	UPROPERTY()
	TObjectPtr<UTexture2D> CachedImage = nullptr;

	/**
	 * Character-specific variables, keyed by name. A TMap ignores case and the editor's names do not, so a
	 * name that differs only in case from one already stored is keyed by its variable's id. Find a
	 * variable with FindVariable rather than by key.
	 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	TMap<FString, FStoryFlowVariable> Variables;

	/** The variable whose id is IdOrName, else the one named exactly IdOrName, as the editor matches. Null when neither is. */
	FStoryFlowVariable* FindVariable(const FString& IdOrName);
	const FStoryFlowVariable* FindVariable(const FString& IdOrName) const;

	/**
	 * FindVariable for the public Blueprint and C++ accessors that take a name, never the story graph: when
	 * nothing matches exactly, the first variable whose name matches IdOrName ignoring case. Those lookups
	 * ignored case before, and game code may rely on it.
	 */
	FStoryFlowVariable* FindHostVariable(const FString& IdOrName);
	const FStoryFlowVariable* FindHostVariable(const FString& IdOrName) const;

	/**
	 * FindHostVariable for an accessor that also serves the Name and Image builtins: an exact spelling first,
	 * the builtin and then a variable, and only then a name in another case, where a builtin wins over a
	 * variable, as it did before. OutVariable is set when the answer is Variable.
	 */
	EStoryFlowCharacterField FindHostField(const FString& VariableName, FStoryFlowVariable*& OutVariable);
	EStoryFlowCharacterField FindHostField(const FString& VariableName, const FStoryFlowVariable*& OutVariable) const;
};

// ============================================================================
// Data Asset System (.sfd)
// ============================================================================

/**
 * One level of a Data Asset chain, as the runtime SEED carries it (engine contract §2.1,
 * mirroring the HTML runtime's seed entries in runtime-data-assets.js).
 *
 * This is the runtime twin of UStoryFlowDataAssetAsset, the same way FStoryFlowCharacterDef
 * is the runtime twin of UStoryFlowCharacterAsset: the subsystem copies the imported assets
 * into these at SetProject so map storage can be detached from the asset (see
 * DeepCopyMapVariables) and so the store can be built from raw JSON in tests without
 * creating UObjects.
 *
 * Unlike the character twin, this one is NEVER MUTATED — contract §3: session writes land in
 * the overlay, and "the seed is never mutated by anything, ever".
 *
 * Not BlueprintType: nothing exposes the seed to Blueprint. Blueprint reads and writes go
 * through the accessor node arms and the typed component API, both of which resolve through
 * the chain — handing out a raw seed level would hand out pre-inheritance values.
 */
USTRUCT()
struct STORYFLOWRUNTIME_API FStoryFlowDataAssetDef
{
	GENERATED_BODY()

	/** Stable da_<32 hex> id — the key everything in the contract is keyed by */
	UPROPERTY()
	FString Id;

	/** Display name (the .sfd filename base). Carried for tooling; nothing resolves through it. */
	UPROPERTY()
	FString Name;

	/** Parent asset id, empty for a root asset */
	UPROPERTY()
	FString Parent;

	/** Declarations in the seed's authored order, each carrying its own declared default */
	UPROPERTY()
	TArray<FStoryFlowVariable> Variables;

	/** This level's file overrides, keyed by variable id (contract §2.1) */
	UPROPERTY()
	TMap<FString, FStoryFlowVariant> Overrides;
};

/**
 * Resolved character data for runtime display
 */
USTRUCT(BlueprintType)
struct STORYFLOWRUNTIME_API FStoryFlowCharacterData
{
	GENERATED_BODY()

	/** Live speaker reference used by nested interpolation. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString CharacterPath;

	/** Resolved character name */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Name;

	/** Loaded character image */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	TObjectPtr<UTexture2D> Image = nullptr;

	/** Character variables (for interpolation) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	TMap<FString, FStoryFlowVariant> Variables;
};

// ============================================================================
// Runtime State Structures
// ============================================================================

/**
 * Call stack frame for script nesting (runScript nodes)
 * Scripts RETURN to the runScript node's output when they end
 */
USTRUCT()
struct STORYFLOWRUNTIME_API FStoryFlowCallFrame
{
	GENERATED_BODY()

	/** Path of the calling script */
	UPROPERTY()
	FString ScriptPath;

	/** Node ID to return to after END */
	UPROPERTY()
	FString ReturnNodeId;

	/** Reference to the calling script asset */
	UPROPERTY()
	TWeakObjectPtr<UStoryFlowScriptAsset> ScriptAsset;

	/** Saved local variables */
	UPROPERTY()
	TMap<FString, FStoryFlowVariable> SavedVariables;

	/** Saved flow call stack (flows are in-script, so we save/restore when crossing script boundaries) */
	UPROPERTY()
	TArray<FString> SavedFlowStack;
};

/**
 * Flow stack entry for in-script flow nesting (runFlow nodes)
 * Flows do NOT return - they simply end when reaching an End node
 * This stack is only for tracking depth to prevent infinite recursion
 */
USTRUCT()
struct STORYFLOWRUNTIME_API FStoryFlowFlowFrame
{
	GENERATED_BODY()

	/** Flow ID being executed */
	UPROPERTY()
	FString FlowId;
};

/**
 * Loop context for forEach nodes
 */
USTRUCT()
struct STORYFLOWRUNTIME_API FStoryFlowLoopContext
{
	GENERATED_BODY()

	/** Loop node ID */
	UPROPERTY()
	FString NodeId;

	/** Loop type */
	UPROPERTY()
	EStoryFlowLoopType Type = EStoryFlowLoopType::ForEach;

	/** Current iteration index */
	UPROPERTY()
	int32 CurrentIndex = 0;
};

// ============================================================================
// Dialogue State (for UI)
// ============================================================================

/**
 * Resolved dialogue option for display
 */
USTRUCT(BlueprintType)
struct STORYFLOWRUNTIME_API FStoryFlowDialogueOption
{
	GENERATED_BODY()

	/** Option ID */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Id;

	/** Resolved display text */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Text;
};

/**
 * Current dialogue display state
 */
USTRUCT(BlueprintType)
struct STORYFLOWRUNTIME_API FStoryFlowDialogueState
{
	GENERATED_BODY()

	/** Current dialogue node ID */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString NodeId;

	/** Resolved title text */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Title;

	/** Resolved dialogue text (with variable interpolation) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Text;

	/** Presentation tags authored on this dialogue node (empty when untagged) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	TArray<FString> Tags;

	/** Current image asset */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	TObjectPtr<UTexture2D> Image = nullptr;

	/** Current audio asset */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	TObjectPtr<USoundBase> Audio = nullptr;

	/** Current character data */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FStoryFlowCharacterData Character;

	/** Visible text blocks (non-interactive) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	TArray<FStoryFlowDialogueOption> TextBlocks;

	/** Visible options (buttons, filtered by visibility and once-only) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	TArray<FStoryFlowDialogueOption> Options;

	/** Is this state valid/active */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	bool bIsValid = false;

	/** True when dialogue can be advanced without options (narrative-only with connected output) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	bool bCanAdvance = false;

	/** True when dialogue will auto-advance after audio finishes playing */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	bool bAudioAdvanceOnEnd = false;

	/** True when player can click to skip audio and advance early (only when bAudioAdvanceOnEnd is true) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	bool bAudioAllowSkip = false;
};

// ============================================================================
// Project Metadata
// ============================================================================

/** Default script nesting limit for legacy projects (retained public API). */
constexpr int32 STORYFLOW_MAX_SCRIPT_DEPTH = 20;

/**
 * Project metadata
 */
USTRUCT(BlueprintType)
struct STORYFLOWRUNTIME_API FStoryFlowRollbackSettings
{
	GENERATED_BODY()
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow|Rollback")
	int32 Version = 1;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow|Rollback")
	bool bEnabled = false;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow|Rollback")
	int32 HistoryLimit = 100;
};

USTRUCT(BlueprintType)
struct STORYFLOWRUNTIME_API FStoryFlowRollbackAvailability
{
	GENERATED_BODY()
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow|Rollback")
	bool bCanGoBack = false;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow|Rollback")
	int32 Steps = 0;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow|Rollback")
	FString Reason = TEXT("disabled");
};

USTRUCT(BlueprintType)
struct STORYFLOWRUNTIME_API FStoryFlowRollbackResult
{
	GENERATED_BODY()
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow|Rollback")
	bool bOk = false;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow|Rollback")
	FString Reason;
};

USTRUCT(BlueprintType)
struct STORYFLOWRUNTIME_API FStoryFlowProjectMetadata
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Title;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Description;

	/** Maximum nested script calls, excluding the root script. Imported from project settings. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow", meta = (ClampMin = "1", ClampMax = "100"))
	int32 MaxScriptNesting = STORYFLOW_MAX_SCRIPT_DEPTH;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow|Rollback")
	FStoryFlowRollbackSettings DialogueRollback;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FDateTime Created;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FDateTime Modified;
};

// ============================================================================
// Utility Functions
// ============================================================================

/**
 * Parse node type string to enum
 */
STORYFLOWRUNTIME_API EStoryFlowNodeType ParseNodeType(const FString& TypeString);

/**
 * Parse an exported WIRE type string ("boolean", "map", ...) to enum. None for anything else,
 * including "category" — a declaration the editor refuses to give a value, so nothing downstream
 * ever resolves one.
 *
 * MATCHING IS CASE-SENSITIVE (ordinal) on the nine exact lowercase tokens — the wire rule of the
 * data-asset engine contract §2.1, ruled 2026-08-24, mirroring the Unity port's ordinal table.
 * The exporter writes those tokens and only those, so a differently cased string is not a type
 * this format has; accepting one would resolve payloads the other runtimes call unknown.
 *
 * THE table, not a copy of it. It used to exist twice: privately in the importer, and again in
 * the data-asset store for the accessor snapshot gate. The two were character-identical, which is
 * exactly what made the drift expensive — adding a wire type to the importer alone would import
 * variables of that type correctly and then degrade every accessor bound to one with a "type
 * changed" warning naming a type that had not changed.
 */
STORYFLOWRUNTIME_API EStoryFlowVariableType ParseVariableType(const FString& TypeString);

/**
 * Parse handle string to components
 */
USTRUCT()
struct STORYFLOWRUNTIME_API FStoryFlowHandle
{
	GENERATED_BODY()

	/** Handle direction */
	bool bIsSource = false;

	/** Node ID */
	FString NodeId;

	/** Data type (boolean, integer, float, string, etc.) */
	FString Type;

	/** Additional suffix (index, option ID, etc.) */
	FString Suffix;

	/** Parse handle string */
	static bool Parse(const FString& HandleString, FStoryFlowHandle& OutHandle);
};
