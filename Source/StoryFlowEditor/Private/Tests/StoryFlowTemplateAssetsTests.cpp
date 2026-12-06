// Copyright 2026 StoryFlow. All Rights Reserved.
#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Engine/Font.h"
#include "Engine/FontFace.h"
#include "Engine/Texture2D.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"

/**
 * The shared assets of the dialogue templates, as the template generator of StoryFlow Editor's repository
 * (tests/integration/unreal-templates/) writes them into Content/Templates/: each image loads with the settings the
 * templates draw it with, and the fonts the templates use load with Rubik-LICENSE.txt beside their faces. The template
 * tasks add their Widget Blueprints here.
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
		Texture->FinishCachePlatformData();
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

#endif
