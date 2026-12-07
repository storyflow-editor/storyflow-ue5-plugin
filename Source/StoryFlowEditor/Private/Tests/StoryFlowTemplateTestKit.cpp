// Copyright 2026 StoryFlow. All Rights Reserved.

#include "StoryFlowTemplateTestKit.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"

// The test classes are UCLASSes, so they build in every configuration; only the rig waits for the automation tests

void UStoryFlowTestOptionRow::InitializeNativeClassData()
{
	Super::InitializeNativeClassData();
	// UUserWidget::Initialize makes the tree only after this runs, and only when there is none
	if (!WidgetTree) WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"), RF_Transient);
	Fill = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("Fill"));
	Fill->SetPadding(FMargin(0.f));
	WidgetTree->RootWidget = Fill;
	Button = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("Button"));
	Fill->SetContent(Button);
	UHorizontalBox* Content = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("Content"));
	Content->SetVisibility(ESlateVisibility::HitTestInvisible);
	Button->SetContent(Content);
	Number = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("Number"));
	Label = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("Label"));
	Content->AddChildToHorizontalBox(Number);
	Content->AddChildToHorizontalBox(Label);
	// A look of its own for each state, so the tests tell them apart
	NormalFill = FLinearColor(0.1f, 0.1f, 0.1f, 0.5f);
	HighlightFill = FLinearColor(0.9f, 0.5f, 0.1f, 1.f);
	DisabledFill = FLinearColor(0.3f, 0.3f, 0.3f, 0.5f);
	NormalText = FLinearColor::White;
	HighlightText = FLinearColor::Black;
	DisabledText = FLinearColor::Gray;
}

UStoryFlowTestTemplate::UStoryFlowTestTemplate()
{
	OptionRowClass = UStoryFlowTestOptionRow::StaticClass();
}

void UStoryFlowTestTemplate::InitializeNativeClassData()
{
	Super::InitializeNativeClassData();
	if (!WidgetTree) WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"), RF_Transient);
	// The Stage takes the clicks no button takes
	UCanvasPanel* Stage = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("Stage"));
	Stage->SetVisibility(ESlateVisibility::Visible);
	WidgetTree->RootWidget = Stage;

	Line = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("Line"));
	Line->SetVisibility(ESlateVisibility::HitTestInvisible);
	UCanvasPanelSlot* LineSlot = Stage->AddChildToCanvas(Line);
	LineSlot->SetAnchors(FAnchors(0.5f, 1.f));
	LineSlot->SetAlignment(FVector2D(0.5, 1.0));
	LineSlot->SetPosition(FVector2D(0.0, -120.0));
	LineSlot->SetAutoSize(true);

	Options = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("Options"));
	Options->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	UCanvasPanelSlot* OptionsSlot = Stage->AddChildToCanvas(Options);
	OptionsSlot->SetAnchors(FAnchors(0.5f, 1.f));
	OptionsSlot->SetAlignment(FVector2D(0.5, 1.0));
	OptionsSlot->SetPosition(FVector2D(0.0, -200.0));
	OptionsSlot->SetAutoSize(true);

	// Back and Leave sit at the top right corner, 32 du square
	Back = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("Back"));
	Leave = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("Leave"));
	const TPair<UButton*, double> Corner[] = { { Back.Get(), -96.0 }, { Leave.Get(), -56.0 } };
	for (const TPair<UButton*, double>& Each : Corner)
	{
		UCanvasPanelSlot* ButtonSlot = Stage->AddChildToCanvas(Each.Key);
		ButtonSlot->SetAnchors(FAnchors(1.f, 0.f));
		ButtonSlot->SetAlignment(FVector2D(0.0, 0.0));
		ButtonSlot->SetPosition(FVector2D(Each.Value, 24.0));
		ButtonSlot->SetSize(FVector2D(32.0, 32.0));
	}
}

void UStoryFlowTestTemplate::ShowState(const FStoryFlowDialogueState& State, const EStoryFlowTemplateShow How)
{
	Shows.Add(How);
	ShownNodes.Add(State.NodeId);
	Line->SetText(FText::FromString(CollapseWhiteSpace(State.Text)));
	ShowRows(State.Options);
}

UPanelWidget* UStoryFlowTestTemplate::GetOptionsPanel() const
{
	return Options.Get();
}

#if WITH_DEV_AUTOMATION_TESTS

#include "Application/SlateApplicationBase.h"
#include "Components/PanelWidget.h"
#include "Components/StoryFlowComponent.h"
#include "Data/StoryFlowProjectAsset.h"
#include "EditorAssetLibrary.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformInput.h"
#include "Import/StoryFlowImporter.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/App.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "Slate/WidgetRenderer.h"
#include "Subsystems/StoryFlowSubsystem.h"
#include "TextureResource.h"
#include "UObject/StrongObjectPtr.h"

namespace StoryFlowTemplateTestKitPrivate
{
	const FVector2D OffFrame(-10000.0, -10000.0);

	/** The widget Widget sits in: its panel or, for the root of a user widget's tree, that user widget. */
	UWidget* Up(UWidget* Widget)
	{
		if (UPanelWidget* Parent = Widget->GetParent()) return Parent;
		UWidgetTree* Tree = Cast<UWidgetTree>(Widget->GetOuter());
		return Tree ? Cast<UUserWidget>(Tree->GetOuter()) : nullptr;
	}

	/** Whether Part shows: it and every widget it sits in, up to Root, are visible and not fully transparent. */
	bool IsShown(UWidget* Part, const UUserWidget* Root)
	{
		for (UWidget* At = Part; At; At = Up(At))
		{
			if (!At->IsVisible() || At->GetRenderOpacity() <= 0.f) return false;
			if (At == Root) return true;
		}
		return false;
	}

	/** The widget a pointer over Part hits: a row's Button, else Part or the nearest widget it sits in that takes hits. */
	UWidget* HitOf(UWidget* Part, const UUserWidget* Root)
	{
		if (const UStoryFlowTemplateOptionRow* Row = Cast<UStoryFlowTemplateOptionRow>(Part)) return Row->Button;
		for (UWidget* At = Part; At; At = Up(At))
		{
			if (At->GetVisibility() == ESlateVisibility::Visible || At == Root) return At;
		}
		return nullptr;
	}

	/** LocalDu in Widget, in the absolute space of the last paint. */
	FVector2D AbsoluteOf(const UWidget* Widget, const FVector2D LocalDu)
	{
		const FVector2f At = Widget->GetCachedGeometry().LocalToAbsolute(FVector2f(LocalDu));
		return FVector2D(At.X, At.Y);
	}

	FVector2D CentreOf(const UWidget* Widget)
	{
		const FVector2f Size = Widget->GetCachedGeometry().GetLocalSize();
		return AbsoluteOf(Widget, FVector2D(Size.X * 0.5, Size.Y * 0.5));
	}
}

namespace StoryFlowTemplateTests
{
	bool CanPaint(FAutomationTestBase& Test)
	{
		if (FApp::CanEverRender()) return true;
		Test.AddError(TEXT("Painting needs a renderer: run with --render."));
		return false;
	}

	FLogTally::FLogTally()
	{
		GLog->AddOutputDevice(this);
	}

	FLogTally::~FLogTally()
	{
		GLog->RemoveOutputDevice(this);
	}

	void FLogTally::Serialize(const TCHAR* Line, const ELogVerbosity::Type Verbosity, const FName& Category)
	{
		const ELogVerbosity::Type Level = ELogVerbosity::Type(Verbosity & ELogVerbosity::VerbosityMask);
		// What the tests do runs on the game thread; other threads log what has nothing to do with them
		if (!IsInGameThread() || Level == ELogVerbosity::NoLogging || Level > ELogVerbosity::Warning) return;
		FScopeLock Lock(&Guard);
		if (Level == ELogVerbosity::Warning) ++WarningCount;
		else ++ErrorCount;
		Counted.Add(Category.ToString() + TEXT(": ") + Line);
	}

	int32 FLogTally::Warnings() const
	{
		FScopeLock Lock(&Guard);
		return WarningCount;
	}

	int32 FLogTally::Errors() const
	{
		FScopeLock Lock(&Guard);
		return ErrorCount;
	}

	FString FLogTally::Lines() const
	{
		FScopeLock Lock(&Guard);
		return FString::Join(Counted, TEXT("\n"));
	}

	bool FTemplateRig::Init(FAutomationTestBase& Test, const TCHAR* LogCase, UClass* TemplateClass, const bool bRollback)
	{
		Content = TEXT("/Game/StoryFlowTemplateTests/") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		const FString Fixtures = FPaths::Combine(IPluginManager::Get().FindPlugin(TEXT("StoryFlowPlugin"))->GetBaseDir(), TEXT("TestContent/dialogue-log-v1"));
		UStoryFlowProjectAsset* Imported = UStoryFlowImporter::ImportProject(FPaths::Combine(Fixtures, LogCase), Content);
		if (!Test.TestNotNull(FString::Printf(TEXT("the %s case imports"), LogCase), Imported)) return false;
		Imported->Metadata.DialogueRollback.bEnabled = bRollback;
		return Init(Test, Imported, TemplateClass);
	}

	bool FTemplateRig::Init(FAutomationTestBase& Test, UStoryFlowProjectAsset* InProject, UClass* TemplateClass)
	{
		if (!Test.TestTrue(TEXT("the world starts"), W.Init())) return false;
		// The component makes its widget for the world's first player controller, which must be a local one. A world
		// that has not begun play registers no controller, and CreateLocalPlayer ensures on the missing game viewport,
		// so both are made by hand as the lifecycle tests make them.
		UClass* LocalPlayerClass = GEngine->LocalPlayerClass ? GEngine->LocalPlayerClass.Get() : ULocalPlayer::StaticClass();
		ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine, LocalPlayerClass);
		Player = W.World->SpawnActor<APlayerController>();
		if (!Test.TestTrue(TEXT("the world has a local player"), Player && LocalPlayer)) return false;
		Player->Player = LocalPlayer;
		LocalPlayer->PlayerController = Player;
		W.World->AddController(Player);

		Project = InProject;
		W.Subsystem->SetProject(Project);
		W.Component->bTraceEnabled = false;
		W.Component->DialogueWidgetClass = TemplateClass;
		W.Component->bAutoAddWidgetToViewport = false;
		return true;
	}

	void FTemplateRig::Start()
	{
		Slate.Reset();
		Template = nullptr;
		W.Subsystem->GetUsedOnceOnlyOptions().Reset();
		W.Component->StartDialogueWithScript(Project->StartupScript);
		Template = Cast<UStoryFlowTemplateWidget>(W.Component->GetDialogueWidget());
		if (Template) Slate = Template->TakeWidget();
	}

	bool FTemplateRig::Paint(const float WidthDu)
	{
		if (!Template || !Slate.IsValid()) return false;
		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			if (Pass == 1) Template->FinishReveal();
			FWidgetRenderer Renderer(true, true);
			UTextureRenderTarget2D* Target = Renderer.DrawWidget(Slate.ToSharedRef(), FVector2D(WidthDu, 1080.0));
			TArray<FColor> Pixels;
			if (!Target || !Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels)) return false;
		}
		return true;
	}

	bool FTemplateRig::Draw(const FIntPoint Frame, const float Scale, TArray<FColor>* Pixels)
	{
		if (!Template || !Slate.IsValid()) return false;
		const FVector2D Size(Frame.X, Frame.Y);
		// Gamma-corrected drawing into an 8-bit target with no sRGB write, as Slate draws into a game's back buffer. The
		// target CreateTargetFor makes for gamma correction writes sRGB, which encodes the gamma-corrected colours again
		// and blends them in linear light: an opaque #808080 would read 188.
		FWidgetRenderer Renderer(true, true);
		const TStrongObjectPtr<UTextureRenderTarget2D> Target(FWidgetRenderer::CreateTargetFor(Size, TF_Bilinear, false));
		if (!Target.IsValid()) return false;
		Renderer.DrawWidget(Target.Get(), Slate.ToSharedRef(), Scale, Size, 0.f);
		TArray<FColor> Read;
		if (!Target->GameThread_GetRenderTargetResource()->ReadPixels(Read) || Read.Num() != Frame.X * Frame.Y) return false;
		if (Pixels) *Pixels = MoveTemp(Read);
		return true;
	}

	TOptional<FStoryFlowWheelRect> FTemplateRig::RectOf(const FName Part) const
	{
		using namespace StoryFlowTemplateTestKitPrivate;
		UWidget* Widget = Template ? Template->FindPart(Part) : nullptr;
		if (!Widget || !IsShown(Widget, Template)) return {};
		const FGeometry& Geometry = Widget->GetCachedGeometry();
		const FVector2f Position = FVector2f(Geometry.GetAbsolutePosition()) - FVector2f(Template->GetCachedGeometry().GetAbsolutePosition());
		const FVector2f Size = Geometry.GetAbsoluteSize();
		return FStoryFlowWheelRect{ Position.X, Position.Y, Size.X, Size.Y };
	}

	void FTemplateRig::Show(const FStoryFlowDialogueState& State)
	{
		UFunction* Function = Template ? Template->FindFunction(TEXT("OnDialogueUpdated")) : nullptr;
		if (!Function) return;
		struct
		{
			FStoryFlowDialogueState DialogueState;
		} Params{ State };
		Template->ProcessEvent(Function, &Params);
	}

	void FTemplateRig::PointerEnter(const FName Part, const bool bMoving)
	{
		using namespace StoryFlowTemplateTestKitPrivate;
		UWidget* Widget = Template ? Template->FindPart(Part) : nullptr;
		const TSharedPtr<SWidget> Target = Widget ? Widget->GetCachedWidget() : nullptr;
		if (!Target.IsValid()) return;
		const FVector2D At = CentreOf(Widget);
		if (!bMoving) Pointer = At;
		Target->OnMouseEnter(Widget->GetCachedGeometry(), PointerEventTo(At, NoButtons, EKeys::Invalid));
	}

	void FTemplateRig::PointerLeave(const FName Part)
	{
		UWidget* Widget = Template ? Template->FindPart(Part) : nullptr;
		const TSharedPtr<SWidget> Target = Widget ? Widget->GetCachedWidget() : nullptr;
		if (!Target.IsValid()) return;
		Target->OnMouseLeave(PointerEventTo(StoryFlowTemplateTestKitPrivate::OffFrame, NoButtons, EKeys::Invalid));
	}

	FReply FTemplateRig::MoveTo(const FName Part, const FVector2D LocalDu)
	{
		UWidget* Widget = Template ? Template->FindPart(Part) : nullptr;
		const TSharedPtr<SWidget> Target = Widget ? Widget->GetCachedWidget() : nullptr;
		if (!Target.IsValid()) return FReply::Unhandled();
		const FPointerEvent Event = PointerEventTo(StoryFlowTemplateTestKitPrivate::AbsoluteOf(Widget, LocalDu), NoButtons, EKeys::Invalid);
		return Target->OnMouseMove(Widget->GetCachedGeometry(), Event);
	}

	FReply FTemplateRig::PressAt(const FName Part, const FVector2D LocalDu, const bool bDoubleClick)
	{
		using namespace StoryFlowTemplateTestKitPrivate;
		UWidget* Widget = Template ? Template->FindPart(Part) : nullptr;
		UWidget* Hit = Widget ? HitOf(Widget, Template) : nullptr;
		if (!Hit) return FReply::Unhandled();
		const FPointerEvent Event = PointerEventTo(AbsoluteOf(Widget, LocalDu), LeftButton, EKeys::LeftMouseButton);
		const FReply Reply = Route(Hit, [&Event, bDoubleClick](SWidget& Target, const FGeometry& Geometry)
		{
			return bDoubleClick ? Target.OnMouseButtonDoubleClick(Geometry, Event) : Target.OnMouseButtonDown(Geometry, Event);
		});
		Captor = Reply.GetMouseCaptor();
		return Reply;
	}

	FReply FTemplateRig::ReleaseAt(const FName Part, const FVector2D LocalDu)
	{
		using namespace StoryFlowTemplateTestKitPrivate;
		UWidget* Widget = Template ? Template->FindPart(Part) : nullptr;
		if (!Widget) return FReply::Unhandled();
		const FPointerEvent Event = PointerEventTo(AbsoluteOf(Widget, LocalDu), NoButtons, EKeys::LeftMouseButton);
		FReply Reply = FReply::Unhandled();
		if (const TSharedPtr<SWidget> Captured = Captor.Pin())
		{
			// Slate sends a captured mouse's release to its captor alone
			Reply = Captured->OnMouseButtonUp(Captured->GetTickSpaceGeometry(), Event);
		}
		else if (UWidget* Hit = HitOf(Widget, Template))
		{
			Reply = Route(Hit, [&Event](SWidget& Target, const FGeometry& Geometry) { return Target.OnMouseButtonUp(Geometry, Event); });
		}
		if (Reply.ShouldReleaseMouse()) Captor.Reset();
		return Reply;
	}

	FReply FTemplateRig::WheelOver(const FName Part, const float Delta, const FModifierKeysState& Modifiers)
	{
		using namespace StoryFlowTemplateTestKitPrivate;
		UWidget* Widget = Template ? Template->FindPart(Part) : nullptr;
		UWidget* Hit = Widget ? HitOf(Widget, Template) : nullptr;
		if (!Hit) return FReply::Unhandled();
		const FPointerEvent Event = PointerEventTo(CentreOf(Widget), NoButtons, EKeys::Invalid, Delta, Modifiers);
		return Route(Hit, [&Event](SWidget& Target, const FGeometry& Geometry) { return Target.OnMouseWheel(Geometry, Event); });
	}

	FReply FTemplateRig::KeyDown(const FKey& Key, const FModifierKeysState& Modifiers, const bool bRepeat, const uint32 KeyCode)
	{
		if (!Template || !Slate.IsValid()) return FReply::Unhandled();
		const FKeyEvent Event(Key, Modifiers, FSlateApplicationBase::CursorUserIndex, bRepeat, 0, KeyCode);
		return Slate->OnPreviewKeyDown(Template->GetCachedGeometry(), Event);
	}

	FReply FTemplateRig::StickTo(const FKey& Axis, const float Value)
	{
		if (!Template || !Slate.IsValid()) return FReply::Unhandled();
		const FAnalogInputEvent Event(Axis, FModifierKeysState(), FSlateApplicationBase::CursorUserIndex, false, 0, 0, Value);
		return Slate->OnAnalogValueChanged(Template->GetCachedGeometry(), Event);
	}

	FTemplateRig::~FTemplateRig()
	{
		if (IsValid(W.Component)) W.Component->StopDialogue();
		Slate.Reset();
		if (W.Subsystem) W.Subsystem->SetProject(nullptr);
		if (!Content.IsEmpty()) UEditorAssetLibrary::DeleteDirectory(Content);
	}

	FPointerEvent FTemplateRig::PointerEventTo(const FVector2D At, const TSet<FKey>& Pressed, const FKey Effecting, const float WheelDelta,
		const FModifierKeysState& Modifiers)
	{
		const FVector2D From = Pointer;
		Pointer = At;
		return FPointerEvent(FSlateApplicationBase::CursorUserIndex, FSlateApplicationBase::CursorPointerIndex, FVector2f(At), FVector2f(From),
			Pressed, Effecting, WheelDelta, Modifiers);
	}

	FReply FTemplateRig::Route(UWidget* From, const TFunctionRef<FReply(SWidget&, const FGeometry&)> Send) const
	{
		for (UWidget* At = From; At; At = StoryFlowTemplateTestKitPrivate::Up(At))
		{
			const TSharedPtr<SWidget> Target = At->GetCachedWidget();
			if (Target.IsValid())
			{
				const FReply Reply = Send(*Target, At->GetCachedGeometry());
				if (Reply.IsEventHandled()) return Reply;
			}
			if (At == Template) break;
		}
		return FReply::Unhandled();
	}

	FKey GamepadAccept()
	{
		return FPlatformInput::GetGamepadAcceptKey();
	}

	FKey GamepadBack()
	{
		return FPlatformInput::GetGamepadBackKey();
	}

	FString NodeOn(const FTemplateRig& Rig)
	{
		return Rig.W.Component->GetCurrentDialogue().NodeId;
	}

	FString LastReply(const FTemplateRig& Rig)
	{
		const TArray<FStoryFlowDialogueLogEntry> Log = Rig.W.Component->GetDialogueLog();
		for (int32 Index = Log.Num() - 1; Index >= 0; --Index)
		{
			if (Log[Index].Kind == EStoryFlowDialogueLogEntryKind::Reply) return Log[Index].Text;
		}
		return FString();
	}

	bool IsVisibility(const UWidget* Widget, const ESlateVisibility Visibility)
	{
		return Widget && Widget->GetVisibility() == Visibility;
	}

	void ShowWaitingForAudio(FTemplateRig& Rig)
	{
		FStoryFlowDialogueState State = Rig.W.Component->GetCurrentDialogue();
		State.bAudioAdvanceOnEnd = true;
		State.bAudioAllowSkip = false;
		Rig.Show(State);
	}

	FStoryFlowDialogueState WithOptions(const FTemplateRig& Rig, const int32 Count)
	{
		FStoryFlowDialogueState State = Rig.W.Component->GetCurrentDialogue();
		State.Options.Reset();
		for (int32 Index = 0; Index < Count; ++Index)
		{
			FStoryFlowDialogueOption& Option = State.Options.AddDefaulted_GetRef();
			Option.Id = FString::Printf(TEXT("test-option-%d"), Index + 1);
			Option.Text = FString::Printf(TEXT("Option %d"), Index + 1);
		}
		return State;
	}

	void ExpectRect(FAutomationTestBase& Test, const FTemplateRig& Rig, const TCHAR* Part, const double WidthDu, const FStoryFlowWheelRect& Expected,
		const double Tolerance, const bool bInFrame)
	{
		const FString At = FString::Printf(TEXT("%s at %.0f du"), Part, WidthDu);
		const TOptional<FStoryFlowWheelRect> Rect = Rig.RectOf(Part);
		if (!Test.TestTrue(At + TEXT(" shows"), Rect.IsSet())) return;
		const FStoryFlowWheelRect& Got = Rect.GetValue();
		Test.TestEqual(At + TEXT(": x"), Got.X, Expected.X, Tolerance);
		Test.TestEqual(At + TEXT(": y"), Got.Y, Expected.Y, Tolerance);
		Test.TestEqual(At + TEXT(": width"), Got.W, Expected.W, Tolerance);
		Test.TestEqual(At + TEXT(": height"), Got.H, Expected.H, Tolerance);
		if (bInFrame)
		{
			Test.TestTrue(At + TEXT(" lies inside the frame"), Got.X >= 0.0 && Got.Y >= 0.0 && Got.X + Got.W <= WidthDu && Got.Y + Got.H <= 1080.0);
		}
	}

	void ExpectAbsent(FAutomationTestBase& Test, const FTemplateRig& Rig, const TCHAR* Part, const FString& When)
	{
		const TOptional<FStoryFlowWheelRect> Rect = Rig.RectOf(Part);
		Test.TestTrue(FString::Printf(TEXT("%s does not show %s"), Part, *When), !Rect.IsSet() || Rect->W <= 0.0 || Rect->H <= 0.0);
	}

	UTexture2D* TransientTexture(const int32 Width, const int32 Height, const FColor Colour)
	{
		UTexture2D* Texture = UTexture2D::CreateTransient(Width, Height, PF_B8G8R8A8);
		if (!Texture) return nullptr;
		FTexture2DMipMap& Mip = Texture->GetPlatformData()->Mips[0];
		FColor* Texels = static_cast<FColor*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
		for (int32 Index = 0; Index < Width * Height; ++Index) Texels[Index] = Colour;
		Mip.BulkData.Unlock();
		Texture->SRGB = true;
		Texture->UpdateResource();
		return Texture;
	}

	void ExpectPixel(FAutomationTestBase& Test, const TArray<FColor>& Pixels, const int32 Width, const int32 X, const int32 Y, const FColor Expected,
		const FString& What, const int32 Tolerance)
	{
		const int32 Index = Y * Width + X;
		if (!Test.TestTrue(FString::Printf(TEXT("%s at (%d, %d) lies in the frame"), *What, X, Y), X >= 0 && X < Width && Y >= 0 && Pixels.IsValidIndex(Index))) return;
		const FColor Got = Pixels[Index];
		Test.TestTrue(FString::Printf(TEXT("%s at (%d, %d) reads (%d, %d, %d), not (%d, %d, %d)"), *What, X, Y, Expected.R, Expected.G, Expected.B,
			Got.R, Got.G, Got.B),
			FMath::Abs(Got.R - Expected.R) <= Tolerance && FMath::Abs(Got.G - Expected.G) <= Tolerance && FMath::Abs(Got.B - Expected.B) <= Tolerance);
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS
