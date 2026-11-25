// Copyright 2026 StoryFlow. All Rights Reserved.

#include "Import/SStoryFlowLeftoversDialog.h"
#include "Import/StoryFlowReconcilePrivate.h"
#include "StoryFlowRuntime.h"
#include "Editor.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SHeaderRow.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Views/STableRow.h"

#define LOCTEXT_NAMESPACE "SStoryFlowLeftoversDialog"

namespace StoryFlowLeftoversDialogPrivate
{
	const FName ChosenColumn(TEXT("Chosen"));
	const FName AssetColumn(TEXT("Asset"));
	const FName KindColumn(TEXT("Kind"));
	const FName UsedByColumn(TEXT("UsedBy"));
	const FName PairColumn(TEXT("Pair"));

	FText KindName(EStoryFlowOwnedKind Kind)
	{
		switch (Kind)
		{
		case EStoryFlowOwnedKind::Script:
			return LOCTEXT("KindScript", "Script");
		case EStoryFlowOwnedKind::Character:
			return LOCTEXT("KindCharacter", "Character");
		case EStoryFlowOwnedKind::DataAsset:
			return LOCTEXT("KindDataAsset", "Data Asset");
		case EStoryFlowOwnedKind::Media:
			break;
		}
		return LOCTEXT("KindMedia", "Media");
	}

	/** Say Message in the log and in a notification, as a sync says its summary. */
	void Notify(const FString& Message)
	{
		UE_LOG(LogStoryFlow, Display, TEXT("StoryFlow: %s"), *Message);
		if (FSlateApplication::IsInitialized())
		{
			FNotificationInfo Info(LOCTEXT("NotificationTitle", "Clean Up Leftovers"));
			Info.SubText = FText::FromString(Message);
			Info.ExpireDuration = 5.0f;
			FSlateNotificationManager::Get().AddNotification(Info);
		}
	}
}

/** One leftover's row: its check box, then its path, kind, what uses it and its pair. */
class SStoryFlowLeftoverRow : public SMultiColumnTableRow<TSharedPtr<SStoryFlowLeftoversDialog::FRow>>
{
public:
	SLATE_BEGIN_ARGS(SStoryFlowLeftoverRow) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& Owner, TSharedPtr<SStoryFlowLeftoversDialog::FRow> InRow)
	{
		Row = InRow;
		FSuperRowType::Construct(FSuperRowType::FArguments(), Owner);
	}

	virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& Column) override
	{
		using namespace StoryFlowLeftoversDialogPrivate;

		if (Column == ChosenColumn)
		{
			return SNew(SCheckBox)
				.IsChecked_Lambda([Chosen = Row]() { return Chosen->bChosen ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
				.OnCheckStateChanged_Lambda([Chosen = Row](ECheckBoxState State) { Chosen->bChosen = State == ECheckBoxState::Checked; });
		}
		const FStoryFlowLeftover& Leftover = Row->Leftover;
		FText Text;
		if (Column == AssetColumn)
		{
			Text = FText::FromName(Leftover.Asset.PackageName);
		}
		else if (Column == KindColumn)
		{
			Text = KindName(Leftover.Kind);
		}
		else if (Column == UsedByColumn)
		{
			Text = Leftover.UsedBy.Num() > 0
				? FText::FromString(FString::JoinBy(Leftover.UsedBy, TEXT(", "), [](const FName& User) { return User.ToString(); }))
				: LOCTEXT("UsedByNothing", "Nothing");
		}
		else
		{
			Text = Leftover.PairedWith.IsEmpty() ? LOCTEXT("NoPair", "None") : FText::FromString(Leftover.PairedWith);
		}
		return SNew(STextBlock)
			.Text(Text)
			.ToolTipText(Text);
	}

private:
	TSharedPtr<SStoryFlowLeftoversDialog::FRow> Row;
};

void SStoryFlowLeftoversDialog::Construct(const FArguments& InArgs)
{
	using namespace StoryFlowLeftoversDialogPrivate;

	for (const FStoryFlowLeftover& Leftover : InArgs._Leftovers)
	{
		Rows.Add(MakeShared<FRow>(FRow{ Leftover }));
	}

	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		.Padding(16.0f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 12.0f)
			[
				SNew(STextBlock)
				.AutoWrapText(true)
				.Text(FText::Format(LOCTEXT("Explanation", "No sync tracks these assets in {0}: earlier syncs left them or they were imported on their own. Remove takes away each ticked one that nothing uses. A ticked one in use goes only when it has a pair, and what uses it then uses the pair. Unticked ones stay, and syncs stop counting them. Anything that can't go stays, and the Output Log says why."),
					FText::FromString(InArgs._ContentPath)))
			]
			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			[
				SNew(SListView<TSharedPtr<FRow>>)
				.ListItemsSource(&Rows)
				.SelectionMode(ESelectionMode::None)
				.OnGenerateRow(this, &SStoryFlowLeftoversDialog::MakeRow)
				.HeaderRow
				(
					SNew(SHeaderRow)
					+ SHeaderRow::Column(ChosenColumn).DefaultLabel(FText::GetEmpty()).FixedWidth(28.0f)
					+ SHeaderRow::Column(AssetColumn).DefaultLabel(LOCTEXT("AssetColumn", "Asset")).FillWidth(0.4f)
					+ SHeaderRow::Column(KindColumn).DefaultLabel(LOCTEXT("KindColumn", "Kind")).FillWidth(0.1f)
					+ SHeaderRow::Column(UsedByColumn).DefaultLabel(LOCTEXT("UsedByColumn", "Used by")).FillWidth(0.25f)
					+ SHeaderRow::Column(PairColumn).DefaultLabel(LOCTEXT("PairColumn", "Pair")).FillWidth(0.25f)
				)
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Right)
			.Padding(0.0f, 12.0f, 0.0f, 0.0f)
			[
				SNew(SHorizontalBox)
				// The editor's Replace References closes every asset editor before it moves a reference
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0.0f, 0.0f, 12.0f, 0.0f)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("ClosesEditors", "Replacing references closes any open asset editors."))
					.Visibility_Lambda([this]()
					{
						return Rows.ContainsByPredicate([](const TSharedPtr<FRow>& Row)
						{
							return Row->bChosen && !Row->Leftover.PairedWith.IsEmpty() && Row->Leftover.UsedBy.Num() > 0;
						}) ? EVisibility::Visible : EVisibility::Collapsed;
					})
				]
				// With nothing ticked, Remove only leaves every leftover alone
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(0.0f, 0.0f, 8.0f, 0.0f)
				[
					SNew(SButton)
					.ButtonStyle(FAppStyle::Get(), "PrimaryButton")
					.Text(LOCTEXT("Remove", "Remove"))
					.OnClicked(this, &SStoryFlowLeftoversDialog::Close, true)
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SButton)
					.Text(LOCTEXT("Cancel", "Cancel"))
					.OnClicked(this, &SStoryFlowLeftoversDialog::Close, false)
				]
			]
		]
	];
}

TSharedRef<ITableRow> SStoryFlowLeftoversDialog::MakeRow(TSharedPtr<FRow> Row, const TSharedRef<STableViewBase>& Owner)
{
	return SNew(SStoryFlowLeftoverRow, Owner, Row);
}

FReply SStoryFlowLeftoversDialog::Close(bool bInRemove)
{
	bRemove = bInRemove;
	if (const TSharedPtr<SWindow> Pinned = Window.Pin())
	{
		Pinned->RequestDestroyWindow();
	}
	return FReply::Handled();
}

void SStoryFlowLeftoversDialog::Open(const FString& ContentPath)
{
	using namespace StoryFlowLeftoversDialogPrivate;

	if (!GEditor)
	{
		return;
	}
	if (GEditor->IsPlaySessionInProgress())
	{
		Notify(TEXT("Clean Up Leftovers can't run during Play In Editor. Stop playing, then try again."));
		return;
	}
	// Until the registry has found every asset, a leftover can be missing and an asset left alone can look gone
	StoryFlowReconcilePrivate::WaitForAssetRegistry();
	const TWeakObjectPtr<UStoryFlowProjectAsset> Project = StoryFlowSyncedProject(ContentPath);
	if (!Project.IsValid())
	{
		Notify(FString::Printf(TEXT("Nothing to clean up: no project has been synced to %s yet."), *ContentPath));
		return;
	}
	TArray<FStoryFlowLeftover> Leftovers = StoryFlowFindLeftovers(ContentPath, *Project);
	if (Leftovers.Num() == 0)
	{
		Notify(FString::Printf(TEXT("Nothing to clean up in %s."), *ContentPath));
		return;
	}
	StoryFlowPairLeftovers(Leftovers, *Project);

	const TSharedRef<SWindow> DialogWindow = SNew(SWindow)
		.Title(LOCTEXT("Title", "Clean Up Leftovers"))
		.ClientSize(FVector2D(1100.0f, 560.0f))
		.SupportsMinimize(false)
		.SupportsMaximize(false);
	const TSharedRef<SStoryFlowLeftoversDialog> Dialog = SNew(SStoryFlowLeftoversDialog)
		.ContentPath(ContentPath)
		.Leftovers(Leftovers);
	Dialog->Window = DialogWindow;
	DialogWindow->SetContent(Dialog);
	GEditor->EditorAddModalWindow(DialogWindow);

	// Only the Remove button does anything: it cleans up the ticked leftovers and leaves the unticked ones alone from now on
	if (!Dialog->bRemove)
	{
		return;
	}
	TArray<FStoryFlowLeftover> Ticked;
	TArray<FStoryFlowLeftover> Unticked;
	for (const TSharedPtr<FRow>& Row : Dialog->Rows)
	{
		(Row->bChosen ? Ticked : Unticked).Add(Row->Leftover);
	}
	FString Summary;
	if (Ticked.Num() > 0)
	{
		Summary = StoryFlowCleanUpLeftovers(Ticked).Summary();
	}
	if (Project.IsValid())
	{
		StoryFlowLeaveLeftoversAlone(*Project, Unticked);
	}
	if (Unticked.Num() > 0)
	{
		Summary += FString::Printf(TEXT("%sLeft %d %s alone, and syncs no longer count %s."), Summary.IsEmpty() ? TEXT("") : TEXT(" "),
			Unticked.Num(), Unticked.Num() == 1 ? TEXT("asset") : TEXT("assets"), Unticked.Num() == 1 ? TEXT("it") : TEXT("them"));
	}
	Notify(Summary);
}

#undef LOCTEXT_NAMESPACE
