// Copyright 2026 StoryFlow. All Rights Reserved.

#include "UI/Templates/StoryFlowLogEntryText.h"
#include "Data/StoryFlowDialogueLogTypes.h"
#include "Engine/Font.h"
#include "Internationalization/TextTransformer.h"
#include "Styling/SlateStyle.h"
#include "StoryFlowLogRunParser.h"
#include "UObject/ConstructorHelpers.h"
#include "Widgets/Text/SRichTextBlock.h"

namespace StoryFlowLogEntryTextPrivate
{
	const FName NameRun(TEXT("Name"));
	const FName TextRun(TEXT("Text"));
	const FName ReplyRun(TEXT("Reply"));
	const FName NumberRun(TEXT("Number"));

	/** Text with every "\r\n" and lone "\r" made "\n" */
	FString WithLineFeeds(const FString& Text)
	{
		return Text.Replace(TEXT("\r\n"), TEXT("\n")).Replace(TEXT("\r"), TEXT("\n"));
	}
}

UStoryFlowLogEntryText::UStoryFlowLogEntryText(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// Each style starts as plain white text in the engine's default font; a Widget Blueprint sets the look
	FTextBlockStyle Plain;
	Plain.SetColorAndOpacity(FSlateColor(FLinearColor::White));
	if (!IsRunningDedicatedServer())
	{
		static ConstructorHelpers::FObjectFinder<UFont> DefaultFont(*UWidget::GetDefaultFontName());
		Plain.SetFont(FSlateFontInfo(DefaultFont.Object, 17, FName(TEXT("Regular"))));
	}
	NameStyle = Plain;
	TextStyle = Plain;
	ReplyStyle = Plain;
	ReplyStyle.Font.SkewAmount = 0.25f;
	NumberStyle = Plain;

	Parser = MakeShared<FStoryFlowLogRunParser>();
	Gap = MakeShared<FStoryFlowLogGapDecorator>();
	Styles = MakeShared<FSlateStyleSet>(TEXT("StoryFlowLogEntryText"));
	SetVisibility(ESlateVisibility::HitTestInvisible);
}

void UStoryFlowLogEntryText::SetEntry(const FStoryFlowDialogueLogEntry& Entry)
{
	using namespace StoryFlowLogEntryTextPrivate;
	TArray<FStoryFlowLogRun> Runs;
	// Empty parts take no line of their own
	bool bAny = false;
	const auto Add = [&Runs, &bAny](const FName Style, const FString& Text, const bool bOwnLine)
	{
		if (Text.IsEmpty()) return;
		Runs.Add(FStoryFlowLogRun{ Style.ToString(), (bOwnLine && bAny ? TEXT("\n") : TEXT("")) + WithLineFeeds(Text) });
		bAny = true;
	};
	if (Entry.Kind == EStoryFlowDialogueLogEntryKind::Reply)
	{
		Add(ReplyRun, Entry.Text, false);
	}
	else
	{
		if (!Entry.Speaker.IsEmpty())
		{
			// Upper case for display only, by the culture's full Unicode rules
			Add(NameRun, FTextTransformer::ToUpper(Entry.Speaker), false);
			Runs.Add(FStoryFlowLogRun{ FStoryFlowLogRunParser::GapStyle, FString() });
		}
		Add(TextRun, Entry.Text, false);
		for (const FString& Block : Entry.TextBlocks)
		{
			Add(TextRun, Block, true);
		}
	}
	const bool bChanged = Runs != Parser->Runs;
	Parser->Runs = MoveTemp(Runs);
	ShowRuns(bChanged);
}

void UStoryFlowLogEntryText::SetNumbered(const int32 Number, const FString& Text)
{
	using namespace StoryFlowLogEntryTextPrivate;
	TArray<FStoryFlowLogRun> Runs;
	Runs.Add(FStoryFlowLogRun{ NumberRun.ToString(), FString::Printf(TEXT("%d. "), Number) });
	if (!Text.IsEmpty()) Runs.Add(FStoryFlowLogRun{ TextRun.ToString(), WithLineFeeds(Text) });
	const bool bChanged = Runs != Parser->Runs;
	Parser->Runs = MoveTemp(Runs);
	ShowRuns(bChanged);
}

void UStoryFlowLogEntryText::CopyLook(const UStoryFlowLogEntryText& Model)
{
	NameStyle = Model.NameStyle;
	TextStyle = Model.TextStyle;
	ReplyStyle = Model.ReplyStyle;
	NumberStyle = Model.NumberStyle;
	NameGap = Model.NameGap;
	SynchronizeProperties();
}

FString UStoryFlowLogEntryText::GetShownText() const
{
	FString Shown;
	for (const FStoryFlowLogRun& Run : Parser->Runs)
	{
		Shown += Run.Text;
	}
	return Shown;
}

TArray<FString> UStoryFlowLogEntryText::GetRunStyles() const
{
	TArray<FString> Shown;
	for (const FStoryFlowLogRun& Run : Parser->Runs)
	{
		Shown.Add(Run.Style);
	}
	return Shown;
}

TSharedRef<SWidget> UStoryFlowLogEntryText::RebuildWidget()
{
	UpdateStyles();
	MyRichText = SNew(SRichTextBlock)
		.Text(FText::AsCultureInvariant(GetShownText()))
		.TextStyle(&TextStyle)
		.DecoratorStyleSet(Styles.Get())
		.Parser(Parser)
		.Decorators({ Gap.ToSharedRef() })
		.AutoWrapText(true)
		.WrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping);
	return MyRichText.ToSharedRef();
}

void UStoryFlowLogEntryText::SynchronizeProperties()
{
	Super::SynchronizeProperties();
	UpdateStyles();
	if (MyRichText.IsValid())
	{
		MyRichText->SetTextStyle(TextStyle);
		MyRichText->Refresh();
	}
}

void UStoryFlowLogEntryText::ReleaseSlateResources(const bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	MyRichText.Reset();
}

void UStoryFlowLogEntryText::UpdateStyles()
{
	using namespace StoryFlowLogEntryTextPrivate;
	Styles->Set(NameRun, NameStyle);
	Styles->Set(TextRun, TextStyle);
	Styles->Set(ReplyRun, ReplyStyle);
	Styles->Set(NumberRun, NumberStyle);
	Gap->Width = NameGap;
}

void UStoryFlowLogEntryText::ShowRuns(const bool bChanged)
{
	if (!bChanged || !MyRichText.IsValid()) return;
	MyRichText->SetText(FText::AsCultureInvariant(GetShownText()));
	MyRichText->Refresh();
}
