// Copyright 2026 StoryFlow. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "StoryFlowScopedWorld.h"
#include "StoryFlowTagAccumulator.h"
#include "Components/StoryFlowComponent.h"
#include "Data/StoryFlowCharacterAsset.h"
#include "Data/StoryFlowProjectAsset.h"
#include "Data/StoryFlowScriptAsset.h"
#include "Dom/JsonObject.h"
#include "EditorAssetLibrary.h"
#include "Engine/Texture2D.h"
#include "Evaluation/StoryFlowEvaluator.h"
#include "Evaluation/StoryFlowExecutionContext.h"
#include "HAL/FileManager.h"
#include "Import/StoryFlowImporter.h"
#include "Import/StoryFlowReconcile.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopeLock.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Subsystems/StoryFlowSubsystem.h"
#include "UObject/GCObjectScopeGuard.h"

/**
 * Old paths after a move. A script or character moved or renamed in StoryFlow Editor is still found by the path or key it
 * had, through the aliases a sync records, and a game run warns once for each old one, naming both. Each test but the
 * last syncs fixture builds written by hand under Saved/Temp, in the shape StoryFlow Editor exports, into
 * /Game/StoryFlowReconcileAliasTests/StoryFlow, then plays the project.
 *
 * Run via: Session Frontend > Automation > "StoryFlow.Reconcile.Aliases", or
 *   UnrealEditor-Cmd.exe StoryFlow.uproject -ExecCmds="Automation RunTests StoryFlow.Reconcile.Aliases" -TestExit="Automation Test Queue Empty" -unattended -nullrhi
 */

namespace StoryFlowReconcileAliasTestHelpers
{
	using StoryFlowTestWorld::FScopedWorld;

	const TCHAR* const TestRoot = TEXT("/Game/StoryFlowReconcileAliasTests");
	/** The sync's output folder. */
	const TCHAR* const ContentRoot = TEXT("/Game/StoryFlowReconcileAliasTests/StoryFlow");
	const TCHAR* const ProjectId = TEXT("5e2a9c41-7b3d-4f6e-8a1c-2d4b6f8e0a3c");
	const TCHAR* const SaveSlot = TEXT("StoryFlowReconcileAliasTests");

	/** Export times, oldest first. */
	const TCHAR* const FirstExport = TEXT("2026-11-17T09:00:00.000Z");
	const TCHAR* const SecondExport = TEXT("2026-11-18T10:30:00.000Z");
	const TCHAR* const ThirdExport = TEXT("2026-11-19T11:45:00.000Z");

	const TCHAR* const MainId = TEXT("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
	const TCHAR* const IntroId = TEXT("bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb");
	const TCHAR* const LegacyId = TEXT("cccccccccccccccccccccccccccccccc");
	const TCHAR* const HeroId = TEXT("da_hero0001");
	const TCHAR* const VillainId = TEXT("da_villain02");

	/** The hero's record key before and after it moves, and the villain's, which never moves. */
	const TCHAR* const OldHeroKey = TEXT("characters\\hero.sfc");
	const TCHAR* const NewHeroKey = TEXT("characters\\heroes\\hero.sfc");
	const TCHAR* const VillainKey = TEXT("characters\\villain.sfc");

	/** The warning an old path or key gives, and the line a save load writes for an old key. */
	const TCHAR* const IntroMoved = TEXT("Script 'scripts/intro' moved to 'act1/intro' in StoryFlow Editor");
	const TCHAR* const HeroMoved = TEXT("Character 'characters\\hero.sfc' moved to 'characters\\heroes\\hero.sfc' in StoryFlow Editor");
	const TCHAR* const HeroLoadedMoved = TEXT("Loading the save put character 'characters\\hero.sfc' at 'characters\\heroes\\hero.sfc'");

	FString FixtureDir()
	{
		return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Temp/StoryFlowReconcileAliasFixture"));
	}

	FString BuildDir()
	{
		return FPaths::Combine(FixtureDir(), TEXT("build"));
	}

	/** Text as a regular expression that matches it as it is, for AddExpectedError. */
	FString Literally(const FString& Text)
	{
		FString Pattern;
		for (const TCHAR Char : Text)
		{
			if (FCString::Strchr(TEXT("\\.^$|?*+()[]{}"), Char))
			{
				Pattern.AppendChar(TEXT('\\'));
			}
			Pattern.AppendChar(Char);
		}
		return Pattern;
	}

	/** A script whose start shows one line, tagged Tag. */
	FString Line(const FString& Tag)
	{
		return FString::Printf(TEXT(R"JSON("nodes":{"0":{"type":"start","id":"0"},"1":{"type":"dialogue","id":"1","text":"%s","tags":["%s"]}},"connections":[{"id":"c1","source":"0","target":"1","sourceHandle":"source-0-","targetHandle":"target-1-0"}])JSON"),
			*Tag, *Tag);
	}

	/** A script whose start runs the script at Target, a build path. */
	FString Call(const FString& Target)
	{
		return FString::Printf(TEXT(R"JSON("nodes":{"0":{"type":"start","id":"0"},"1":{"type":"runScript","id":"1","script":"%s"}},"connections":[{"id":"c1","source":"0","target":"1","sourceHandle":"source-0-","targetHandle":"target-1-0"}])JSON"),
			*Target);
	}

	bool WriteJson(const TSharedRef<FJsonObject>& Json, const FString& File)
	{
		FString Text;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text);
		return FJsonSerializer::Serialize(Json, Writer) && FFileHelper::SaveStringToFile(Text, *File);
	}

	/** A build as StoryFlow Editor exports it: scripts, characters with a Coins variable each, project.json last. */
	struct FBuild
	{
		FString Modified = FirstExport;
		/** Build path, id and the script's nodes and connections. */
		TArray<TTuple<FString, FString, FString>> Scripts;
		/** Id, record key and the Coins the character starts with. */
		TArray<TTuple<FString, FString, int32>> Characters;

		FBuild& Script(const FString& Path, const FString& Id, const FString& Body)
		{
			Scripts.Emplace(Path, Id, Body);
			return *this;
		}

		FBuild& Character(const FString& Id, const FString& Key, int32 Coins)
		{
			Characters.Emplace(Id, Key, Coins);
			return *this;
		}

		FBuild& At(const FString& InModified)
		{
			Modified = InModified;
			return *this;
		}

		bool Write() const
		{
			const FString Dir = BuildDir();
			IFileManager::Get().DeleteDirectory(*Dir, /*RequireExists*/ false, /*Tree*/ true);
			IFileManager::Get().MakeDirectory(*Dir, /*Tree*/ true);

			TArray<TSharedPtr<FJsonValue>> Listed;
			for (const TTuple<FString, FString, FString>& Script : Scripts)
			{
				const TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
				Entry->SetStringField(TEXT("path"), Script.Get<0>());
				Entry->SetStringField(TEXT("id"), Script.Get<1>());
				Listed.Add(MakeShared<FJsonValueObject>(Entry));
				const FString Text = FString::Printf(TEXT(R"JSON({"id":"%s","startNode":"0",%s})JSON"), *Script.Get<1>(), *Script.Get<2>());
				if (!FFileHelper::SaveStringToFile(Text, *FPaths::Combine(Dir, Script.Get<0>())))
				{
					return false;
				}
			}

			const TSharedRef<FJsonObject> Records = MakeShared<FJsonObject>();
			const TSharedRef<FJsonObject> IndexEntries = MakeShared<FJsonObject>();
			for (const TTuple<FString, FString, int32>& Character : Characters)
			{
				const TSharedRef<FJsonObject> Coins = MakeShared<FJsonObject>();
				Coins->SetStringField(TEXT("name"), TEXT("Coins"));
				Coins->SetStringField(TEXT("type"), TEXT("integer"));
				Coins->SetNumberField(TEXT("value"), Character.Get<2>());
				const TSharedRef<FJsonObject> Variables = MakeShared<FJsonObject>();
				Variables->SetObjectField(TEXT("var_coins"), Coins);
				const TSharedRef<FJsonObject> Record = MakeShared<FJsonObject>();
				Record->SetStringField(TEXT("name"), Character.Get<0>());
				Record->SetObjectField(TEXT("variables"), Variables);
				Records->SetObjectField(Character.Get<1>(), Record);
				IndexEntries->SetStringField(Character.Get<0>(), Character.Get<1>());
			}
			const TSharedRef<FJsonObject> CharactersJson = MakeShared<FJsonObject>();
			CharactersJson->SetObjectField(TEXT("characters"), Records);
			const TSharedRef<FJsonObject> Index = MakeShared<FJsonObject>();
			Index->SetStringField(TEXT("schemaVersion"), TEXT("1"));
			Index->SetObjectField(TEXT("characters"), IndexEntries);
			const TSharedRef<FJsonObject> Globals = MakeShared<FJsonObject>();
			Globals->SetObjectField(TEXT("variables"), MakeShared<FJsonObject>());
			Globals->SetObjectField(TEXT("assets"), MakeShared<FJsonObject>());
			const TSharedRef<FJsonObject> DataAssets = MakeShared<FJsonObject>();
			DataAssets->SetObjectField(TEXT("dataAssets"), MakeShared<FJsonObject>());

			const TSharedRef<FJsonObject> Project = MakeShared<FJsonObject>();
			Project->SetStringField(TEXT("version"), TEXT("1.8.3"));
			Project->SetStringField(TEXT("apiVersion"), TEXT("1.0"));
			const TSharedRef<FJsonObject> Metadata = MakeShared<FJsonObject>();
			Metadata->SetStringField(TEXT("title"), TEXT("Alias Fixture"));
			Metadata->SetStringField(TEXT("created"), FirstExport);
			Metadata->SetStringField(TEXT("modified"), Modified);
			Project->SetObjectField(TEXT("metadata"), Metadata);
			Project->SetStringField(TEXT("startupScript"), Scripts[0].Get<0>());
			Project->SetStringField(TEXT("projectId"), ProjectId);
			Project->SetBoolField(TEXT("dataOnly"), false);
			const TSharedRef<FJsonObject> Contents = MakeShared<FJsonObject>();
			Contents->SetArrayField(TEXT("scripts"), Listed);
			Contents->SetArrayField(TEXT("media"), TArray<TSharedPtr<FJsonValue>>());
			Project->SetObjectField(TEXT("contents"), Contents);

			return WriteJson(CharactersJson, FPaths::Combine(Dir, TEXT("characters.json")))
				&& WriteJson(Index, FPaths::Combine(Dir, TEXT("character-index.json")))
				&& WriteJson(DataAssets, FPaths::Combine(Dir, TEXT("data-assets.json")))
				&& WriteJson(Globals, FPaths::Combine(Dir, TEXT("global-variables.json")))
				&& WriteJson(Project, FPaths::Combine(Dir, TEXT("project.json")));
		}
	};

	/** Write Build and sync it into the output folder, as Live Sync does. Null when either fails. */
	UStoryFlowProjectAsset* Sync(FAutomationTestBase& Test, const FBuild& Build)
	{
		if (!Test.TestTrue(TEXT("the fixture build is written"), Build.Write()))
		{
			return nullptr;
		}
		FStoryFlowReconcileReport Report;
		UStoryFlowProjectAsset* Project = UStoryFlowImporter::ImportProject(BuildDir(), ContentRoot, Report);
		Test.TestTrue(TEXT("the sync reconciles"), Report.NotReconciledReason.IsEmpty());
		return Project;
	}

	void CleanUp()
	{
		UGameplayStatics::DeleteGameInSlot(SaveSlot, 0);
		UEditorAssetLibrary::DeleteDirectory(TestRoot);
		IFileManager::Get().DeleteDirectory(*FPaths::ConvertRelativePathToFull(FPackageName::LongPackageNameToFilename(FString(TestRoot) + TEXT("/"))),
			/*RequireExists*/ false, /*Tree*/ true);
		IFileManager::Get().DeleteDirectory(*FixtureDir(), /*RequireExists*/ false, /*Tree*/ true);
	}

	/** Record Component's line tags in Lines and its errors in Errors. */
	void Listen(UStoryFlowComponent* Component, UStoryFlowTagAccumulator* Lines, UStoryFlowTagAccumulator* Errors)
	{
		Component->OnDialogueTagReached.AddDynamic(Lines, &UStoryFlowTagAccumulator::OnTag);
		Component->OnError.AddDynamic(Errors, &UStoryFlowTagAccumulator::OnTag);
	}

	/**
	 * The LogStoryFlow lines logged while it lives, at any verbosity: the test framework passes a warning a test expects
	 * on as Verbose. AddExpectedError is what holds such a line to a warning, and to its count by the end of the test.
	 */
	class FLogLines : public FOutputDevice
	{
	public:
		FLogLines()
		{
			GLog->AddOutputDevice(this);
		}

		virtual ~FLogLines() override
		{
			GLog->RemoveOutputDevice(this);
		}

		/** Called on the thread that logs, so a line is here as soon as it is logged. */
		virtual bool CanBeUsedOnMultipleThreads() const override
		{
			return true;
		}

		virtual void Serialize(const TCHAR* Line, ELogVerbosity::Type Verbosity, const FName& Category) override
		{
			if (Category == TEXT("LogStoryFlow"))
			{
				FScopeLock Lock(&Guard);
				Lines.Add(Line);
			}
		}

		/** The lines holding Text. */
		int32 Count(const FString& Text)
		{
			FScopeLock Lock(&Guard);
			return Lines.FilterByPredicate([&Text](const FString& Line) { return Line.Contains(Text); }).Num();
		}

	private:
		FCriticalSection Guard;
		TArray<FString> Lines;
	};

	/** The Coins a loaded character holds, or -1 when it holds none. */
	int32 CoinsOf(const FStoryFlowCharacterDef* Character)
	{
		const FStoryFlowVariable* Coins = Character ? Character->FindVariable(TEXT("Coins")) : nullptr;
		return Coins ? Coins->Value.GetInt() : -1;
	}

	/** The name a loaded character has, or empty when none is loaded at Key. */
	FString NameAt(const UStoryFlowSubsystem* Subsystem, const FString& Key)
	{
		const FStoryFlowCharacterDef* Character = Subsystem->GetRuntimeCharacters().Find(Key);
		return Character ? Character->Name : FString();
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileAliasesStartFromOldPathTest,
	"StoryFlow.Reconcile.Aliases.StartFromOldPath",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileAliasesStartFromOldPathTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcileAliasTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	FBuild First;
	First.Script(TEXT("scripts/main.json"), MainId, Line(TEXT("main"))).Script(TEXT("scripts/intro.json"), IntroId, Line(TEXT("intro")));
	FBuild Moved;
	Moved.Script(TEXT("scripts/main.json"), MainId, Line(TEXT("main"))).Script(TEXT("act1/intro.json"), IntroId, Line(TEXT("intro"))).At(SecondExport);
	UStoryFlowProjectAsset* Project = Sync(*this, First) ? Sync(*this, Moved) : nullptr;
	if (!TestNotNull(TEXT("both syncs import the project"), Project)
		|| !TestFalse(TEXT("no script is at intro's old path"), Project->Scripts.Contains(TEXT("scripts/intro")))
		|| !TestEqual(TEXT("the sync left an alias from it"), Project->ScriptAliases.FindRef(TEXT("scripts/intro")), FString(TEXT("act1/intro"))))
	{
		return false;
	}

	// Once in each game run: this one, and the next one below
	AddExpectedError(Literally(IntroMoved), EAutomationExpectedErrorFlags::Contains, 2);
	FLogLines Log;
	{
		FScopedWorld World;
		if (!TestTrue(TEXT("the first run starts"), World.Init()))
		{
			return false;
		}
		World.Subsystem->SetProject(Project);
		UStoryFlowTagAccumulator* Lines = NewObject<UStoryFlowTagAccumulator>();
		UStoryFlowTagAccumulator* Errors = NewObject<UStoryFlowTagAccumulator>();
		UStoryFlowTagAccumulator* Started = NewObject<UStoryFlowTagAccumulator>();
		UStoryFlowTagAccumulator* Ended = NewObject<UStoryFlowTagAccumulator>();
		FGCObjectScopeGuard LinesGuard(Lines);
		FGCObjectScopeGuard ErrorsGuard(Errors);
		FGCObjectScopeGuard StartedGuard(Started);
		FGCObjectScopeGuard EndedGuard(Ended);
		Listen(World.Component, Lines, Errors);
		World.Component->OnScriptStarted.AddDynamic(Started, &UStoryFlowTagAccumulator::OnTag);
		World.Component->OnScriptEnded.AddDynamic(Ended, &UStoryFlowTagAccumulator::OnTag);

		// The component still names the old path, as a level saved before the move does
		World.Component->Script = TEXT("scripts/intro");
		World.Component->StartDialogue();
		TestEqual(TEXT("the old path starts the moved script"), FString::Join(Lines->Tags, TEXT(",")), FString(TEXT("intro")));
		TestEqual(TEXT("with a warning naming both paths"), Log.Count(IntroMoved), 1);
		World.Component->StopDialogue();
		// A host pairing the two events by path matches them: both name the script's path now
		TestEqual(TEXT("the start event names the script's path now"), FString::Join(Started->Tags, TEXT(",")), FString(TEXT("act1/intro")));
		TestEqual(TEXT("as the end event does"), FString::Join(Ended->Tags, TEXT(",")), FString(TEXT("act1/intro")));

		// The same old path again, from a second component and with the file name: the run has warned already
		UStoryFlowComponent* Other = NewObject<UStoryFlowComponent>(World.Component->GetOwner());
		Other->RegisterComponent();
		Listen(Other, Lines, Errors);
		Other->StartDialogueWithScript(TEXT("scripts/intro.json"));
		Other->StopDialogue();
		World.Component->StartDialogue();
		World.Component->StopDialogue();
		TestEqual(TEXT("each start runs the moved script"), FString::Join(Lines->Tags, TEXT(",")), FString(TEXT("intro,intro,intro")));
		TestEqual(TEXT("one warning a run, not one a call or a component"), Log.Count(IntroMoved), 1);
		TestEqual(TEXT("no errors"), FString::Join(Errors->Tags, TEXT("|")), FString());
	}
	{
		FScopedWorld World;
		if (!TestTrue(TEXT("the next run starts"), World.Init()))
		{
			return false;
		}
		World.Subsystem->SetProject(Project);
		UStoryFlowTagAccumulator* Lines = NewObject<UStoryFlowTagAccumulator>();
		UStoryFlowTagAccumulator* Errors = NewObject<UStoryFlowTagAccumulator>();
		FGCObjectScopeGuard LinesGuard(Lines);
		FGCObjectScopeGuard ErrorsGuard(Errors);
		Listen(World.Component, Lines, Errors);

		World.Component->Script = TEXT("scripts/intro");
		World.Component->StartDialogue();
		World.Component->StopDialogue();
		TestEqual(TEXT("the next run starts the moved script by its old path"), FString::Join(Lines->Tags, TEXT(",")), FString(TEXT("intro")));
		TestEqual(TEXT("and warns again"), Log.Count(IntroMoved), 2);
		TestEqual(TEXT("no errors in the next run"), FString::Join(Errors->Tags, TEXT("|")), FString());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileAliasesRunScriptTest,
	"StoryFlow.Reconcile.Aliases.RunScriptIntoMovedScript",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileAliasesRunScriptTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcileAliasTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	FBuild First;
	First.Script(TEXT("scripts/main.json"), MainId, Call(TEXT("scripts/intro.json"))).Script(TEXT("scripts/intro.json"), IntroId, Line(TEXT("intro")));
	// intro moves to act1: StoryFlow Editor exports main's Run Script with the new path, while legacy still names the old one
	FBuild Moved;
	Moved.Script(TEXT("scripts/main.json"), MainId, Call(TEXT("act1/intro.json")))
		.Script(TEXT("act1/intro.json"), IntroId, Line(TEXT("intro")))
		.Script(TEXT("scripts/legacy.json"), LegacyId, Call(TEXT("scripts/intro.json")))
		.At(SecondExport);
	UStoryFlowProjectAsset* Project = Sync(*this, First) ? Sync(*this, Moved) : nullptr;
	if (!TestNotNull(TEXT("both syncs import the project"), Project)
		|| !TestEqual(TEXT("the sync left an alias from intro's old path"), Project->ScriptAliases.FindRef(TEXT("scripts/intro")), FString(TEXT("act1/intro"))))
	{
		return false;
	}

	AddExpectedError(Literally(IntroMoved), EAutomationExpectedErrorFlags::Contains, 1);
	FLogLines Log;
	FScopedWorld World;
	if (!TestTrue(TEXT("the run starts"), World.Init()))
	{
		return false;
	}
	World.Subsystem->SetProject(Project);
	UStoryFlowTagAccumulator* Lines = NewObject<UStoryFlowTagAccumulator>();
	UStoryFlowTagAccumulator* Errors = NewObject<UStoryFlowTagAccumulator>();
	UStoryFlowTagAccumulator* Started = NewObject<UStoryFlowTagAccumulator>();
	UStoryFlowTagAccumulator* Ended = NewObject<UStoryFlowTagAccumulator>();
	FGCObjectScopeGuard LinesGuard(Lines);
	FGCObjectScopeGuard ErrorsGuard(Errors);
	FGCObjectScopeGuard StartedGuard(Started);
	FGCObjectScopeGuard EndedGuard(Ended);
	Listen(World.Component, Lines, Errors);
	World.Component->OnScriptStarted.AddDynamic(Started, &UStoryFlowTagAccumulator::OnTag);
	World.Component->OnScriptEnded.AddDynamic(Ended, &UStoryFlowTagAccumulator::OnTag);

	World.Component->StartDialogueWithScript(TEXT("scripts/main"));
	World.Component->StopDialogue();
	TestEqual(TEXT("main's Run Script reaches the moved script"), FString::Join(Lines->Tags, TEXT(",")), FString(TEXT("intro")));
	TestEqual(TEXT("by its new path, with no warning"), Log.Count(IntroMoved), 0);

	World.Component->StartDialogueWithScript(TEXT("scripts/legacy"));
	World.Component->StopDialogue();
	TestEqual(TEXT("a Run Script naming the old path reaches it too"), FString::Join(Lines->Tags, TEXT(",")), FString(TEXT("intro,intro")));
	TestEqual(TEXT("with one warning naming both paths"), Log.Count(IntroMoved), 1);
	TestEqual(TEXT("no errors"), FString::Join(Errors->Tags, TEXT("|")), FString());
	// The script events name the called script by its path now, however the Run Script named it, as the end events do
	TestEqual(TEXT("each start event names the script's path now"), FString::Join(Started->Tags, TEXT(",")), FString(TEXT("scripts/main,act1/intro,scripts/legacy,act1/intro")));
	TestEqual(TEXT("the end events name the moved script by its path now"), FString::Join(Ended->Tags, TEXT(",")), FString(TEXT("act1/intro,act1/intro")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileAliasesCharacterTest,
	"StoryFlow.Reconcile.Aliases.CharacterFromOldKey",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileAliasesCharacterTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcileAliasTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	FBuild First;
	First.Script(TEXT("scripts/main.json"), MainId, Line(TEXT("main"))).Character(HeroId, OldHeroKey, 7);
	FBuild Moved;
	Moved.Script(TEXT("scripts/main.json"), MainId, Line(TEXT("main"))).Character(HeroId, NewHeroKey, 7).At(SecondExport);
	UStoryFlowProjectAsset* Project = Sync(*this, First) ? Sync(*this, Moved) : nullptr;
	UStoryFlowCharacterAsset* Hero = Project ? Project->Characters.FindRef(NewHeroKey) : nullptr;
	if (!TestNotNull(TEXT("the hero is at its new key"), Hero)
		|| !TestEqual(TEXT("the sync left an alias from its old key"), Project->CharacterAliases.FindRef(OldHeroKey), FString(NewHeroKey)))
	{
		return false;
	}

	AddExpectedError(Literally(HeroMoved), EAutomationExpectedErrorFlags::Contains, 1);
	FLogLines Log;
	FScopedWorld World;
	if (!TestTrue(TEXT("the run starts"), World.Init()))
	{
		return false;
	}
	World.Subsystem->SetProject(Project);

	// Spelled as a game names it, with forward slashes: the old key goes through the lookup's own normalizing
	TestEqual(TEXT("the old key reads the moved character"), World.Component->GetCharacterVariable(TEXT("characters/hero.sfc"), TEXT("Coins")).GetInt(), 7);
	TestEqual(TEXT("with a warning naming both keys"), Log.Count(HeroMoved), 1);
	World.Component->SetCharacterVariable(OldHeroKey, TEXT("Coins"), FStoryFlowVariant::FromInt(9));
	TestEqual(TEXT("the old key writes the moved character"), World.Component->GetCharacterVariable(NewHeroKey, TEXT("Coins")).GetInt(), 9);

	// An asset that still names the old key, as a copy of the character kept by an earlier sync does
	UStoryFlowCharacterAsset* Kept = NewObject<UStoryFlowCharacterAsset>();
	FGCObjectScopeGuard KeptGuard(Kept);
	Kept->CharacterPath = OldHeroKey;
	TestEqual(TEXT("an asset naming the old key reads the moved character"), World.Component->GetCharacterIntVariable(Kept, TEXT("Coins")), 9);
	TestTrue(TEXT("the project gives the moved character's asset for the old key"), Project->GetCharacterAsset(OldHeroKey) == Hero);

	// During a dialogue, whose own state the lookup goes through
	World.Component->StartDialogueWithScript(TEXT("scripts/main"));
	TestTrue(TEXT("a dialogue is running"), World.Component->IsDialogueActive());
	TestEqual(TEXT("the old key reads the moved character during a dialogue"), World.Component->GetCharacterVariable(OldHeroKey, TEXT("Coins")).GetInt(), 9);
	World.Component->StopDialogue();
	TestEqual(TEXT("one warning a run"), Log.Count(HeroMoved), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileAliasesSaveTest,
	"StoryFlow.Reconcile.Aliases.SaveWithOldCharacterKey",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileAliasesSaveTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcileAliasTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	FBuild First;
	First.Script(TEXT("scripts/main.json"), MainId, Line(TEXT("main"))).Character(HeroId, OldHeroKey, 7).Character(VillainId, VillainKey, 1);
	UStoryFlowProjectAsset* Project = Sync(*this, First);
	if (!TestNotNull(TEXT("the first sync imports the project"), Project))
	{
		return false;
	}
	{
		// A player saves before the hero moves
		FScopedWorld World;
		if (!TestTrue(TEXT("the first run starts"), World.Init()))
		{
			return false;
		}
		World.Subsystem->SetProject(Project);
		World.Component->SetCharacterVariable(OldHeroKey, TEXT("Coins"), FStoryFlowVariant::FromInt(21));
		World.Component->SetCharacterVariable(VillainKey, TEXT("Coins"), FStoryFlowVariant::FromInt(3));
		if (!TestTrue(TEXT("the save is written"), World.Subsystem->SaveToSlot(SaveSlot)))
		{
			return false;
		}
	}

	FBuild Moved;
	Moved.Script(TEXT("scripts/main.json"), MainId, Line(TEXT("main"))).Character(HeroId, NewHeroKey, 7).Character(VillainId, VillainKey, 1).At(SecondExport);
	Project = Sync(*this, Moved);
	if (!TestNotNull(TEXT("the second sync imports the project"), Project)
		|| !TestEqual(TEXT("the sync left an alias from the hero's old key"), Project->CharacterAliases.FindRef(OldHeroKey), FString(NewHeroKey)))
	{
		return false;
	}

	FLogLines Log;
	FScopedWorld World;
	if (!TestTrue(TEXT("the next run starts"), World.Init()))
	{
		return false;
	}
	World.Subsystem->SetProject(Project);
	if (!TestTrue(TEXT("the save loads"), World.Subsystem->LoadFromSlot(SaveSlot)))
	{
		return false;
	}
	const TMap<FString, FStoryFlowCharacterDef>& Loaded = World.Subsystem->GetRuntimeCharacters();
	TestFalse(TEXT("nothing loads at the hero's old key"), Loaded.Contains(OldHeroKey));
	TestEqual(TEXT("the hero's saved state loads at its new key"), CoinsOf(Loaded.Find(NewHeroKey)), 21);
	TestEqual(TEXT("the villain, which did not move, loads at its own key"), CoinsOf(Loaded.Find(VillainKey)), 3);
	TestEqual(TEXT("the hero's id reads the saved state"), World.Component->GetCharacterVariableById(HeroId, TEXT("Coins")).GetInt(), 21);
	TestEqual(TEXT("the log names both keys"), Log.Count(HeroLoadedMoved), 1);
	TestEqual(TEXT("nothing looked the hero up by its old key, so nothing warns"), Log.Count(TEXT("moved to")), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileAliasesRealItemWinsTest,
	"StoryFlow.Reconcile.Aliases.RealItemWins",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileAliasesRealItemWinsTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcileAliasTestHelpers;
	UGameplayStatics::DeleteGameInSlot(SaveSlot, 0);
	ON_SCOPE_EXIT
	{
		UGameplayStatics::DeleteGameInSlot(SaveSlot, 0);
	};

	// A swap leaves an alias each way while both paths hold real items, and an alias can lead to an item gone since
	UStoryFlowProjectAsset* Project = NewObject<UStoryFlowProjectAsset>();
	FGCObjectScopeGuard ProjectGuard(Project);
	for (const TCHAR* Path : { TEXT("scripts/a"), TEXT("scripts/b") })
	{
		UStoryFlowScriptAsset* Script = NewObject<UStoryFlowScriptAsset>(Project);
		Script->ScriptPath = Path;
		Project->Scripts.Add(Path, Script);
	}
	Project->ScriptAliases.Add(TEXT("scripts/a"), TEXT("scripts/b"));
	Project->ScriptAliases.Add(TEXT("scripts/b"), TEXT("scripts/a"));
	Project->ScriptAliases.Add(TEXT("scripts/gone"), TEXT("scripts/nowhere"));
	for (const TPair<const TCHAR*, const TCHAR*>& Character : { TPair<const TCHAR*, const TCHAR*>(TEXT("chars\\a.sfc"), TEXT("A")), TPair<const TCHAR*, const TCHAR*>(TEXT("chars\\b.sfc"), TEXT("B")) })
	{
		UStoryFlowCharacterAsset* Asset = NewObject<UStoryFlowCharacterAsset>(Project);
		Asset->CharacterPath = Character.Key;
		Asset->Name = Character.Value;
		Project->Characters.Add(Character.Key, Asset);
	}
	Project->CharacterAliases.Add(TEXT("chars\\a.sfc"), TEXT("chars\\b.sfc"));
	Project->CharacterAliases.Add(TEXT("chars\\b.sfc"), TEXT("chars\\a.sfc"));
	Project->CharacterAliases.Add(TEXT("chars\\old.sfc"), TEXT("chars\\a.sfc"));
	Project->CharacterAliases.Add(TEXT("chars\\gone.sfc"), TEXT("chars\\nowhere.sfc"));

	FLogLines Log;
	TestTrue(TEXT("a path a script has finds that script, not the one its alias leads to"), Project->GetScriptByPath(TEXT("scripts/a")) == Project->Scripts.FindRef(TEXT("scripts/a")));
	TestTrue(TEXT("the other way too"), Project->GetScriptByPath(TEXT("scripts/b.json")) == Project->Scripts.FindRef(TEXT("scripts/b")));
	TestNull(TEXT("an alias to a script no longer there finds nothing"), Project->GetScriptByPath(TEXT("scripts/gone")));
	TestTrue(TEXT("a key a character has finds that character"), Project->GetCharacterAsset(TEXT("chars\\a.sfc")) == Project->Characters.FindRef(TEXT("chars\\a.sfc")));
	TestNull(TEXT("an alias to a character no longer there finds nothing"), Project->GetCharacterAsset(TEXT("chars\\gone.sfc")));

	FScopedWorld World;
	if (!TestTrue(TEXT("the run starts"), World.Init()))
	{
		return false;
	}
	World.Subsystem->SetProject(Project);
	TestEqual(TEXT("the component reads a character at its own key"), World.Component->GetCharacterVariable(TEXT("chars/b.sfc"), TEXT("Name")).GetString(), FString(TEXT("B")));

	// A save holding both swapped keys, and an old key whose new key it holds as well
	World.Component->SetCharacterVariable(TEXT("chars\\a.sfc"), TEXT("Name"), FStoryFlowVariant::FromString(TEXT("Saved A")));
	World.Component->SetCharacterVariable(TEXT("chars\\b.sfc"), TEXT("Name"), FStoryFlowVariant::FromString(TEXT("Saved B")));
	FStoryFlowCharacterDef Old;
	Old.Name = TEXT("Saved Old");
	Old.bNameIsLiteral = true;
	World.Subsystem->GetRuntimeCharacters().Add(TEXT("chars\\old.sfc"), Old);
	if (!TestTrue(TEXT("the save is written"), World.Subsystem->SaveToSlot(SaveSlot)))
	{
		return false;
	}
	World.Subsystem->ResetRuntimeCharacters();
	if (!TestTrue(TEXT("the save loads"), World.Subsystem->LoadFromSlot(SaveSlot)))
	{
		return false;
	}
	TestEqual(TEXT("a saved key a character has loads at that key"), NameAt(World.Subsystem, TEXT("chars\\a.sfc")), FString(TEXT("Saved A")));
	TestEqual(TEXT("so does its swap partner's"), NameAt(World.Subsystem, TEXT("chars\\b.sfc")), FString(TEXT("Saved B")));
	TestFalse(TEXT("an old key whose new key the save holds too stays at its own key, where no character is, so it loads nothing"), World.Subsystem->GetRuntimeCharacters().Contains(TEXT("chars\\old.sfc")));

	TestEqual(TEXT("no lookup warns"), Log.Count(TEXT("moved to")), 0);
	TestEqual(TEXT("no saved character moves"), Log.Count(TEXT("Loading the save put character")), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileAliasesRotationThenDeleteTest,
	"StoryFlow.Reconcile.Aliases.RotationThenDelete",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileAliasesRotationThenDeleteTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcileAliasTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	// intro is renamed intro_old and intro_new takes its name in one sync, then the script now at intro is deleted
	FBuild First;
	First.Script(TEXT("scripts/main.json"), MainId, Line(TEXT("main")))
		.Script(TEXT("scripts/intro.json"), IntroId, Line(TEXT("intro"))).Script(TEXT("scripts/intro_new.json"), LegacyId, Line(TEXT("newcomer")));
	FBuild Rotated;
	Rotated.Script(TEXT("scripts/main.json"), MainId, Line(TEXT("main")))
		.Script(TEXT("scripts/intro_old.json"), IntroId, Line(TEXT("intro"))).Script(TEXT("scripts/intro.json"), LegacyId, Line(TEXT("newcomer"))).At(SecondExport);
	FBuild Deleted;
	Deleted.Script(TEXT("scripts/main.json"), MainId, Line(TEXT("main"))).Script(TEXT("scripts/intro_old.json"), IntroId, Line(TEXT("intro"))).At(ThirdExport);
	UStoryFlowProjectAsset* Project = Sync(*this, First) && Sync(*this, Rotated) ? Sync(*this, Deleted) : nullptr;
	if (!TestNotNull(TEXT("every sync imports the project"), Project))
	{
		return false;
	}
	TestFalse(TEXT("no alias is left from intro"), Project->ScriptAliases.Contains(TEXT("scripts/intro")));
	TestNull(TEXT("intro finds nothing, never the older script"), Project->GetScriptByPath(TEXT("scripts/intro")));

	// Starting it says the script is not found and plays nothing
	AddExpectedError(TEXT("Script not found: scripts/intro"), EAutomationExpectedErrorFlags::Contains, 1);
	FLogLines Log;
	FScopedWorld World;
	if (!TestTrue(TEXT("the run starts"), World.Init()))
	{
		return false;
	}
	World.Subsystem->SetProject(Project);
	UStoryFlowTagAccumulator* Lines = NewObject<UStoryFlowTagAccumulator>();
	UStoryFlowTagAccumulator* Errors = NewObject<UStoryFlowTagAccumulator>();
	FGCObjectScopeGuard LinesGuard(Lines);
	FGCObjectScopeGuard ErrorsGuard(Errors);
	Listen(World.Component, Lines, Errors);
	World.Component->StartDialogueWithScript(TEXT("scripts/intro"));
	World.Component->StopDialogue();
	TestEqual(TEXT("nothing plays"), FString::Join(Lines->Tags, TEXT(",")), FString());
	TestEqual(TEXT("and no warning sends anyone to the older script"), Log.Count(TEXT("moved to")), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileAliasesNodesFollowCharacterAliasesTest,
	"StoryFlow.Reconcile.Aliases.NodesFollowCharacterAliases",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileAliasesNodesFollowCharacterAliasesTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcileAliasTestHelpers;
	CleanUp();
	ON_SCOPE_EXIT
	{
		CleanUp();
	};

	// The hero moves. A script still names it by its old key, as a reference StoryFlow Editor did not rewrite does: a Set
	// Character Var node gives it 42 Coins, a line is spoken by it and a Get Character Var node reads its Coins.
	const FString OldKeyJson = FString(OldHeroKey).Replace(TEXT("\\"), TEXT("\\\\"));
	const FString Speaker = FString::Printf(TEXT(R"JSON("nodes":{"0":{"type":"start","id":"0"},"1":{"type":"setCharacterVar","id":"1","characterPath":"%s","variable":"Coins","variableType":"integer","value":42},"2":{"type":"dialogue","id":"2","text":"spoken","character":"%s","tags":["spoken"]},"3":{"type":"getCharacterVar","id":"3","characterPath":"%s","variable":"Coins","variableType":"integer"}},"connections":[{"id":"c1","source":"0","target":"1","sourceHandle":"source-0-","targetHandle":"target-1-0"},{"id":"c2","source":"1","target":"2","sourceHandle":"source-1-1","targetHandle":"target-2-0"}])JSON"),
		*OldKeyJson, *OldKeyJson, *OldKeyJson);
	FBuild First;
	First.Script(TEXT("scripts/main.json"), MainId, Line(TEXT("main"))).Character(HeroId, OldHeroKey, 7);
	FBuild Moved;
	Moved.Script(TEXT("scripts/main.json"), MainId, Line(TEXT("main"))).Script(TEXT("scripts/speaker.json"), IntroId, Speaker)
		.Character(HeroId, NewHeroKey, 7).At(SecondExport);
	UStoryFlowProjectAsset* Project = Sync(*this, First) ? Sync(*this, Moved) : nullptr;
	UStoryFlowCharacterAsset* Hero = Project ? Project->Characters.FindRef(NewHeroKey) : nullptr;
	if (!TestNotNull(TEXT("the hero is at its new key"), Hero)
		|| !TestEqual(TEXT("the sync left an alias from its old key"), Project->CharacterAliases.FindRef(OldHeroKey), FString(NewHeroKey)))
	{
		return false;
	}

	// Once in the run, whichever lookup comes first
	AddExpectedError(Literally(HeroMoved), EAutomationExpectedErrorFlags::Contains, 1);
	FLogLines Log;
	FScopedWorld World;
	if (!TestTrue(TEXT("the run starts"), World.Init()))
	{
		return false;
	}
	World.Subsystem->SetProject(Project);
	World.Component->StartDialogueWithScript(TEXT("scripts/speaker"));
	TestTrue(TEXT("the line is shown"), World.Component->IsDialogueActive() && World.Component->GetCurrentDialogue().Text == TEXT("spoken"));
	TestEqual(TEXT("the node wrote the moved hero by its old key"), World.Component->GetCharacterVariable(NewHeroKey, TEXT("Coins")).GetInt(), 42);
	TestEqual(TEXT("the line's speaker is the hero, under its key now"), World.Component->GetCurrentSpeakerPath(), FString(NewHeroKey));
	TestEqual(TEXT("the line names the hero"), World.Component->GetCurrentDialogue().Character.Name, FString(HeroId));

	// The read arm and the lookup map and array reads go through, on the script's own context
	FStoryFlowExecutionContext Context;
	Context.Project = Project;
	Context.CurrentScript = Project->Scripts.FindRef(TEXT("scripts/speaker"));
	Context.ExternalCharacters = &World.Subsystem->GetRuntimeCharacters();
	Context.CharacterIdToPath = &World.Subsystem->GetCharacterIdToPath();
	FStoryFlowEvaluator Evaluator(&Context);
	TestEqual(TEXT("a Get Character Var node reads the hero by its old key"), Evaluator.EvaluateIntegerFromNode(Context.GetNode(TEXT("3")), TEXT(""), TEXT("")), 42);
	TestNotNull(TEXT("a map or array read finds the hero's variable by its old key"), Context.FindCharacterVariable(OldHeroKey, TEXT("Coins")));
	// A line's text reads a character variable that still holds the hero's old key, as one a save kept may
	FStoryFlowVariable Who;
	Who.Id = TEXT("var_who");
	Who.Name = TEXT("Who");
	Who.Type = EStoryFlowVariableType::Character;
	Who.Value.SetString(OldHeroKey);
	Context.LocalVariables.Add(Who.Id, Who);
	TestEqual(TEXT("a line's text names the hero through a variable holding its old key"), Context.InterpolateVariables(TEXT("{Who.Name}")), FString(HeroId));
	// With no characters loaded there is nothing to find, so an old key stays as it is, as in the Unity plugin
	FStoryFlowExecutionContext Unloaded;
	Unloaded.Project = Project;
	TestEqual(TEXT("no characters loaded: an old key stays as it is"), Unloaded.ResolveCharacterKey(OldHeroKey), FString(OldHeroKey));
	World.Component->StopDialogue();

	// A portrait the hero's own asset holds, found by its old key too
	UTexture2D* Portrait = NewObject<UTexture2D>(GetTransientPackage(), TEXT("StoryFlowAliasTestPortrait"));
	FGCObjectScopeGuard PortraitGuard(Portrait);
	Hero->ResolvedAssets.Add(TEXT("portrait"), TSoftObjectPtr<UObject>(Portrait));
	TestTrue(TEXT("the portrait is found by the hero's old key"), World.Component->GetCharacterPortrait(OldHeroKey, TEXT("portrait")) == Portrait);
	TestEqual(TEXT("one warning a run"), Log.Count(HeroMoved), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStoryFlowReconcileAliasesSaveKeysSharingATargetTest,
	"StoryFlow.Reconcile.Aliases.SaveKeysSharingATarget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FStoryFlowReconcileAliasesSaveKeysSharingATargetTest::RunTest(const FString& Parameters)
{
	using namespace StoryFlowReconcileAliasTestHelpers;
	UGameplayStatics::DeleteGameInSlot(SaveSlot, 0);
	ON_SCOPE_EXIT
	{
		UGameplayStatics::DeleteGameInSlot(SaveSlot, 0);
	};

	// Two old keys lead to one character, as chains A to C and B to C collapse to, and a save holds both and not C
	UStoryFlowProjectAsset* Project = NewObject<UStoryFlowProjectAsset>();
	FGCObjectScopeGuard ProjectGuard(Project);
	UStoryFlowCharacterAsset* Current = NewObject<UStoryFlowCharacterAsset>(Project);
	Current->CharacterPath = TEXT("chars\\c.sfc");
	Current->Name = TEXT("C");
	Project->Characters.Add(TEXT("chars\\c.sfc"), Current);
	Project->CharacterAliases.Add(TEXT("chars\\a.sfc"), TEXT("chars\\c.sfc"));
	Project->CharacterAliases.Add(TEXT("chars\\b.sfc"), TEXT("chars\\c.sfc"));

	FLogLines Log;
	FScopedWorld World;
	if (!TestTrue(TEXT("the run starts"), World.Init()))
	{
		return false;
	}
	World.Subsystem->SetProject(Project);

	// Either order the save holds them in loads the same: each stays at its own key, and neither takes C
	for (const bool bAFirst : { true, false })
	{
		const FString Order = bAFirst ? TEXT("a first") : TEXT("b first");
		FStoryFlowCharacterDef A;
		A.Name = TEXT("Saved A");
		A.bNameIsLiteral = true;
		FStoryFlowCharacterDef B;
		B.Name = TEXT("Saved B");
		B.bNameIsLiteral = true;
		TMap<FString, FStoryFlowCharacterDef>& Characters = World.Subsystem->GetRuntimeCharacters();
		Characters.Empty();
		Characters.Add(bAFirst ? TEXT("chars\\a.sfc") : TEXT("chars\\b.sfc"), bAFirst ? A : B);
		Characters.Add(bAFirst ? TEXT("chars\\b.sfc") : TEXT("chars\\a.sfc"), bAFirst ? B : A);
		if (!TestTrue(Order + TEXT(": the save is written"), World.Subsystem->SaveToSlot(SaveSlot)))
		{
			return false;
		}
		World.Subsystem->ResetRuntimeCharacters();
		if (!TestTrue(Order + TEXT(": the save loads"), World.Subsystem->LoadFromSlot(SaveSlot)))
		{
			return false;
		}
		// Each stays at its own key, where no character is, so neither loads
		TestFalse(Order + TEXT(": a stays at its own key and loads nothing"), World.Subsystem->GetRuntimeCharacters().Contains(TEXT("chars\\a.sfc")));
		TestFalse(Order + TEXT(": b stays at its own key and loads nothing"), World.Subsystem->GetRuntimeCharacters().Contains(TEXT("chars\\b.sfc")));
		TestEqual(Order + TEXT(": neither takes the character both lead to"), NameAt(World.Subsystem, TEXT("chars\\c.sfc")), FString(TEXT("C")));
	}
	TestEqual(TEXT("no saved character moves"), Log.Count(TEXT("put character")), 0);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
