// Copyright 2026 StoryFlow. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "Data/StoryFlowDataAssetStore.h"
#include "Data/StoryFlowTypes.h"
#include "StoryFlowSaveGame.generated.h"

class UStoryFlowProjectAsset;

/**
 * Save game object that persists the state of a StoryFlow Editor story.
 *
 * Stores global variables, runtime characters, and once-only option tracking
 * as a JSON string. JSON is used because FStoryFlowVariant::ArrayValue is not
 * a UPROPERTY (UHT can't handle recursive struct arrays), so Unreal's built-in
 * serialization silently drops array data.
 */
UCLASS()
class STORYFLOWRUNTIME_API UStoryFlowSaveGame : public USaveGame
{
	GENERATED_BODY()

public:
	/** JSON-encoded save data containing globals, characters, and once-only options */
	UPROPERTY()
	FString SaveDataJson;

	/** Save format version for future compatibility */
	UPROPERTY()
	FString SaveVersion = TEXT("1");
};

/** JSON serialization helpers for StoryFlow save data */
namespace StoryFlowSaveHelpers
{
	/**
	 * Serialize global variables, runtime characters, once-only options and the Data Asset
	 * overlay to a JSON string.
	 *
	 * The overlay rides the `dataAssets` root key (contract §7): sparse, BARE values, always
	 * present and `{}` when nothing was written — the shape the HTML runtime already persists
	 * (runtime-save.js buildEnvelope), and the first envelope section all four runtimes share.
	 *
	 * SHAPE-identical, not byte-identical: the keys inside each object come out in TMap iteration
	 * order, which is neither sorted nor the order they were written, and the other runtimes use
	 * their own containers. A porter checking parity must compare STRUCTURALLY (the golden save
	 * test's JsonEquals is the reference for what that means: object keys unordered, ARRAY and
	 * map-entry order significant), never by diffing the two documents as text.
	 *
	 * The SEED is passed for shape, never for values: an empty array and a scalar are the same
	 * variant in C++ (FStoryFlowVariant carries the ELEMENT type, with no "is an array" flag),
	 * and only the declaration can say which one an empty container is.
	 */
	STORYFLOWRUNTIME_API FString SerializeSaveData(
		const TMap<FString, FStoryFlowVariable>& GlobalVariables,
		const TMap<FString, FStoryFlowCharacterDef>& RuntimeCharacters,
		const TSet<FString>& UsedOnceOnlyOptions,
		const StoryFlowDataAssets::FSeed& DataAssetSeed,
		const StoryFlowDataAssets::FOverlay& DataAssetOverlay);

	/**
	 * Deserialize a JSON string back into global variables, runtime characters, once-only
	 * options and the Data Asset overlay.
	 *
	 * OutGlobalVariables and OutRuntimeCharacters come back holding exactly the records the save
	 * carries. A game never runs on them as they are: LoadFromSlot puts them onto the project's own
	 * records with ApplySavedState.
	 *
	 * The overlay load is REPLACE, never merge (contract §7): OutDataAssetOverlay is cleared
	 * first, so an absent or malformed `dataAssets` key — every save written before this key
	 * existed — correctly restores seed state. The saved table carries bare values, so the
	 * SEED's declarations are the type authority on the way back in, the same two-pass posture
	 * the importer takes with overrides.
	 *
	 * Project, when given, loads a character saved under a key it had before it moved or was renamed in
	 * StoryFlow Editor at the key it has now (the project's CharacterAliases). A saved key a character
	 * of the project has loads where it is, as does an old key whose new key the save holds itself: a
	 * real character always wins. So does every old key of two or more that would land on one
	 * character: what loads never depends on the save's order.
	 */
	STORYFLOWRUNTIME_API bool DeserializeSaveData(
		const FString& JsonString,
		TMap<FString, FStoryFlowVariable>& OutGlobalVariables,
		TMap<FString, FStoryFlowCharacterDef>& OutRuntimeCharacters,
		TSet<FString>& OutUsedOnceOnlyOptions,
		const StoryFlowDataAssets::FSeed& DataAssetSeed,
		StoryFlowDataAssets::FOverlay& OutDataAssetOverlay,
		const UStoryFlowProjectAsset* Project = nullptr);

	/**
	 * Put a save's global variables and characters onto the project's own records, as the HTML
	 * runtime's Load Game does (runtime-save.js mergeSavedVariables, runtime-media.js
	 * restoreCharacterValues).
	 *
	 * GlobalVariables and RuntimeCharacters come in holding the project's records as a new game has
	 * them. A global takes its saved value by id, and a character takes its saved name, image and
	 * variable values by record key, each variable by id and then by name. Everything the save does
	 * not carry keeps the project's value, so a variable or character added since the save is still
	 * there after loading it. Dropped instead: a saved record the project no longer has, and a saved
	 * value that no longer fits its declaration (another type, array flag or map key or value type,
	 * or an enum option the declaration has lost). Declarations always stay the project's.
	 *
	 * A character name the save marks as authored (not written by the story) keeps the project's
	 * name: no runtime write produces one, so the saved copy can only be the project's own key, or
	 * an older export's key that no longer resolves.
	 */
	STORYFLOWRUNTIME_API void ApplySavedState(
		const TMap<FString, FStoryFlowVariable>& SavedGlobalVariables,
		const TMap<FString, FStoryFlowCharacterDef>& SavedCharacters,
		TMap<FString, FStoryFlowVariable>& GlobalVariables,
		TMap<FString, FStoryFlowCharacterDef>& RuntimeCharacters);
}
