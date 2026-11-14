// Copyright 2026 StoryFlow. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/StoryFlowComponent.h"
#include "Data/StoryFlowHandles.h"
#include "Data/StoryFlowProjectAsset.h"
#include "Data/StoryFlowScriptAsset.h"
#include "Data/StoryFlowTypes.h"
#include "Engine/Texture2D.h"
#include "Sound/SoundWave.h"
#include "StoryFlowCharacterIndexFixture.h"
#include "StoryFlowScopedWorld.h"
#include "Subsystems/StoryFlowSubsystem.h"
#include "UObject/GCObjectScopeGuard.h"
#include "UObject/Package.h"

/**
 * A Dialogue node's Image, Audio and Character input pins, as the HTML runtime reads them: the wired value
 * first, else the one picked in the node, evaluated when the line is entered through an edge and kept when
 * the same line is shown again; the node's Image, Audio and Character outputs give what the line showed.
 *
 * Built on the two-character fixture (StoryFlowCharacterIndexFixture.h): hero and villain, each with an id.
 *
 * Run via: UnrealEditor-Cmd.exe StoryFlow.uproject -ExecCmds="Automation RunTests StoryFlow.Dialogue.InputPins" -TestExit="Automation Test Queue Empty" -unattended -nullrhi
 */

namespace StoryFlowDialogueInputPinTestHelpers
{
	using namespace StoryFlowCharacterIndexTestHelpers;

	const TCHAR* PickedImageKey = TEXT("img_picked");
	const TCHAR* PickedAudioKey = TEXT("aud_picked");
	const TCHAR* GlobalImageKey = TEXT("img_global");
	const TCHAR* GlobalAudioKey = TEXT("aud_global");

	FStoryFlowVariable MakeGlobal(const TCHAR* Id, const TCHAR* Name, EStoryFlowVariableType Type, const TCHAR* Value)
	{
		FStoryFlowVariable Var;
		Var.Id = Id;
		Var.Name = Name;
		Var.Type = Type;
		Var.Value.SetString(Value);
		return Var;
	}

	/** A global variable getter (getCharacter / getImage / getAudio) */
	FStoryFlowNode MakeGlobalGetter(const TCHAR* Id, EStoryFlowNodeType Type, const TCHAR* TypeString, const TCHAR* Variable)
	{
		FStoryFlowNode N = MakeNode(Id, Type, TypeString);
		N.Data.Variable = Variable;
		N.Data.bIsGlobal = true;
		return N;
	}

	FStoryFlowNode MakeLine(const TCHAR* Id, const TCHAR* Text)
	{
		FStoryFlowNode N = MakeNode(Id, EStoryFlowNodeType::Dialogue, TEXT("dialogue"));
		N.Data.Text = Text;
		return N;
	}

	void AddChoice(FStoryFlowNode& Line, const TCHAR* OptionId)
	{
		FStoryFlowChoice Choice;
		Choice.Id = OptionId;
		Choice.Text = OptionId;
		Line.Data.Options.Add(Choice);
	}

	/** A data wire from Source's output pin to Target's input pin */
	void Wire(UStoryFlowScriptAsset* Script, const TCHAR* Source, const FString& OutSuffix, const TCHAR* Target, const FString& InSuffix)
	{
		Script->Connections.Add(MakeEdge(Source, Target, StoryFlowHandles::Source(Source, OutSuffix), StoryFlowHandles::Target(Target, InSuffix)));
	}

	/** A flow edge from Source's handle (empty = header output) to Target's input */
	void Flow(UStoryFlowScriptAsset* Script, const TCHAR* Source, const TCHAR* SourceSuffix, const TCHAR* Target)
	{
		Script->Connections.Add(MakeEdge(Source, Target, StoryFlowHandles::Source(Source, SourceSuffix), StoryFlowHandles::Target(Target)));
	}
}

// ============================================================================
// Wired pins win, are kept when the line is shown again, and feed the outputs
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDialogueWiredInputPinsTest,
	"StoryFlow.Dialogue.InputPins.Wired",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowDialogueWiredInputPinsTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowDialogueInputPinTestHelpers;

	StoryFlowTestWorld::FScopedWorld W;
	if (!TestTrue(TEXT("world initializes"), W.Init()))
	{
		return false;
	}
	UStoryFlowProjectAsset* Project = ImportFixture(*this, TwoCharacterIndex, TwoCharacterVariablesJson);
	if (!Project)
	{
		return false;
	}
	FGCObjectScopeGuard ProjectGuard(Project);

	UTexture2D* PickedImage = NewObject<UTexture2D>(GetTransientPackage());
	UTexture2D* GlobalImage = NewObject<UTexture2D>(GetTransientPackage());
	USoundWave* PickedAudio = NewObject<USoundWave>(GetTransientPackage());
	USoundWave* GlobalAudio = NewObject<USoundWave>(GetTransientPackage());
	FGCObjectScopeGuard G1(PickedImage), G2(GlobalImage), G3(PickedAudio), G4(GlobalAudio);

	// The user's case: a global character variable wired into the Character pin. It holds the villain's id
	// while every line picks the hero. The global image and audio live in the project's assets
	Project->GlobalVariables.Add(TEXT("g_speaker"), MakeGlobal(TEXT("g_speaker"), TEXT("Speaker"), EStoryFlowVariableType::Character, VillainId));
	Project->GlobalVariables.Add(TEXT("g_image"), MakeGlobal(TEXT("g_image"), TEXT("Scene"), EStoryFlowVariableType::Image, GlobalImageKey));
	Project->GlobalVariables.Add(TEXT("g_audio"), MakeGlobal(TEXT("g_audio"), TEXT("Voice"), EStoryFlowVariableType::Audio, GlobalAudioKey));
	Project->ResolvedAssets.Add(GlobalImageKey, TSoftObjectPtr<UObject>(GlobalImage));
	Project->ResolvedAssets.Add(GlobalAudioKey, TSoftObjectPtr<UObject>(GlobalAudio));

	// start -> D1 (all three pins wired from globals; options: "stay" sets the speaker global to the hero
	// and comes back to D1, "next" goes on to D2) ; D2 picks nothing and takes all three from D1's outputs
	UStoryFlowScriptAsset* Script = NewObject<UStoryFlowScriptAsset>(GetTransientPackage());
	FGCObjectScopeGuard ScriptGuard(Script);
	Script->StartNode = TEXT("0");
	Script->ResolvedAssets.Add(PickedImageKey, TSoftObjectPtr<UObject>(PickedImage));
	Script->ResolvedAssets.Add(PickedAudioKey, TSoftObjectPtr<UObject>(PickedAudio));
	Script->Nodes.Add(TEXT("0"), MakeNode(TEXT("0"), EStoryFlowNodeType::Start, TEXT("start")));
	{
		FStoryFlowNode D1 = MakeLine(TEXT("1"), TEXT("{Character.Name} speaks"));
		D1.Data.Character = HeroKey;
		D1.Data.CharacterRefId = HeroId;
		D1.Data.Image = PickedImageKey;
		D1.Data.Audio = PickedAudioKey;
		AddChoice(D1, TEXT("stay"));
		AddChoice(D1, TEXT("next"));
		Script->Nodes.Add(D1.Id, D1);
	}
	{
		FStoryFlowNode D2 = MakeLine(TEXT("2"), TEXT("{Character.Name} answers"));
		AddChoice(D2, TEXT("done"));
		Script->Nodes.Add(D2.Id, D2);
	}
	Script->Nodes.Add(TEXT("GC"), MakeGlobalGetter(TEXT("GC"), EStoryFlowNodeType::GetCharacter, TEXT("getCharacter"), TEXT("g_speaker")));
	Script->Nodes.Add(TEXT("GI"), MakeGlobalGetter(TEXT("GI"), EStoryFlowNodeType::GetImage, TEXT("getImage"), TEXT("g_image")));
	Script->Nodes.Add(TEXT("GA"), MakeGlobalGetter(TEXT("GA"), EStoryFlowNodeType::GetAudio, TEXT("getAudio"), TEXT("g_audio")));
	{
		FStoryFlowNode Set = MakeGlobalGetter(TEXT("SC"), EStoryFlowNodeType::SetCharacter, TEXT("setCharacter"), TEXT("g_speaker"));
		Set.Data.Value.SetString(HeroId);
		Script->Nodes.Add(Set.Id, Set);
	}
	Wire(Script, TEXT("GC"), TEXT("character-"), TEXT("1"), StoryFlowHandles::In_DialogueCharacter);
	Wire(Script, TEXT("GI"), TEXT("image-"), TEXT("1"), StoryFlowHandles::In_DialogueImage);
	Wire(Script, TEXT("GA"), TEXT("audio-"), TEXT("1"), StoryFlowHandles::In_DialogueAudio);
	Wire(Script, TEXT("1"), StoryFlowHandles::Out_DialogueCharacter, TEXT("2"), StoryFlowHandles::In_DialogueCharacter);
	Wire(Script, TEXT("1"), StoryFlowHandles::Out_DialogueImage, TEXT("2"), StoryFlowHandles::In_DialogueImage);
	Wire(Script, TEXT("1"), StoryFlowHandles::Out_DialogueAudio, TEXT("2"), StoryFlowHandles::In_DialogueAudio);
	Flow(Script, TEXT("0"), TEXT(""), TEXT("1"));
	Flow(Script, TEXT("1"), TEXT("stay"), TEXT("SC"));
	Flow(Script, TEXT("1"), TEXT("next"), TEXT("2"));
	Script->BuildConnectionIndices();

	Script->ScriptPath = TEXT("wiredpins");
	Project->Scripts.Add(TEXT("wiredpins"), Script);
	Project->Metadata.DialogueRollback.bEnabled = true;
	W.Subsystem->SetProject(Project);
	W.Component->StartDialogueWithScript(TEXT("wiredpins"));

	{
		const FStoryFlowDialogueState Line = W.Component->GetCurrentDialogue();
		TestEqual(TEXT("wired global character is the speaker"), Line.Character.Name, FString(TEXT("Villain")));
		TestEqual(TEXT("speaker record key"), Line.Character.CharacterPath, FString(VillainKey));
		TestEqual(TEXT("lipsync speaker path follows the wire"), W.Component->GetCurrentSpeakerPath(), FString(VillainKey));
		TestEqual(TEXT("{Character.Name} names the wired speaker"), Line.Text, FString(TEXT("Villain speaks")));
		TestTrue(TEXT("wired image (a global asset) is shown"), Line.Image == GlobalImage);
		TestTrue(TEXT("wired audio (a global asset) is the line's audio"), Line.Audio == GlobalAudio);
	}

	// The option runs a Set Character that points the global at the hero and comes back to the same line:
	// shown again, not entered, so it keeps what it evaluated
	W.Component->SelectOption(TEXT("stay"));
	TestEqual(TEXT("the global did change"), W.Subsystem->GetGlobalVariables().FindChecked(TEXT("g_speaker")).Value.GetString(), FString(HeroId));
	{
		const FStoryFlowDialogueState Line = W.Component->GetCurrentDialogue();
		TestEqual(TEXT("line shown again"), Line.NodeId, FString(TEXT("1")));
		TestEqual(TEXT("shown again: speaker kept"), Line.Character.Name, FString(TEXT("Villain")));
		TestEqual(TEXT("shown again: text kept"), Line.Text, FString(TEXT("Villain speaks")));
		TestEqual(TEXT("shown again: lipsync speaker kept"), W.Component->GetCurrentSpeakerPath(), FString(VillainKey));
		TestTrue(TEXT("shown again: image kept"), Line.Image == GlobalImage);
	}

	// D2 takes all three from D1's outputs: what D1 showed, not the global as it is now
	W.Component->SelectOption(TEXT("next"));
	{
		const FStoryFlowDialogueState Line = W.Component->GetCurrentDialogue();
		TestEqual(TEXT("second line"), Line.NodeId, FString(TEXT("2")));
		TestEqual(TEXT("Character output gives the speaker D1 showed"), Line.Character.Name, FString(TEXT("Villain")));
		TestEqual(TEXT("{Character.Name} on the second line"), Line.Text, FString(TEXT("Villain answers")));
		TestTrue(TEXT("Image output gives the image D1 showed"), Line.Image == GlobalImage);
		TestTrue(TEXT("Audio output gives the audio D1 showed"), Line.Audio == GlobalAudio);
	}

	// Back to D1: the restored line names the speaker it showed, not the one it picks
	TestTrue(TEXT("can go back"), W.Component->CanGoBack());
	const FStoryFlowRollbackResult Back = W.Component->GoBack();
	TestTrue(FString::Printf(TEXT("went back (%s)"), *Back.Reason), Back.bOk);
	{
		const FStoryFlowDialogueState Line = W.Component->GetCurrentDialogue();
		TestEqual(TEXT("back on the first line"), Line.NodeId, FString(TEXT("1")));
		TestEqual(TEXT("restored line keeps the wired speaker"), Line.Character.Name, FString(TEXT("Villain")));
		TestEqual(TEXT("restored line keeps the wired speaker's text"), Line.Text, FString(TEXT("Villain speaks")));
		TestEqual(TEXT("restored lipsync speaker path"), W.Component->GetCurrentSpeakerPath(), FString(VillainKey));
	}
	W.Component->StopDialogue();

	CleanUp();
	return true;
}

// ============================================================================
// Nothing wired: the picked values, exactly as before; outputs give them too
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowDialogueUnwiredInputPinsTest,
	"StoryFlow.Dialogue.InputPins.Unwired",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowDialogueUnwiredInputPinsTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowDialogueInputPinTestHelpers;

	StoryFlowTestWorld::FScopedWorld W;
	if (!TestTrue(TEXT("world initializes"), W.Init()))
	{
		return false;
	}
	UStoryFlowProjectAsset* Project = ImportFixture(*this, TwoCharacterIndex, TwoCharacterVariablesJson);
	if (!Project)
	{
		return false;
	}
	FGCObjectScopeGuard ProjectGuard(Project);

	UTexture2D* PickedImage = NewObject<UTexture2D>(GetTransientPackage());
	USoundWave* PickedAudio = NewObject<USoundWave>(GetTransientPackage());
	FGCObjectScopeGuard G1(PickedImage), G2(PickedAudio);

	UStoryFlowScriptAsset* Script = NewObject<UStoryFlowScriptAsset>(GetTransientPackage());
	FGCObjectScopeGuard ScriptGuard(Script);
	Script->StartNode = TEXT("0");
	Script->ResolvedAssets.Add(PickedImageKey, TSoftObjectPtr<UObject>(PickedImage));
	Script->ResolvedAssets.Add(PickedAudioKey, TSoftObjectPtr<UObject>(PickedAudio));
	Script->Nodes.Add(TEXT("0"), MakeNode(TEXT("0"), EStoryFlowNodeType::Start, TEXT("start")));
	{
		// Id-first: the hero id wins over the villain path in the path field
		FStoryFlowNode D1 = MakeLine(TEXT("1"), TEXT("{Character.Name} speaks"));
		D1.Data.Character = VillainKey;
		D1.Data.CharacterRefId = HeroId;
		D1.Data.Image = PickedImageKey;
		D1.Data.Audio = PickedAudioKey;
		Script->Nodes.Add(D1.Id, D1);
	}
	{
		FStoryFlowNode D2 = MakeLine(TEXT("2"), TEXT("{Character.Name} answers"));
		AddChoice(D2, TEXT("done"));
		Script->Nodes.Add(D2.Id, D2);
	}
	Wire(Script, TEXT("1"), StoryFlowHandles::Out_DialogueCharacter, TEXT("2"), StoryFlowHandles::In_DialogueCharacter);
	Wire(Script, TEXT("1"), StoryFlowHandles::Out_DialogueImage, TEXT("2"), StoryFlowHandles::In_DialogueImage);
	Flow(Script, TEXT("0"), TEXT(""), TEXT("1"));
	Flow(Script, TEXT("1"), TEXT(""), TEXT("2"));
	Script->BuildConnectionIndices();

	Project->Scripts.Add(TEXT("unwiredpins"), Script);
	W.Subsystem->SetProject(Project);
	W.Component->StartDialogueWithScript(TEXT("unwiredpins"));

	{
		const FStoryFlowDialogueState Line = W.Component->GetCurrentDialogue();
		TestEqual(TEXT("picked speaker, id first"), Line.Character.Name, FString(TEXT("Hero")));
		TestEqual(TEXT("lipsync speaker path is the picked one"), W.Component->GetCurrentSpeakerPath(), FString(HeroKey));
		TestEqual(TEXT("{Character.Name} names the picked speaker"), Line.Text, FString(TEXT("Hero speaks")));
		TestTrue(TEXT("picked image"), Line.Image == PickedImage);
		TestTrue(TEXT("picked audio"), Line.Audio == PickedAudio);
	}

	W.Component->AdvanceDialogue();
	{
		const FStoryFlowDialogueState Line = W.Component->GetCurrentDialogue();
		TestEqual(TEXT("second line"), Line.NodeId, FString(TEXT("2")));
		TestEqual(TEXT("Character output gives the picked speaker D1 showed"), Line.Character.Name, FString(TEXT("Hero")));
		TestTrue(TEXT("Image output gives the picked image D1 showed"), Line.Image == PickedImage);
		TestTrue(TEXT("no audio picked or wired on the second line"), Line.Audio == nullptr);
	}

	CleanUp();
	return true;
}

// ============================================================================
// Play Audio as a source: its Audio output gives the audio it plays
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowPlayAudioOutputTest,
	"StoryFlow.InputPins.PlayAudioOutput",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowPlayAudioOutputTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowDialogueInputPinTestHelpers;

	StoryFlowTestWorld::FScopedWorld W;
	if (!TestTrue(TEXT("world initializes"), W.Init()))
	{
		return false;
	}
	UStoryFlowProjectAsset* Project = ImportFixture(*this, TwoCharacterIndex, TwoCharacterVariablesJson);
	if (!Project)
	{
		return false;
	}
	FGCObjectScopeGuard ProjectGuard(Project);

	Project->GlobalVariables.Add(TEXT("g_src"), MakeGlobal(TEXT("g_src"), TEXT("Source"), EStoryFlowVariableType::Audio, TEXT("aud_src")));
	Project->GlobalVariables.Add(TEXT("g_wired"), MakeGlobal(TEXT("g_wired"), TEXT("FromWired"), EStoryFlowVariableType::Audio, TEXT("")));
	Project->GlobalVariables.Add(TEXT("g_picked"), MakeGlobal(TEXT("g_picked"), TEXT("FromPicked"), EStoryFlowVariableType::Audio, TEXT("")));

	// start -> Set Audio (FromWired) -> Set Audio (FromPicked) -> end. Each takes its value from a Play Audio
	// node's Audio output; the first Play Audio has its own input wired from the Source global
	UStoryFlowScriptAsset* Script = NewObject<UStoryFlowScriptAsset>(GetTransientPackage());
	FGCObjectScopeGuard ScriptGuard(Script);
	Script->StartNode = TEXT("0");
	Script->Nodes.Add(TEXT("0"), MakeNode(TEXT("0"), EStoryFlowNodeType::Start, TEXT("start")));
	Script->Nodes.Add(TEXT("GS"), MakeGlobalGetter(TEXT("GS"), EStoryFlowNodeType::GetAudio, TEXT("getAudio"), TEXT("g_src")));
	for (const TCHAR* PlayId : { TEXT("PW"), TEXT("PP") })
	{
		FStoryFlowNode Play = MakeNode(PlayId, EStoryFlowNodeType::PlayAudio, TEXT("playAudio"));
		Play.Data.Value.SetString(PickedAudioKey);
		Script->Nodes.Add(Play.Id, Play);
	}
	Script->Nodes.Add(TEXT("SW"), MakeGlobalGetter(TEXT("SW"), EStoryFlowNodeType::SetAudio, TEXT("setAudio"), TEXT("g_wired")));
	Script->Nodes.Add(TEXT("SP"), MakeGlobalGetter(TEXT("SP"), EStoryFlowNodeType::SetAudio, TEXT("setAudio"), TEXT("g_picked")));
	Script->Nodes.Add(TEXT("End"), MakeNode(TEXT("End"), EStoryFlowNodeType::End, TEXT("end")));
	Wire(Script, TEXT("GS"), TEXT("audio-"), TEXT("PW"), StoryFlowHandles::In_AudioInput);
	Wire(Script, TEXT("PW"), TEXT("audio-audio-output"), TEXT("SW"), TEXT("audio-2"));
	Wire(Script, TEXT("PP"), TEXT("audio-audio-output"), TEXT("SP"), TEXT("audio-2"));
	Flow(Script, TEXT("0"), TEXT(""), TEXT("SW"));
	Flow(Script, TEXT("SW"), StoryFlowHandles::Out_Flow, TEXT("SP"));
	Flow(Script, TEXT("SP"), StoryFlowHandles::Out_Flow, TEXT("End"));
	Script->BuildConnectionIndices();

	Project->Scripts.Add(TEXT("playaudioout"), Script);
	W.Subsystem->SetProject(Project);
	W.Component->StartDialogueWithScript(TEXT("playaudioout"));

	TestEqual(TEXT("Play Audio's output gives its wired audio"),
		W.Subsystem->GetGlobalVariables().FindChecked(TEXT("g_wired")).Value.GetString(), FString(TEXT("aud_src")));
	TestEqual(TEXT("Play Audio's output gives its picked audio"),
		W.Subsystem->GetGlobalVariables().FindChecked(TEXT("g_picked")).Value.GetString(), FString(PickedAudioKey));

	CleanUp();
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
