// Copyright 2026 StoryFlow. All Rights Reserved.
#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Engine/Font.h"
#include "Engine/FontFace.h"
#include "Engine/Texture2D.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "TextureCompiler.h"
#include "UI/Templates/StoryFlowDialogueWheelWidget.h"
#include "UI/Templates/StoryFlowLogEntryText.h"
#include "UI/Templates/StoryFlowSideLogWidget.h"
#include "UI/Templates/StoryFlowSubtitlesWidget.h"
#include "UI/Templates/StoryFlowTemplateOptionRow.h"
#include "UI/Templates/StoryFlowVisualNovelWidget.h"

/**
 * The shared assets of the dialogue templates, as the template generator of StoryFlow Editor's repository
 * (tests/integration/unreal-templates/) writes them into Content/Templates/: each image loads with the settings the
 * templates draw it with, the fonts the templates use load with Rubik-LICENSE.txt beside their faces, and each
 * template's Widget Blueprint and option row load as the templates need them (ExpectTemplateBlueprint).
 */
namespace StoryFlowTemplateAssetsTests
{
	/** An image of Content/Templates/Style and the settings it is drawn with */
	struct FTemplateImage
	{
		const TCHAR* Name;
		int32 Width;
		int32 Height;
		/** The 48 px icons drawn at 32 du get simple-average mips and trilinear filtering; the rest draw at their size */
		bool bMips;
	};

	const FTemplateImage Images[] = {
		{TEXT("T_Back"), 48, 48, true},
		{TEXT("T_Continue"), 48, 48, true},
		{TEXT("T_KeycapSpace"), 40, 22, false},
		{TEXT("T_KeycapEsc"), 40, 22, false},
		{TEXT("T_OptionIcon"), 20, 20, false},
		{TEXT("T_Leave"), 48, 48, true},
	};

	const TCHAR* const StyleFolder = TEXT("/StoryFlowPlugin/Templates/Style");
	const TCHAR* const ExamplesStyleFolder = TEXT("/StoryFlowPlugin/Examples/Style");

	template <class T>
	T* LoadAsset(const FString& Folder, const TCHAR* Name)
	{
		return LoadObject<T>(nullptr, *FString::Printf(TEXT("%s/%s.%s"), *Folder, Name, Name));
	}

	/**
	 * The fonts the templates use: Content/Templates/Style's Rubik when the generator imported it (the plugin's faces
	 * differed from library/fonts/), else the examples' Rubik the templates reuse (UE14).
	 */
	FString TemplateFontFolder()
	{
		const FString Imported = FString::Printf(TEXT("%s/Rubik_Regular"), StyleFolder);
		return FPackageName::DoesPackageExist(Imported) ? FString(StyleFolder) : FString(ExamplesStyleFolder);
	}

	/** A template's Widget Blueprint, its class, its option row's Widget Blueprint and its parts in the parity contract */
	struct FTemplateBlueprint
	{
		const TCHAR* Path;
		UClass* TemplateClass;
		const TCHAR* RowPath;
		TArray<FName> Parts;
	};

	/** The generated class of the Widget Blueprint at the long package name Path */
	UWidgetBlueprintGeneratedClass* LoadBlueprintClass(const TCHAR* Path)
	{
		const FString Name = FPackageName::GetShortName(Path);
		return Cast<UWidgetBlueprintGeneratedClass>(LoadObject<UClass>(nullptr, *FString::Printf(TEXT("%s.%s_C"), Path, *Name)));
	}

	/**
	 * Every widget of Class's tree as the Widget Blueprint saved it: texts, log texts and images are HitTestInvisible, so
	 * a click on them reaches what lies under them, buttons never take the keyboard focus (UE10), and exactly Parts are
	 * Blueprint variables. Returns the tree's root.
	 */
	UWidget* ExpectTree(FAutomationTestBase& Test, const UWidgetBlueprintGeneratedClass* Class, const TArray<FName>& Parts)
	{
		UWidgetTree* Tree = Class->GetWidgetTreeArchetype();
		if (!Test.TestNotNull(FString::Printf(TEXT("%s has a widget tree"), *Class->GetName()), Tree)) return nullptr;
		Tree->ForEachWidget([&Test, &Parts, Class](UWidget* Widget)
		{
			const FString What = FString::Printf(TEXT("%s's %s"), *Class->GetName(), *Widget->GetName());
			if (Widget->IsA<UTextBlock>() || Widget->IsA<UStoryFlowLogEntryText>() || Widget->IsA<UImage>())
			{
				Test.TestEqual(What + TEXT(" is HitTestInvisible"), static_cast<int32>(Widget->GetVisibility()),
					static_cast<int32>(ESlateVisibility::HitTestInvisible));
			}
			if (const UButton* Button = Cast<UButton>(Widget))
			{
				Test.TestFalse(What + TEXT(" can't take the focus"), Button->GetIsFocusable());
			}
			Test.TestEqual(What + TEXT(" is a Blueprint variable exactly when it is a part"), static_cast<bool>(Widget->bIsVariable), Parts.Contains(Widget->GetFName()));
		});
		return Tree->RootWidget;
	}

	/**
	 * A template's Widget Blueprint loads, derives from its class, names its option row's class and can take the focus;
	 * its root takes hits and its tree is as ExpectTree says. Its row derives from the option row class and its tree is
	 * as ExpectTree says, with no parts.
	 */
	void ExpectTemplateBlueprint(FAutomationTestBase& Test, const FTemplateBlueprint& Expected)
	{
		UWidgetBlueprintGeneratedClass* Class = LoadBlueprintClass(Expected.Path);
		UWidgetBlueprintGeneratedClass* Row = LoadBlueprintClass(Expected.RowPath);
		if (!Test.TestNotNull(FString::Printf(TEXT("%s loads"), Expected.Path), Class)
			|| !Test.TestNotNull(FString::Printf(TEXT("%s loads"), Expected.RowPath), Row))
		{
			return;
		}
		Test.TestTrue(FString::Printf(TEXT("%s derives from %s"), *Class->GetName(), *Expected.TemplateClass->GetName()), Class->IsChildOf(Expected.TemplateClass));
		Test.TestTrue(FString::Printf(TEXT("%s derives from the option row"), *Row->GetName()), Row->IsChildOf(UStoryFlowTemplateOptionRow::StaticClass()));
		if (const UStoryFlowTemplateWidget* Defaults = Cast<UStoryFlowTemplateWidget>(Class->GetDefaultObject()))
		{
			Test.TestTrue(FString::Printf(TEXT("%s names its row class"), *Class->GetName()), Defaults->OptionRowClass.Get() == Row);
			Test.TestTrue(FString::Printf(TEXT("%s can take the focus"), *Class->GetName()), Defaults->IsFocusable());
		}
		else
		{
			Test.AddError(FString::Printf(TEXT("%s's defaults are no template"), *Class->GetName()));
		}

		const UWidget* Root = ExpectTree(Test, Class, Expected.Parts);
		if (Test.TestNotNull(FString::Printf(TEXT("%s has a root"), *Class->GetName()), Root))
		{
			Test.TestEqual(FString::Printf(TEXT("%s's root takes hits"), *Class->GetName()), static_cast<int32>(Root->GetVisibility()),
				static_cast<int32>(ESlateVisibility::Visible));
		}
		for (const TCHAR* Corner : { TEXT("Back"), TEXT("Leave") })
		{
			const UButton* Button = Cast<UButton>(Class->GetWidgetTreeArchetype()->FindWidget(Corner));
			if (Test.TestNotNull(FString::Printf(TEXT("%s has a button %s"), *Class->GetName(), Corner), Button))
			{
				Test.TestFalse(FString::Printf(TEXT("%s's %s can't take the focus"), *Class->GetName(), Corner), Button->GetIsFocusable());
			}
		}

		ExpectTree(Test, Row, TArray<FName>());
		const UButton* RowButton = Cast<UButton>(Row->GetWidgetTreeArchetype()->FindWidget(TEXT("Button")));
		if (Test.TestNotNull(FString::Printf(TEXT("%s has its Button"), *Row->GetName()), RowButton))
		{
			Test.TestFalse(FString::Printf(TEXT("%s's Button can't take the focus"), *Row->GetName()), RowButton->GetIsFocusable());
		}
	}
}

using namespace StoryFlowTemplateAssetsTests;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowTemplateAssetsImagesTest, "StoryFlow.Templates.Assets.ImagesLoadWithTheirSettings", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowTemplateAssetsImagesTest::RunTest(const FString& Parameters)
{
	for (const FTemplateImage& Image : Images)
	{
		UTexture2D* Texture = LoadAsset<UTexture2D>(StyleFolder, Image.Name);
		if (!TestNotNull(FString::Printf(TEXT("%s loads"), Image.Name), Texture))
		{
			continue;
		}
		const FString What = Image.Name;
		TestEqual(What + TEXT(" source width"), static_cast<int32>(Texture->Source.GetSizeX()), Image.Width);
		TestEqual(What + TEXT(" source height"), static_cast<int32>(Texture->Source.GetSizeY()), Image.Height);
		TestEqual(What + TEXT(" LOD group"), static_cast<int32>(Texture->LODGroup), static_cast<int32>(TEXTUREGROUP_UI));
		TestEqual(What + TEXT(" compression"), static_cast<int32>(Texture->CompressionSettings), static_cast<int32>(TC_EditorIcon));
		TestTrue(What + TEXT(" is sRGB"), Texture->SRGB);
		TestEqual(What + TEXT(" mip generation"), static_cast<int32>(Texture->MipGenSettings),
			static_cast<int32>(Image.bMips ? TMGS_SimpleAverage : TMGS_NoMipmaps));
		TestEqual(What + TEXT(" filter"), static_cast<int32>(Texture->Filter), static_cast<int32>(Image.bMips ? TF_Trilinear : TF_Default));

		// Unreal builds a texture's platform data only where it can render (UTexture::CachePlatformData asks
		// FApp::CanEverRender), so the built mips are checked with --render and the settings alone under -nullrhi
		if (!FApp::CanEverRender())
		{
			continue;
		}
		// Textures build in the background unless the project's editor settings turn that off, and one just loaded
		// answers with the mips and size of a 32 px stand-in until the texture compiler has put the texture's own
		// resource in. FinishCachePlatformData() ends the build and leaves the stand-in, so the compiler does the wait
		FTextureCompilingManager::Get().FinishCompilation({Texture});
		// 48, 24, 12, 6, 3 and 1: a full chain for the icons, one level for the rest
		const int32 Mips = Image.bMips ? FMath::FloorLog2(Image.Width) + 1 : 1;
		TestEqual(What + TEXT(" built mips"), Texture->GetNumMips(), Mips);
		TestEqual(What + TEXT(" built width"), Texture->GetSizeX(), Image.Width);
		TestEqual(What + TEXT(" built height"), Texture->GetSizeY(), Image.Height);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowTemplateAssetsFontsTest, "StoryFlow.Templates.Assets.FontsLoadWithTheirLicence", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowTemplateAssetsFontsTest::RunTest(const FString& Parameters)
{
	const FString Folder = TemplateFontFolder();
	for (const TCHAR* Name : {TEXT("Rubik_Regular"), TEXT("Rubik_Bold")})
	{
		const UFont* Font = LoadAsset<UFont>(Folder, Name);
		if (!TestNotNull(FString::Printf(TEXT("%s/%s loads"), *Folder, Name), Font))
		{
			continue;
		}
		const TArray<FTypefaceEntry>& Faces = Font->GetCompositeFont()->DefaultTypeface.Fonts;
		TestTrue(FString::Printf(TEXT("%s has a face"), Name), Faces.Num() > 0);
		for (const FTypefaceEntry& Entry : Faces)
		{
			const UFontFace* Face = Cast<UFontFace>(Entry.Font.GetFontFaceAsset());
			if (!TestNotNull(FString::Printf(TEXT("%s's face %s is a font face asset"), Name, *Entry.Name.ToString()), Face))
			{
				continue;
			}
			TestTrue(FString::Printf(TEXT("%s holds its font data"), *Face->GetPathName()), Face->GetFontFaceData()->HasData());
			const FString FaceFile = FPackageName::LongPackageNameToFilename(Face->GetOutermost()->GetName(), FPackageName::GetAssetPackageExtension());
			const FString Licence = FPaths::Combine(FPaths::GetPath(FaceFile), TEXT("Rubik-LICENSE.txt"));
			TestTrue(FString::Printf(TEXT("Rubik-LICENSE.txt lies beside %s"), *Face->GetPathName()), FPaths::FileExists(Licence));
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowTemplateAssetsSubtitlesTest, "StoryFlow.Templates.Subtitles.Assets", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowTemplateAssetsSubtitlesTest::RunTest(const FString& Parameters)
{
	ExpectTemplateBlueprint(*this, FTemplateBlueprint{
		TEXT("/StoryFlowPlugin/Templates/WBP_Dialogue_Subtitles"),
		UStoryFlowSubtitlesWidget::StaticClass(),
		TEXT("/StoryFlowPlugin/Templates/Rows/WBP_DialogueOptionRow_Subtitles"),
		{ TEXT("Line"), TEXT("Options"), TEXT("Back"), TEXT("ShowReplies"), TEXT("Leave") }});
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowTemplateAssetsDialogueWheelTest, "StoryFlow.Templates.DialogueWheel.Assets", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowTemplateAssetsDialogueWheelTest::RunTest(const FString& Parameters)
{
	ExpectTemplateBlueprint(*this, FTemplateBlueprint{
		TEXT("/StoryFlowPlugin/Templates/WBP_Dialogue_Wheel"),
		UStoryFlowDialogueWheelWidget::StaticClass(),
		TEXT("/StoryFlowPlugin/Templates/Rows/WBP_DialogueOptionRow_WheelList"),
		{ TEXT("Line"), TEXT("Wheel"), TEXT("Option1"), TEXT("Option2"), TEXT("Option3"), TEXT("Option4"), TEXT("Option5"), TEXT("Option6"),
			TEXT("Back"), TEXT("Leave") }});
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowTemplateAssetsSideLogTest, "StoryFlow.Templates.SideLog.Assets", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowTemplateAssetsSideLogTest::RunTest(const FString& Parameters)
{
	ExpectTemplateBlueprint(*this, FTemplateBlueprint{
		TEXT("/StoryFlowPlugin/Templates/WBP_Dialogue_SideLog"),
		UStoryFlowSideLogWidget::StaticClass(),
		TEXT("/StoryFlowPlugin/Templates/Rows/WBP_DialogueOptionRow_SideLog"),
		{ TEXT("Panel"), TEXT("Log"), TEXT("Options"), TEXT("Continue"), TEXT("Back"), TEXT("Leave") }});
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowTemplateAssetsVisualNovelTest, "StoryFlow.Templates.VisualNovel.Assets", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FStoryFlowTemplateAssetsVisualNovelTest::RunTest(const FString& Parameters)
{
	ExpectTemplateBlueprint(*this, FTemplateBlueprint{
		TEXT("/StoryFlowPlugin/Templates/WBP_Dialogue_VisualNovel"),
		UStoryFlowVisualNovelWidget::StaticClass(),
		TEXT("/StoryFlowPlugin/Templates/Rows/WBP_DialogueOptionRow_VisualNovel"),
		{ TEXT("Background"), TEXT("Portrait"), TEXT("TextBox"), TEXT("Speaker"), TEXT("Line"), TEXT("Options"), TEXT("Continue"),
			TEXT("Back"), TEXT("Leave") }});
	return true;
}

#endif
