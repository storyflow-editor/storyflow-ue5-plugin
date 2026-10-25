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
#include "Lipsync/StoryFlowVisemeTable.h"
#include "MetaHuman/StoryFlowMetaHumanLipsyncComponent.h"
#include "Misc/AutomationTest.h"
#include "ReferenceSkeleton.h"
#include "Sound/SoundSubmix.h"
#include "StoryFlowRuntime.h"

#include "StoryFlowScopedWorld.h"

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
}

/**
 * Log-only micro-benchmark: what an IDLE face costs per frame. Not a pass/fail gate, because timings differ
 * by machine; it exists so a change to the idle path can be measured before and after on the same box.
 *
 * Driven through TickComponent with a 60 Hz real delta, so the one-second rebind, discovery and face
 * reconcile polls are included at their real cadence.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowLipsyncIdleBenchmark,
	"StoryFlow.Lipsync.Benchmark.IdleFaceTick", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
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

#endif // WITH_DEV_AUTOMATION_TESTS
