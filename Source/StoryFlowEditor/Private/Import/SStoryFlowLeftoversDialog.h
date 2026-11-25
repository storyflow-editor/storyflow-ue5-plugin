// Copyright 2026 StoryFlow. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Import/StoryFlowLeftovers.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/STableViewBase.h"

class ITableRow;
class SWindow;

/**
 * The Clean Up Leftovers dialog: what no sync tracks in the output folder (what earlier syncs left and scripts imported
 * on their own), each with its path, kind, what uses it and its pair, ticked to go. Nothing happens unless its Remove
 * button is pressed, which cleans up the ticked leftovers and leaves the unticked ones alone from now on.
 */
class SStoryFlowLeftoversDialog : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SStoryFlowLeftoversDialog) {}
		SLATE_ARGUMENT(FString, ContentPath)
		SLATE_ARGUMENT(TArray<FStoryFlowLeftover>, Leftovers)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	/**
	 * Clean Up Leftovers..., the toolbar command, for the output folder ContentPath: once the asset registry has found
	 * every asset, find and pair the leftovers there and list them in the dialog. Once Remove is pressed, clean up
	 * the ticked leftovers and leave the unticked ones alone, so syncs stop counting them. During Play In Editor, or with
	 * nothing to clean up, it only says so.
	 */
	static void Open(const FString& ContentPath);

	/** A leftover the dialog lists, and whether it is ticked to go. */
	struct FRow
	{
		FStoryFlowLeftover Leftover;
		bool bChosen = true;
	};

private:
	TSharedRef<ITableRow> MakeRow(TSharedPtr<FRow> Row, const TSharedRef<STableViewBase>& Owner);

	/** Close the dialog, removing the checked leftovers after or not. */
	FReply Close(bool bRemove);

	TArray<TSharedPtr<FRow>> Rows;
	TWeakPtr<SWindow> Window;
	bool bRemove = false;
};
