// Copyright 2026 StoryFlow. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Animation/MorphTarget.h"
#include "Animation/Skeleton.h"
#include "AudioDevice.h"
#include "AudioThread.h"
#include "Components/AudioComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StoryFlowComponent.h"
#include "Data/StoryFlowCharacterAsset.h"
#include "Data/StoryFlowHandles.h"
#include "Data/StoryFlowProjectAsset.h"
#include "Data/StoryFlowScriptAsset.h"
#include "Data/StoryFlowTypes.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "GameFramework/GameModeBase.h"
#include "HAL/PlatformTime.h"
#include "Lipsync/StoryFlowLipsyncComponent.h"
#include "Lipsync/StoryFlowLipsyncDriver.h"
#include "Lipsync/StoryFlowVisemeTable.h"
#include "MetaHuman/StoryFlowMetaHumanAnimInstance.h"
#include "MetaHuman/StoryFlowMetaHumanLipsyncComponent.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "ReferenceSkeleton.h"
#include "Settings/LevelEditorMiscSettings.h"
#include "Sound/SoundWave.h"
#include "StoryFlowRuntime.h"
#include "Subsystems/StoryFlowSubsystem.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

/**
 * THE LIPSYNC SMOKE: a scene the way a game runs one, headless.
 *
 * A real Game world with a game mode, begun for play and ticked by UWorld::Tick once per engine frame, so every
 * component ticks through the tick task manager exactly as in a level, and the editor's own frame keeps the audio
 * device updating in between. Nothing calls TickComponent by hand. The dialogue is real StoryFlow flow
 * (StartDialogueWithScript, AdvanceDialogue, the component's own PlayDialogueAudio) and the first line carries a
 * real SoundWave from StarterContent, played through the audio mixer and analysed by the voice tap.
 *
 * What is synthetic: the faces. The project has no Sidekick or MetaHuman assets, so the speaker and bystander are
 * Sidekick-shaped actors whose parts carry every default ARKit morph, and the MetaHuman is the same minimal
 * facial-root mesh the MetaHuman tests use. They are registered components on spawned actors in the ticking world.
 *
 * The editor holds non-UI game sounds unless real-time audio is on, so the scene switches that setting on for its
 * duration, and plays the line at 1% volume: the voice tap reads it before volume, so analysis is unchanged.
 *
 * STRESS-FILTERED: it runs for about 45 real seconds (most of it the idle-cost measurement over real frames) and
 * wants an audio device, so ordinary runs skip it.
 *   -ExecCmds="Automation SetFilter Stress; RunTests StoryFlow.Smoke.Lipsync"
 * Run it WITHOUT -nosound for the audio checks. Under -nosound there is no mixer: the audio checks are reported as
 * skipped with a warning and the rest of the scene still runs.
 */

namespace StoryFlowLipsyncSmokeAccess
{
	template<class Tag, typename Tag::Type Member> struct Grant { friend typename Tag::Type Get(Tag) { return Member; } };
	template<class Tag, class Component> decltype(auto) Field(Component* C) { return C->*Get(Tag{}); }
	struct Driver { using Type = TUniquePtr<FStoryFlowLipsyncDriver> UStoryFlowLipsyncComponent::*; friend Type Get(Driver); }; template struct Grant<Driver, &UStoryFlowLipsyncComponent::Driver>;
	struct Magnitudes { using Type = TArray<float> UStoryFlowLipsyncComponent::*; friend Type Get(Magnitudes); }; template struct Grant<Magnitudes, &UStoryFlowLipsyncComponent::Magnitudes>;
	struct bAnalysisAvailable { using Type = bool UStoryFlowLipsyncComponent::*; friend Type Get(bAnalysisAvailable); }; template struct Grant<bAnalysisAvailable, &UStoryFlowLipsyncComponent::bAnalysisAvailable>;
	struct SinceFaceCheck { using Type = float UStoryFlowLipsyncComponent::*; friend Type Get(SinceFaceCheck); }; template struct Grant<SinceFaceCheck, &UStoryFlowLipsyncComponent::SinceFaceCheck>;
}

namespace StoryFlowLipsyncSmoke
{
	using namespace StoryFlowLipsyncSmokeAccess;

	const TCHAR* const SpeakerId = TEXT("da_smoke_speaker");
	const TCHAR* const BystanderId = TEXT("da_smoke_bystander");
	const TCHAR* const CrowdId = TEXT("da_smoke_crowd");
	const TCHAR* const SpeakerPath = TEXT("characters\\speaker.sfc");
	const TCHAR* const BystanderPath = TEXT("characters\\bystander.sfc");
	const TCHAR* const CrowdPath = TEXT("characters\\crowd.sfc");
	const TCHAR* const VoiceKey = TEXT("audio\\smoke_line.wav");
	const FName Jaw(TEXT("jawOpen"));
	const FName RigJaw(TEXT("CTRL_expressions_jawOpen"));

	/** Idle NPCs for the per-face cost figure, per rig. */
	constexpr int32 CrowdSize = 100;

	USkeletalMesh* CreateArkitPartMesh()
	{
		USkeletalMesh* Asset = NewObject<USkeletalMesh>();
		// A one-bone skeleton, so a registered, ticking part is a valid mesh component rather than a warning per frame.
		USkeleton* Skeleton = NewObject<USkeleton>();
		{
			FReferenceSkeletonModifier Modifier(Asset->GetRefSkeleton(), Skeleton);
			Modifier.Add(FMeshBoneInfo(TEXT("root"), TEXT("root"), INDEX_NONE), FTransform::Identity);
		}
		Skeleton->MergeAllBonesToBoneTree(Asset);
		Asset->SetSkeleton(Skeleton);
		for (const FName& Name : StoryFlowVisemeTable::OwnedMorphs(StoryFlowVisemeTable::Default()))
		{
			UMorphTarget* Morph = NewObject<UMorphTarget>(Asset, Name);
			auto& LOD = Morph->GetMorphLODModels().AddDefaulted_GetRef();
			LOD.Vertices.AddDefaulted();
			LOD.NumVertices = 1;
			Asset->RegisterMorphTarget(Morph, false);
		}
		Asset->InitMorphTargets();
		return Asset;
	}

	USkeletalMesh* CreateMetaHumanFaceMesh()
	{
		USkeletalMesh* Mesh = NewObject<USkeletalMesh>();
		USkeleton* Skeleton = NewObject<USkeleton>();
		{
			FReferenceSkeletonModifier Modifier(Mesh->GetRefSkeleton(), Skeleton);
			Modifier.Add(FMeshBoneInfo(TEXT("root"), TEXT("root"), INDEX_NONE), FTransform::Identity);
			Modifier.Add(FMeshBoneInfo(TEXT("FACIAL_C_FacialRoot"), TEXT("FACIAL_C_FacialRoot"), 0), FTransform::Identity);
		}
		Skeleton->MergeAllBonesToBoneTree(Mesh);
		Mesh->SetSkeleton(Skeleton);
		Mesh->SetPostProcessAnimBlueprint(UAnimInstance::StaticClass());
		return Mesh;
	}

	FStoryFlowNode MakeNode(const FString& Id, EStoryFlowNodeType Type, const TCHAR* TypeString)
	{
		FStoryFlowNode N;
		N.Id = Id;
		N.Type = Type;
		N.TypeString = TypeString;
		return N;
	}

	FStoryFlowNode MakeLine(const TCHAR* Id, const TCHAR* CharacterId, const TCHAR* CharacterPath, const TCHAR* Text, const TCHAR* Audio = TEXT(""))
	{
		FStoryFlowNode Line = MakeNode(Id, EStoryFlowNodeType::Dialogue, TEXT("dialogue"));
		Line.Data.Text = Text;
		Line.Data.Character = CharacterPath;
		Line.Data.CharacterRefId = CharacterId;
		Line.Data.Audio = Audio;
		return Line;
	}

	UStoryFlowCharacterAsset* MakeCharacter(const TCHAR* Name, const TCHAR* Path)
	{
		UStoryFlowCharacterAsset* Character = NewObject<UStoryFlowCharacterAsset>(GetTransientPackage());
		Character->Name = Name;
		Character->CharacterPath = Path;
		return Character;
	}

	/** The shortest real, non-looping StarterContent sound long enough to hold a line. */
	USoundWave* PickVoice(FAutomationTestBase& Test)
	{
		const TCHAR* Candidates[] = {
			TEXT("Collapse01"), TEXT("Collapse02"), TEXT("Explosion01"), TEXT("Explosion02"), TEXT("Light01"), TEXT("Light02"),
			TEXT("Steam01"), TEXT("Smoke01"), TEXT("Fire01"), TEXT("Fire_Sparks01"), TEXT("Starter_Birds01"), TEXT("Starter_Wind05")};
		USoundWave* Best = nullptr;
		for (const TCHAR* Name : Candidates)
		{
			USoundWave* Wave = LoadObject<USoundWave>(nullptr, *FString::Printf(TEXT("/Game/StarterContent/Audio/%s.%s"), Name, Name));
			if (!Wave) continue;
			const FString Line = FString::Printf(TEXT("candidate voice %s: %.2f s, looping=%d, channels=%d"), Name, Wave->Duration, Wave->bLooping ? 1 : 0, Wave->NumChannels);
			UE_LOG(LogStoryFlow, Display, TEXT("Lipsync smoke: %s"), *Line);
			Test.AddInfo(Line);
			if (Wave->bLooping || Wave->Duration < 1.5f || Wave->Duration > 8.0f) continue;
			if (!Best || Wave->Duration < Best->Duration) Best = Wave;
		}
		return Best;
	}

	struct FFace
	{
		UStoryFlowLipsyncComponent* Lipsync = nullptr;
		TArray<USkeletalMeshComponent*> Parts;

		float MaxOwned() const
		{
			float Max = 0.0f;
			for (const USkeletalMeshComponent* Part : Parts)
				for (const FName& Name : StoryFlowVisemeTable::OwnedMorphs(StoryFlowVisemeTable::Default()))
					Max = FMath::Max(Max, FMath::Abs(Part->GetMorphTarget(Name)));
			return Max;
		}

		bool AtRest() const { return Field<Driver>(Lipsync).IsValid() && Field<Driver>(Lipsync)->IsAtRest(); }
		USkeletalMeshComponent* Head() const { return Parts[0]; }
	};

	struct FSmokeScene
	{
		FAutomationTestBase* Test = nullptr;
		TStrongObjectPtr<UGameInstance> GameInstance;
		TStrongObjectPtr<UStoryFlowProjectAsset> Project;
		TStrongObjectPtr<USoundWave> Voice;
		UWorld* World = nullptr;
		UStoryFlowComponent* Dialogue = nullptr;
		FFace Speaker, Bystander;
		UStoryFlowMetaHumanLipsyncComponent* MetaHuman = nullptr;
		USkeletalMeshComponent* MetaHumanFace = nullptr;
		TArray<FFace> CrowdSidekick;
		TArray<UStoryFlowMetaHumanLipsyncComponent*> CrowdMetaHuman;
		bool bRealTimeAudioWas = false;

		// Clock
		int32 Frame = 0;
		double Clock = 0.0;
		double StepStart = 0.0;
		int32 StepStartFrame = 0;
		int32 Step = 0;
		bool bFailed = false;

		// Watches
		bool bWatchBystander = false;
		float BystanderPeakWhileWatched = 0.0f;
		int32 BystanderFramesWatched = 0;

		// Line 1 (real audio)
		bool bAudio = false;
		float LineOnePeak = 0.0f;
		int32 LineOneFirstMoveFrame = -1;
		double LineOneFirstMoveMs = -1.0;
		float LineOneMaxMagnitude = 0.0f;
		float LineOneMaxRms = 0.0f;
		int32 LineOneFramesWithSpectrum = 0;
		int32 LineOneFrames = 0;
		TSet<float> MetaHumanJawValues;
		float MetaHumanPeak = 0.0f;
		int32 LineOneFirstSpectrumFrame = -1;
		int32 LineOneLastOpenFrame = -1;
		float LineOneLastOpenValue = 0.0f;

		// (4) on the voiced line: 0 before, 1 deactivated, 2 reactivated, 3 skipped
		int32 AudioToggle = 0;
		double AudioToggleAt = 0.0;
		bool bAudioToggleClosed = false;
		bool bAudioTogglePlantSurvived = true;
		float AfterActivatePeak = 0.0f;
		float AfterActivateMetaHumanPeak = 0.0f;
		float AfterActivateRms = 0.0f;

		// Scratch for the step in progress
		float StepPeak = 0.0f;
		int32 StepFirstMove = -1;
		bool bPlantSurvived = true;
		float MetaHumanStepPeak = 0.0f;

		int32 WorldTicks = 0;
		FDelegateHandle TickCounter;

		double Elapsed() const { return Clock - StepStart; }

		/** Into the test report AND the log, so a headless run's log carries the evidence. */
		void Info(const FString& Line)
		{
			UE_LOG(LogStoryFlow, Display, TEXT("Lipsync smoke: %s"), *Line);
			Test->AddInfo(Line);
		}
		int32 StepFrames() const { return Frame - StepStartFrame; }

		UStoryFlowMetaHumanAnimInstance* MetaHumanAnim() const
		{
			return MetaHumanFace ? Cast<UStoryFlowMetaHumanAnimInstance>(MetaHumanFace->GetAnimInstance()) : nullptr;
		}

		float MetaHumanMax() const
		{
			float Max = 0.0f;
			if (const UStoryFlowMetaHumanAnimInstance* Anim = MetaHumanAnim())
				for (const auto& Control : Anim->RigControls) Max = FMath::Max(Max, FMath::Abs(Control.Value));
			return Max;
		}

		FFace SpawnSidekick(USkeletalMesh* PartAsset, const TCHAR* CharacterId, const FVector& Location)
		{
			FFace Face;
			AActor* Owner = World->SpawnActor<AActor>();
			auto* Root = NewObject<USceneComponent>(Owner, TEXT("Root"));
			Owner->SetRootComponent(Root);
			Root->RegisterComponent();
			Root->SetWorldLocation(Location);
			for (const TCHAR* PartName : {TEXT("Head"), TEXT("Teeth"), TEXT("Tongue")})
			{
				auto* Part = NewObject<USkeletalMeshComponent>(Owner, PartName);
				Part->SetSkeletalMesh(PartAsset);
				Part->SetupAttachment(Root);
				Part->RegisterComponent();
				Face.Parts.Add(Part);
			}
			Face.Lipsync = NewObject<UStoryFlowLipsyncComponent>(Owner, TEXT("Lipsync"));
			Face.Lipsync->SourceActor = Dialogue->GetOwner();
			Face.Lipsync->CharacterId = CharacterId;
			Face.Lipsync->bIdleMouthWithoutAudio = true;
			Face.Lipsync->RegisterComponent();
			return Face;
		}

		UStoryFlowMetaHumanLipsyncComponent* SpawnMetaHuman(const TCHAR* CharacterId, const FVector& Location, USkeletalMeshComponent** OutFace = nullptr)
		{
			AActor* Owner = World->SpawnActor<AActor>();
			auto* Face = NewObject<USkeletalMeshComponent>(Owner, TEXT("Face"));
			Owner->SetRootComponent(Face);
			Face->SetSkeletalMeshAsset(CreateMetaHumanFaceMesh());
			Face->RegisterComponent();
			Face->SetWorldLocation(Location);
			auto* Lipsync = NewObject<UStoryFlowMetaHumanLipsyncComponent>(Owner, TEXT("MetaHumanLipsync"));
			Lipsync->SourceActor = Dialogue->GetOwner();
			Lipsync->CharacterId = CharacterId;
			Lipsync->bIdleMouthWithoutAudio = true;
			Lipsync->RegisterComponent();
			if (OutFace) *OutFace = Face;
			return Lipsync;
		}

		bool Init()
		{
			// The editor holds non-UI game sounds until something says the game is ticking, which a level in a
			// running game always is. This is that switch, put back on teardown.
			ULevelEditorMiscSettings* Misc = GetMutableDefault<ULevelEditorMiscSettings>();
			bRealTimeAudioWas = Misc->bEnableRealTimeAudio;
			Misc->bEnableRealTimeAudio = true;

			GameInstance.Reset(NewObject<UGameInstance>(GEngine));
			GameInstance->InitializeStandalone();
			World = GameInstance->GetWorld();
			if (!Test->TestNotNull(TEXT("a game world"), World)) return false;
			Test->TestEqual(TEXT("the world is a Game world"), int32(World->WorldType), int32(EWorldType::Game));

			// The project: three characters with ids, and a script of three lines.
			Voice.Reset(PickVoice(*Test));
			Project.Reset(NewObject<UStoryFlowProjectAsset>(GetTransientPackage()));
			Project->Characters.Add(SpeakerPath, MakeCharacter(TEXT("Speaker"), SpeakerPath));
			Project->Characters.Add(BystanderPath, MakeCharacter(TEXT("Bystander"), BystanderPath));
			Project->Characters.Add(CrowdPath, MakeCharacter(TEXT("Crowd"), CrowdPath));
			Project->CharacterIdToPath.Add(SpeakerId, SpeakerPath);
			Project->CharacterIdToPath.Add(BystanderId, BystanderPath);
			Project->CharacterIdToPath.Add(CrowdId, CrowdPath);

			UStoryFlowScriptAsset* Script = NewObject<UStoryFlowScriptAsset>(Project.Get());
			Script->StartNode = TEXT("0");
			Script->Nodes.Add(TEXT("0"), MakeNode(TEXT("0"), EStoryFlowNodeType::Start, TEXT("start")));
			Script->Nodes.Add(TEXT("1"), MakeLine(TEXT("1"), SpeakerId, SpeakerPath, TEXT("A voiced line."), Voice.IsValid() ? VoiceKey : TEXT("")));
			Script->Nodes.Add(TEXT("2"), MakeLine(TEXT("2"), SpeakerId, SpeakerPath, TEXT("A line with no audio.")));
			Script->Nodes.Add(TEXT("3"), MakeLine(TEXT("3"), BystanderId, BystanderPath, TEXT("The bystander's line.")));
			Script->Nodes.Add(TEXT("4"), MakeNode(TEXT("4"), EStoryFlowNodeType::End, TEXT("end")));
			const TCHAR* Chain[] = {TEXT("0"), TEXT("1"), TEXT("2"), TEXT("3"), TEXT("4")};
			for (int32 Index = 0; Index + 1 < UE_ARRAY_COUNT(Chain); ++Index)
			{
				FStoryFlowConnection Edge;
				Edge.Id = FString::Printf(TEXT("e%d"), Index);
				Edge.Source = Chain[Index];
				Edge.Target = Chain[Index + 1];
				Edge.SourceHandle = StoryFlowHandles::Source(Chain[Index]);
				Edge.TargetHandle = StoryFlowHandles::Target(Chain[Index + 1]);
				Script->Connections.Add(Edge);
			}
			if (Voice.IsValid()) Script->ResolvedAssets.Add(VoiceKey, TSoftObjectPtr<UObject>(Voice.Get()));
			Script->BuildConnectionIndices();
			Project->Scripts.Add(TEXT("smoke"), Script);
			GameInstance->GetSubsystem<UStoryFlowSubsystem>()->SetProject(Project.Get());

			// The level, laid out before play begins, as a level's actors are.
			AActor* DialogueActor = World->SpawnActor<AActor>();
			Dialogue = NewObject<UStoryFlowComponent>(DialogueActor, TEXT("StoryFlow"));
			// The voice tap reads the line BEFORE volume, so the run can stay near-silent on a real output device.
			Dialogue->DialogueVolumeMultiplier = 0.01f;
			Dialogue->RegisterComponent();

			USkeletalMesh* PartAsset = CreateArkitPartMesh();
			Speaker = SpawnSidekick(PartAsset, SpeakerId, FVector(0, 0, 0));
			Bystander = SpawnSidekick(PartAsset, BystanderId, FVector(200, 0, 0));
			MetaHuman = SpawnMetaHuman(SpeakerId, FVector(-200, 0, 0), &MetaHumanFace);
			for (int32 Index = 0; Index < CrowdSize; ++Index)
			{
				CrowdSidekick.Add(SpawnSidekick(PartAsset, CrowdId, FVector(400 + 100 * Index, 300, 0)));
				CrowdMetaHuman.Add(SpawnMetaHuman(CrowdId, FVector(400 + 100 * Index, -300, 0)));
			}

			// Counts the world's own ticks, to prove one UWorld::Tick per engine frame and nothing ticking it besides.
			TickCounter = FWorldDelegates::OnWorldTickStart.AddLambda([this](UWorld* Ticked, ELevelTick, float) { WorldTicks += Ticked == World ? 1 : 0; });

			// Begin play the way LoadMap does: a game mode, actors initialized for play, then BeginPlay.
			FURL Url;
			Url.AddOption(TEXT("game=/Script/Engine.GameModeBase"));
			Test->TestTrue(TEXT("the world takes a game mode"), World->SetGameMode(Url));
			World->InitializeActorsForPlay(Url);
			World->BeginPlay();
			Test->TestTrue(TEXT("the world has begun play"), World->HasBegunPlay());
			Test->TestNotNull(TEXT("the world runs a game mode"), World->GetAuthGameMode());
			Test->TestTrue(TEXT("the speaker's tick function is registered with the world"), Speaker.Lipsync->PrimaryComponentTick.IsTickFunctionRegistered());
			Test->TestTrue(TEXT("the MetaHuman face runs the speech anim instance"), MetaHumanAnim() != nullptr);

			const FAudioDeviceHandle Device = World->GetAudioDevice();
			bAudio = Field<bAnalysisAvailable>(Speaker.Lipsync) && Voice.IsValid();
			Info(FString::Printf(TEXT("audio device valid=%d id=%u sample rate=%.0f, audio mixer (analysis available)=%d, voice=%s (%.2f s)"),
				Device.IsValid() ? 1 : 0, Device.IsValid() ? Device.GetDeviceID() : 0u, Device.IsValid() ? Device->GetSampleRate() : 0.0f,
				Field<bAnalysisAvailable>(Speaker.Lipsync) ? 1 : 0, Voice.IsValid() ? *Voice->GetName() : TEXT("none"), Voice.IsValid() ? Voice->Duration : 0.0f));
			if (!bAudio)
				Test->AddWarning(TEXT("No audio mixer or no StarterContent voice: the real-audio checks are skipped. Run without -nosound."));
			return true;
		}

		void TearDown()
		{
			FWorldDelegates::OnWorldTickStart.Remove(TickCounter);
			if (Dialogue) Dialogue->StopDialogue();
			if (World)
			{
				TArray<AActor*> Actors;
				for (TActorIterator<AActor> It(World); It; ++It) Actors.Add(*It);
				for (AActor* Actor : Actors) if (IsValid(Actor) && !Actor->IsA<AGameModeBase>()) Actor->Destroy();
				FAudioCommandFence Fence;
				Fence.BeginFence();
				Fence.Wait();
				World->DestroyWorld(false);
				World = nullptr;
			}
			GetMutableDefault<ULevelEditorMiscSettings>()->bEnableRealTimeAudio = bRealTimeAudioWas;
		}

		double LastTickMs = 0.0;
		double LastDelta = 0.0;

		void TickWorld(float DeltaSeconds)
		{
			const double Start = FPlatformTime::Seconds();
			World->Tick(LEVELTICK_All, DeltaSeconds);
			LastTickMs = (FPlatformTime::Seconds() - Start) * 1000.0;
			LastDelta = DeltaSeconds;
			++Frame;
			Clock += DeltaSeconds;
			if (bWatchBystander)
			{
				BystanderPeakWhileWatched = FMath::Max(BystanderPeakWhileWatched, Bystander.MaxOwned());
				++BystanderFramesWatched;
			}
		}

		void Fail(const FString& What)
		{
			Test->AddError(FString::Printf(TEXT("step %d after %.2f s (%d frames): %s"), Step, Elapsed(), StepFrames(), *What));
			bFailed = true;
		}

		/**
		 * ms per idle face per frame, from real world ticks: the world tick with a crowd of idle faces ticking, minus
		 * the same world with that crowd deactivated (its tick off). One world tick per ENGINE frame, timed around
		 * UWorld::Tick alone: the tick task manager queues a function once per GFrameCounter, so a tight loop of
		 * world ticks inside one engine frame would tick no component after the first and time an empty world.
		 */
		static constexpr int32 BenchWarmup = 30;
		static constexpr int32 BenchFrames = 400;
		static constexpr int32 BenchPasses = 3;
		TArray<double> BenchSamples;
		int32 BenchPhase = -1;
		int32 BenchFrame = 0;
		double BenchSum = 0.0;
		double BenchDelta = 0.0;
		double BenchBest[3] = {TNumericLimits<double>::Max(), TNumericLimits<double>::Max(), TNumericLimits<double>::Max()};
		int32 BenchTicks[3][2] = {};
		TArray<double> BenchMedians[3];

		void SetCrowd(bool bSidekick, bool bMetaHuman)
		{
			for (FFace& Face : CrowdSidekick) Face.Lipsync->SetActive(bSidekick);
			for (UStoryFlowMetaHumanLipsyncComponent* Face : CrowdMetaHuman) Face->SetActive(bMetaHuman);
		}

		/** One engine frame of the measurement. True when every phase is done and the figure is reported. */
		bool MeasureIdleCostFrame()
		{
			auto StartPhase = [this](int32 Phase) {
				BenchPhase = Phase;
				const int32 Config = Phase % 3;
				SetCrowd(Config == 1, Config == 2);
				BenchFrame = 0;
				BenchSum = 0.0;
				BenchDelta = 0.0;
				BenchSamples.Reset();
			};
			if (BenchPhase < 0)
			{
				StartPhase(0);
				return false;
			}
			if (BenchFrame == BenchWarmup - 1)
			{
				// Proof the crowd really ticks: each tick adds the real delta to the face-reconcile accumulator, so
				// parking it far below its one-second threshold makes it count exactly the time this face ticked for.
				Field<SinceFaceCheck>(CrowdSidekick[0].Lipsync) = -100.0f;
				Field<SinceFaceCheck>(CrowdMetaHuman[0]) = -100.0f;
			}
			else if (BenchFrame >= BenchWarmup)
			{
				BenchSum += LastTickMs;
				BenchSamples.Add(LastTickMs);
				BenchDelta += LastDelta;
			}
			if (++BenchFrame < BenchWarmup + BenchFrames) return false;

			const int32 Config = BenchPhase % 3;
			// The median frame, not the mean: an editor frame that hitches would otherwise swamp a per-face figure.
			BenchSamples.Sort();
			BenchBest[Config] = FMath::Min(BenchBest[Config], BenchSamples[BenchSamples.Num() / 2]);
			BenchMedians[Config].Add(BenchSamples[BenchSamples.Num() / 2]);
			BenchTicks[Config][0] = FMath::RoundToInt((Field<SinceFaceCheck>(CrowdSidekick[0].Lipsync) + 100.0f) / BenchDelta * BenchFrames);
			BenchTicks[Config][1] = FMath::RoundToInt((Field<SinceFaceCheck>(CrowdMetaHuman[0]) + 100.0f) / BenchDelta * BenchFrames);
			if (BenchPhase + 1 >= 3 * BenchPasses) return ReportIdleCost();
			StartPhase(BenchPhase + 1);
			return false;
		}

		bool ReportIdleCost()
		{
			Info(FString::Printf(TEXT("crowd ticks counted over the last %d-frame pass: crowd off: Sidekick %d, MetaHuman %d; Sidekick crowd on: %d; MetaHuman crowd on: %d"),
				BenchFrames, BenchTicks[0][0], BenchTicks[0][1], BenchTicks[1][0], BenchTicks[2][1]));
			Test->TestEqual(TEXT("an active idle Sidekick face ticks once per world tick while timed"), BenchTicks[1][0], BenchFrames);
			Test->TestEqual(TEXT("an active idle MetaHuman face ticks once per world tick while timed"), BenchTicks[2][1], BenchFrames);
			Test->TestEqual(TEXT("a deactivated face does not tick"), BenchTicks[0][0] + BenchTicks[0][1], 0);
			SetCrowd(true, true);
			bool bCrowdClosed = true;
			for (const FFace& Face : CrowdSidekick) bCrowdClosed &= Face.MaxOwned() == 0.0f;
			Test->TestTrue(TEXT("every idle crowd face is still exactly closed"), bCrowdClosed);
			const double None = BenchBest[0], Sidekick = BenchBest[1], MetaHumans = BenchBest[2];
			auto Join = [](const TArray<double>& Values) {
				FString Out;
				for (const double Value : Values) Out += FString::Printf(TEXT("%s%.4f"), Out.IsEmpty() ? TEXT("") : TEXT(" / "), Value);
				return Out;
			};
			Info(FString::Printf(TEXT("UWorld::Tick median per pass (ms): crowd off %s; Sidekick crowd on %s; MetaHuman crowd on %s"),
				*Join(BenchMedians[0]), *Join(BenchMedians[1]), *Join(BenchMedians[2])));
			Info(FString::Printf(
				TEXT("Idle face cost over real world ticks (one per engine frame), %d idle NPCs per rig, best of %d passes of the median of %d frames: UWorld::Tick %.4f ms with the crowd off, ")
				TEXT("%.4f ms with %d idle Sidekick faces (%.5f ms per face per frame), %.4f ms with %d idle MetaHuman faces (%.5f ms per face per frame)."),
				CrowdSize, BenchPasses, BenchFrames, None, Sidekick, CrowdSize, (Sidekick - None) / CrowdSize, MetaHumans, CrowdSize, (MetaHumans - None) / CrowdSize));
			return true;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowLipsyncSmokeScene,
	"StoryFlow.Smoke.LipsyncScene", EAutomationTestFlags::EditorContext | EAutomationTestFlags::StressFilter)
bool FStoryFlowLipsyncSmokeScene::RunTest(const FString& Parameters)
{
	using namespace StoryFlowLipsyncSmoke;
	using namespace StoryFlowLipsyncSmokeAccess;

	TSharedRef<FSmokeScene> Scene = MakeShared<FSmokeScene>();
	Scene->Test = this;
	if (!Scene->Init())
	{
		Scene->TearDown();
		return false;
	}

	using FStep = TFunction<bool(FSmokeScene&)>;
	TArray<TPair<FString, FStep>> Steps;
	auto Add = [&Steps](const TCHAR* Name, FStep Step) { Steps.Emplace(Name, MoveTemp(Step)); };

	Add(TEXT("settle before any line"), [](FSmokeScene& S) {
		if (S.Elapsed() < 0.5) return false;
		S.Test->TestTrue(TEXT("before any line: the speaker is closed"), S.Speaker.MaxOwned() == 0.0f);
		S.Test->TestTrue(TEXT("before any line: the bystander is closed"), S.Bystander.MaxOwned() == 0.0f);
		S.Test->TestTrue(TEXT("before any line: the speaker's driver is at rest"), S.Speaker.AtRest());
		S.Info(FString::Printf(TEXT("world ticked %d frames in %.2f s before the line (mean %.2f ms per frame); UWorld::Tick ran %d times for this world"), S.Frame, S.Clock, S.Clock * 1000.0 / FMath::Max(1, S.Frame), S.WorldTicks));
		S.Test->TestEqual(TEXT("the world is ticked exactly once per engine frame, by this test alone"), S.WorldTicks, S.Frame);
		// A foreign pose: only a write on the line's first world tick can clear it.
		S.Speaker.Head()->SetMorphTarget(Jaw, 0.6f);
		S.bWatchBystander = true;
		S.Dialogue->StartDialogueWithScript(TEXT("smoke"));
		S.Test->TestTrue(TEXT("the dialogue started on the voiced line"), S.Dialogue->IsDialogueActive());
		if (S.bAudio) S.Test->TestTrue(TEXT("the dialogue component is playing the line's real SoundWave"), S.Dialogue->IsDialogueAudioPlaying());
		return true;
	});

	Add(TEXT("first world tick of the voiced line"), [](FSmokeScene& S) {
		S.Info(FString::Printf(TEXT("voiced line, first world tick: jawOpen=%.4f (planted 0.6), largest owned=%.4f"), S.Speaker.Head()->GetMorphTarget(Jaw), S.Speaker.MaxOwned()));
		S.Test->TestTrue(TEXT("(1) the speaker's face is written on the first world tick of the line"), S.Speaker.Head()->GetMorphTarget(Jaw) != 0.6f);
		return true;
	});

	Add(TEXT("the voiced line plays"), [](FSmokeScene& S) {
		// While the faces are switched off for (4) the head holds a planted value, which is not the line's.
		const float Max = S.AudioToggle == 1 ? 0.0f : S.Speaker.MaxOwned();
		// Line frame 1 is the first world tick of the line, checked by the step before this one.
		const int32 LineFrame = ++S.LineOneFrames + 1;
		if (Max > 0.01f && S.LineOneFirstMoveFrame < 0)
		{
			S.LineOneFirstMoveFrame = LineFrame;
			S.LineOneFirstMoveMs = S.Elapsed() * 1000.0;
		}
		S.LineOnePeak = FMath::Max(S.LineOnePeak, Max);
		if (Max > 0.0f)
		{
			S.LineOneLastOpenFrame = LineFrame;
			S.LineOneLastOpenValue = Max;
		}
		float Magnitude = 0.0f;
		for (const float Value : Field<Magnitudes>(S.Speaker.Lipsync)) Magnitude = FMath::Max(Magnitude, Value);
		if (Magnitude > 0.0f && S.LineOneFirstSpectrumFrame < 0) S.LineOneFirstSpectrumFrame = LineFrame;
		S.LineOneMaxMagnitude = FMath::Max(S.LineOneMaxMagnitude, Magnitude);
		S.LineOneFramesWithSpectrum += Magnitude > 0.0f ? 1 : 0;
		S.LineOneMaxRms = FMath::Max(S.LineOneMaxRms, S.Speaker.Lipsync->GetSourceAnalysisRMS());
		if (const UStoryFlowMetaHumanAnimInstance* Anim = S.MetaHumanAnim()) S.MetaHumanJawValues.Add(Anim->RigControls.FindRef(RigJaw));
		S.MetaHumanPeak = FMath::Max(S.MetaHumanPeak, S.MetaHumanMax());
		const bool bPlaying = S.Dialogue->IsDialogueAudioPlaying();

		// (4) with real audio: switch both speaker faces off a second into the line and back on 0.3 s later, while
		// the sound is still playing. Activate must pick the line up again and follow the same audio.
		if (S.AudioToggle == 0 && S.bAudio && S.LineOneFirstMoveFrame >= 0 && S.Elapsed() >= 1.0)
		{
			S.Speaker.Lipsync->SetActive(false);
			S.MetaHuman->SetActive(false);
			S.bAudioToggleClosed = S.Speaker.MaxOwned() == 0.0f && S.MetaHumanMax() == 0.0f && !S.Speaker.Lipsync->IsComponentTickEnabled();
			S.Speaker.Head()->SetMorphTarget(Jaw, 0.5f);
			S.AudioToggle = 1;
			S.AudioToggleAt = S.Elapsed();
		}
		else if (S.AudioToggle == 1)
		{
			S.bAudioTogglePlantSurvived &= S.Speaker.Head()->GetMorphTarget(Jaw) == 0.5f;
			if (S.Elapsed() >= S.AudioToggleAt + 0.3)
			{
				S.Speaker.Lipsync->SetActive(true);
				S.MetaHuman->SetActive(true);
				S.AudioToggle = 2;
				S.AudioToggleAt = S.Elapsed();
			}
		}
		else if (S.AudioToggle == 2)
		{
			S.AfterActivatePeak = FMath::Max(S.AfterActivatePeak, Max);
			S.AfterActivateMetaHumanPeak = FMath::Max(S.AfterActivateMetaHumanPeak, S.MetaHumanMax());
			S.AfterActivateRms = FMath::Max(S.AfterActivateRms, S.Speaker.Lipsync->GetSourceAnalysisRMS());
		}
		if (bPlaying && S.Elapsed() < (S.Voice.IsValid() ? S.Voice->Duration : 0.0f) + 5.0) return false;
		S.Info(FString::Printf(
			TEXT("voiced line over %d frames / %.2f s: audio still playing=%d, speaker peak=%.4f, first movement at line frame %d (%.1f ms after the first), ")
			TEXT("max spectrum magnitude=%.5f on %d frames, max voice RMS=%.5f, MetaHuman peak control=%.4f with %d distinct jaw values"),
			S.LineOneFrames, S.Elapsed(), bPlaying ? 1 : 0, S.LineOnePeak, S.LineOneFirstMoveFrame, S.LineOneFirstMoveMs,
			S.LineOneMaxMagnitude, S.LineOneFramesWithSpectrum, S.LineOneMaxRms, S.MetaHumanPeak, S.MetaHumanJawValues.Num()));
		if (S.bAudio)
		{
			S.Test->TestFalse(TEXT("the line's audio finished within its duration"), bPlaying);
			S.Test->TestTrue(TEXT("the voice tap read a non-zero spectrum from the mixer"), S.LineOneMaxMagnitude > 0.0f && S.LineOneMaxRms > 0.0f);
			S.Test->TestTrue(TEXT("(1) real audio moves the speaker's mouth"), S.LineOnePeak > 0.05f);
			S.Test->TestTrue(TEXT("(1) real audio moves the MetaHuman's controls"), S.MetaHumanPeak > 0.05f && S.MetaHumanJawValues.Num() > 2);
			S.Info(FString::Printf(TEXT("voiced line: spectrum first non-zero at frame %d, mouth first open at frame %d, mouth last non-zero (%.8f) at frame %d of %d"),
				S.LineOneFirstSpectrumFrame, S.LineOneFirstMoveFrame, S.LineOneLastOpenValue, S.LineOneLastOpenFrame, S.LineOneFrames + 1));
			S.Info(FString::Printf(TEXT("voiced line Deactivate/Activate: toggled=%d, closed at once=%d, planted value survived while off=%d, after Activate: peak=%.4f, MetaHuman peak=%.4f, voice RMS=%.5f"),
				S.AudioToggle, S.bAudioToggleClosed ? 1 : 0, S.bAudioTogglePlantSurvived ? 1 : 0, S.AfterActivatePeak, S.AfterActivateMetaHumanPeak, S.AfterActivateRms));
			if (S.Test->TestTrue(TEXT("(4) the voiced line was long enough to switch the faces off and on during it"), S.AudioToggle == 2))
			{
				S.Test->TestTrue(TEXT("(4) Deactivate during real audio closes both faces exactly and stops the tick"), S.bAudioToggleClosed);
				S.Test->TestTrue(TEXT("(4) a face switched off during real audio writes nothing"), S.bAudioTogglePlantSurvived);
				S.Test->TestTrue(TEXT("(4) after Activate the speaker follows the same real audio again"), S.AfterActivatePeak > 0.05f && S.AfterActivateRms > 0.0f);
				S.Test->TestTrue(TEXT("(4) after Activate the MetaHuman follows the same real audio again"), S.AfterActivateMetaHumanPeak > 0.05f);
			}
		}
		return true;
	});

	Add(TEXT("the voiced line's mouth closes"), [](FSmokeScene& S) {
		if (!S.bAudio)
		{
			// Without a mixer the line's audio cannot be heard, so by contract the idle mouth carries the line while
			// it shows. (2) is then checked where the dialogue ends instead.
			S.Info(TEXT("no audio: the voiced line idles while it shows; its close is checked at the end of the dialogue"));
			return true;
		}
		const bool bClosed = S.Speaker.MaxOwned() == 0.0f && S.Speaker.AtRest() && S.MetaHumanMax() == 0.0f;
		if (!bClosed && S.Elapsed() < 3.0) return false;
		S.Info(FString::Printf(TEXT("after the voiced line's audio: closed after %.2f s (%d frames), speaker largest=%.8f, MetaHuman largest=%.8f"),
			S.Elapsed(), S.StepFrames(), S.Speaker.MaxOwned(), S.MetaHumanMax()));
		S.Test->TestTrue(TEXT("(2) after the audio the speaker's mouth is EXACTLY 0 and at rest"), S.Speaker.MaxOwned() == 0.0f && S.Speaker.AtRest());
		S.Test->TestTrue(TEXT("(2) after the audio every MetaHuman control is EXACTLY 0"), S.MetaHumanMax() == 0.0f);
		S.Speaker.Head()->SetMorphTarget(Jaw, 0.6f);
		if (UStoryFlowMetaHumanAnimInstance* Anim = S.MetaHumanAnim()) Anim->RigControls.Add(RigJaw, 0.5f);
		S.bPlantSurvived = true;
		return true;
	});

	Add(TEXT("an idle face writes nothing"), [](FSmokeScene& S) {
		if (!S.bAudio)
		{
			S.Speaker.Head()->SetMorphTarget(Jaw, 0.6f);
			S.Dialogue->AdvanceDialogue();
			return true;
		}
		const UStoryFlowMetaHumanAnimInstance* Anim = S.MetaHumanAnim();
		S.bPlantSurvived &= S.Speaker.Head()->GetMorphTarget(Jaw) == 0.6f && (!Anim || Anim->RigControls.FindRef(RigJaw) == 0.5f);
		if (S.Elapsed() < 2.5) return false;
		S.Info(FString::Printf(TEXT("foreign values after %.2f s (%d world ticks, two face reconciles): speaker jawOpen=%.4f, MetaHuman jaw=%.4f"),
			S.Elapsed(), S.StepFrames(), S.Speaker.Head()->GetMorphTarget(Jaw), Anim ? Anim->RigControls.FindRef(RigJaw) : -1.0f));
		S.Test->TestTrue(TEXT("(2) a closed face performs no further writes: the foreign values survive every tick"), S.bPlantSurvived);
		S.Speaker.Head()->SetMorphTarget(Jaw, 0.6f);
		S.Dialogue->AdvanceDialogue();
		return true;
	});

	Add(TEXT("first world tick of the audio-less line"), [](FSmokeScene& S) {
		S.Info(FString::Printf(TEXT("audio-less line, first world tick: jawOpen=%.4f (planted 0.6), largest owned=%.4f"), S.Speaker.Head()->GetMorphTarget(Jaw), S.Speaker.MaxOwned()));
		S.Test->TestTrue(TEXT("(1) an audio-less line writes the face on its first world tick"), S.Speaker.Head()->GetMorphTarget(Jaw) != 0.6f);
		S.StepPeak = S.Speaker.MaxOwned();
		S.StepFirstMove = S.StepPeak > 0.01f ? 1 : -1;
		S.MetaHumanStepPeak = S.MetaHumanMax();
		return true;
	});

	Add(TEXT("the idle mouth carries the audio-less line"), [](FSmokeScene& S) {
		S.StepPeak = FMath::Max(S.StepPeak, S.Speaker.MaxOwned());
		S.MetaHumanStepPeak = FMath::Max(S.MetaHumanStepPeak, S.MetaHumanMax());
		if (S.StepFirstMove < 0 && S.Speaker.MaxOwned() > 0.01f) S.StepFirstMove = S.StepFrames() + 1;
		if ((S.StepPeak <= 0.05f || S.MetaHumanStepPeak <= 0.05f) && S.Elapsed() < 2.0) return false;
		S.Info(FString::Printf(TEXT("audio-less line: first movement on world tick %d of the line, peak=%.4f, MetaHuman peak=%.4f"), S.StepFirstMove, S.StepPeak, S.MetaHumanStepPeak));
		S.Test->TestTrue(TEXT("(1) the idle mouth moves the speaker on an audio-less line"), S.StepPeak > 0.05f);
		S.Test->TestTrue(TEXT("(1) the idle mouth moves the MetaHuman on an audio-less line"), S.MetaHumanStepPeak > 0.05f);
		// (4) Deactivate mid-line.
		S.Speaker.Lipsync->SetActive(false);
		S.MetaHuman->SetActive(false);
		S.Test->TestFalse(TEXT("(4) Deactivate stops the speaker's tick"), S.Speaker.Lipsync->IsComponentTickEnabled());
		S.Test->TestTrue(TEXT("(4) Deactivate closes the speaker's mouth exactly, at once"), S.Speaker.MaxOwned() == 0.0f);
		S.Test->TestTrue(TEXT("(4) Deactivate closes the MetaHuman exactly, at once"), S.MetaHumanMax() == 0.0f);
		S.Test->TestFalse(TEXT("(4) Deactivate stops lipsync"), S.Speaker.Lipsync->IsLipsyncActive());
		S.Speaker.Head()->SetMorphTarget(Jaw, 0.5f);
		S.bPlantSurvived = true;
		return true;
	});

	Add(TEXT("a deactivated face mid-line"), [](FSmokeScene& S) {
		S.bPlantSurvived &= S.Speaker.Head()->GetMorphTarget(Jaw) == 0.5f;
		if (S.Elapsed() < 0.75) return false;
		S.Test->TestTrue(TEXT("(4) a deactivated face writes nothing while the line goes on"), S.bPlantSurvived);
		S.Speaker.Lipsync->SetActive(true);
		S.MetaHuman->SetActive(true);
		S.Test->TestTrue(TEXT("(4) Activate restarts the speaker's tick"), S.Speaker.Lipsync->IsComponentTickEnabled());
		S.Test->TestTrue(TEXT("(4) Activate picks the line back up"), S.Speaker.Lipsync->IsLipsyncActive());
		S.StepPeak = 0.0f;
		S.MetaHumanStepPeak = 0.0f;
		return true;
	});

	Add(TEXT("the face resumes after Activate"), [](FSmokeScene& S) {
		S.StepPeak = FMath::Max(S.StepPeak, S.Speaker.MaxOwned());
		S.MetaHumanStepPeak = FMath::Max(S.MetaHumanStepPeak, S.MetaHumanMax());
		if ((S.StepPeak <= 0.05f || S.MetaHumanStepPeak <= 0.05f) && S.Elapsed() < 2.0) return false;
		S.Info(FString::Printf(TEXT("after Activate mid-line: peak=%.4f, MetaHuman peak=%.4f within %.2f s"), S.StepPeak, S.MetaHumanStepPeak, S.Elapsed()));
		S.Test->TestTrue(TEXT("(4) the speaker's mouth moves again after Activate during the line"), S.StepPeak > 0.05f);
		S.Test->TestTrue(TEXT("(4) the MetaHuman moves again after Activate during the line"), S.MetaHumanStepPeak > 0.05f);
		S.Info(FString::Printf(TEXT("bystander over the speaker's lines: %d world ticks, largest owned morph=%.8f"), S.BystanderFramesWatched, S.BystanderPeakWhileWatched));
		S.Test->TestTrue(TEXT("(3) the bystander stayed EXACTLY 0 through every one of the speaker's lines"), S.BystanderPeakWhileWatched == 0.0f && S.BystanderFramesWatched > 0);
		S.bWatchBystander = false;
		S.Dialogue->AdvanceDialogue();
		S.StepPeak = 0.0f;
		return true;
	});

	Add(TEXT("the bystander's own line"), [](FSmokeScene& S) {
		S.StepPeak = FMath::Max(S.StepPeak, S.Bystander.MaxOwned());
		const bool bSpeakerClosed = S.Speaker.MaxOwned() == 0.0f && S.MetaHumanMax() == 0.0f;
		if ((S.StepPeak <= 0.05f || !bSpeakerClosed) && S.Elapsed() < 3.0) return false;
		S.Info(FString::Printf(TEXT("bystander's line: bystander peak=%.4f, speaker closed=%d after %.2f s"), S.StepPeak, bSpeakerClosed ? 1 : 0, S.Elapsed()));
		S.Test->TestTrue(TEXT("(3) the bystander is wired: it moves on its own line"), S.StepPeak > 0.05f);
		S.Test->TestTrue(TEXT("the speaker closes exactly on someone else's line"), bSpeakerClosed);
		S.Dialogue->AdvanceDialogue();
		return true;
	});

	Add(TEXT("the dialogue ends and every face closes"), [](FSmokeScene& S) {
		const bool bClosed = S.Speaker.MaxOwned() == 0.0f && S.Speaker.AtRest() && S.Bystander.MaxOwned() == 0.0f && S.Bystander.AtRest() && S.MetaHumanMax() == 0.0f;
		if (!bClosed && S.Elapsed() < 3.0) return false;
		S.Test->TestFalse(TEXT("the dialogue ended"), S.Dialogue->IsDialogueActive());
		S.Test->TestTrue(TEXT("(2) after the dialogue every face is EXACTLY 0 and at rest"), bClosed);
		S.Speaker.Head()->SetMorphTarget(Jaw, 0.6f);
		S.Bystander.Head()->SetMorphTarget(Jaw, 0.4f);
		if (UStoryFlowMetaHumanAnimInstance* Anim = S.MetaHumanAnim()) Anim->RigControls.Add(RigJaw, 0.5f);
		S.bPlantSurvived = true;
		return true;
	});

	Add(TEXT("after the dialogue no face writes"), [](FSmokeScene& S) {
		const UStoryFlowMetaHumanAnimInstance* Anim = S.MetaHumanAnim();
		S.bPlantSurvived &= S.Speaker.Head()->GetMorphTarget(Jaw) == 0.6f && S.Bystander.Head()->GetMorphTarget(Jaw) == 0.4f
			&& (!Anim || Anim->RigControls.FindRef(RigJaw) == 0.5f);
		if (S.Elapsed() < 2.5) return false;
		S.Test->TestTrue(TEXT("(2) after the dialogue the foreign values survive every world tick"), S.bPlantSurvived);
		S.Speaker.Head()->SetMorphTarget(Jaw, 0.0f);
		S.Bystander.Head()->SetMorphTarget(Jaw, 0.0f);
		return true;
	});

	Add(TEXT("measure the idle face cost"), [](FSmokeScene& S) { return S.MeasureIdleCostFrame(); });

	struct FRun { int32 Index = 0; };
	TSharedRef<FRun> Run = MakeShared<FRun>();
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Scene, Run, Steps = MoveTemp(Steps)]() {
		// One world tick per engine frame, at the engine's own real delta, so the audio device the editor frame
		// updates and the world the lipsync ticks in move together.
		Scene->TickWorld(FMath::Clamp(float(FApp::GetDeltaTime()), 1.0f / 1000.0f, 0.1f));
		Scene->Step = Run->Index;
		if (Steps[Run->Index].Value(*Scene))
		{
			UE_LOG(LogStoryFlow, Display, TEXT("Lipsync smoke: step %d '%s' done after %.2f s (%d world ticks)"), Run->Index, *Steps[Run->Index].Key, Scene->Elapsed(), Scene->StepFrames());
			++Run->Index;
			Scene->StepStart = Scene->Clock;
			Scene->StepStartFrame = Scene->Frame;
		}
		else if (Scene->Elapsed() > 60.0)
		{
			Scene->Fail(FString::Printf(TEXT("'%s' never finished"), *Steps[Run->Index].Key));
		}
		if (Run->Index >= Steps.Num() || Scene->bFailed)
		{
			Scene->TearDown();
			return true;
		}
		return false;
	}));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
