// Copyright 2026 StoryFlow. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "StoryFlowTemplateTestKit.h"
#include "Components/Button.h"
#include "Components/StoryFlowComponent.h"
#include "Components/TextBlock.h"
#include "Data/StoryFlowDialogueLogTypes.h"
#include "Data/StoryFlowProjectAsset.h"
#include "Dom/JsonObject.h"
#include "EditorAssetLibrary.h"
#include "Engine/UserInterfaceSettings.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "Import/StoryFlowImporter.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "ShaderCompiler.h"
#include "UI/Templates/StoryFlowTemplateOptionRow.h"
#include "UObject/StrongObjectPtr.h"

// Captures the plugin's dialogue templates for the screenshot parity with StoryFlow Editor's (ruling UE15 of the
// editor's Unreal port plan): each template played through the parity story's walk at each size, with a PNG, the rect
// of each of its parts and the dialogue log at every state. The editor's npm run ui-parity:unreal runs it with
// -sfRun=<parity-run.json>, which names the build to import, the output folder, the walk, states, sizes and lines, and
// each template's Widget Blueprint class and parts.
namespace StoryFlowTemplateParityProbe
{
	const TCHAR* const ContentRoot = TEXT("/Game/StoryFlowTemplateParity/");
	/** The height the templates lay out in, in du. */
	constexpr double LayoutHeight = 1080.0;
	/**
	 * The contract's parts that hold text, each checked to draw some where it shows: a RetainerBox read too early or an
	 * effect material not yet compiled leaves its text blank inside a rect that is still right.
	 */
	const TCHAR* const TextParts[] = { TEXT("Line"), TEXT("Speaker"), TEXT("Log"), TEXT("Option1"), TEXT("Option2"), TEXT("Option3"),
		TEXT("Option4"), TEXT("Option5"), TEXT("Option6"), TEXT("ShowReplies"), TEXT("Leave") };
	/**
	 * The Dialogue Wheel's parts that hold text in place of its Option1 to Option6, which are segments: its labels and
	 * the rows of its list past six options
	 */
	const TCHAR* const WheelTextParts[] = { TEXT("Line"), TEXT("Leave"), TEXT("OptionLabel1"), TEXT("OptionLabel2"), TEXT("OptionLabel3"),
		TEXT("OptionLabel4"), TEXT("OptionLabel5"), TEXT("OptionLabel6"), TEXT("ListOption1"), TEXT("ListOption2"), TEXT("ListOption3"),
		TEXT("ListOption4"), TEXT("ListOption5"), TEXT("ListOption6"), TEXT("ListOption7"), TEXT("ListOption8"), TEXT("ListOption9"),
		TEXT("ListOption10") };
	/** The Side Log's parts that hold text: its log entries and its option rows, not its icon buttons */
	const TCHAR* const SideLogTextParts[] = { TEXT("Log"), TEXT("Option1"), TEXT("Option2"), TEXT("Option3"), TEXT("Option4"), TEXT("Option5"),
		TEXT("Option6") };
	/** The Visual Novel's parts that hold text: its Line, its name plate and its option rows, not its icon buttons */
	const TCHAR* const VisualNovelTextParts[] = { TEXT("Line"), TEXT("Speaker"), TEXT("Option1"), TEXT("Option2"), TEXT("Option3"),
		TEXT("Option4"), TEXT("Option5"), TEXT("Option6") };
	/** The luma a text part's brightest pixel must pass: drawn text reads 224 to 254 even mid-fade, blank text 0. */
	constexpr int32 TextLumaFloor = 128;

	struct FTemplate
	{
		FString Id;
		FString WidgetClass;
		TArray<FString> Parts;
	};

	/** What parity-run.json holds. */
	struct FRun
	{
		FString Build;
		FString Out;
		FString Only;
		TArray<FString> Walk;
		TMap<FString, int32> States;
		TArray<FIntPoint> Sizes;
		TMap<FString, FString> Lines;
		TArray<FTemplate> Templates;
	};

	bool ReadRun(const FString& File, FRun& Run, FString& Error)
	{
		FString Text;
		TSharedPtr<FJsonObject> Root;
		if (!FFileHelper::LoadFileToString(Text, *File) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root)
		{
			Error = FString::Printf(TEXT("%s could not be read as JSON"), *File);
			return false;
		}
		const TArray<TSharedPtr<FJsonValue>>* Walk = nullptr;
		const TSharedPtr<FJsonObject>* States = nullptr;
		const TArray<TSharedPtr<FJsonValue>>* Sizes = nullptr;
		const TSharedPtr<FJsonObject>* Lines = nullptr;
		const TSharedPtr<FJsonObject>* Templates = nullptr;
		if (!Root->TryGetStringField(TEXT("build"), Run.Build) || !Root->TryGetStringField(TEXT("out"), Run.Out)
			|| !Root->TryGetArrayField(TEXT("walk"), Walk) || !Root->TryGetObjectField(TEXT("states"), States)
			|| !Root->TryGetArrayField(TEXT("sizes"), Sizes) || !Root->TryGetObjectField(TEXT("lines"), Lines)
			|| !Root->TryGetObjectField(TEXT("templates"), Templates))
		{
			Error = FString::Printf(TEXT("%s lacks build, out, walk, states, sizes, lines or templates"), *File);
			return false;
		}
		Root->TryGetStringField(TEXT("only"), Run.Only);
		for (const TSharedPtr<FJsonValue>& Step : *Walk) Run.Walk.Add(Step->AsString());
		for (const TPair<FString, TSharedPtr<FJsonValue>>& State : (*States)->Values) Run.States.Add(State.Key, (int32)State.Value->AsNumber());
		for (const TSharedPtr<FJsonValue>& Size : *Sizes)
		{
			const TArray<TSharedPtr<FJsonValue>>& Pair = Size->AsArray();
			if (Pair.Num() != 2)
			{
				Error = FString::Printf(TEXT("%s has a size that is not [width, height]"), *File);
				return false;
			}
			Run.Sizes.Add(FIntPoint((int32)Pair[0]->AsNumber(), (int32)Pair[1]->AsNumber()));
		}
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Line : (*Lines)->Values) Run.Lines.Add(Line.Key, Line.Value->AsString());
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Each : (*Templates)->Values)
		{
			const TSharedPtr<FJsonObject>& Object = Each.Value->AsObject();
			FTemplate& Template = Run.Templates.AddDefaulted_GetRef();
			Template.Id = Each.Key;
			const TArray<TSharedPtr<FJsonValue>>* Parts = nullptr;
			if (!Object || !Object->TryGetStringField(TEXT("widgetClass"), Template.WidgetClass) || !Object->TryGetArrayField(TEXT("parts"), Parts))
			{
				Error = FString::Printf(TEXT("%s's template %s lacks widgetClass or parts"), *File, *Each.Key);
				return false;
			}
			for (const TSharedPtr<FJsonValue>& Part : *Parts) Template.Parts.Add(Part->AsString());
		}
		return true;
	}

	/**
	 * Where Part's text draws in Rig's template: an option row's Label when the row has one, so the white option icon
	 * beside it never stands in for its text, else the part's own rect
	 */
	TOptional<FStoryFlowWheelRect> TextRectOf(const StoryFlowTemplateTests::FTemplateRig& Rig, const TCHAR* Part)
	{
		const TOptional<FStoryFlowWheelRect> Rect = Rig.RectOf(Part);
		const UStoryFlowTemplateOptionRow* Row = Rect.IsSet() ? Cast<UStoryFlowTemplateOptionRow>(Rig.Template->FindPart(Part)) : nullptr;
		if (!Row || !Row->Label) return Rect;
		const FGeometry& Label = Row->Label->GetCachedGeometry();
		const FVector2f Position = FVector2f(Label.GetAbsolutePosition()) - FVector2f(Rig.Template->GetCachedGeometry().GetAbsolutePosition());
		const FVector2f Size = Label.GetAbsoluteSize();
		return FStoryFlowWheelRect{ Position.X, Position.Y, Size.X, Size.Y };
	}

	/** The parts of Template that hold text: the wheel's, the Side Log's and the Visual Novel's own lists, or the contract's text parts it has */
	TArray<const TCHAR*> TextPartsOf(const FTemplate& Template)
	{
		if (Template.Id == TEXT("dialogue-wheel")) return TArray<const TCHAR*>(WheelTextParts, UE_ARRAY_COUNT(WheelTextParts));
		if (Template.Id == TEXT("side-log")) return TArray<const TCHAR*>(SideLogTextParts, UE_ARRAY_COUNT(SideLogTextParts));
		if (Template.Id == TEXT("visual-novel")) return TArray<const TCHAR*>(VisualNovelTextParts, UE_ARRAY_COUNT(VisualNovelTextParts));
		TArray<const TCHAR*> Parts;
		for (const TCHAR* Part : TextParts)
		{
			if (Template.Parts.Contains(Part)) Parts.Add(Part);
		}
		return Parts;
	}

	using FJsonOut = TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>;

	/** A rect edge or size in whole capture pixels, halves away from zero as the other engines' captures round. */
	int32 Pixel(const double Value)
	{
		return (int32)FMath::RoundHalfFromZero(Value);
	}

	/**
	 * Plays one template at one size through the walk, a stage of a state per engine frame, capturing every state into
	 * Run.Out. A RetainerBox repaints its whole content only once an engine frame, so a state is read back a frame after
	 * it settles, as a game would show it.
	 */
	class FPlay
	{
	public:
		FPlay(FAutomationTestBase& InTest, const FRun& InRun, const FTemplate& InTemplate, const FIntPoint InFrame)
			: Test(InTest), Run(InRun), Template(InTemplate), Frame(InFrame),
			  Label(FString::Printf(TEXT("%s at %dx%d"), *InTemplate.Id, InFrame.X, InFrame.Y)) {}

		/** Has a component on Project make the template and start the startup script. */
		bool Begin(UStoryFlowProjectAsset* Project, FString& Error)
		{
			UClass* WidgetClass = LoadClass<UStoryFlowTemplateWidget>(nullptr, *Template.WidgetClass);
			if (!WidgetClass)
			{
				Error = FString::Printf(TEXT("%s: %s did not load as a dialogue template"), *Label, *Template.WidgetClass);
				return false;
			}
			Scale = GetDefault<UUserInterfaceSettings>()->GetDPIScaleBasedOnSize(Frame);
			if (FMath::Abs(Scale - Frame.Y / LayoutHeight) > 0.002)
			{
				Error = FString::Printf(TEXT("%s: the project's DPI scale is %f, not %f"), *Label, Scale, Frame.Y / LayoutHeight);
				return false;
			}
			if (!Rig.Init(Test, Project, WidgetClass))
			{
				Error = FString::Printf(TEXT("%s: the world did not start"), *Label);
				return false;
			}
			Rig.Start();
			if (!Rig.Template || !Rig.Slate.IsValid())
			{
				Error = FString::Printf(TEXT("%s: the component made no %s"), *Label, *Template.WidgetClass);
				return false;
			}
			return true;
		}

		/**
		 * One engine frame of the walk. The first of a step takes the step, ticks the world once, checks the line and
		 * paints the template settled; the next reads it back and captures each state the step reaches. bDone once the
		 * walk is over.
		 */
		bool Advance(bool& bDone, FString& Error)
		{
			const FString At = Count == 0 ? FString::Printf(TEXT("The start of %s"), *Label)
				: FString::Printf(TEXT("Walk step %d (%s) of %s"), Count, *Run.Walk[Count - 1], *Label);
			TArray<FString> States;
			for (const TPair<FString, int32>& State : Run.States)
			{
				if (State.Value == Count) States.Add(State.Key);
			}
			if (!bSettled)
			{
				if (Count > 0 && !Step(Run.Walk[Count - 1], At, Error)) return false;
				Rig.W.World->Tick(LEVELTICK_All, 0.016f);
				for (const FString& State : States)
				{
					const FString* Line = Run.Lines.Find(State);
					const FString Text = Rig.W.Component->GetCurrentDialogue().Text;
					if (!Line || Text != *Line)
					{
						Error = FString::Printf(TEXT("%s shows \"%s\", not \"%s\""), *At, *Text, Line ? **Line : TEXT("(no line in parity-run.json)"));
						return false;
					}
				}
				if (!States.IsEmpty() && !Settle(At, Error)) return false;
				bSettled = !States.IsEmpty();
			}
			else
			{
				TArray<FColor> Pixels;
				if (!Rig.Template->IsSettled() || !Rig.Draw(Frame, Scale, &Pixels))
				{
					Error = At + TEXT(": the template moved or could not be read back a frame after it settled");
					return false;
				}
				for (FColor& Pixel : Pixels) Pixel.A = 255;
				for (const FString& State : States)
				{
					if (!Capture(State, Pixels, Error)) return false;
				}
				bSettled = false;
			}
			if (!bSettled) ++Count;
			bDone = Count > Run.Walk.Num();
			return true;
		}

	private:
		FAutomationTestBase& Test;
		const FRun& Run;
		const FTemplate& Template;
		const FIntPoint Frame;
		const FString Label;
		float Scale = 1.f;
		StoryFlowTemplateTests::FTemplateRig Rig;
		/** The walk steps taken. */
		int32 Count = 0;
		/** Whether the states the steps reach are painted settled, to read back on the next frame. */
		bool bSettled = false;

		/**
		 * Paints the template, waits for the shaders that paint compiled (a RetainerBox's effect material compiles on its
		 * first use and draws nothing until then), finishes every fade and paints it again.
		 */
		bool Settle(const FString& At, FString& Error)
		{
			if (!Rig.Draw(Frame, Scale))
			{
				Error = At + TEXT(": the template could not be painted");
				return false;
			}
			if (GShaderCompilingManager) GShaderCompilingManager->FinishAllCompilation();
			Rig.Template->FinishReveal();
			if (!Rig.Template->IsSettled())
			{
				Error = At + TEXT(": the template has not settled after FinishReveal");
				return false;
			}
			if (!Rig.Draw(Frame, Scale))
			{
				Error = At + TEXT(": the template could not be painted settled");
				return false;
			}
			return true;
		}

		/** The highest luma (0.299 R + 0.587 G + 0.114 B) of Pixels inside Rect, cut to the frame; -1 for none. */
		int32 BrightestLuma(const TArray<FColor>& Pixels, const FStoryFlowWheelRect& Rect) const
		{
			int32 Brightest = -1;
			const int32 Left = FMath::Clamp(FMath::FloorToInt32(Rect.X), 0, Frame.X);
			const int32 Right = FMath::Clamp(FMath::CeilToInt32(Rect.X + Rect.W), 0, Frame.X);
			const int32 Top = FMath::Clamp(FMath::FloorToInt32(Rect.Y), 0, Frame.Y);
			const int32 Bottom = FMath::Clamp(FMath::CeilToInt32(Rect.Y + Rect.H), 0, Frame.Y);
			for (int32 Y = Top; Y < Bottom; ++Y)
			{
				for (int32 X = Left; X < Right; ++X)
				{
					const FColor& Pixel = Pixels[Y * Frame.X + X];
					Brightest = FMath::Max(Brightest, (299 * Pixel.R + 587 * Pixel.G + 114 * Pixel.B) / 1000);
				}
			}
			return Brightest;
		}

		/** Takes one step of the walk: advance, choose:<n> or back. */
		bool Step(const FString& Step, const FString& At, FString& Error)
		{
			UStoryFlowComponent* Component = Rig.W.Component;
			if (Step == TEXT("advance"))
			{
				Component->AdvanceDialogue();
				return true;
			}
			if (Step == TEXT("back"))
			{
				if (!Rig.Template->Back)
				{
					Error = At + TEXT(": the template has no Back");
					return false;
				}
				Rig.Template->Back->OnClicked.Broadcast();
				if (!Component->IsCurrentDialogueRestored())
				{
					Error = At + TEXT(": Back restored no line");
					return false;
				}
				return true;
			}
			FString Number;
			if (Step.Split(TEXT(":"), nullptr, &Number) && Step.StartsWith(TEXT("choose:")))
			{
				const int32 N = FCString::Atoi(*Number);
				const TArray<FStoryFlowDialogueOption> Options = Component->GetCurrentDialogue().Options;
				if (N < 1 || N > Options.Num())
				{
					Error = FString::Printf(TEXT("%s: the line has %d options, not %d"), *At, Options.Num(), N);
					return false;
				}
				Component->SelectOption(Options[N - 1].Id);
				return true;
			}
			Error = FString::Printf(TEXT("%s: the walk has an unknown step %s"), *At, *Step);
			return false;
		}

		/** Writes <id>-<state>-<W>x<H>.png of Pixels and .json: the frame, the rect of each part shown and the log. */
		bool Capture(const FString& State, const TArray<FColor>& Pixels, FString& Error)
		{
			const FString Name = FString::Printf(TEXT("%s-%s-%dx%d"), *Template.Id, *State, Frame.X, Frame.Y);
			TSet<FColor> Colors;
			for (const FColor& Pixel : Pixels)
			{
				Colors.Add(Pixel);
				if (Colors.Num() > 10) break;
			}
			if (Colors.Num() <= 10)
			{
				Error = FString::Printf(TEXT("%s shows nothing (%d colours)"), *Name, Colors.Num());
				return false;
			}
			for (const TCHAR* Part : TextPartsOf(Template))
			{
				const TOptional<FStoryFlowWheelRect> Rect = TextRectOf(Rig, Part);
				if (!Rect.IsSet() || Rect->W <= 0.0 || Rect->H <= 0.0) continue;
				const int32 Brightest = BrightestLuma(Pixels, *Rect);
				if (Brightest <= TextLumaFloor)
				{
					Error = FString::Printf(TEXT("%s: %s shows but draws no text (brightest luma %d, floor %d)"), *Name, Part, Brightest, TextLumaFloor);
					return false;
				}
			}
			if (!FImageUtils::SaveImageByExtension(*FPaths::Combine(Run.Out, Name + TEXT(".png")), FImageView(Pixels.GetData(), Frame.X, Frame.Y)))
			{
				Error = Name + TEXT(".png could not be saved");
				return false;
			}

			FString Text;
			const TSharedRef<FJsonOut> Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text);
			Writer->WriteObjectStart();
			Writer->WriteArrayStart(TEXT("frame"));
			Writer->WriteValue(Frame.X);
			Writer->WriteValue(Frame.Y);
			Writer->WriteArrayEnd();
			Writer->WriteObjectStart(TEXT("rects"));
			TArray<FString> Shown;
			for (const FString& Part : Template.Parts)
			{
				const TOptional<FStoryFlowWheelRect> Rect = Rig.RectOf(FName(*Part));
				if (!Rect.IsSet() || Rect->W <= 0.0 || Rect->H <= 0.0) continue;
				Writer->WriteArrayStart(Part);
				Writer->WriteValue(Pixel(Rect->X));
				Writer->WriteValue(Pixel(Rect->Y));
				Writer->WriteValue(Pixel(Rect->W));
				Writer->WriteValue(Pixel(Rect->H));
				Writer->WriteArrayEnd();
				Shown.Add(Part);
			}
			Writer->WriteObjectEnd();
			Writer->WriteArrayStart(TEXT("log"));
			for (const FStoryFlowDialogueLogEntry& Entry : Rig.W.Component->GetDialogueLog())
			{
				Writer->WriteObjectStart();
				if (Entry.Kind == EStoryFlowDialogueLogEntryKind::Reply)
				{
					Writer->WriteValue(TEXT("kind"), TEXT("reply"));
					Writer->WriteValue(TEXT("text"), Entry.Text);
				}
				else
				{
					Writer->WriteValue(TEXT("kind"), TEXT("line"));
					Writer->WriteValue(TEXT("nodeId"), Entry.NodeId);
					Writer->WriteValue(TEXT("speaker"), Entry.Speaker);
					Writer->WriteValue(TEXT("text"), Entry.Text);
					Writer->WriteValue(TEXT("blocks"), Entry.TextBlocks);
				}
				Writer->WriteObjectEnd();
			}
			Writer->WriteArrayEnd();
			Writer->WriteObjectEnd();
			if (!Writer->Close() || !FFileHelper::SaveStringToFile(Text, *FPaths::Combine(Run.Out, Name + TEXT(".json")),
				FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
			{
				Error = Name + TEXT(".json could not be saved");
				return false;
			}
			Test.AddInfo(FString::Printf(TEXT("%s: %s"), *Name, Shown.IsEmpty() ? TEXT("no parts") : *FString::Join(Shown, TEXT(", "))));
			return true;
		}
	};

	/**
	 * Captures every template the run names (or only Run.Only) at every size, a play at a time and a stage of it per
	 * engine frame, then deletes the import and writes template-parity.txt, or failure.txt with the reason.
	 */
	class FCaptureAll : public IAutomationLatentCommand
	{
	public:
		FCaptureAll(FAutomationTestBase* InTest, const FRun& InRun, const FString& InContent, UStoryFlowProjectAsset* InProject)
			: Test(InTest), Run(InRun), Content(InContent), Project(InProject)
		{
			for (int32 Index = 0; Index < Run.Templates.Num(); ++Index)
			{
				if (!Run.Only.IsEmpty() && Run.Templates[Index].Id != Run.Only) continue;
				for (const FIntPoint& Size : Run.Sizes) Plays.Add({ Index, Size });
			}
		}

		virtual bool Update() override
		{
			FString Error;
			if (!Play)
			{
				if (Next >= Plays.Num()) return Finish(FString());
				Play = MakeUnique<FPlay>(*Test, Run, Run.Templates[Plays[Next].Key], Plays[Next].Value);
				return Play->Begin(Project.Get(), Error) ? false : Finish(Error);
			}
			bool bDone = false;
			if (!Play->Advance(bDone, Error)) return Finish(Error);
			if (bDone)
			{
				Play.Reset();
				++Next;
			}
			return false;
		}

	private:
		FAutomationTestBase* Test;
		const FRun Run;
		const FString Content;
		TStrongObjectPtr<UStoryFlowProjectAsset> Project;
		/** Each template, by its index in Run.Templates, at each size. */
		TArray<TPair<int32, FIntPoint>> Plays;
		int32 Next = 0;
		TUniquePtr<FPlay> Play;

		bool Finish(const FString& Error)
		{
			Play.Reset();
			Project.Reset();
			UEditorAssetLibrary::DeleteDirectory(Content);
			if (Error.IsEmpty())
			{
				FFileHelper::SaveStringToFile(TEXT("passed\n"), *FPaths::Combine(Run.Out, TEXT("template-parity.txt")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
				return true;
			}
			Test->AddError(Error);
			FFileHelper::SaveStringToFile(Error, *FPaths::Combine(Run.Out, TEXT("failure.txt")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
			return true;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowTemplateParityTest, "StoryFlow.Integration.TemplateParity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowTemplateParityTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowTemplateParityProbe;
	FString RunFile;
	if (!FParse::Value(FCommandLine::Get(), TEXT("-sfRun="), RunFile) || RunFile.IsEmpty())
	{
		AddError(TEXT("The template parity capture needs -sfRun=<parity-run.json>: run it with npm run ui-parity:unreal"));
		return false;
	}
	if (!StoryFlowTemplateTests::CanPaint(*this)) return false;
	FRun Run;
	FString Error;
	if (!ReadRun(RunFile, Run, Error))
	{
		AddError(Error);
		return false;
	}
	IFileManager::Get().MakeDirectory(*Run.Out, true);
	if (!Run.Only.IsEmpty() && !Run.Templates.ContainsByPredicate([&Run](const FTemplate& Each) { return Each.Id == Run.Only; }))
		Error = FString::Printf(TEXT("parity-run.json has no template %s"), *Run.Only);
	const FString Content = ContentRoot + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	UStoryFlowProjectAsset* Project = Error.IsEmpty() ? UStoryFlowImporter::ImportProject(Run.Build, Content) : nullptr;
	if (Error.IsEmpty() && !Project) Error = FString::Printf(TEXT("The build %s did not import"), *Run.Build);
	if (!Error.IsEmpty())
	{
		UEditorAssetLibrary::DeleteDirectory(Content);
		AddError(Error);
		FFileHelper::SaveStringToFile(Error, *FPaths::Combine(Run.Out, TEXT("failure.txt")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FCaptureAll(this, Run, Content, Project));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
