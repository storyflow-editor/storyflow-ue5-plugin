// Copyright 2026 StoryFlow. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Data/StoryFlowProjectAsset.h"
#include "Data/StoryFlowSaveGame.h"
#include "Data/StoryFlowTypes.h"
#include "Kismet/GameplayStatics.h"
#include "StoryFlowScopedWorld.h"
#include "Subsystems/StoryFlowSubsystem.h"
#include "UObject/GCObjectScopeGuard.h"
#include "UObject/Package.h"

/**
 * Loading a save puts its global variables onto the project's own, as the HTML runtime's Load Game
 * does (runtime-save.js mergeSavedVariables): a variable added since the save keeps its project value,
 * one deleted since is dropped, and a saved value whose type, array flag or enum options no longer fit
 * its variable leaves the project's value in place. The declarations always stay the project's.
 *
 * Run via: Session Frontend > Automation > "StoryFlow.Save.Globals", or
 *   UnrealEditor-Cmd.exe StoryFlow.uproject -ExecCmds="Automation RunTests StoryFlow.Save.Globals" -TestExit="Automation Test Queue Empty" -unattended -nullrhi
 */

namespace StoryFlowGlobalSaveTestHelpers
{
	const TCHAR* SlotName = TEXT("StoryFlowGlobalSaveTest");

	FStoryFlowVariable MakeGlobal(const TCHAR* Id, const TCHAR* Name, EStoryFlowVariableType Type, const FStoryFlowVariant& Value)
	{
		FStoryFlowVariable Variable;
		Variable.Id = Id;
		Variable.Name = Name;
		Variable.Type = Type;
		Variable.Value = Value;
		return Variable;
	}

	FStoryFlowVariant StringValue(const TCHAR* Text)
	{
		FStoryFlowVariant Value;
		Value.SetString(Text);
		return Value;
	}

	/** Gold, Mood, Rank, Items and Trust, as the project declares them now. */
	UStoryFlowProjectAsset* MakeProject()
	{
		UStoryFlowProjectAsset* Project = NewObject<UStoryFlowProjectAsset>(GetTransientPackage());

		FStoryFlowVariant Gold;
		Gold.SetInt(10);
		Project->GlobalVariables.Add(TEXT("var_gold"), MakeGlobal(TEXT("var_gold"), TEXT("Gold"), EStoryFlowVariableType::Integer, Gold));

		FStoryFlowVariant Calm;
		Calm.SetEnum(TEXT("calm"));
		FStoryFlowVariable Mood = MakeGlobal(TEXT("var_mood"), TEXT("Mood"), EStoryFlowVariableType::Enum, Calm);
		Mood.EnumValues = { TEXT("calm"), TEXT("angry") };
		Project->GlobalVariables.Add(Mood.Id, Mood);

		FStoryFlowVariant Private;
		Private.SetEnum(TEXT("private"));
		FStoryFlowVariable Rank = MakeGlobal(TEXT("var_rank"), TEXT("Rank"), EStoryFlowVariableType::Enum, Private);
		Rank.EnumValues = { TEXT("private"), TEXT("sergeant") };
		Project->GlobalVariables.Add(Rank.Id, Rank);

		FStoryFlowVariant Items;
		Items.SetArray({ StringValue(TEXT("map")) }, EStoryFlowVariableType::String);
		FStoryFlowVariable ItemsVariable = MakeGlobal(TEXT("var_items"), TEXT("Items"), EStoryFlowVariableType::String, Items);
		ItemsVariable.bIsArray = true;
		Project->GlobalVariables.Add(ItemsVariable.Id, ItemsVariable);

		FStoryFlowVariant Trust;
		Trust.SetBool(true);
		Project->GlobalVariables.Add(TEXT("var_trust"), MakeGlobal(TEXT("var_trust"), TEXT("Trust"), EStoryFlowVariableType::Boolean, Trust));

		return Project;
	}

	/**
	 * A save written before the project changed: Mood was text then, Rank had a "captain" option, Trust
	 * did not exist yet and Gone has been deleted since.
	 */
	const TCHAR* OlderSaveJson = TEXT(R"JSON({"version":"1","globalVariables":{
		"var_gold":{"id":"var_gold","name":"Gold","type":"Integer","isArray":false,"value":40},
		"var_mood":{"id":"var_mood","name":"Mood","type":"String","isArray":false,"value":"happy"},
		"var_rank":{"id":"var_rank","name":"Rank","type":"Enum","isArray":false,"value":"captain","enumValues":["private","captain"]},
		"var_items":{"id":"var_items","name":"Items","type":"String","isArray":true,"value":["map","rope"]},
		"var_gone":{"id":"var_gone","name":"Gone","type":"Integer","isArray":false,"value":5}
		},"characters":{},"usedOnceOnlyOptions":[],"dataAssets":{}})JSON");
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowGlobalSaveLoadsOntoProjectTest,
	"StoryFlow.Save.Globals.LoadPutsTheSaveOntoTheProject",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowGlobalSaveLoadsOntoProjectTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowGlobalSaveTestHelpers;

	StoryFlowTestWorld::FScopedWorld W;
	if (!TestTrue(TEXT("world initializes"), W.Init()))
	{
		return false;
	}
	UStoryFlowProjectAsset* Project = MakeProject();
	FGCObjectScopeGuard ProjectGuard(Project);
	W.Subsystem->SetProject(Project);

	UStoryFlowSaveGame* Save = NewObject<UStoryFlowSaveGame>();
	Save->SaveDataJson = OlderSaveJson;
	if (!TestTrue(TEXT("the older save writes to the slot"), UGameplayStatics::SaveGameToSlot(Save, SlotName, 0)))
	{
		return false;
	}

	// A session write to a variable the save does not carry, which the loaded game must not keep.
	W.Subsystem->GetGlobalVariables().FindChecked(TEXT("var_trust")).Value.SetBool(false);

	const bool bLoaded = W.Subsystem->LoadFromSlot(SlotName, 0);
	UGameplayStatics::DeleteGameInSlot(SlotName, 0);
	if (!TestTrue(TEXT("the older save loads"), bLoaded))
	{
		return false;
	}

	const TMap<FString, FStoryFlowVariable>& Globals = W.Subsystem->GetGlobalVariables();
	TestEqual(TEXT("the loaded game has the project's five variables"), Globals.Num(), 5);
	TestFalse(TEXT("a saved variable the project deleted is dropped"), Globals.Contains(TEXT("var_gone")));

	if (const FStoryFlowVariable* Gold = Globals.Find(TEXT("var_gold")))
	{
		TestEqual(TEXT("a saved value that still fits comes back"), Gold->Value.GetInt(), 40);
	}
	if (const FStoryFlowVariable* Mood = Globals.Find(TEXT("var_mood")))
	{
		TestEqual(TEXT("a value saved as another type leaves the project's value"), Mood->Value.GetString(), FString(TEXT("calm")));
		TestEqual(TEXT("and the project's enum options"), Mood->EnumValues.Num(), 2);
	}
	if (const FStoryFlowVariable* Rank = Globals.Find(TEXT("var_rank")))
	{
		TestEqual(TEXT("an enum option the project no longer has leaves the project's value"), Rank->Value.GetString(), FString(TEXT("private")));
		TestTrue(TEXT("and the options stay the project's, not the save's"), Rank->EnumValues.Contains(TEXT("sergeant")));
	}
	if (const FStoryFlowVariable* Items = Globals.Find(TEXT("var_items")))
	{
		const TArray<FStoryFlowVariant>& Elements = Items->Value.GetArray();
		if (TestEqual(TEXT("a saved list comes back whole"), Elements.Num(), 2))
		{
			TestEqual(TEXT("in its saved order"), Elements[1].GetString(), FString(TEXT("rope")));
		}
	}
	if (const FStoryFlowVariable* Trust = Globals.Find(TEXT("var_trust")))
	{
		TestTrue(TEXT("a variable added since the save has the project's value, not the session's"), Trust->Value.GetBool());
	}
	else
	{
		AddError(TEXT("the load lost the variable added since the save"));
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
