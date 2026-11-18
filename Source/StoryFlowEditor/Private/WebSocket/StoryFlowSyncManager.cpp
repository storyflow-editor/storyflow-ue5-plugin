// Copyright 2026 StoryFlow. All Rights Reserved.

#include "WebSocket/StoryFlowSyncManager.h"
#include "Dom/JsonObject.h"
#include "StoryFlowRuntime.h"
#include "WebSocket/StoryFlowWebSocketClient.h"
#include "Import/StoryFlowImporter.h"
#include "Import/StoryFlowReconcile.h"
#include "Data/StoryFlowProjectAsset.h"
#include "Async/Async.h"
#include "Editor.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"

FStoryFlowSyncManager::FStoryFlowSyncManager()
{
}

FStoryFlowSyncManager::~FStoryFlowSyncManager()
{
	Shutdown();
}

void FStoryFlowSyncManager::Initialize(TSharedPtr<FStoryFlowWebSocketClient> InClient)
{
	Client = InClient;

	if (Client.IsValid())
	{
		MessageReceivedHandle = Client->OnMessageReceived.AddRaw(this, &FStoryFlowSyncManager::HandleMessage);
	}
}

void FStoryFlowSyncManager::Shutdown()
{
	if (Client.IsValid() && MessageReceivedHandle.IsValid())
	{
		Client->OnMessageReceived.Remove(MessageReceivedHandle);
		MessageReceivedHandle.Reset();
	}

	Client.Reset();
}

void FStoryFlowSyncManager::SetContentPath(const FString& Path)
{
	ContentPath = Path;
}

void FStoryFlowSyncManager::SetProjectPath(const FString& Path)
{
	ProjectPath = Path;
}

void FStoryFlowSyncManager::HandleMessage(const FString& Type, TSharedPtr<FJsonObject> Payload)
{
	if (Type == TEXT("project-updated"))
	{
		HandleProjectUpdated(Payload);
	}
	else if (Type == TEXT("sync-failed"))
	{
		// A sync StoryFlow Editor could not run: its export failed or its files could not be saved
		FString Reason;
		if (Payload.IsValid())
		{
			Payload->TryGetStringField(TEXT("message"), Reason);
		}
		UE_LOG(LogStoryFlow, Error, TEXT("StoryFlow: Sync failed in StoryFlow Editor: %s"), *Reason);
	}
}

void FStoryFlowSyncManager::HandleProjectUpdated(const TSharedPtr<FJsonObject>& Payload)
{
	if (!Payload.IsValid())
	{
		return;
	}

	// Get project path from payload
	FString NewProjectPath;
	if (Payload->TryGetStringField(TEXT("projectPath"), NewProjectPath) && !NewProjectPath.IsEmpty())
	{
		ProjectPath = NewProjectPath;
	}

	// Get build directory
	FString BuildDir = FPaths::Combine(ProjectPath, TEXT("build"));
	if (!FPaths::DirectoryExists(BuildDir))
	{
		UE_LOG(LogStoryFlow, Warning, TEXT("StoryFlow: Build directory not found: %s"), *BuildDir);
		return;
	}

	// Ensure import runs on the game thread (WebSocket callbacks may arrive on other threads)
	FString CapturedBuildDir = BuildDir;
	FString CapturedContentPath = ContentPath;
	TWeakPtr<FStoryFlowSyncManager> WeakSelf = AsShared();

	AsyncTask(ENamedThreads::GameThread, [WeakSelf, CapturedBuildDir, CapturedContentPath]()
	{
		TSharedPtr<FStoryFlowSyncManager> Self = WeakSelf.Pin();
		if (!Self.IsValid())
		{
			return;
		}

		if (Self->bImporting)
		{
			UE_LOG(LogStoryFlow, Warning, TEXT("StoryFlow: Import already in progress, skipping sync request"));
			return;
		}

		if (GEditor && GEditor->IsPlaySessionInProgress())
		{
			UE_LOG(LogStoryFlow, Warning, TEXT("StoryFlow: Cannot sync while Play-In-Editor is active. Stop playing to sync."));
			return;
		}

		Self->bImporting = true;

		FStoryFlowReconcileReport Report;
		UStoryFlowProjectAsset* ImportedAsset = UStoryFlowImporter::ImportProject(CapturedBuildDir, CapturedContentPath, Report);
		Self->ProjectAsset.Reset(ImportedAsset);

		Self->bImporting = false;

		if (ImportedAsset)
		{
			// The import has logged what it moved, removed and kept, and why it did not, each once
			UE_LOG(LogStoryFlow, Log, TEXT("StoryFlow: Project synced successfully"));
			const FString Summary = Report.Summary();
			if (!Summary.IsEmpty() && FSlateApplication::IsInitialized())
			{
				FNotificationInfo Info(FText::FromString(TEXT("StoryFlow Editor project synced")));
				Info.SubText = FText::FromString(Summary);
				Info.ExpireDuration = 5.0f;
				FSlateNotificationManager::Get().AddNotification(Info);
			}
			Self->OnSyncComplete.Broadcast(ImportedAsset);
		}
		else
		{
			UE_LOG(LogStoryFlow, Error, TEXT("StoryFlow: Failed to import project"));
		}
	});
}

