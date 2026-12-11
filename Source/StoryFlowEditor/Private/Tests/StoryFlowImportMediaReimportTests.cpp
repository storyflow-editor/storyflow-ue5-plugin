// Copyright 2026 StoryFlow. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Import/StoryFlowImporter.h"
#include "Data/StoryFlowProjectAsset.h"
#include "EditorAssetLibrary.h"
#include "EditorReimportHandler.h"
#include "Engine/Texture2D.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Sound/SoundWave.h"

/**
 * Tests that syncing again after an image or sound was edited in StoryFlow
 * Editor updates the texture or sound wave the plugin imported earlier, in
 * place, and that an unchanged file is left alone.
 *
 * Run via: Session Frontend > Automation > "StoryFlow.Import", or
 *   UnrealEditor-Cmd.exe StoryFlow.uproject -ExecCmds="Automation RunTests StoryFlow.Import.MediaReimport" -TestExit="Automation Test Queue Empty" -unattended -nullrhi
 */

namespace StoryFlowMediaReimportTestHelpers
{
	const TCHAR* TestRoot = TEXT("/Game/StoryFlowMediaReimportTests");

	FString FixtureDir()
	{
		return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Temp/StoryFlowMediaReimportFixture"));
	}

	void AppendU16(TArray<uint8>& Bytes, uint16 Value)
	{
		Bytes.Add(Value & 0xFF);
		Bytes.Add((Value >> 8) & 0xFF);
	}

	void AppendU32(TArray<uint8>& Bytes, uint32 Value)
	{
		AppendU16(Bytes, Value & 0xFFFF);
		AppendU16(Bytes, (Value >> 16) & 0xFFFF);
	}

	/** A Size x Size 24-bit BMP filled with one colour. */
	bool WriteBmp(const FString& Path, int32 Size, uint8 Red)
	{
		const int32 RowBytes = (Size * 3 + 3) & ~3;
		const int32 PixelBytes = RowBytes * Size;
		TArray<uint8> Bytes;
		Bytes.Add('B');
		Bytes.Add('M');
		AppendU32(Bytes, 54 + PixelBytes);
		AppendU32(Bytes, 0);
		AppendU32(Bytes, 54);
		AppendU32(Bytes, 40);
		AppendU32(Bytes, Size);
		AppendU32(Bytes, Size);
		AppendU16(Bytes, 1);
		AppendU16(Bytes, 24);
		AppendU32(Bytes, 0);
		AppendU32(Bytes, PixelBytes);
		AppendU32(Bytes, 2835);
		AppendU32(Bytes, 2835);
		AppendU32(Bytes, 0);
		AppendU32(Bytes, 0);
		for (int32 Row = 0; Row < Size; ++Row)
		{
			for (int32 Column = 0; Column < Size; ++Column)
			{
				Bytes.Add(0);
				Bytes.Add(0);
				Bytes.Add(Red);
			}
			for (int32 Pad = Size * 3; Pad < RowBytes; ++Pad)
			{
				Bytes.Add(0);
			}
		}
		return FFileHelper::SaveArrayToFile(Bytes, *Path);
	}

	/** A mono 16-bit PCM WAV of silence, SampleCount samples at 22050 Hz. */
	bool WriteWav(const FString& Path, int32 SampleCount)
	{
		const uint32 SampleRate = 22050;
		const uint32 DataBytes = SampleCount * 2;
		TArray<uint8> Bytes;
		Bytes.Append(reinterpret_cast<const uint8*>("RIFF"), 4);
		AppendU32(Bytes, 36 + DataBytes);
		Bytes.Append(reinterpret_cast<const uint8*>("WAVE"), 4);
		Bytes.Append(reinterpret_cast<const uint8*>("fmt "), 4);
		AppendU32(Bytes, 16);
		AppendU16(Bytes, 1);
		AppendU16(Bytes, 1);
		AppendU32(Bytes, SampleRate);
		AppendU32(Bytes, SampleRate * 2);
		AppendU16(Bytes, 2);
		AppendU16(Bytes, 16);
		Bytes.Append(reinterpret_cast<const uint8*>("data"), 4);
		AppendU32(Bytes, DataBytes);
		Bytes.AddZeroed(DataBytes);
		return FFileHelper::SaveArrayToFile(Bytes, *Path);
	}

	/** An exported build whose global variables use one image and one sound. */
	bool WriteBuildFixture()
	{
		const FString Dir = FixtureDir();
		return FFileHelper::SaveStringToFile(TEXT(R"JSON({"version":"1.0","apiVersion":"1","startupScript":"main"})JSON"),
				*FPaths::Combine(Dir, TEXT("project.json")))
			&& FFileHelper::SaveStringToFile(TEXT(R"JSON({"startNode":"0","nodes":{"0":{"type":"start","id":"0"}}})JSON"),
				*FPaths::Combine(Dir, TEXT("main.json")))
			&& FFileHelper::SaveStringToFile(TEXT(R"JSON({"variables":{},"assets":{
				"asset_image_1":{"id":"asset_image_1","type":"image","path":"characters/hero.bmp"},
				"asset_audio_1":{"id":"asset_audio_1","type":"audio","path":"sounds/hit.wav"}}})JSON"),
				*FPaths::Combine(Dir, TEXT("global-variables.json")));
	}

	/** Sync the fixture and hand back what its image and sound resolved to. */
	void Sync(UObject*& OutImage, UObject*& OutSound)
	{
		UStoryFlowProjectAsset* Project = UStoryFlowImporter::ImportProject(FixtureDir(), TestRoot);
		OutImage = Project ? Project->ResolvedAssets.FindRef(TEXT("asset_image_1")).Get() : nullptr;
		OutSound = Project ? Project->ResolvedAssets.FindRef(TEXT("asset_audio_1")).Get() : nullptr;
	}

	/** Counts the re-imports FReimportManager reports while it is alive. */
	struct FReimportCounter
	{
		int32 Count = 0;
		FDelegateHandle Handle;

		FReimportCounter()
		{
			Handle = FReimportManager::Instance()->OnPostReimport().AddLambda([this](UObject*, bool)
			{
				++Count;
			});
		}

		~FReimportCounter()
		{
			FReimportManager::Instance()->OnPostReimport().Remove(Handle);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowImportMediaReimportTest,
	"StoryFlow.Import.MediaReimport",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowImportMediaReimportTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowMediaReimportTestHelpers;

	// Start from nothing, so an asset a previous run left cannot pass for a fresh import.
	UEditorAssetLibrary::DeleteDirectory(TestRoot);
	IFileManager::Get().DeleteDirectory(*FixtureDir(), false, true);

	const FString ImagePath = FPaths::Combine(FixtureDir(), TEXT("characters/hero.bmp"));
	const FString SoundPath = FPaths::Combine(FixtureDir(), TEXT("sounds/hit.wav"));
	if (!TestTrue(TEXT("fixture files are written"), WriteBuildFixture() && WriteBmp(ImagePath, 2, 200) && WriteWav(SoundPath, 2205)))
	{
		return false;
	}

	UObject* FirstImage = nullptr;
	UObject* FirstSound = nullptr;
	Sync(FirstImage, FirstSound);
	UTexture2D* Texture = Cast<UTexture2D>(FirstImage);
	USoundWave* Sound = Cast<USoundWave>(FirstSound);
	if (!TestNotNull(TEXT("the image is imported"), Texture) || !TestNotNull(TEXT("the sound is imported"), Sound))
	{
		UEditorAssetLibrary::DeleteDirectory(TestRoot);
		return false;
	}
	TestEqual(TEXT("the first image is 2 pixels wide"), static_cast<int32>(Texture->Source.GetSizeX()), 2);
	TestEqual(TEXT("the first sound lasts 0.1 s"), Sound->Duration, 0.1f, 0.001f);

	// Syncing again with nothing changed must not re-import either file.
	{
		FReimportCounter Reimports;
		UObject* Image = nullptr;
		UObject* Audio = nullptr;
		Sync(Image, Audio);
		TestEqual(TEXT("an unchanged sync re-imports nothing"), Reimports.Count, 0);
		TestTrue(TEXT("an unchanged sync hands back the same texture"), Image == Texture);
		TestTrue(TEXT("an unchanged sync hands back the same sound"), Audio == Sound);
	}

	// The writer edits both files in StoryFlow Editor and syncs again.
	if (!TestTrue(TEXT("edited fixture files are written"), WriteBmp(ImagePath, 4, 50) && WriteWav(SoundPath, 4410)))
	{
		UEditorAssetLibrary::DeleteDirectory(TestRoot);
		return false;
	}
	{
		FReimportCounter Reimports;
		UObject* Image = nullptr;
		UObject* Audio = nullptr;
		Sync(Image, Audio);
		TestEqual(TEXT("an edited sync re-imports both files"), Reimports.Count, 2);

		// Updated in place, so every reference the game already holds sees the change.
		TestTrue(TEXT("the edited image is the same texture"), Image == Texture);
		TestTrue(TEXT("the edited sound is the same sound wave"), Audio == Sound);
		TestEqual(TEXT("the texture now holds the edited image"), static_cast<int32>(Texture->Source.GetSizeX()), 4);
		TestEqual(TEXT("the sound now holds the edited audio"), Sound->Duration, 0.2f, 0.001f);
		TestEqual(TEXT("the texture keeps its UI compression"), static_cast<int32>(Texture->CompressionSettings), static_cast<int32>(TC_EditorIcon));
		TestEqual(TEXT("the texture keeps its UI group"), static_cast<int32>(Texture->LODGroup), static_cast<int32>(TEXTUREGROUP_UI));
	}

	// And once it has caught up, the next sync leaves it alone again.
	{
		FReimportCounter Reimports;
		UObject* Image = nullptr;
		UObject* Audio = nullptr;
		Sync(Image, Audio);
		TestEqual(TEXT("a sync after the update re-imports nothing"), Reimports.Count, 0);
	}

	UEditorAssetLibrary::DeleteDirectory(TestRoot);
	IFileManager::Get().DeleteDirectory(*FixtureDir(), false, true);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
