// Copyright 2026 StoryFlow. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Animation/MorphTarget.h"
#include "Animation/Skeleton.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StoryFlowComponent.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/Actor.h"
#include "HAL/PlatformTime.h"
#include "Lipsync/StoryFlowLipsyncComponent.h"
#include "Lipsync/StoryFlowLipsyncDriver.h"
#include "Lipsync/StoryFlowVisemeTable.h"
#include "MetaHuman/StoryFlowMetaHumanAnimInstance.h"
#include "MetaHuman/StoryFlowMetaHumanLipsyncComponent.h"
#include "Misc/AutomationTest.h"
#include "ReferenceSkeleton.h"
#include "Sound/SoundSubmix.h"
#include "StoryFlowRuntime.h"

#include "StoryFlowScopedWorld.h"

// Explicit-instantiation access keeps MSVC member names and all production code intact.
namespace StoryFlowLipsyncIdleAccess
{
	template<class Tag, typename Tag::Type Member> struct Grant { friend typename Tag::Type Get(Tag) { return Member; } };
	template<class Tag, class Component> decltype(auto) Field(Component* C) { return C->*Get(Tag{}); }
	template<class Tag, class Component, class... Args> decltype(auto) Call(Component* C, Args&&... A) { return (C->*Get(Tag{}))(Forward<Args>(A)...); }
	struct Driver { using Type = TUniquePtr<FStoryFlowLipsyncDriver> UStoryFlowLipsyncComponent::*; friend Type Get(Driver); }; template struct Grant<Driver, &UStoryFlowLipsyncComponent::Driver>;
	struct ResolvedTable { using Type = StoryFlowVisemeTable::FTable UStoryFlowLipsyncComponent::*; friend Type Get(ResolvedTable); }; template struct Grant<ResolvedTable, &UStoryFlowLipsyncComponent::ResolvedTable>;
	struct bAnalysisAvailable { using Type = bool UStoryFlowLipsyncComponent::*; friend Type Get(bAnalysisAvailable); }; template struct Grant<bAnalysisAvailable, &UStoryFlowLipsyncComponent::bAnalysisAvailable>;
	struct HandleDialogueUpdated { using Type = void (UStoryFlowLipsyncComponent::*)(const FStoryFlowDialogueState&); friend Type Get(HandleDialogueUpdated); }; template struct Grant<HandleDialogueUpdated, &UStoryFlowLipsyncComponent::HandleDialogueUpdated>;
	struct HandleDialogueEnded { using Type = void (UStoryFlowLipsyncComponent::*)(); friend Type Get(HandleDialogueEnded); }; template struct Grant<HandleDialogueEnded, &UStoryFlowLipsyncComponent::HandleDialogueEnded>;
	struct ZeroOwnedMorphs { using Type = void (UStoryFlowMetaHumanLipsyncComponent::*)(); friend Type Get(ZeroOwnedMorphs); }; template struct Grant<ZeroOwnedMorphs, &UStoryFlowMetaHumanLipsyncComponent::ZeroOwnedMorphs>;
}

namespace StoryFlowLipsyncIdleFixture
{
	/** A part mesh that owns every morph the default table drives, so a face resolves exactly as a Sidekick part does. */
	USkeletalMesh* CreateArkitPartMesh()
	{
		USkeletalMesh* Asset = NewObject<USkeletalMesh>();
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

	/** A Sidekick-shaped actor: a root with head, teeth and tongue parts, all carrying the ARKit morphs. */
	USkeletalMeshComponent* AddSidekickFace(AActor* Owner, USkeletalMesh* PartAsset, int32 Parts = 3)
	{
		auto* Root = NewObject<USceneComponent>(Owner);
		Owner->SetRootComponent(Root);
		USkeletalMeshComponent* First = nullptr;
		for (int32 Part = 0; Part < Parts; ++Part)
		{
			auto* Mesh = NewObject<USkeletalMeshComponent>(Owner);
			Mesh->SetSkeletalMesh(PartAsset);
			Mesh->AttachToComponent(Root, FAttachmentTransformRules::KeepRelativeTransform);
			First = First != nullptr ? First : Mesh;
		}
		return First;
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

	void TickFace(UActorComponent* Face, float DeltaSeconds = 1.0f / 60.0f)
	{
		Face->TickComponent(DeltaSeconds, LEVELTICK_All, nullptr);
	}

	void TickFrames(UActorComponent* Face, int32 Frames)
	{
		for (int32 Frame = 0; Frame < Frames; ++Frame) TickFace(Face);
	}

	/**
	 * Begin play, then make the mouth deterministic: no mixer (so a line drives the idle mouth, which needs no
	 * audio hardware) and a driver built from a fixed seed, so its idle poses are the same on every run.
	 */
	void BeginIdleFace(UStoryFlowLipsyncComponent* Lipsync, AActor* Owner, UWorld* World, int32 Seed)
	{
		using namespace StoryFlowLipsyncIdleAccess;
		Lipsync->bIdleMouthWithoutAudio = true;
		Lipsync->RegisterComponent();
		Owner->DispatchBeginPlay();
		Lipsync->SetActive(true);
		Field<bAnalysisAvailable>(Lipsync) = false;
		FMath::RandInit(Seed);
		Field<Driver>(Lipsync) = MakeUnique<FStoryFlowLipsyncDriver>(Field<ResolvedTable>(Lipsync));
		World->DeltaRealTimeSeconds = 1.0f / 60.0f;
	}

	UStoryFlowLipsyncComponent* SpawnSidekickLipsync(StoryFlowTestWorld::FScopedWorld& W, USkeletalMeshComponent*& OutMesh, int32 Seed = 7)
	{
		AActor* Owner = W.World->SpawnActor<AActor>();
		OutMesh = AddSidekickFace(Owner, CreateArkitPartMesh(), 1);
		auto* Lipsync = NewObject<UStoryFlowLipsyncComponent>(Owner);
		Lipsync->Source = W.Component;
		BeginIdleFace(Lipsync, Owner, W.World, Seed);
		return Lipsync;
	}

	float MaxOwnedMorph(const USkeletalMeshComponent* Mesh)
	{
		float Max = 0.0f;
		for (const FName& Name : StoryFlowVisemeTable::OwnedMorphs(StoryFlowVisemeTable::Default()))
			Max = FMath::Max(Max, FMath::Abs(Mesh->GetMorphTarget(Name)));
		return Max;
	}

	FStoryFlowDialogueState TextLine(const TCHAR* NodeId)
	{
		FStoryFlowDialogueState Line;
		Line.NodeId = NodeId;
		Line.bIsValid = true;
		return Line;
	}
}

/**
 * Log-only micro-benchmark: what an IDLE face costs per frame. Not a pass/fail gate, because timings differ
 * by machine; it exists so a change to the idle path can be measured before and after on the same box.
 *
 * Driven through TickComponent with a 60 Hz real delta, so the one-second rebind, discovery and face
 * reconcile polls are included at their real cadence.
 *
 * STRESS-FILTERED, and outside the StoryFlow.Lipsync prefix, so it costs ordinary runs nothing: neither
 * RunTests StoryFlow nor RunTests StoryFlow.Lipsync picks it up. Run it on request with
 * -ExecCmds="Automation SetFilter Stress; RunTests StoryFlow.Benchmark".
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowLipsyncIdleBenchmark,
	"StoryFlow.Benchmark.LipsyncIdleFaceTick", EAutomationTestFlags::EditorContext | EAutomationTestFlags::StressFilter)
bool FStoryFlowLipsyncIdleBenchmark::RunTest(const FString& Parameters)
{
	using namespace StoryFlowLipsyncIdleFixture;

	constexpr int32 Faces = 32;
	constexpr int32 WarmupFrames = 120;
	constexpr int32 Frames = 600;
	constexpr int32 Passes = 3;

	StoryFlowTestWorld::FScopedWorld W;
	if (!W.Init()) return false;
	W.World->DeltaRealTimeSeconds = 1.0f / 60.0f;

	auto Measure = [&](const TArray<UActorComponent*>& Components) {
		for (int32 Frame = 0; Frame < WarmupFrames; ++Frame)
			for (UActorComponent* Face : Components) TickFace(Face);
		double Best = TNumericLimits<double>::Max();
		for (int32 Pass = 0; Pass < Passes; ++Pass)
		{
			const double Start = FPlatformTime::Seconds();
			for (int32 Frame = 0; Frame < Frames; ++Frame)
				for (UActorComponent* Face : Components) TickFace(Face);
			Best = FMath::Min(Best, FPlatformTime::Seconds() - Start);
		}
		return Best * 1000.0 / (double(Components.Num()) * Frames);
	};

	// Sidekick: three parts per face, every default morph on each.
	USkeletalMesh* PartAsset = CreateArkitPartMesh();
	TArray<UActorComponent*> Sidekick;
	for (int32 Index = 0; Index < Faces; ++Index)
	{
		AActor* Owner = W.World->SpawnActor<AActor>();
		AddSidekickFace(Owner, PartAsset);
		auto* Lipsync = NewObject<UStoryFlowLipsyncComponent>(Owner);
		Lipsync->Source = W.Component;
		Lipsync->RegisterComponent();
		Owner->DispatchBeginPlay();
		Lipsync->SetActive(true);
		Sidekick.Add(Lipsync);
	}
	const double SidekickMs = Measure(Sidekick);

	// MetaHuman: one bound face each, with the speech anim instance live so the rig-control copy runs.
	TArray<UActorComponent*> MetaHuman;
	int32 WithAnimInstance = 0;
	for (int32 Index = 0; Index < Faces; ++Index)
	{
		AActor* Owner = W.World->SpawnActor<AActor>();
		auto* Face = NewObject<USkeletalMeshComponent>(Owner);
		Owner->SetRootComponent(Face);
		Face->SetSkeletalMeshAsset(CreateMetaHumanFaceMesh());
		Face->RegisterComponent();
		auto* Lipsync = NewObject<UStoryFlowMetaHumanLipsyncComponent>(Owner);
		Lipsync->Source = W.Component;
		Lipsync->AnalysisSubmix = NewObject<USoundSubmix>(Lipsync);
		Lipsync->RegisterComponent();
		Owner->DispatchBeginPlay();
		Lipsync->SetActive(true);
		WithAnimInstance += Lipsync->GetDrivenFace() != nullptr && Lipsync->GetDrivenFace()->GetAnimInstance() != nullptr ? 1 : 0;
		MetaHuman.Add(Lipsync);
	}
	const double MetaHumanMs = Measure(MetaHuman);

	const FString Report = FString::Printf(
		TEXT("Idle face tick benchmark: %d faces x %d frames, best of %d passes. Sidekick (3 parts): %.5f ms per face-tick. ")
		TEXT("MetaHuman (%d of %d with a live anim instance): %.5f ms per face-tick."),
		Faces, Frames, Passes, SidekickMs, WithAnimInstance, Faces, MetaHumanMs);
	UE_LOG(LogStoryFlow, Display, TEXT("%s"), *Report);
	AddInfo(Report);
	TestTrue(TEXT("the benchmark measured something"), SidekickMs > 0.0 && MetaHumanMs > 0.0);

	for (UActorComponent* Face : Sidekick) Face->DestroyComponent();
	for (UActorComponent* Face : MetaHuman) Face->DestroyComponent();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowLipsyncIdleSettles,
	"StoryFlow.Lipsync.Idle.SettlesClosedThenStopsWriting", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowLipsyncIdleSettles::RunTest(const FString& Parameters)
{
	using namespace StoryFlowLipsyncIdleAccess;
	using namespace StoryFlowLipsyncIdleFixture;

	StoryFlowTestWorld::FScopedWorld W;
	if (!W.Init()) return false;
	USkeletalMeshComponent* Mesh = nullptr;
	auto* Lipsync = SpawnSidekickLipsync(W, Mesh);
	Call<HandleDialogueUpdated>(Lipsync, TextLine(TEXT("idle-line")));
	float Peak = 0.0f;
	for (int32 Frame = 0; Frame < 60; ++Frame)
	{
		TickFace(Lipsync);
		Peak = FMath::Max(Peak, MaxOwnedMorph(Mesh));
	}
	TestTrue(TEXT("fixture: the line moves the mouth"), Peak > 0.05f);

	Call<HandleDialogueEnded>(Lipsync);
	TickFrames(Lipsync, 120);
	AddInfo(FString::Printf(TEXT("peak during line=%.4f, largest owned morph after closing=%.8f"), Peak, MaxOwnedMorph(Mesh)));
	TestTrue(TEXT("a closed face ends EXACTLY closed, never mid-vowel"), MaxOwnedMorph(Mesh) == 0.0f);
	TestTrue(TEXT("the driver reports rest"), Field<Driver>(Lipsync)->IsAtRest());
	bool bExact = true;
	for (const auto& Weight : Field<Driver>(Lipsync)->Current()) bExact &= Weight.Value == 0.0f;
	TestTrue(TEXT("the settled pose is snapped to exact zero"), bExact);

	// Another animation posing an owned morph. An idle face that still wrote would zero it on its next tick,
	// and the one-second face reconcile would zero it on its next pass; 150 frames covers two of them.
	Mesh->SetMorphTarget(TEXT("jawOpen"), 0.6f);
	TickFrames(Lipsync, 150);
	AddInfo(FString::Printf(TEXT("foreign jawOpen after 150 idle ticks=%.4f"), Mesh->GetMorphTarget(TEXT("jawOpen"))));
	TestEqual(TEXT("an idle face no longer writes its morphs"), Mesh->GetMorphTarget(TEXT("jawOpen")), 0.6f);
	TestFalse(TEXT("nothing is driving the face"), Lipsync->IsLipsyncActive());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowLipsyncIdleLineWakes,
	"StoryFlow.Lipsync.Idle.LineAfterIdleMovesOnFirstTick", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowLipsyncIdleLineWakes::RunTest(const FString& Parameters)
{
	using namespace StoryFlowLipsyncIdleAccess;
	using namespace StoryFlowLipsyncIdleFixture;

	StoryFlowTestWorld::FScopedWorld W;
	if (!W.Init()) return false;
	USkeletalMeshComponent* Mesh = nullptr;
	auto* Lipsync = SpawnSidekickLipsync(W, Mesh);
	TickFrames(Lipsync, 120);
	TestTrue(TEXT("fixture: an untouched face is closed"), MaxOwnedMorph(Mesh) == 0.0f);
	TestTrue(TEXT("fixture: an untouched face is at rest"), Field<Driver>(Lipsync)->IsAtRest());

	// The first-tick check is a WRITE check, not a movement one: the idle mouth may open on a rest gap, and a
	// face that writes rest has still woken. A planted foreign value only goes if the line wrote this tick.
	auto WakesOnFirstTick = [&](const TCHAR* NodeId, const TCHAR* What) {
		Mesh->SetMorphTarget(TEXT("jawOpen"), 0.6f);
		Call<HandleDialogueUpdated>(Lipsync, TextLine(NodeId));
		TickFace(Lipsync);
		AddInfo(FString::Printf(TEXT("%s: jawOpen after the first tick=%.4f"), What, Mesh->GetMorphTarget(TEXT("jawOpen"))));
		TestTrue(*FString::Printf(TEXT("%s writes the face on its first tick"), What), Mesh->GetMorphTarget(TEXT("jawOpen")) != 0.6f);
		float Peak = MaxOwnedMorph(Mesh);
		for (int32 Frame = 0; Frame < 60; ++Frame) { TickFace(Lipsync); Peak = FMath::Max(Peak, MaxOwnedMorph(Mesh)); }
		TestTrue(*FString::Printf(TEXT("%s then moves the mouth"), What), Peak > 0.05f);
	};
	WakesOnFirstTick(TEXT("first"), TEXT("a line after idle"));

	// And again after a second idle spell, which this time began from a real line closing.
	Call<HandleDialogueEnded>(Lipsync);
	TickFrames(Lipsync, 120);
	TestTrue(TEXT("the first line closes"), MaxOwnedMorph(Mesh) == 0.0f);
	WakesOnFirstTick(TEXT("second"), TEXT("a second line after idle"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowLipsyncIdleManualWakes,
	"StoryFlow.Lipsync.Idle.ManualLipsyncAfterIdleMoves", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowLipsyncIdleManualWakes::RunTest(const FString& Parameters)
{
	using namespace StoryFlowLipsyncIdleFixture;

	StoryFlowTestWorld::FScopedWorld W;
	if (!W.Init()) return false;
	USkeletalMeshComponent* Mesh = nullptr;
	auto* Lipsync = SpawnSidekickLipsync(W, Mesh);
	TickFrames(Lipsync, 120);
	Mesh->SetMorphTarget(TEXT("jawOpen"), 0.3f);
	TickFrames(Lipsync, 10);
	TestEqual(TEXT("fixture: the idle face leaves the foreign pose alone"), Mesh->GetMorphTarget(TEXT("jawOpen")), 0.3f);

	Lipsync->StartLipsync();
	TickFace(Lipsync);
	AddInfo(FString::Printf(TEXT("first tick of StartLipsync after idle: jawOpen=%.4f, largest owned=%.4f"), Mesh->GetMorphTarget(TEXT("jawOpen")), MaxOwnedMorph(Mesh)));
	TestTrue(TEXT("manual lipsync writes its own pose again on its first tick"), Mesh->GetMorphTarget(TEXT("jawOpen")) != 0.3f);
	TestTrue(TEXT("manual lipsync after idle moves the mouth"), MaxOwnedMorph(Mesh) > 0.0f);
	TickFrames(Lipsync, 120);
	TestTrue(TEXT("manual lipsync keeps running, it is the game's to end"), Lipsync->IsLipsyncActive());
	Lipsync->StopLipsync();
	TickFrames(Lipsync, 120);
	TestTrue(TEXT("StopLipsync closes the face exactly"), MaxOwnedMorph(Mesh) == 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowLipsyncIdleActivation,
	"StoryFlow.Lipsync.Idle.DeactivateAndActivateStillBehave", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowLipsyncIdleActivation::RunTest(const FString& Parameters)
{
	using namespace StoryFlowLipsyncIdleAccess;
	using namespace StoryFlowLipsyncIdleFixture;

	StoryFlowTestWorld::FScopedWorld W;
	if (!W.Init()) return false;
	USkeletalMeshComponent* Mesh = nullptr;
	auto* Lipsync = SpawnSidekickLipsync(W, Mesh);
	Call<HandleDialogueUpdated>(Lipsync, TextLine(TEXT("line")));
	TickFrames(Lipsync, 10);
	TestTrue(TEXT("fixture: mid-line"), MaxOwnedMorph(Mesh) > 0.0f);

	Lipsync->SetActive(false);
	TestFalse(TEXT("Deactivate still stops the tick"), Lipsync->IsComponentTickEnabled());
	TestTrue(TEXT("Deactivate still closes the mouth exactly"), MaxOwnedMorph(Mesh) == 0.0f);
	TestFalse(TEXT("Deactivate still stops lipsync"), Lipsync->IsLipsyncActive());
	Mesh->SetMorphTarget(TEXT("jawOpen"), 0.5f);
	TickFrames(Lipsync, 30);
	TestEqual(TEXT("an inactive face writes nothing"), Mesh->GetMorphTarget(TEXT("jawOpen")), 0.5f);

	Lipsync->SetActive(true);
	TestTrue(TEXT("Activate still starts the tick"), Lipsync->IsComponentTickEnabled());
	TickFace(Lipsync);
	TestTrue(TEXT("a face switched back on writes its own (rest) pose once"), Mesh->GetMorphTarget(TEXT("jawOpen")) == 0.0f);
	Mesh->SetMorphTarget(TEXT("jawOpen"), 0.4f);
	TickFrames(Lipsync, 90);
	TestEqual(TEXT("and then leaves the face to other animation while idle"), Mesh->GetMorphTarget(TEXT("jawOpen")), 0.4f);

	Call<HandleDialogueUpdated>(Lipsync, TextLine(TEXT("after-activate")));
	TickFace(Lipsync);
	AddInfo(FString::Printf(TEXT("first tick of a line after Activate: largest owned=%.4f"), MaxOwnedMorph(Mesh)));
	TestTrue(TEXT("a line after Activate writes on its first tick"), Mesh->GetMorphTarget(TEXT("jawOpen")) != 0.4f);
	TestTrue(TEXT("a line after Activate moves the mouth"), MaxOwnedMorph(Mesh) > 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowLipsyncIdleActivateFromRest,
	"StoryFlow.Lipsync.Idle.ActivateFromRestWritesRestOnce", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowLipsyncIdleActivateFromRest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowLipsyncIdleFixture;

	// Deactivated from REST, not mid-line: the face has already written rest and stopped, so only Activate's
	// own wake can make it write again.
	StoryFlowTestWorld::FScopedWorld W;
	if (!W.Init()) return false;
	USkeletalMeshComponent* Mesh = nullptr;
	auto* Lipsync = SpawnSidekickLipsync(W, Mesh);
	TickFrames(Lipsync, 120);
	Lipsync->SetActive(false);
	Mesh->SetMorphTarget(TEXT("jawOpen"), 0.5f);
	Lipsync->SetActive(true);
	TickFace(Lipsync);
	AddInfo(FString::Printf(TEXT("jawOpen after Activate from rest and one tick=%.4f"), Mesh->GetMorphTarget(TEXT("jawOpen"))));
	TestTrue(TEXT("a face activated from rest writes its rest pose on the first tick"), Mesh->GetMorphTarget(TEXT("jawOpen")) == 0.0f);
	Mesh->SetMorphTarget(TEXT("jawOpen"), 0.4f);
	TickFrames(Lipsync, 90);
	TestEqual(TEXT("once, and then no more"), Mesh->GetMorphTarget(TEXT("jawOpen")), 0.4f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowLipsyncSnapKeepsRawPeak,
	"StoryFlow.Lipsync.Idle.SnapToRestKeepsRawPeak", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowLipsyncSnapKeepsRawPeak::RunTest(const FString& Parameters)
{
	// GetRawPeak is read AFTER a loud line to calibrate AnalysisFullScale, by which time the face has settled.
	FStoryFlowLipsyncDriver Driver(StoryFlowVisemeTable::Default());
	TArray<float> Loud;
	Loud.Init(5.0f, 24);
	for (int32 Frame = 0; Frame < 30; ++Frame) Driver.AdvanceFromMagnitudes(Loud, 1.0f / 60.0f);
	const float Peak = Driver.RawPeak();
	TestTrue(TEXT("fixture: the loud line opens the mouth and records a peak"), Peak > 0.0f && !Driver.IsAtRest());
	int32 Frames = 0;
	while (!Driver.IsAtRest() && Frames < 6000) { Driver.AdvanceSilent(1.0f / 60.0f); ++Frames; }
	TestTrue(TEXT("silence reaches rest"), Driver.IsAtRest());
	Driver.SnapToRest();
	AddInfo(FString::Printf(TEXT("rest after %d silent frames; raw peak %.4f before, %.4f after the snap"), Frames, Peak, Driver.RawPeak()));
	TestEqual(TEXT("the snap keeps the raw peak"), Driver.RawPeak(), Peak);
	bool bExact = true;
	for (const auto& Weight : Driver.Current()) bExact &= Weight.Value == 0.0f;
	TestTrue(TEXT("the snap lands exactly on zero"), bExact);
	Driver.ResetPose();
	TestEqual(TEXT("ResetPose, by contrast, still forgets it"), Driver.RawPeak(), 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowMetaHumanRigControlNames,
	"StoryFlow.MetaHuman.RigControlNamesUnchanged", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStoryFlowMetaHumanRigControlNames::RunTest(const FString& Parameters)
{
	// The rig control names and what each reads, spelled out literally: the table is built once now, and
	// this is what it must still produce, name for name.
	const TArray<TPair<const TCHAR*, const TCHAR*>> Expected = {
		{TEXT("CTRL_expressions_jawOpen"), TEXT("jawOpen")},
		{TEXT("CTRL_expressions_mouthFunnelUL"), TEXT("mouthFunnel")}, {TEXT("CTRL_expressions_mouthFunnelUR"), TEXT("mouthFunnel")},
		{TEXT("CTRL_expressions_mouthFunnelDL"), TEXT("mouthFunnel")}, {TEXT("CTRL_expressions_mouthFunnelDR"), TEXT("mouthFunnel")},
		{TEXT("CTRL_expressions_mouthLipsPurseUL"), TEXT("mouthPucker")}, {TEXT("CTRL_expressions_mouthLipsPurseUR"), TEXT("mouthPucker")},
		{TEXT("CTRL_expressions_mouthLipsPurseDL"), TEXT("mouthPucker")}, {TEXT("CTRL_expressions_mouthLipsPurseDR"), TEXT("mouthPucker")},
		{TEXT("CTRL_expressions_mouthLipsTogetherUL"), TEXT("mouthClose")}, {TEXT("CTRL_expressions_mouthLipsTogetherUR"), TEXT("mouthClose")},
		{TEXT("CTRL_expressions_mouthLipsTogetherDL"), TEXT("mouthClose")}, {TEXT("CTRL_expressions_mouthLipsTogetherDR"), TEXT("mouthClose")},
		{TEXT("CTRL_expressions_mouthStretchL"), TEXT("mouthStretchLeft")}, {TEXT("CTRL_expressions_mouthStretchR"), TEXT("mouthStretchRight")},
		{TEXT("CTRL_expressions_mouthLowerLipDepressL"), TEXT("mouthLowerDownLeft")}, {TEXT("CTRL_expressions_mouthLowerLipDepressR"), TEXT("mouthLowerDownRight")},
		{TEXT("CTRL_expressions_mouthUpperLipRaiseL"), TEXT("mouthUpperUpLeft")}, {TEXT("CTRL_expressions_mouthUpperLipRaiseR"), TEXT("mouthUpperUpRight")},
		{TEXT("CTRL_expressions_mouthCornerPullL"), TEXT("mouthSmileLeft")}, {TEXT("CTRL_expressions_mouthCornerPullR"), TEXT("mouthSmileRight")},
		{TEXT("CTRL_expressions_mouthLipsPressL"), TEXT("mouthPressLeft")}, {TEXT("CTRL_expressions_mouthLipsPressR"), TEXT("mouthPressRight")},
		{TEXT("CTRL_expressions_mouthLowerLipRollInL"), TEXT("mouthRollLower")}, {TEXT("CTRL_expressions_mouthLowerLipRollInR"), TEXT("mouthRollLower")},
		{TEXT("CTRL_expressions_tongueOut"), TEXT("tongueOut")},
		{TEXT("CTRL_expressions_tongueUp"), TEXT("tongueUp")}};

	// A distinct value per input, so a control reading the wrong input cannot pass by coincidence.
	TMap<FName, float> Weights;
	for (const auto& Pair : Expected)
		if (!Weights.Contains(FName(Pair.Value))) Weights.Add(FName(Pair.Value), 0.01f * (Weights.Num() + 1));
	const TMap<FName, float> Controls = UStoryFlowMetaHumanLipsyncComponent::MapRigControls(Weights);
	TestEqual(TEXT("the same number of controls"), Controls.Num(), Expected.Num());
	for (const auto& Pair : Expected)
	{
		TestTrue(*FString::Printf(TEXT("control %s is written"), Pair.Key), Controls.Contains(FName(Pair.Key)));
		TestEqual(*FString::Printf(TEXT("control %s reads %s"), Pair.Key, Pair.Value), Controls.FindRef(FName(Pair.Key)), Weights.FindRef(FName(Pair.Value)));
	}
	TestEqual(TEXT("tongueUp takes the larger of tongueUp and tongueRaise"),
		UStoryFlowMetaHumanLipsyncComponent::MapRigControls({{TEXT("tongueUp"), .2f}, {TEXT("tongueRaise"), .7f}}).FindRef(TEXT("CTRL_expressions_tongueUp")), .7f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowMetaHumanIdleStopsWriting,
	"StoryFlow.MetaHuman.IdleStopsRewritingAndSpeechUpdates", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStoryFlowMetaHumanIdleStopsWriting::RunTest(const FString& Parameters)
{
	using namespace StoryFlowLipsyncIdleAccess;
	using namespace StoryFlowLipsyncIdleFixture;

	StoryFlowTestWorld::FScopedWorld W;
	if (!W.Init()) return false;
	AActor* Owner = W.World->SpawnActor<AActor>();
	auto* Face = NewObject<USkeletalMeshComponent>(Owner);
	Owner->SetRootComponent(Face);
	Face->SetSkeletalMeshAsset(CreateMetaHumanFaceMesh());
	Face->RegisterComponent();
	auto* Lipsync = NewObject<UStoryFlowMetaHumanLipsyncComponent>(Owner);
	Lipsync->Source = W.Component;
	Lipsync->AnalysisSubmix = NewObject<USoundSubmix>(Lipsync);
	BeginIdleFace(Lipsync, Owner, W.World, 7);
	auto* Anim = Cast<UStoryFlowMetaHumanAnimInstance>(Face->GetAnimInstance());
	if (!TestNotNull(TEXT("fixture: the face runs the speech anim instance"), Anim)) return false;
	const FName Jaw = TEXT("CTRL_expressions_jawOpen");

	Call<HandleDialogueUpdated>(Lipsync, TextLine(TEXT("mh-line")));
	TSet<float> JawValues;
	float Peak = 0.0f;
	for (int32 Frame = 0; Frame < 60; ++Frame)
	{
		TickFace(Lipsync);
		for (const auto& Control : Anim->RigControls) Peak = FMath::Max(Peak, Control.Value);
		JawValues.Add(Anim->RigControls.FindRef(Jaw));
	}
	AddInfo(FString::Printf(TEXT("during speech: %d distinct jaw values, peak control=%.4f"), JawValues.Num(), Peak));
	TestTrue(TEXT("controls update during speech"), JawValues.Num() > 2 && Peak > 0.05f);

	Call<HandleDialogueEnded>(Lipsync);
	TickFrames(Lipsync, 120);
	float Largest = 0.0f;
	for (const auto& Control : Anim->RigControls) Largest = FMath::Max(Largest, FMath::Abs(Control.Value));
	TestEqual(TEXT("every control is still written"), Anim->RigControls.Num(), 27);
	TestTrue(TEXT("a closed MetaHuman face ends EXACTLY closed"), Largest == 0.0f);

	// Only this component writes RigControls, so a value planted here survives exactly as long as it stops writing.
	// The rest write is redone first because it also forgets the unchanged-pose cache. Otherwise a next line
	// opening on an idle rest gap would match the cached rest pose and rightly skip its write, and the planted
	// value would survive for a reason this test is not about.
	Call<ZeroOwnedMorphs>(Lipsync);
	Anim->RigControls.Add(Jaw, 0.5f);
	TickFrames(Lipsync, 150);
	TestEqual(TEXT("an idle MetaHuman face no longer remaps or copies its controls"), Anim->RigControls.FindRef(Jaw), 0.5f);

	Call<HandleDialogueUpdated>(Lipsync, TextLine(TEXT("mh-second")));
	TickFace(Lipsync);
	AddInfo(FString::Printf(TEXT("first tick of the next line: jaw=%.4f"), Anim->RigControls.FindRef(Jaw)));
	TestTrue(TEXT("the next line writes the controls on its first tick"), Anim->RigControls.FindRef(Jaw) != 0.5f);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
