// Copyright 2026 StoryFlow. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "UObject/ObjectSaveContext.h"
#include "Data/StoryFlowTypes.h"
#include "StoryFlowProjectAsset.generated.h"

class UStoryFlowScriptAsset;
class UStoryFlowCharacterAsset;
class UStoryFlowDataAssetAsset;

/** The kind of StoryFlow Editor item an ownership record entry stands for. */
UENUM()
enum class EStoryFlowOwnedKind : uint8
{
	Script,
	Character,
	DataAsset,
	Media
};

/**
 * One asset Live Sync made for this project, in the ownership record later syncs reconcile from: the identity finds
 * the item in the next build, so a sync can move what moved and remove what was deleted.
 */
USTRUCT()
struct STORYFLOWRUNTIME_API FStoryFlowOwnedEntry
{
	GENERATED_BODY()

	UPROPERTY()
	EStoryFlowOwnedKind Kind = EStoryFlowOwnedKind::Script;

	/** The item's StoryFlow Editor identity: a script's id, a character's or Data Asset's `da_` id, a media path. */
	UPROPERTY()
	FString Identity;

	/** Where the item was in the build the entry was last written from. */
	UPROPERTY()
	FString SourcePath;

	/**
	 * The asset the sync made for it, as an object path. A plain string on purpose: a soft object path would make
	 * SF_Project an on-disk referencer of every asset the record lists, and the editor refuses to delete a referenced
	 * asset, so no removal could ever go through.
	 */
	UPROPERTY()
	FString Object;

	/** Media only: the content hash of the file, which recognizes a renamed one. */
	UPROPERTY()
	FString ContentHash;

	/** True while the asset could not be removed yet because something still uses it. */
	UPROPERTY()
	bool bPending = false;
};

/**
 * DataAsset containing a StoryFlow Editor project with all its scripts
 */
UCLASS(BlueprintType)
class STORYFLOWRUNTIME_API UStoryFlowProjectAsset : public UDataAsset
{
	GENERATED_BODY()

public:
	/** StoryFlow Editor version */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString Version;

	/** Export format version */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString ApiVersion;

	/** Project metadata */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FStoryFlowProjectMetadata Metadata;

	/** Entry point script path */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString StartupScript;

	/** All scripts in the project, keyed by normalized path */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	TMap<FString, UStoryFlowScriptAsset*> Scripts;

	/** Global variables (shared across scripts) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	TMap<FString, FStoryFlowVariable> GlobalVariables;

	/** Characters (each is a separate DataAsset) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	TMap<FString, UStoryFlowCharacterAsset*> Characters;

	/**
	 * Character FILE id (`da_`) -> the Characters map's key, from character-index.json
	 * (P4 contract §1.4). Values are stored VERBATIM: the export guarantees they are the
	 * exact NormalizeCharacterPath shape (lowercase, backslashes), so lookups need no
	 * re-normalization. Empty on pre-P4 exports — ids then resolve nothing and the path
	 * fields stay authoritative.
	 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	TMap<FString, FString> CharacterIdToPath;

	/**
	 * Data Assets (.sfd) the project's scripts reference, PLUS their full ancestor chains,
	 * keyed by assetId (engine contract §2.1). Keyed by id and not by path because that is
	 * what the whole contract is keyed by — pills bind ids, the resolver walks ids, saves
	 * persist ids. Each is a separate DataAsset.
	 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	TMap<FString, UStoryFlowDataAssetAsset*> DataAssets;

	/** data-assets.json localization contract. Legacy imports localize declarations only. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	int32 DataAssetLocalizationVersion = 1;

	/** Global string table */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	TMap<FString, FString> GlobalStrings;

	/**
	 * THE FILE-PRESENCE MARKER (localization spec §9): true when this project was imported from a
	 * build that carried a `localization.json` beside its artifacts.
	 *
	 * A bool and not a "are there any tables" test ON PURPOSE. An absent sidecar and a sidecar
	 * carrying no rows are the same empty TMap in C++, and only one of them is a pre-localization
	 * export. The contract branches on the FILE EXISTING, never on a key count: an author who
	 * registered a language and translated nothing still ships full tables of source text, and
	 * that is a localized project. False here means source-only and ZERO behavior change — every
	 * lookup below falls straight through to the artifact tables it always used.
	 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	bool bHasLocalization = false;

	/**
	 * The language the documents are AUTHORED in, and therefore the language the artifacts' own
	 * `strings` blocks hold — the second tier of the lookup. "en" without a sidecar, which is
	 * exactly what every pre-localization export's `strings` block is keyed by.
	 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	FString SourceLanguage = TEXT("en");

	/** The project's TARGET languages, in the author's registry order. Never includes the source. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	TArray<FStoryFlowLanguage> Languages;

	/**
	 * `<language code>` -> that language's FULL, PRE-RESOLVED table, straight from the sidecar.
	 *
	 * Full and pre-resolved is the whole engine contract (§9): the export already applied every
	 * fallback rule — an outdated row ships the OLD translation, an untranslated or cleared one
	 * ships the source text, an orphan has no row at all — so this plugin computes NO status,
	 * compares NO hash, and holds no rule beyond the three-step lookup in GetGlobalString.
	 *
	 * These ids are the ids that KEYED an engine artifact. `.sfui` widget and dropdown strings
	 * have no rows here and never will: `.sfui` documents do not reach a plugin at all and their
	 * text localizes in the HTML lane. Their absence is the contract, not a missing feature.
	 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	TMap<FString, FStoryFlowStringTable> LanguageStrings;

	/** Resolved Unreal asset references */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	TMap<FString, TSoftObjectPtr<UObject>> ResolvedAssets;

	/** A script's old path -> its path now, for scripts moved or renamed in StoryFlow Editor, kept so an old path can still find the script. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	TMap<FString, FString> ScriptAliases;

	/** A character's old record key -> its record key now, for characters moved or renamed in StoryFlow Editor. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "StoryFlow")
	TMap<FString, FString> CharacterAliases;

#if WITH_EDITORONLY_DATA
	/** Hash of the StoryFlow source this asset was last successfully imported
	    and saved from; lets sync skip rewriting unchanged assets. Cleared when
	    a save fails so the next sync retries. */
	UPROPERTY()
	FString ImportedSourceHash;

	/** project.json's projectId of the project OwnedEntries belongs to: empty before its first reconciling sync. */
	UPROPERTY()
	FString SyncedProjectId;

	/** metadata.modified of the last build reconciled, kept so an older build never moves or removes anything. */
	UPROPERTY()
	FString LastReconciledExport;

	/** The ownership record: every asset this project's syncs made, by StoryFlow Editor identity. */
	UPROPERTY()
	TArray<FStoryFlowOwnedEntry> OwnedEntries;

	/** The shape the ownership record was written in: 1 from the first reconciling sync, 0 before it. */
	UPROPERTY()
	int32 RecordVersion = 0;

	/**
	 * Object paths Clean Up Leftovers leaves alone, plain strings as the record's objects are: what the record forgot when
	 * this folder switched to another project, so two projects sharing it never offer each other's assets, and what the
	 * user chose to keep. Neither a sync's count nor the command offers them. One goes once the record owns its object
	 * again or the asset is gone.
	 */
	UPROPERTY()
	TArray<FString> IgnoredLeftovers;
#endif

public:
	/** Get the startup script asset */
	UFUNCTION(BlueprintPure, Category = "StoryFlow")
	UStoryFlowScriptAsset* GetStartupScriptAsset() const;

	/**
	 * Get a script by path. When no script has the path, one a script had before it moved or was renamed in StoryFlow
	 * Editor finds that script through ScriptAliases, with a warning once a session naming both paths.
	 */
	UFUNCTION(BlueprintPure, Category = "StoryFlow")
	UStoryFlowScriptAsset* GetScriptByPath(const FString& ScriptPath) const;

	/** Get a global variable by name */
	UFUNCTION(BlueprintPure, Category = "StoryFlow")
	FStoryFlowVariable GetGlobalVariable(const FString& VariableName) const;

	/** Check if a global variable exists by name */
	UFUNCTION(BlueprintPure, Category = "StoryFlow")
	bool HasGlobalVariable(const FString& VariableName) const;

	/**
	 * Get a character asset by path. When no character has the key, one a character had before it moved or was renamed in
	 * StoryFlow Editor finds that character, as GetScriptByPath finds a moved script.
	 */
	UFUNCTION(BlueprintPure, Category = "StoryFlow")
	UStoryFlowCharacterAsset* GetCharacterAsset(const FString& CharacterPath) const;

	/**
	 * The key a character has now, for CharacterKey, a key it had before it moved or was renamed in StoryFlow Editor
	 * (CharacterAliases), with a warning once a session naming both. Empty when no character of this project moved from
	 * CharacterKey or one has CharacterKey itself, since a real character always wins.
	 */
	FString ResolveCharacterAlias(const FString& CharacterKey) const;

	/** Start a session: an old path or key warns again the first time it finds the item that moved. SetProject calls it. */
	void ResetAliasWarnings();

	/** Get a global string */
	UFUNCTION(BlueprintPure, Category = "StoryFlow")
	FString GetGlobalString(const FString& Key, const FString& LanguageCode = TEXT("en")) const;

	/**
	 * THE OVERLAY TIER (localization spec §9), and the first step of every string lookup in this
	 * plugin: the sidecar's row for `Key` in `LanguageCode`, or null when there is none.
	 *
	 * Null covers all four ways a row can be absent — no sidecar, an unknown code, the SOURCE
	 * language (which has no table by construction), and an id this table does not carry — and
	 * every one of them means the same thing to a caller: fall through to the artifact's own
	 * source table. An EMPTY row reads as absent too: the export already turned a cleared
	 * translation back into source text, and this is the second net for a hand-edited sidecar.
	 */
	const FString* FindLocalizedString(const FString& Key, const FString& LanguageCode) const;

	/**
	 * The code this project actually carries that matches `Code`, or EMPTY when it carries none.
	 *
	 * Case-INSENSITIVE with the registered casing winning, matching the HTML runtime's
	 * resolveLanguage and the store's own rule that a code IS a file name: "ES" and "es" are one
	 * language, and the canonical form is the one the tables are keyed by. The SOURCE language
	 * matches too — running in the authored language is a legitimate choice, it simply has no
	 * table. A project with no sidecar therefore matches its source language and nothing else.
	 */
	FString ResolveLanguageCode(const FString& Code) const;

	/** Unpack array variables after loading from disk */
	virtual void PostLoad() override;

	/** Pack array variables before saving */
	virtual void PreSave(FObjectPreSaveContext SaveContext) override;

private:
	/** The old script paths and character keys that have warned this session. */
	mutable TSet<FString> WarnedAliases;

	/** Warn that OldPath, the path or key of a moved script or character, was used, unless it has warned this session. */
	void WarnAliasOnce(const TCHAR* Kind, const TCHAR* Noun, const FString& OldPath, const FString& NewPath) const;
};
