// M9 tests: user settings (accessibility, quality, display and gravity mode, key remapping), the
// ship's design-board speed cap, and the settings applied in a running game session.

#include "Tests/RueTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Core/RueUserSettings.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Exploration/RueExplorerPawn.h"
#include "Exploration/RueFlightModel.h"
#include "Exploration/RuePlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/Paths.h"
#include "Rendering/RueGalaxyView.h"
#include "Simulation/RueSimulationSubsystem.h"
#include "Tests/AutomationCommon.h"

using Rue::Tests::ValueMessage;

BEGIN_DEFINE_SPEC(FRuePolishSpec, "RUE.Polish", RUE_UNIT_TEST_FLAGS)
END_DEFINE_SPEC(FRuePolishSpec)

void FRuePolishSpec::Define()
{
	Describe(TEXT("UserSettings"), [this]()
	{
		It(TEXT("round-trips every field through JSON"), [this]()
		{
			FRueUserSettings Settings;
			Settings.UiScale = 1.5f;
			Settings.bHighContrast = true;
			Settings.LookSensitivity = 0.5f;
			Settings.bInvertLookY = true;
			Settings.MovementSpeed = 2.0f;
			Settings.Quality = ERueQualityLevel::Low;
			Settings.DisplayMode = ERueDisplayMode::Borderless;
			Settings.bNBodyGravity = true;
			Settings.KeyBindings.Add(TEXT("Pause"), EKeys::P);
			Settings.KeyBindings.Add(TEXT("GalaxyMap"), EKeys::K);
			FRueUserSettings Back;
			TArray<FString> Warnings;
			TestTrue(TEXT("parses"), FRueUserSettings::ParseJson(Settings.ToJson(), Back, Warnings));
			TestEqual(TEXT("no warnings"), Warnings.Num(), 0);
			TestTrue(TEXT("identical after the round trip"), Back == Settings);
			TestTrue(TEXT("defaults are accessible-by-default values"), FRueUserSettings().UiScale == 1.0f && !FRueUserSettings().bHighContrast
				&& FRueUserSettings().Quality == ERueQualityLevel::High && !FRueUserSettings().bNBodyGravity);
		});

		It(TEXT("reports bad values and keeps the defaults instead of clamping them"), [this]()
		{
			const FString Text = TEXT("{\"schema\":\"rue.user-settings\",\"schemaVersion\":1,\"uiScale\":5,\"lookSensitivity\":\"fast\",\"movementSpeed\":0.5,")
				TEXT("\"quality\":\"ultra\",\"displayMode\":\"borderless\",\"highContrast\":1,\"colour\":\"red\",")
				TEXT("\"keyBindings\":{\"Pause\":\"Gamepad_FaceButton_Bottom\",\"Fly\":\"F\",\"Bookmark\":\"NotAKey\",\"Map\":\"M\"}}");
			FRueUserSettings Settings;
			TArray<FString> Warnings;
			TestTrue(TEXT("parses"), FRueUserSettings::ParseJson(Text, Settings, Warnings));
			auto Warned = [&Warnings](const TCHAR* Part) { return Warnings.ContainsByPredicate([Part](const FString& W) { return W.Contains(Part); }); };
			TestEqual(TEXT("uiScale 5 rejected (default kept)"), Settings.UiScale, 1.0f);
			TestTrue(TEXT("uiScale warned"), Warned(TEXT("uiScale")));
			TestTrue(TEXT("non-number sensitivity warned"), Warned(TEXT("lookSensitivity")));
			TestEqual(TEXT("valid movement speed kept"), Settings.MovementSpeed, 0.5f);
			TestTrue(TEXT("unknown quality warned"), Warned(TEXT("quality")) && Settings.Quality == ERueQualityLevel::High);
			TestEqual(TEXT("display mode read"), static_cast<int32>(Settings.DisplayMode), static_cast<int32>(ERueDisplayMode::Borderless));
			TestTrue(TEXT("non-boolean contrast warned"), Warned(TEXT("highContrast")) && !Settings.bHighContrast);
			TestTrue(TEXT("unknown key warned"), Warned(TEXT("colour")));
			TestTrue(TEXT("gamepad key refused for remapping"), Warned(TEXT("Gamepad_FaceButton_Bottom")) && !Settings.KeyBindings.Contains(TEXT("Pause")));
			TestTrue(TEXT("unknown action refused"), Warned(TEXT("'Fly'")));
			TestTrue(TEXT("invalid key refused"), Warned(TEXT("NotAKey")));
			TestTrue(TEXT("valid remap kept"), Settings.KeyBindings.FindRef(TEXT("Map")) == EKeys::M);
			FRueUserSettings Garbage;
			TArray<FString> GarbageWarnings;
			TestFalse(TEXT("not a settings file"), FRueUserSettings::ParseJson(TEXT("{\"schema\":\"other\"}"), Garbage, GarbageWarnings));
			TestTrue(TEXT("defaults after garbage"), Garbage == FRueUserSettings());
		});

		It(TEXT("caps assisted flight at the design boards' 0.35 c"), [this]()
		{
			const FRueFlightTuning Tuning;
			FRueShipInput Input;
			Input.SpeedMultiplier = 100.0;
			Input.bBoost = true;
			const double Speed = Rue::Flight::CruiseSpeedMPerS(1.0e20, Input, Tuning);
			TestTrue(ValueMessage(TEXT("cap (c)"), Speed / 299792458.0, 0.35), FMath::IsNearlyEqual(Speed / 299792458.0, 0.35, 1.0e-12));
			TestTrue(TEXT("landing clearance matches the v002 pads (4.14 m)"), Tuning.ClearanceM >= 4.14 && Tuning.ClearanceM < 4.3);
		});
	});
}

namespace
{
	UWorld* GameWorld()
	{
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if (Context.WorldType == EWorldType::Game && Context.World())
			{
				return Context.World();
			}
		}
		return nullptr;
	}

	struct FPolishState
	{
		double WaitedS = 0.0;
		int32 HighStars = 0;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuePolishScenarioTest, "RUE.Runtime.PolishScenario", EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FRuePolishScenarioTest::RunTest(const FString& Parameters)
{
	UWorld* World = GameWorld();
	ARuePlayerController* Controller = World ? Cast<ARuePlayerController>(World->GetFirstPlayerController()) : nullptr;
	URueUserSettingsSubsystem* Settings = World ? World->GetGameInstance()->GetSubsystem<URueUserSettingsSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("controller"), Controller) || !TestNotNull(TEXT("user settings"), Settings))
	{
		return false;
	}
	// Work on a scratch settings file, never the user's.
	const FString TestFile = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("rue_user_settings_test.json"));
	IFileManager::Get().Delete(*TestFile, false, true, true);
	Settings->SetFilePathForTesting(TestFile);
	Controller->ApplyUserSettings(true);
	FAutomationTestBase* Test = this;
	const TSharedRef<FPolishState> State = MakeShared<FPolishState>();

	// 1) High quality (default): wait until the galaxy bands are built, count the star sprites.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State, Controller]()
	{
		ARueGalaxyView* Galaxy = Controller->GetGalaxyView();
		State->WaitedS += Controller->GetWorld()->GetDeltaSeconds();
		if (Galaxy && !Galaxy->IsSettled() && State->WaitedS < 60.0)
		{
			return false;
		}
		State->HighStars = Galaxy ? Galaxy->GetStats().StarInstances : 0;
		Test->AddInfo(FString::Printf(TEXT("High quality: %d star sprites"), State->HighStars));
		return true;
	}));
	// 2) Change every setting through the subsystem, as the settings panel does.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, Controller]()
	{
		URueUserSettingsSubsystem* Settings = Controller->GetGameInstance()->GetSubsystem<URueUserSettingsSubsystem>();
		FRueUserSettings Changed = Settings->Get();
		Changed.UiScale = 1.5f;
		Changed.bHighContrast = true;
		Changed.LookSensitivity = 2.0f;
		Changed.MovementSpeed = 3.0f;
		Changed.Quality = ERueQualityLevel::Low;
		Settings->Set(Changed);
		Controller->ApplyUserSettings();
		ARueExplorerPawn* Pawn = Controller->GetExplorerPawn();
		Test->TestTrue(TEXT("look sensitivity applied"), Pawn && FMath::IsNearlyEqual(Pawn->LookSensitivity, ARuePlayerController::BaseLookSensitivity * 2.0f));
		Test->TestTrue(TEXT("movement speed applied"), Pawn && FMath::IsNearlyEqual(Pawn->MoveSpeedMultiplier, 3.0f));
		Test->TestEqual(TEXT("galaxy quality Low"), static_cast<int32>(Controller->GetGalaxyView()->GetQualityLevel()), static_cast<int32>(ERueQualityLevel::Low));
		IConsoleVariable* ScreenPercentage = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage"));
		Test->TestTrue(TEXT("render resolution 70% at Low"), ScreenPercentage && FMath::IsNearlyEqual(ScreenPercentage->GetFloat(), 70.0f));
		Test->TestTrue(TEXT("settings saved to the file"), IFileManager::Get().FileExists(*Settings->GetFilePath()));
		Controller->ToggleSettingsPanel();
		Test->TestTrue(TEXT("settings panel opens"), Controller->IsSettingsPanelVisible());
		Controller->ToggleSettingsPanel();
		return true;
	}));
	// 3) Low quality: the bands rebuild with fewer stars.
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.5));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State, Controller]()
	{
		ARueGalaxyView* Galaxy = Controller->GetGalaxyView();
		State->WaitedS += Controller->GetWorld()->GetDeltaSeconds();
		if (Galaxy && !Galaxy->IsSettled() && State->WaitedS < 120.0)
		{
			return false;
		}
		const int32 LowStars = Galaxy ? Galaxy->GetStats().StarInstances : 0;
		Test->AddInfo(FString::Printf(TEXT("Low quality: %d star sprites (High: %d)"), LowStars, State->HighStars));
		Test->TestTrue(TEXT("Low draws far fewer star sprites"), LowStars > 8785 && LowStars < State->HighStars * 0.6);
		// 4) A reload from the file gives the same settings (persistence); then restore the user's file.
		URueUserSettingsSubsystem* Settings = Controller->GetGameInstance()->GetSubsystem<URueUserSettingsSubsystem>();
		const FRueUserSettings Saved = Settings->Get();
		Settings->SetFilePathForTesting(Settings->GetFilePath());
		Test->TestTrue(TEXT("settings persist across a reload"), Settings->Get() == Saved);
		IFileManager::Get().Delete(*Settings->GetFilePath(), false, true, true);
		Settings->SetFilePathForTesting(FString());
		Controller->ApplyUserSettings(true);
		return true;
	}));
	return true;
}

#endif
