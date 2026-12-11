// Copyright 2026 StoryFlow. All Rights Reserved.

#include "Import/StoryFlowBuildInfo.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace StoryFlowBuildInfoPrivate
{
	/** A build file parsed as a JSON object, or null when it can't be read or parsed as one. */
	TSharedPtr<FJsonObject> LoadBuildJson(const FString& FilePath)
	{
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *FilePath))
		{
			return nullptr;
		}
		TSharedPtr<FJsonObject> Json;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
		if (!FJsonSerializer::Deserialize(Reader, Json))
		{
			return nullptr;
		}
		return Json;
	}
}

bool StoryFlowReadBuildInfo(const FString& BuildDir, FStoryFlowBuildInfo& Out, FString& OutError)
{
	using namespace StoryFlowBuildInfoPrivate;

	Out = FStoryFlowBuildInfo();
	OutError.Reset();
	const auto Refuse = [&Out, &OutError](const FString& Reason)
	{
		Out = FStoryFlowBuildInfo();
		OutError = Reason;
		return false;
	};

	const FString ProjectPath = FPaths::Combine(BuildDir, TEXT("project.json"));
	if (!FPaths::FileExists(ProjectPath))
	{
		return Refuse(FString::Printf(TEXT("The build at %s has no project.json."), *BuildDir));
	}
	const TSharedPtr<FJsonObject> Project = LoadBuildJson(ProjectPath);
	if (!Project.IsValid())
	{
		return Refuse(TEXT("The build's project.json is not valid JSON."));
	}

	Project->TryGetStringField(TEXT("projectId"), Out.ProjectId);
	Project->TryGetBoolField(TEXT("dataOnly"), Out.bDataOnly);
	const TSharedPtr<FJsonObject>* Metadata = nullptr;
	if (Project->TryGetObjectField(TEXT("metadata"), Metadata))
	{
		(*Metadata)->TryGetStringField(TEXT("modified"), Out.Modified);
	}

	// No contents is a build from an older StoryFlow Editor. Contents that are there are read whole or not at all.
	if (Project->HasField(TEXT("contents")))
	{
		const TSharedPtr<FJsonObject>* Contents = nullptr;
		const TArray<TSharedPtr<FJsonValue>>* ScriptValues = nullptr;
		const TArray<TSharedPtr<FJsonValue>>* MediaValues = nullptr;
		if (!Project->TryGetObjectField(TEXT("contents"), Contents)
			|| !(*Contents)->TryGetArrayField(TEXT("scripts"), ScriptValues)
			|| !(*Contents)->TryGetArrayField(TEXT("media"), MediaValues))
		{
			return Refuse(TEXT("The build's project.json lists its contents in a shape this plugin can't read."));
		}
		Out.bHasContents = true;

		for (const TSharedPtr<FJsonValue>& ScriptValue : *ScriptValues)
		{
			const TSharedPtr<FJsonObject>* ScriptObject = nullptr;
			FStoryFlowBuildScript Script;
			if (!ScriptValue.IsValid() || !ScriptValue->TryGetObject(ScriptObject)
				|| !(*ScriptObject)->TryGetStringField(TEXT("path"), Script.Path) || Script.Path.IsEmpty())
			{
				return Refuse(TEXT("The build's project.json lists a script with no path."));
			}
			// Kept with whatever id it has, none included: judging the ids is the reconcile's.
			(*ScriptObject)->TryGetStringField(TEXT("id"), Script.Id);
			Out.Scripts.Add(MoveTemp(Script));
		}

		for (const TSharedPtr<FJsonValue>& MediaValue : *MediaValues)
		{
			FString MediaPath;
			if (!MediaValue.IsValid() || !MediaValue->TryGetString(MediaPath) || MediaPath.IsEmpty())
			{
				return Refuse(TEXT("The build's project.json lists a media entry that is not a path."));
			}
			Out.Media.Add(MoveTemp(MediaPath));
		}
	}

	// The sources the export could not read and left out, written only when there are any: absent or null skipped none.
	// Read whole or not at all: a list read in part could pass for a build that left nothing out.
	const TSharedPtr<FJsonValue> SkippedField = Project->TryGetField(TEXT("skippedSources"));
	if (SkippedField.IsValid() && SkippedField->Type != EJson::Null)
	{
		const TArray<TSharedPtr<FJsonValue>>* SkippedValues = nullptr;
		if (!SkippedField->TryGetArray(SkippedValues))
		{
			return Refuse(TEXT("The build's project.json lists its skipped sources in a shape this plugin can't read."));
		}
		for (const TSharedPtr<FJsonValue>& SkippedValue : *SkippedValues)
		{
			FString Skipped;
			if (!SkippedValue.IsValid() || SkippedValue->Type != EJson::String || !SkippedValue->TryGetString(Skipped) || Skipped.IsEmpty())
			{
				return Refuse(TEXT("The build's project.json lists a skipped source that is not a path."));
			}
			Out.SkippedSources.Add(MoveTemp(Skipped));
		}
	}

	// The sidecars, read where the importer reads them. Absent from a build that lists no contents is an export from
	// before them, as the importer takes it. An export that lists its contents writes both first, so one missing then is
	// a damaged build. There but unreadable refuses too, where the importer goes on without the file: a reconcile would
	// take every character or Data Asset for deleted.
	for (const TCHAR* Sidecar : { TEXT("character-index.json"), TEXT("data-assets.json") })
	{
		if (Out.bHasContents && !FPaths::FileExists(FPaths::Combine(BuildDir, Sidecar)))
		{
			return Refuse(FString::Printf(TEXT("The build is incomplete: %s is missing. Export it again from StoryFlow Editor."), Sidecar));
		}
	}
	const FString CharacterIndexPath = FPaths::Combine(BuildDir, TEXT("character-index.json"));
	if (FPaths::FileExists(CharacterIndexPath))
	{
		const TSharedPtr<FJsonObject> CharacterIndex = LoadBuildJson(CharacterIndexPath);
		if (!CharacterIndex.IsValid())
		{
			return Refuse(TEXT("The build's character-index.json is not valid JSON."));
		}
		FString SchemaVersion;
		if (!CharacterIndex->TryGetStringField(TEXT("schemaVersion"), SchemaVersion))
		{
			return Refuse(TEXT("The build's character-index.json declares no schemaVersion."));
		}
		if (SchemaVersion != TEXT("1"))
		{
			return Refuse(FString::Printf(TEXT("The build's character-index.json declares schemaVersion '%s', which this plugin version does not read."), *SchemaVersion));
		}
		const TSharedPtr<FJsonObject>* Characters = nullptr;
		if (!CharacterIndex->TryGetObjectField(TEXT("characters"), Characters))
		{
			return Refuse(TEXT("The build's character-index.json has no characters object."));
		}
		for (const auto& Entry : (*Characters)->Values)
		{
			const FString CharacterId(Entry.Key);
			FString RecordKey;
			if (!Entry.Value.IsValid() || !Entry.Value->TryGetString(RecordKey))
			{
				return Refuse(FString::Printf(TEXT("The build's character-index.json maps %s to something other than a record key."), *CharacterId));
			}
			// As written, as the importer stores it: the export already gives the record key's exact shape.
			Out.CharacterIdToKey.Add(CharacterId, RecordKey);
		}
	}

	const FString DataAssetsPath = FPaths::Combine(BuildDir, TEXT("data-assets.json"));
	if (FPaths::FileExists(DataAssetsPath))
	{
		const TSharedPtr<FJsonObject> DataAssets = LoadBuildJson(DataAssetsPath);
		const TSharedPtr<FJsonObject>* AssetsObject = nullptr;
		if (!DataAssets.IsValid() || !DataAssets->TryGetObjectField(TEXT("dataAssets"), AssetsObject))
		{
			return Refuse(TEXT("The build's data-assets.json has no readable dataAssets object."));
		}
		for (const auto& Entry : (*AssetsObject)->Values)
		{
			Out.DataAssetIds.Add(FString(Entry.Key));
		}
	}

	return true;
}
