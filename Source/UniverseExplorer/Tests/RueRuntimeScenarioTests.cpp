// Runtime scenario test: runs only in a game session (ClientContext), e.g.
//   UnrealEditor-Cmd.exe UniverseExplorer.uproject -game -nullrhi -ExecCmds="Automation RunTests StartsWith:RUE.Runtime"
// See Tools/test.ps1 -Runtime (headless) and -Runtime -Rendered (screenshot). The unit test at the end checks the
// runtime scenarios' scratch user settings (Tests/RueAuditScenarioHelpers.h) without a game session.

#include "Tests/RueTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Core/RueClockSubsystem.h"
#include "Core/RueGameMode.h"
#include "Core/RueSelectionSubsystem.h"
#include "Core/RueUniverseSubsystem.h"
#include "Core/RueUserSettings.h"
#include "Developer/RueDebugOverlay.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Exploration/RueExplorerPawn.h"
#include "Exploration/RuePlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Rendering/RueSystemView.h"
#include "Simulation/RueSimulationSubsystem.h"
#include "Tests/AutomationCommon.h"
#include "Tests/RueAuditScenarioHelpers.h"
#include "UI/RueHUD.h"
#include "UObject/Package.h"
#include "UnrealClient.h"

namespace
{
	constexpr double ScenarioRate = 86400.0; // one day per second

	struct FRueScenarioState
	{
		double WallStartSeconds = 0.0;
		double SimStartSeconds = 0.0;
		double EarthLongitudeStartRad = 0.0;
		double PausedAtSeconds = 0.0;
	};

	UWorld* FindGameWorld()
	{
		if (!GEngine)
		{
			return nullptr;
		}
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if (Context.WorldType == EWorldType::Game && Context.World())
			{
				return Context.World();
			}
		}
		return nullptr;
	}

	FRueObjectId Oid(const TCHAR* Text)
	{
		FRueObjectId Id;
		FRueObjectId::TryParse(Text, Id);
		return Id;
	}

	double EarthLongitude(UWorld* World)
	{
		const FRueBodyState* Earth = World->GetSubsystem<URueSimulationSubsystem>()->FindState(Oid(TEXT("earth")));
		return Earth ? FMath::Atan2(Earth->PositionM.Y, Earth->PositionM.X) : 0.0;
	}
}

DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FRueVerifyTimeFlow, FAutomationTestBase*, Test, TSharedRef<FRueScenarioState>, State);
bool FRueVerifyTimeFlow::Update()
{
	UWorld* World = FindGameWorld();
	URueClockSubsystem* Clock = World ? World->GetSubsystem<URueClockSubsystem>() : nullptr;
	if (!Test->TestNotNull(TEXT("clock still available"), Clock))
	{
		return true;
	}
	const double WallElapsed = FPlatformTime::Seconds() - State->WallStartSeconds;
	const double SimElapsed = Clock->GetClock().GetSecondsSinceJ2000() - State->SimStartSeconds;
	const double Expected = ScenarioRate * WallElapsed;
	const FString Measurement = FString::Printf(TEXT("sim advanced %.0f s over %.3f s wall at %.0fx (expected about %.0f s)"),
		SimElapsed, WallElapsed, ScenarioRate, Expected);
	Test->AddInfo(Measurement);
	UE_LOG(LogTemp, Display, TEXT("RUE runtime scenario: %s"), *Measurement);
	Test->TestTrue(Measurement, SimElapsed > 0.5 * Expected && SimElapsed < Expected + 0.5 * ScenarioRate);

	// Earth must have moved along its orbit by about 360 deg / 365.26 d per simulated day.
	const double LongitudeDelta = FMath::UnwindRadians(EarthLongitude(World) - State->EarthLongitudeStartRad);
	const double ExpectedDelta = SimElapsed / (365.256 * 86400.0) * UE_DOUBLE_TWO_PI;
	const FString Motion = FString::Printf(TEXT("Earth longitude advanced %.4f rad (expected %.4f rad, prograde)"), LongitudeDelta, ExpectedDelta);
	Test->AddInfo(Motion);
	Test->TestTrue(Motion, LongitudeDelta > 0.0 && FMath::Abs(LongitudeDelta - ExpectedDelta) < 0.25 * ExpectedDelta + 1.0e-4);

	Clock->ApplyControl(TEXT("Pause"), [](FRueSimulationClock& C) { C.Pause(); return ERueClockResult::Ok; });
	State->PausedAtSeconds = Clock->GetClock().GetSecondsSinceJ2000();
	return true;
}

DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FRueVerifyPausedAndRestore, FAutomationTestBase*, Test, TSharedRef<FRueScenarioState>, State);
bool FRueVerifyPausedAndRestore::Update()
{
	UWorld* World = FindGameWorld();
	URueClockSubsystem* Clock = World ? World->GetSubsystem<URueClockSubsystem>() : nullptr;
	if (!Test->TestNotNull(TEXT("clock still available"), Clock))
	{
		return true;
	}
	Test->TestTrue(TEXT("time did not move while paused"), Clock->GetClock().GetSecondsSinceJ2000() == State->PausedAtSeconds);
	Clock->ApplyControl(TEXT("Restore"), [](FRueSimulationClock& C) { C.Resume(); return C.SetRate(1.0); });
	return true;
}

DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FRueVerifyFocusArrived, FAutomationTestBase*, Test, FRueObjectId, Target);
bool FRueVerifyFocusArrived::Update()
{
	UWorld* World = FindGameWorld();
	ARuePlayerController* Controller = World ? Cast<ARuePlayerController>(World->GetFirstPlayerController()) : nullptr;
	ARueExplorerPawn* Pawn = Controller ? Controller->GetExplorerPawn() : nullptr;
	if (!Pawn)
	{
		Test->AddError(TEXT("explorer pawn missing"));
		return true;
	}
	if (Pawn->IsTransitioning())
	{
		return false; // keep waiting
	}
	Test->TestEqual(TEXT("camera focused on the target"), Pawn->GetFocusId().ToString(), Target.ToString());
	const double Altitude = Pawn->GetAltitudeAboveFocusM();
	Test->TestTrue(FString::Printf(TEXT("camera outside the body, altitude %.0f km"), Altitude / 1000.0), Altitude > 0.0);
	return true;
}

/** Optional visual evidence: with -RueScreenshot=<path> (rendered runs only), captures the viewport including the UI. */
DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FRueRequestScreenshot, FString, Path);
bool FRueRequestScreenshot::Update()
{
	FScreenshotRequest::RequestScreenshot(Path, /*bInShowUI*/ true, /*bAddFilenameSuffix*/ false);
	UE_LOG(LogTemp, Display, TEXT("RUE runtime scenario: requested screenshot %s"), *Path);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRueRuntimeScenarioTest, "RUE.Runtime.SolarSystemScenario",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FRueRuntimeScenarioTest::RunTest(const FString& Parameters)
{
	UWorld* World = FindGameWorld();
	if (!TestNotNull(TEXT("game world"), World))
	{
		return false;
	}

	// Game framework wiring.
	const AGameModeBase* GameMode = World->GetAuthGameMode();
	TestTrue(TEXT("game mode is ARueGameMode"), GameMode && GameMode->IsA<ARueGameMode>());
	TestTrue(TEXT("HUD class is ARueHUD"), GameMode && GameMode->HUDClass == ARueHUD::StaticClass());
	ARuePlayerController* Controller = Cast<ARuePlayerController>(World->GetFirstPlayerController());
	if (!TestNotNull(TEXT("RUE player controller"), Controller) || !TestNotNull(TEXT("explorer pawn"), Controller->GetExplorerPawn()))
	{
		return false;
	}
	if (!TestTrue(TEXT("scratch user settings (defaults), not the user's file"), Rue::Tests::BeginRuntimeScenario(TEXT("solarsystem"))))
	{
		return false;
	}

	// Catalog and representation.
	const URueUniverseSubsystem* Universe = World->GetGameInstance()->GetSubsystem<URueUniverseSubsystem>();
	TestEqual(TEXT("solar-system catalog objects (10 bodies + the fictional station, M8)"), Universe->GetCatalog().NumObjects(), 11);
	TestEqual(TEXT("no catalog errors"), Universe->GetNumErrors(), 0);
	const ARueSystemView* View = Controller->GetSystemView();
	if (TestNotNull(TEXT("system view"), View))
	{
		TestEqual(TEXT("one visual per body"), View->GetNumBodyVisuals(), 11);
		TestEqual(TEXT("placements computed"), View->GetPlacements().Num(), 11);
	}

	// Search resolves names and IDs; selection rejects unknown objects.
	const TArray<FRueSearchResult> Results = Rue::Search::Run(Universe->GetCatalog(), TEXT("mar"), 5);
	TestTrue(TEXT("search 'mar' finds Mars first"), !Results.IsEmpty() && Results[0].Id.ToString() == TEXT("mars"));
	IConsoleManager::Get().ProcessUserConsoleInput(TEXT("rue.Select Mars"), *GLog, World);
	TestEqual(TEXT("console selected Mars by name"), Controller->GetSelectedId().ToString(), FString(TEXT("mars")));
	AddExpectedMessage(TEXT("object 'pluto' is not in the catalog"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	TestFalse(TEXT("object not in catalog is rejected"), Controller->SelectObject(Oid(TEXT("pluto"))));
	TestEqual(TEXT("selection unchanged after rejection"), Controller->GetSelectedId().ToString(), FString(TEXT("mars")));
	const FString Overlay = FString::Join(Rue::Debug::BuildOverlayLines(Rue::Debug::CaptureSnapshot(World)), TEXT("\n"));
	TestTrue(TEXT("developer overlay shows selection"), Overlay.Contains(TEXT("Selected: mars (Mars)")));

	// Focus on Saturn: the camera flies there and stops outside the planet.
	Controller->SelectObject(Oid(TEXT("saturn")));
	Controller->FocusSelected();
	ADD_LATENT_AUTOMATION_COMMAND(FRueVerifyFocusArrived(this, Oid(TEXT("saturn"))));

	// Time control through the console; observe flow and Earth's orbital motion over real frames.
	URueClockSubsystem* Clock = World->GetSubsystem<URueClockSubsystem>();
	IConsoleManager::Get().ProcessUserConsoleInput(TEXT("rue.Time.Rate 86400"), *GLog, World);
	TestTrue(TEXT("console set rate"), Clock->GetClock().GetRate() == ScenarioRate);
	Clock->ApplyControl(TEXT("Resume"), [](FRueSimulationClock& C) { C.Resume(); return ERueClockResult::Ok; });

	const TSharedRef<FRueScenarioState> State = MakeShared<FRueScenarioState>();
	State->WallStartSeconds = FPlatformTime::Seconds();
	State->SimStartSeconds = Clock->GetClock().GetSecondsSinceJ2000();
	State->EarthLongitudeStartRad = EarthLongitude(World);

	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(2.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FRueVerifyTimeFlow(this, State));
	FString ScreenshotPath;
	if (FParse::Value(FCommandLine::Get(), TEXT("RueScreenshot="), ScreenshotPath) && !ScreenshotPath.IsEmpty())
	{
		ADD_LATENT_AUTOMATION_COMMAND(FRueRequestScreenshot(ScreenshotPath));
		ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(3.0f));
	}
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(0.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FRueVerifyPausedAndRestore(this, State));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([]() { Rue::Tests::EndRuntimeScenario(TEXT("solarsystem")); return true; }));
	return true;
}

// Audit F20/F47: a runtime scenario's settings go to a fresh scratch file; the user's file is neither changed nor used.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRueAuditScratchUserSettingsTest, "RUE.Audit.Settings.ScratchUserSettings", RUE_UNIT_TEST_FLAGS)

bool FRueAuditScratchUserSettingsTest::RunTest(const FString& Parameters)
{
	// Stand-ins for the user's file (values a user may well choose) and for a scratch file left by an interrupted run.
	const FString Folder = FPaths::Combine(FPaths::AutomationTransientDir(), TEXT("RueAuditSettings"));
	const FString UserFile = FPaths::Combine(Folder, TEXT("rue_user_settings.json"));
	const FString ScratchFile = FPaths::Combine(Folder, TEXT("rue_user_settings_scenario.json"));
	IFileManager::Get().DeleteDirectory(*Folder, false, true);
	FRueUserSettings User;
	User.Quality = ERueQualityLevel::Low;
	User.bNBodyGravity = true;
	User.UiScale = 1.5f;
	User.bHighContrast = true;
	User.MovementSpeed = 0.25f;
	User.DisplayMode = ERueDisplayMode::Borderless;
	User.KeyBindings.Add(TEXT("Pause"), EKeys::P);
	FRueUserSettings Stale;
	Stale.Quality = ERueQualityLevel::Medium;
	Stale.UiScale = 2.0f;
	const bool bWritten = FFileHelper::SaveStringToFile(User.ToJson(), *UserFile, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)
		&& FFileHelper::SaveStringToFile(Stale.ToJson(), *ScratchFile, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	FString UserTextBefore;
	if (!TestTrue(TEXT("fixture files written"), bWritten && FFileHelper::LoadFileToString(UserTextBefore, *UserFile)))
	{
		IFileManager::Get().DeleteDirectory(*Folder, false, true);
		return false;
	}

	// The game's settings subsystem on the user's file, as when the game starts (its class lives within a game instance).
	URueUserSettingsSubsystem* Settings = NewObject<URueUserSettingsSubsystem>(NewObject<UGameInstance>(GetTransientPackage()));
	Settings->SetFilePathForTesting(UserFile);
	TestTrue(TEXT("the session starts with the user's values"), Settings->Get() == User);

	// What a runtime scenario does first: every default, in the scratch file, except the session's display mode.
	TestTrue(TEXT("the switch reports the scratch file and its defaults in use"), Rue::Tests::SwitchToScratchUserSettings(*Settings, ScratchFile));
	FRueUserSettings Expected;
	Expected.DisplayMode = ERueDisplayMode::Borderless;
	TestEqual(TEXT("the scenario works on the scratch file"), Settings->GetFilePath(), ScratchFile);
	TestTrue(TEXT("every value at its default (the stale scratch file is discarded), the display mode kept"), Settings->Get() == Expected);

	// Changes the scenario makes (the gravity toggle, the gallery's quality presets) are saved to the scratch file only.
	FRueUserSettings Changed = Settings->Get();
	Changed.bNBodyGravity = true;
	Changed.Quality = ERueQualityLevel::Medium;
	Settings->Set(Changed);
	FString ScratchText;
	FRueUserSettings Saved;
	TArray<FString> Warnings;
	TestTrue(TEXT("the change is saved to the scratch file"), FFileHelper::LoadFileToString(ScratchText, *ScratchFile)
		&& FRueUserSettings::ParseJson(ScratchText, Saved, Warnings) && Saved == Changed);
	FString UserTextAfter;
	TestTrue(TEXT("the user's file is unchanged"), FFileHelper::LoadFileToString(UserTextAfter, *UserFile) && UserTextAfter == UserTextBefore);

	// A stale scratch file that could not be deleted (held open elsewhere) is read by the switch: the defaults replace its
	// values all the same, in the game and in the file.
	Settings->SetFilePathForTesting(ScratchFile);
	TestTrue(TEXT("fixture: the stale scratch file's values are loaded"), Settings->Get() == Changed);
	TestTrue(TEXT("the defaults replace a stale scratch file's values, the display mode kept"),
		Rue::Tests::ResetToScratchDefaults(*Settings, ERueDisplayMode::Borderless) && Settings->Get() == Expected);
	FString ResetText;
	FRueUserSettings ResetSaved;
	TestTrue(TEXT("the stale scratch file now holds the defaults"), FFileHelper::LoadFileToString(ResetText, *ScratchFile)
		&& FRueUserSettings::ParseJson(ResetText, ResetSaved, Warnings) && ResetSaved == Expected);

	// A session on the default window mode starts its scratch file without writing anything.
	Settings->SetFilePathForTesting(UserFile);
	FRueUserSettings Windowed = User;
	Windowed.DisplayMode = ERueDisplayMode::Windowed;
	Settings->Set(Windowed);
	FString WindowedUserText;
	FFileHelper::LoadFileToString(WindowedUserText, *UserFile);
	TestTrue(TEXT("the windowed session's switch reports the scratch file and its defaults in use"), Rue::Tests::SwitchToScratchUserSettings(*Settings, ScratchFile));
	TestTrue(TEXT("defaults everywhere for a windowed session"), Settings->Get() == FRueUserSettings());
	TestFalse(TEXT("no scratch file until the scenario changes a setting"), FPaths::FileExists(ScratchFile));
	FString UserTextLast;
	TestTrue(TEXT("the user's file is still as the session left it"), FFileHelper::LoadFileToString(UserTextLast, *UserFile) && UserTextLast == WindowedUserText);

	IFileManager::Get().DeleteDirectory(*Folder, false, true);
	return true;
}

#endif
