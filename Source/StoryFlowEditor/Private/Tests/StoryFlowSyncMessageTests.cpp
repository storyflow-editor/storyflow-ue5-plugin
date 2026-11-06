// Copyright 2026 StoryFlow. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "WebSocket/StoryFlowSyncManager.h"
#include "WebSocket/StoryFlowWebSocketClient.h"

// StoryFlow Editor sends sync-failed when a sync an engine asked for did not run there: its export failed, or its files
// could not be saved first. The sync manager logs it with the reason, as an error like a failed import, so the Output Log
// says why no sync arrived.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowSyncFailedMessageTest,
	"StoryFlow.Sync.LogsASyncTheEditorCouldNotRun",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowSyncFailedMessageTest::RunTest(const FString& Parameters)
{
	auto Client = MakeShared<FStoryFlowWebSocketClient>();
	auto Sync = MakeShared<FStoryFlowSyncManager>();
	Sync->Initialize(Client);
	AddExpectedError(TEXT("Sync failed in StoryFlow Editor: The build folder is read-only"), EAutomationExpectedErrorFlags::Contains, 1);

	auto Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("message"), TEXT("The build folder is read-only"));
	Client->OnMessageReceived.Broadcast(TEXT("sync-failed"), Payload);

	Sync->Shutdown();
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
