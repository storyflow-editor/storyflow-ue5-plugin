// Copyright 2026 StoryFlow. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "StoryFlowScopedWorld.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/PanelWidget.h"
#include "Components/StoryFlowComponent.h"
#include "Components/TextBlock.h"
#include "Data/StoryFlowProjectAsset.h"
#include "Editor.h"
#include "EditorAssetLibrary.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/TextureRenderTarget2D.h"
#include "TextureResource.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/Parse.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonWriter.h"
#include "Subsystems/StoryFlowEditorSubsystem.h"
#include "Subsystems/StoryFlowSubsystem.h"
#include "Slate/WidgetRenderer.h"
#include "UI/StoryFlowDialogueWidget.h"

// Captures WBP_Dialogue, the plugin's example dialogue widget, as the reference for StoryFlow Editor's Subtitles
// template: at each state of the parity story, a PNG of the widget drawn at 1920x1080 and a JSON of where its parts
// are drawn. The editor's ui-parity-reference spec runs it against a Live Sync of the editor's library project.
namespace StoryFlowUiParityProbe
{
	const TCHAR* const TestRoot = TEXT("/Game/StoryFlowUiParityProbe");
	constexpr int32 FrameWidth = 1920;
	constexpr int32 FrameHeight = 1080;

	enum class EAct : uint8 { Advance, ChooseFirst, None };

	// One state of the walk: its name, the number of options its line has and what moves the dialogue on from it.
	struct FWalkStep
	{
		const TCHAR* State;
		int32 Options;
		EAct Act;
	};

	const FWalkStep Walk[] = {
		{ TEXT("narration"), 0, EAct::Advance },
		{ TEXT("speaker"), 0, EAct::Advance },
		{ TEXT("options-3"), 3, EAct::ChooseFirst },
		{ TEXT("options-6"), 6, EAct::ChooseFirst },
		{ TEXT("log"), 0, EAct::None },
	};

	// WBP_Dialogue's widgets with the contract's names for them. The k-th row of Choices is Option<k>.
	struct FPart
	{
		const TCHAR* Widget;
		const TCHAR* Name;
	};

	const FPart Parts[] = {
		{ TEXT("Subtitle"), TEXT("Line") },
		{ TEXT("Choices"), TEXT("Options") },
		{ TEXT("SkipButton"), TEXT("ShowReplies") },
		{ TEXT("ExitButton"), TEXT("Leave") },
	};

	// Paints the widget once, with no time passing. Painting is what ticks a widget outside a viewport, and the
	// UMG tick manager advances the animations of a widget only on engine frames after it ticked. Reading the
	// target back waits for the render thread to finish the draw before the renderer goes away. Every paint here is
	// at the capture's size, since Slate wraps text that wraps itself to the width of the previous paint.
	void PaintOnce(const TSharedRef<SWidget>& SlateWidget)
	{
		FWidgetRenderer Renderer(true, true);
		UTextureRenderTarget2D* Frame = Renderer.DrawWidget(SlateWidget, FVector2D(FrameWidth, FrameHeight));
		TArray<FColor> Pixels;
		if (Frame) Frame->GameThread_GetRenderTargetResource()->ReadPixels(Pixels);
	}

	enum class ESettle : uint8 { Animating, Settled, TimedOut };

	// Call once per engine frame after the example widget moved to a new line. The widget then plays UMG
	// animations (SubtitleFade on the line, ChoiceFade on its choices and, when the widget is constructed,
	// DialogueFade on itself), which only engine frames advance. Animating while one plays, after painting the
	// widget once for this frame; TimedOut when one still plays 10 s after Since; Settled once none does, after
	// calling the widget's FinishReveal once, which shows the line's revealed choices at full opacity and lets
	// them take a click (the widget calls it itself when ChoiceFade ends). A widget without FinishReveal gets a
	// warning. WBP_Dialogue holds a line's choices back while the line's audio plays, and FinishReveal does not
	// reveal them; the spec launches Unreal with -nosound, so no audio plays and the reveal does not wait for it.
	ESettle SettleLine(FAutomationTestBase& Test, UUserWidget* Widget, const TSharedRef<SWidget>& SlateWidget, double Since)
	{
		if (Widget->IsAnyAnimationPlaying())
		{
			if (FPlatformTime::Seconds() - Since > 10.0) return ESettle::TimedOut;
			PaintOnce(SlateWidget);
			return ESettle::Animating;
		}
		UFunction* Finish = Widget->FindFunction(FName(TEXT("FinishReveal")));
		if (Finish && Finish->NumParms == 0) Widget->ProcessEvent(Finish, nullptr);
		else Test.AddWarning(Widget->GetClass()->GetName() + TEXT(" has no FinishReveal function; its choices are read and clicked as they are"));
		return ESettle::Settled;
	}

	UButton* OptionButton(UUserWidget* Root, const FString& Label)
	{
		if (!Root || !Root->WidgetTree) return nullptr;
		TArray<UWidget*> Direct;
		Root->WidgetTree->GetAllWidgets(Direct);
		for (UWidget* Child : Direct)
		{
			UUserWidget* Nested = Cast<UUserWidget>(Child);
			if (!Nested || !Nested->WidgetTree) continue;
			TArray<UWidget*> Inner;
			Nested->WidgetTree->GetAllWidgets(Inner);
			bool bHasLabel = false;
			UButton* Button = nullptr;
			for (UWidget* Item : Inner)
			{
				if (UTextBlock* Text = Cast<UTextBlock>(Item)) bHasLabel |= Text->GetText().ToString() == Label;
				if (UButton* Found = Cast<UButton>(Item)) Button = Found;
			}
			if (bHasLabel && Button) return Button;
		}
		return nullptr;
	}

	// The widget Widget sits in: its panel or, for the root of a user widget's tree, that user widget.
	UWidget* Up(UWidget* Widget)
	{
		if (UPanelWidget* Parent = Widget->GetParent()) return Parent;
		UWidgetTree* Tree = Cast<UWidgetTree>(Widget->GetOuter());
		return Tree ? Cast<UUserWidget>(Tree->GetOuter()) : nullptr;
	}

	bool IsWithin(UWidget* Inner, const UWidget* Outer)
	{
		for (UWidget* At = Inner; At; At = Up(At))
		{
			if (At == Outer) return true;
		}
		return false;
	}

	// Whether Part shows in a capture of Root: it and every widget it sits in, up to Root, are visible and not
	// fully transparent.
	bool IsShown(UWidget* Part, const UUserWidget* Root)
	{
		for (UWidget* At = Part; At; At = Up(At))
		{
			if (!At->IsVisible() || At->GetRenderOpacity() <= 0.f) return false;
			if (At == Root) return true;
		}
		return false;
	}

	// Part's rect in the capture's pixels as [x, y, w, h] from Root's top-left, rounded and cut to the frame, from
	// the geometry of the last paint. Empty when Part does not show or has no area in the frame.
	TArray<int32> RectOf(UWidget* Part, const UUserWidget* Root)
	{
		if (!Part || !IsShown(Part, Root)) return {};
		const FGeometry& Geometry = Part->GetCachedGeometry();
		const FVector2f Origin = Root->GetCachedGeometry().GetAbsolutePosition();
		const FVector2f Position = FVector2f(Geometry.GetAbsolutePosition()) - Origin;
		const FVector2f Size = Geometry.GetAbsoluteSize();
		const int32 X = FMath::RoundToInt(Position.X);
		const int32 Y = FMath::RoundToInt(Position.Y);
		const int32 Left = FMath::Clamp(X, 0, FrameWidth);
		const int32 Top = FMath::Clamp(Y, 0, FrameHeight);
		const int32 Right = FMath::Clamp(X + FMath::RoundToInt(Size.X), 0, FrameWidth);
		const int32 Bottom = FMath::Clamp(Y + FMath::RoundToInt(Size.Y), 0, FrameHeight);
		if (Right <= Left || Bottom <= Top) return {};
		return { Left, Top, Right - Left, Bottom - Top };
	}

	// What the log says about a part: whether it shows, its own visibility and opacity and its unrounded geometry.
	FString Describe(UWidget* Part, const UUserWidget* Root)
	{
		const FGeometry& Geometry = Part->GetCachedGeometry();
		const FVector2f Position = Geometry.GetAbsolutePosition();
		const FVector2f Size = Geometry.GetAbsoluteSize();
		return FString::Printf(TEXT("%s (%s): shown=%d visible=%d opacity=%.2f at %.1f,%.1f size %.1fx%.1f"), *Part->GetName(),
			*Part->GetClass()->GetName(), (int32)IsShown(Part, Root), (int32)Part->IsVisible(), Part->GetRenderOpacity(),
			Position.X, Position.Y, Size.X, Size.Y);
	}

	using FRectWriter = TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>;

	void WriteNumbers(FRectWriter& Writer, const FString& Name, const TArray<int32>& Numbers)
	{
		Writer.WriteArrayStart(Name);
		for (const int32 Number : Numbers) Writer.WriteValue(Number);
		Writer.WriteArrayEnd();
	}

	// Once the Live Sync has imported the script, plays it in WBP_Dialogue and, on each line of the walk, waits for
	// the widget to settle, captures it and moves the dialogue on as a player would. Writes ui-parity.txt when
	// every state is captured, or failure.txt.
	class FCaptureWalk : public IAutomationLatentCommand
	{
	public:
		FCaptureWalk(FAutomationTestBase* InTest, UStoryFlowEditorSubsystem* InSubsystem, const FString& InResultDir, const FString& InScript)
			: Test(InTest), Subsystem(InSubsystem), ResultDir(InResultDir), Script(InScript) {}

		bool Update() override
		{
			UStoryFlowEditorSubsystem* Live = Subsystem.Get();
			if (!Live) { Test->AddError(TEXT("StoryFlow editor subsystem disappeared")); return true; }
			return PlayWorld ? ContinueWalk(Live) : WaitForImport(Live);
		}

	private:
		FAutomationTestBase* Test;
		TWeakObjectPtr<UStoryFlowEditorSubsystem> Subsystem;
		FString ResultDir;
		FString Script;
		double Started = FPlatformTime::Seconds();
		TUniquePtr<StoryFlowTestWorld::FScopedWorld> PlayWorld;
		TSharedPtr<SWidget> SlateWidget;
		int32 Step = 0;
		// The node of the line the walk last moved the dialogue on from.
		FString LeftNode;

		bool Fail(UStoryFlowEditorSubsystem* Live, const FString& Failure)
		{
			Test->AddError(Failure);
			FFileHelper::SaveStringToFile(Failure, *FPaths::Combine(ResultDir, TEXT("failure.txt")));
			Live->Disconnect();
			return true;
		}

		bool WaitForImport(UStoryFlowEditorSubsystem* Live)
		{
			UStoryFlowProjectAsset* Project = Live->GetProjectAsset();
			if (!Project || !Project->GetScriptByPath(Script))
			{
				if (FPlatformTime::Seconds() - Started < 240.0) return false;
				return Fail(Live, FString::Printf(TEXT("Timed out waiting for the Live Sync to import %s"), *Script));
			}
			PlayWorld = MakeUnique<StoryFlowTestWorld::FScopedWorld>();
			if (!PlayWorld->Init()) return Fail(Live, TEXT("The runtime world did not initialize"));
			PlayWorld->Subsystem->SetProject(Project);
			UClass* WidgetClass = LoadClass<UStoryFlowDialogueWidget>(nullptr,
				TEXT("/StoryFlowPlugin/Examples/WBP_Dialogue.WBP_Dialogue_C"));
			if (!WidgetClass) return Fail(Live, TEXT("WBP_Dialogue did not load"));
			ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine,
				GEngine->LocalPlayerClass ? GEngine->LocalPlayerClass.Get() : ULocalPlayer::StaticClass());
			APlayerController* Controller = PlayWorld->World->SpawnActor<APlayerController>();
			if (!LocalPlayer || !Controller) return Fail(Live, TEXT("No local player controller for WBP_Dialogue"));
			Controller->Player = LocalPlayer;
			LocalPlayer->PlayerController = Controller;
			PlayWorld->World->AddController(Controller);
			PlayWorld->Component->DialogueWidgetClass = WidgetClass;
			PlayWorld->Component->bAutoAddWidgetToViewport = false;
			PlayWorld->Component->StartDialogueWithScript(Script);
			UStoryFlowDialogueWidget* Widget = PlayWorld->Component->GetDialogueWidget();
			if (!Widget) return Fail(Live, FString::Printf(TEXT("%s created no WBP_Dialogue widget"), *Script));
			SlateWidget = Widget->TakeWidget();
			for (const FPart& Part : Parts)
			{
				if (!Widget->GetWidgetFromName(FName(Part.Widget))) return Fail(Live, FString::Printf(TEXT("WBP_Dialogue has no %s widget"), Part.Widget));
			}
			if (!Cast<UTextBlock>(Widget->GetWidgetFromName(TEXT("Subtitle")))) return Fail(Live, TEXT("WBP_Dialogue's Subtitle is not a text block"));
			if (!Cast<UPanelWidget>(Widget->GetWidgetFromName(TEXT("Choices")))) return Fail(Live, TEXT("WBP_Dialogue's Choices is not a panel"));
			if (!Cast<UButton>(Widget->GetWidgetFromName(TEXT("SkipButton")))) return Fail(Live, TEXT("WBP_Dialogue's SkipButton is not a button"));
			Started = FPlatformTime::Seconds();
			return false;
		}

		// One engine frame of the walk: once the dialogue is on the step's line, WBP_Dialogue shows it and has settled
		// on it (see SettleLine), captures the state and moves the dialogue on.
		bool ContinueWalk(UStoryFlowEditorSubsystem* Live)
		{
			PlayWorld->World->Tick(LEVELTICK_All, 0.016f);
			UStoryFlowDialogueWidget* Widget = PlayWorld->Component->GetDialogueWidget();
			if (!Widget || !SlateWidget.IsValid()) return Fail(Live, TEXT("WBP_Dialogue disappeared during the walk"));
			const FWalkStep& Current = Walk[Step];
			const FStoryFlowDialogueState Line = PlayWorld->Component->GetCurrentDialogue();
			// WBP_Dialogue writes a line into its subtitle when the line starts.
			const FString Subtitle = Cast<UTextBlock>(Widget->GetWidgetFromName(TEXT("Subtitle")))->GetText().ToString();
			if (!Line.bIsValid || Line.NodeId == LeftNode || !Subtitle.Contains(Line.Text))
			{
				PaintOnce(SlateWidget.ToSharedRef());
				if (FPlatformTime::Seconds() - Started < 10.0) return false;
				return Fail(Live, FString::Printf(TEXT("WBP_Dialogue never showed the %s line; node=%s (%s); valid=%d; subtitle: %s"),
					Current.State, *Line.NodeId, Line.NodeId == LeftNode ? TEXT("the line the walk moved on from") : TEXT("a new line"),
					(int32)Line.bIsValid, *Subtitle));
			}
			switch (SettleLine(*Test, Widget, SlateWidget.ToSharedRef(), Started))
			{
			case ESettle::Animating: return false;
			case ESettle::TimedOut:
				return Fail(Live, FString::Printf(TEXT("WBP_Dialogue was still animating 10 s after the walk started waiting for the %s line"), Current.State));
			default: break;
			}
			if (Line.Options.Num() != Current.Options)
			{
				return Fail(Live, FString::Printf(TEXT("The %s line (node %s) has %d options, not %d"), Current.State, *Line.NodeId,
					Line.Options.Num(), Current.Options));
			}
			FString Error;
			if (!Capture(Widget, Line, Current, Error)) return Fail(Live, Error);
			if (Current.Act == EAct::None) return Finish(Live);
			if (!MoveOn(Widget, Line, Current, Error)) return Fail(Live, Error);
			LeftNode = Line.NodeId;
			++Step;
			Started = FPlatformTime::Seconds();
			return false;
		}

		// Saves the state as WBP_Dialogue draws it now: subtitles-<state>-1920x1080.png, and .json with the rect of
		// each part that shows.
		bool Capture(UStoryFlowDialogueWidget* Widget, const FStoryFlowDialogueState& Line, const FWalkStep& Current, FString& Error)
		{
			const FString Name = FString::Printf(TEXT("subtitles-%s-%dx%d"), Current.State, FrameWidth, FrameHeight);
			// One draw more before the capture's own, so text that wraps itself wraps to this frame.
			PaintOnce(SlateWidget.ToSharedRef());
			TArray<FColor> Pixels;
			{
				FWidgetRenderer Renderer(true, true);
				UTextureRenderTarget2D* Frame = Renderer.DrawWidget(SlateWidget.ToSharedRef(), FVector2D(FrameWidth, FrameHeight));
				if (!Frame || !Frame->GameThread_GetRenderTargetResource()->ReadPixels(Pixels)) Pixels.Reset();
			}
			if (Pixels.Num() != FrameWidth * FrameHeight)
			{
				Error = FString::Printf(TEXT("The %s frame could not be read back"), *Name);
				return false;
			}
			TSet<FColor> Colors;
			for (int32 I = 0; I < Pixels.Num(); I += 97) Colors.Add(Pixels[I]);
			if (Colors.Num() <= 10)
			{
				Error = FString::Printf(TEXT("The %s frame shows nothing (%d colours)"), *Name, Colors.Num());
				return false;
			}
			for (FColor& Pixel : Pixels) Pixel.A = 255;
			if (!FImageUtils::SaveImageByExtension(*FPaths::Combine(ResultDir, Name + TEXT(".png")), FImageView(Pixels.GetData(), FrameWidth, FrameHeight)))
			{
				Error = FString::Printf(TEXT("%s.png could not be saved"), *Name);
				return false;
			}

			const FVector2f RootPosition = Widget->GetCachedGeometry().GetAbsolutePosition();
			const FVector2f RootSize = Widget->GetCachedGeometry().GetAbsoluteSize();
			if (!RootPosition.Equals(FVector2f::ZeroVector, 0.5f) || !RootSize.Equals(FVector2f(FrameWidth, FrameHeight), 0.5f))
			{
				Error = FString::Printf(TEXT("WBP_Dialogue does not fill the %s frame: it is drawn at %.1f,%.1f size %.1fx%.1f"), *Name,
					RootPosition.X, RootPosition.Y, RootSize.X, RootSize.Y);
				return false;
			}
			UPanelWidget* Choices = Cast<UPanelWidget>(Widget->GetWidgetFromName(TEXT("Choices")));
			FString Text;
			const TSharedRef<FRectWriter> Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text);
			Writer->WriteObjectStart();
			WriteNumbers(*Writer, TEXT("frame"), { FrameWidth, FrameHeight });
			Writer->WriteObjectStart(TEXT("rects"));
			int32 RowsShown = 0;
			for (const FPart& Part : Parts)
			{
				UWidget* Found = Widget->GetWidgetFromName(FName(Part.Widget));
				Test->AddInfo(FString::Printf(TEXT("UI parity %s: %s"), Current.State, *Describe(Found, Widget)));
				const TArray<int32> Rect = RectOf(Found, Widget);
				if (!Rect.IsEmpty()) WriteNumbers(*Writer, Part.Name, Rect);
				if (Found != Choices) continue;
				for (int32 Row = 0; Row < Choices->GetChildrenCount(); ++Row)
				{
					UWidget* Child = Choices->GetChildAt(Row);
					Test->AddInfo(FString::Printf(TEXT("UI parity %s: row %d %s"), Current.State, Row + 1, *Describe(Child, Widget)));
					const TArray<int32> RowRect = RectOf(Child, Widget);
					if (RowRect.IsEmpty()) continue;
					WriteNumbers(*Writer, FString::Printf(TEXT("Option%d"), Row + 1), RowRect);
					++RowsShown;
				}
			}
			Writer->WriteObjectEnd();
			Writer->WriteObjectEnd();
			if (!Writer->Close() || !FFileHelper::SaveStringToFile(Text, *FPaths::Combine(ResultDir, Name + TEXT(".json")),
				FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
			{
				Error = FString::Printf(TEXT("%s.json could not be saved"), *Name);
				return false;
			}
			if (RowsShown != Line.Options.Num())
			{
				Test->AddWarning(FString::Printf(TEXT("UI parity %s: WBP_Dialogue shows %d option rows for %d options"), Current.State,
					RowsShown, Line.Options.Num()));
			}
			Test->AddInfo(FString::Printf(TEXT("UI parity %s: node %s, speaker '%s', subtitle '%s', %s"), Current.State, *Line.NodeId,
				*Line.Character.Name, *Cast<UTextBlock>(Widget->GetWidgetFromName(TEXT("Subtitle")))->GetText().ToString(), *Text));
			return true;
		}

		// Moves the dialogue on from the step's line as a player would, through WBP_Dialogue's buttons: a line with
		// no options by its skip button (Skip line), which Space also presses, and an options line by the button of
		// its first option, which must be the first row of Choices. The next step waits for the line it leads to.
		bool MoveOn(UStoryFlowDialogueWidget* Widget, const FStoryFlowDialogueState& Line, const FWalkStep& Current, FString& Error)
		{
			if (Current.Act == EAct::Advance)
			{
				Cast<UButton>(Widget->GetWidgetFromName(TEXT("SkipButton")))->OnClicked.Broadcast();
			}
			else
			{
				const FString& Label = Line.Options[0].Text;
				UButton* Button = OptionButton(Widget, Label);
				if (!Button)
				{
					Error = FString::Printf(TEXT("WBP_Dialogue has no button for '%s' on the %s line"), *Label, Current.State);
					return false;
				}
				UPanelWidget* Choices = Cast<UPanelWidget>(Widget->GetWidgetFromName(TEXT("Choices")));
				if (!IsWithin(Button, Choices->GetChildAt(0)))
				{
					Error = FString::Printf(TEXT("The button for '%s' on the %s line is not in the first row of Choices"), *Label, Current.State);
					return false;
				}
				Button->OnClicked.Broadcast();
			}
			return true;
		}

		bool Finish(UStoryFlowEditorSubsystem* Live)
		{
			PlayWorld->Component->StopDialogue();
			SlateWidget.Reset();
			PlayWorld.Reset();
			FFileHelper::SaveStringToFile(TEXT("ui_parity=passed\n"), *FPaths::Combine(ResultDir, TEXT("ui-parity.txt")));
			Live->Disconnect();
			return true;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowUiParityTest, "StoryFlow.Integration.UiParity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowUiParityTest::RunTest(const FString& Parameters)
{
	FString ResultDir, Script;
	int32 Port = 0;
	FParse::Value(FCommandLine::Get(), TEXT("-sfPort="), Port);
	FParse::Value(FCommandLine::Get(), TEXT("-sfResultDir="), ResultDir);
	FParse::Value(FCommandLine::Get(), TEXT("-sfScript="), Script);
	Script.ReplaceInline(TEXT("_"), TEXT(" "));
	if (!TestTrue(TEXT("UI parity arguments supplied"), Port > 0 && !ResultDir.IsEmpty() && !Script.IsEmpty())) return false;
	IFileManager::Get().MakeDirectory(*ResultDir, true);
	UStoryFlowEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UStoryFlowEditorSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("StoryFlow editor subsystem"), Subsystem)) return false;
	UEditorAssetLibrary::DeleteDirectory(StoryFlowUiParityProbe::TestRoot);
	Subsystem->SetContentPath(StoryFlowUiParityProbe::TestRoot);
	Subsystem->ConnectToStoryFlow(TEXT("127.0.0.1"), Port);
	ADD_LATENT_AUTOMATION_COMMAND(StoryFlowUiParityProbe::FCaptureWalk(this, Subsystem, ResultDir, Script));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
