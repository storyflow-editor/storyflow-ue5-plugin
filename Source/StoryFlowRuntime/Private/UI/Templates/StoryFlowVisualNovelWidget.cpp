// Copyright 2026 StoryFlow. All Rights Reserved.

#include "UI/Templates/StoryFlowVisualNovelWidget.h"
#include "Components/Image.h"
#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"
#include "Engine/Texture2D.h"
#if WITH_EDITOR
#include "TextureCompiler.h"
#endif

FString UStoryFlowVisualNovelWidget::LineTextOf(const FStoryFlowDialogueState& State)
{
	TArray<FString> Parts;
	if (!State.Text.IsEmpty()) Parts.Add(State.Text);
	for (const FStoryFlowDialogueOption& Block : State.TextBlocks)
	{
		if (!Block.Text.IsEmpty()) Parts.Add(Block.Text);
	}
	// A CRLF or a lone CR breaks the line once, as a browser reads it
	return FString::Join(Parts, TEXT("\n")).Replace(TEXT("\r\n"), TEXT("\n")).Replace(TEXT("\r"), TEXT("\n"));
}

void UStoryFlowVisualNovelWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (Background) Background->SetVisibility(ESlateVisibility::Collapsed);
	if (Portrait) Portrait->SetVisibility(ESlateVisibility::Collapsed);
	if (Speaker) Speaker->SetVisibility(ESlateVisibility::Collapsed);
	if (Continue) Continue->SetVisibility(ESlateVisibility::Collapsed);
}

void UStoryFlowVisualNovelWidget::NativeTick(const FGeometry& MyGeometry, const float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	// A line waiting for its audio shows Continue once the audio ends
	UpdateContinue();
	CoverStage(MyGeometry.GetLocalSize());
}

void UStoryFlowVisualNovelWidget::ShowState(const FStoryFlowDialogueState& State, const EStoryFlowTemplateShow How)
{
	if (ShowPicture(Background, State.Image)) CoverStage(GetCachedGeometry().GetLocalSize());

	// The component names a speaker it found by path; narration and a speaker without a picture show no portrait
	const bool bPortrait = !State.Character.CharacterPath.IsEmpty() && ShowPicture(PortraitImage, State.Character.Image);
	if (Portrait) Portrait->SetVisibility(bPortrait ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);

	const FString Name = CollapseWhiteSpace(State.Character.Name);
	if (SpeakerName) SpeakerName->SetText(FText::FromString(Name));
	if (Speaker) Speaker->SetVisibility(Name.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);

	if (Line) Line->SetText(FText::FromString(LineTextOf(State)));

	TArray<FStoryFlowDialogueOption> Shown = State.Options;
	for (FStoryFlowDialogueOption& Option : Shown)
	{
		Option.Text = CollapseWhiteSpace(Option.Text);
	}
	ShowRows(Shown);
	SpaceRows(RowGap);
	// With no rows Options takes no space
	if (Options) Options->SetVisibility(Shown.Num() > 0 ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	UpdateContinue();
}

void UStoryFlowVisualNovelWidget::UpdateContinue()
{
	if (!Continue) return;
	const ESlateVisibility Shown = CanAdvanceNow() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
	if (Continue->GetVisibility() != Shown) Continue->SetVisibility(Shown);
}

void UStoryFlowVisualNovelWidget::CoverStage(const FVector2D& Size)
{
	if (!Background || !Background->IsVisible()) return;
	FSlateBrush Brush = Background->GetBrush();
	const FVector2D Picture = Brush.GetImageSize();
	if (Size.X <= 0.0 || Size.Y <= 0.0 || Picture.X <= 0.0 || Picture.Y <= 0.0) return;
	// The picture scales to cover the stage and the stage shows its centre: the share of each side the stage sees
	const double Scale = FMath::Max(Size.X / Picture.X, Size.Y / Picture.Y);
	const FVector2f Seen(static_cast<float>(Size.X / (Picture.X * Scale)), static_cast<float>(Size.Y / (Picture.Y * Scale)));
	const FVector2f Min = (FVector2f(1.f, 1.f) - Seen) * 0.5f;
	Brush.SetUVRegion(FBox2f(Min, Min + Seen));
	Background->SetBrush(Brush);
}

bool UStoryFlowVisualNovelWidget::ShowPicture(UImage* Image, UTexture2D* Texture)
{
	if (!Image) return false;
	if (!Texture)
	{
		Image->SetVisibility(ESlateVisibility::Collapsed);
		return false;
	}
#if WITH_EDITOR
	// The editor builds a texture in the background, and until it is built the texture answers with the size of a
	// 32 px stand-in: a picture the editor had not loaded yet would be sized as that square, and the Background cropped
	// as one, until the next line. Its build is finished first. A packaged game loads its textures built
	if (Texture->IsCompiling()) FTextureCompilingManager::Get().FinishCompilation({Texture});
#endif
	// SetBrushFromTexture keeps the old size for a texture it already shows, so the brush is built whole
	FSlateBrush Brush;
	Brush.DrawAs = ESlateBrushDrawType::Image;
	Brush.SetResourceObject(Texture);
	Brush.ImageSize = FVector2D(Texture->GetSizeX(), Texture->GetSizeY());
	Brush.SetUVRegion(FBox2f(FVector2f(0.f, 0.f), FVector2f(1.f, 1.f)));
	Image->SetBrush(Brush);
	Image->SetVisibility(ESlateVisibility::HitTestInvisible);
	return true;
}
