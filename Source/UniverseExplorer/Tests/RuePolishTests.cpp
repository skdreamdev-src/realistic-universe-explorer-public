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
#include "Tests/RueAuditScenarioHelpers.h"
#include "Framework/Application/SlateApplication.h"
#include "UI/SRueMainOverlay.h"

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
			Settings.bEnhancedVisibility = false;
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
				TEXT("\"keyBindings\":{\"Pause\":\"Gamepad_FaceButton_Bottom\",\"Fly\":\"F\",\"Bookmark\":\"NotAKey\",\"Map\":\"K\"}}");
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
			TestTrue(TEXT("valid remap kept"), Settings.KeyBindings.FindRef(TEXT("Map")) == EKeys::K);
			FRueUserSettings Garbage;
			TArray<FString> GarbageWarnings;
			TestFalse(TEXT("not a settings file"), FRueUserSettings::ParseJson(TEXT("{\"schema\":\"other\"}"), Garbage, GarbageWarnings));
			TestTrue(TEXT("defaults after garbage"), Garbage == FRueUserSettings());
		});

		It(TEXT("validates in-app key rebinding (M10)"), [this]()
		{
			FRueUserSettings Settings;
			for (const FName& Action : FRueUserSettings::RemappableActions())
			{
				TestTrue(FString::Printf(TEXT("%s has a keyboard default"), *Action.ToString()), FRueUserSettings::DefaultKey(Action).IsValid());
				TestEqual(FString::Printf(TEXT("%s owns its default key"), *Action.ToString()), Settings.ActionForKey(Settings.KeyFor(Action)), Action);
			}
			TestTrue(TEXT("free key accepted"), Settings.Rebind(TEXT("Pause"), EKeys::P).IsEmpty() && Settings.KeyFor(TEXT("Pause")) == EKeys::P);
			TestTrue(TEXT("the old key is free again"), Settings.ActionForKey(EKeys::SpaceBar).IsNone());
			TestTrue(TEXT("key of another action refused, naming it"), Settings.Rebind(TEXT("Land"), EKeys::P).Contains(TEXT("Pause / play")) && Settings.KeyFor(TEXT("Land")) == EKeys::J);
			TestEqual(TEXT("readable action names"), FRueUserSettings::ActionLabel(TEXT("ToggleShip")), FString(TEXT("Ship")));
			TestFalse(TEXT("movement key refused"), Settings.Rebind(TEXT("Land"), EKeys::W).IsEmpty());
			TestFalse(TEXT("mouse button refused"), Settings.Rebind(TEXT("Land"), EKeys::LeftMouseButton).IsEmpty());
			TestFalse(TEXT("gamepad key refused"), Settings.Rebind(TEXT("Land"), EKeys::Gamepad_FaceButton_Top).IsEmpty());
			TestFalse(TEXT("unknown action refused"), Settings.Rebind(TEXT("Fly"), EKeys::K).IsEmpty());
			TestTrue(TEXT("rebinding to the default removes the entry"), Settings.Rebind(TEXT("Pause"), EKeys::SpaceBar).IsEmpty() && Settings.KeyBindings.IsEmpty());
			Settings.Rebind(TEXT("Map"), EKeys::K);
			Settings.ResetKeyBindings();
			TestTrue(TEXT("reset restores every default"), Settings == FRueUserSettings());

			// A file that gives two actions one key keeps both defaults and says so.
			const FString Text = TEXT("{\"schema\":\"rue.user-settings\",\"schemaVersion\":1,\"keyBindings\":{\"Pause\":\"K\",\"Map\":\"K\",\"Land\":\"W\",\"Bookmark\":\"B\"}}");
			FRueUserSettings Parsed;
			TArray<FString> Warnings;
			TestTrue(TEXT("parses"), FRueUserSettings::ParseJson(Text, Parsed, Warnings));
			TestTrue(TEXT("shared key warned"), Warnings.ContainsByPredicate([](const FString& W) { return W.Contains(TEXT("both use K")); }));
			TestTrue(TEXT("reserved key warned"), Warnings.ContainsByPredicate([](const FString& W) { return W.Contains(TEXT("reserved")); }));
			TestTrue(TEXT("conflicting and reserved entries dropped; the default-valued one is not stored"), Parsed.KeyBindings.IsEmpty());
		});

		It(TEXT("caps assisted flight at the design boards' 0.35 c"), [this]()
		{
			const FRueFlightTuning Tuning;
			FRueShipInput Input;
			Input.SpeedMultiplier = 100.0;
			Input.bBoost = true;
			const double Speed = Rue::Flight::CruiseSpeedMPerS(1.0e20, Input, Tuning);
			TestTrue(ValueMessage(TEXT("cap (c)"), Speed / 299792458.0, 0.35), FMath::IsNearlyEqual(Speed / 299792458.0, 0.35, 1.0e-12));
			TestTrue(TEXT("landing clearance matches the v003 pads (3.36 m)"), Tuning.ClearanceM >= 3.36 && Tuning.ClearanceM < 3.45);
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
	// Work on a scratch settings file with every value at its default (Saved/rue_user_settings_test.json), never the user's.
	if (!TestTrue(TEXT("scratch user settings (defaults), not the user's file"), Rue::Tests::BeginRuntimeScenario(TEXT("test"))))
	{
		return false;
	}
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
		Changed.bEnhancedVisibility = false;
		Settings->Set(Changed);
		Controller->ApplyUserSettings();
		ARueExplorerPawn* Pawn = Controller->GetExplorerPawn();
		Test->TestTrue(TEXT("look sensitivity applied"), Pawn && FMath::IsNearlyEqual(Pawn->LookSensitivity, ARuePlayerController::BaseLookSensitivity * 2.0f));
		Test->TestTrue(TEXT("movement speed applied"), Pawn && FMath::IsNearlyEqual(Pawn->MoveSpeedMultiplier, 3.0f));
		Test->TestFalse(TEXT("realistic brightness applied to the galaxy view"), Controller->GetGalaxyView()->IsEnhancedVisibility());
		Test->TestEqual(TEXT("galaxy quality Low"), static_cast<int32>(Controller->GetGalaxyView()->GetQualityLevel()), static_cast<int32>(ERueQualityLevel::Low));
		Test->TestTrue(TEXT("settings saved to the file"), IFileManager::Get().FileExists(*Settings->GetFilePath()));
		Controller->ToggleSettingsPanel();
		Test->TestTrue(TEXT("settings panel opens"), Controller->IsSettingsPanelVisible());

		// M10 in-app rebinding: every default key is mapped; a rebind applies at once.
		for (const FName& Action : FRueUserSettings::RemappableActions())
		{
			Test->TestTrue(FString::Printf(TEXT("%s mapped to its default key"), *Action.ToString()), Controller->IsKeyMapped(Action, FRueUserSettings::DefaultKey(Action)));
		}
		Test->TestTrue(TEXT("rebind Pause to P"), Controller->RebindKey(TEXT("Pause"), EKeys::P).IsEmpty());
		Test->TestTrue(TEXT("P now pauses"), Controller->IsKeyMapped(TEXT("Pause"), EKeys::P));
		Test->TestFalse(TEXT("Space no longer pauses"), Controller->IsKeyMapped(TEXT("Pause"), EKeys::SpaceBar));
		Test->TestTrue(TEXT("the gamepad pause button stays"), Controller->IsKeyMapped(TEXT("Pause"), EKeys::Gamepad_Special_Right));
		Test->TestFalse(TEXT("a key in use is refused"), Controller->RebindKey(TEXT("Land"), EKeys::P).IsEmpty());
		Test->TestTrue(TEXT("Land keeps J"), Controller->IsKeyMapped(TEXT("Land"), EKeys::J));

		// The settings panel's capture: the next key press (through Slate) becomes the key.
		const TSharedPtr<SRueMainOverlay> Overlay = Controller->GetOverlayWidget();
		if (Test->TestTrue(TEXT("overlay"), Overlay.IsValid()))
		{
			Overlay->BeginKeyCapture(TEXT("GalaxyMap"));
			const bool bFocused = Overlay->HasKeyboardFocus();
			if (bFocused)
			{
				FSlateApplication::Get().ProcessKeyDownEvent(FKeyEvent(EKeys::K, FModifierKeysState(), 0, false, 0, 0));
				FSlateApplication::Get().ProcessKeyUpEvent(FKeyEvent(EKeys::K, FModifierKeysState(), 0, false, 0, 0));
			}
			else
			{
				Test->AddInfo(TEXT("No keyboard focus in this session: the captured key is handed over directly"));
				Overlay->HandleCapturedKey(EKeys::K);
			}
			Test->AddInfo(FString::Printf(TEXT("Capture through Slate key events: %s; status: %s"), bFocused ? TEXT("yes") : TEXT("no"), *Overlay->GetCaptureStatus()));
			Test->TestTrue(TEXT("capture finished"), Overlay->GetCapturingAction().IsNone());
			Test->TestTrue(TEXT("K opens the galaxy map"), Controller->IsKeyMapped(TEXT("GalaxyMap"), EKeys::K));
			Overlay->BeginKeyCapture(TEXT("Land"));
			Overlay->HandleCapturedKey(EKeys::Escape);
			Test->TestTrue(TEXT("Escape cancels the capture"), Overlay->GetCapturingAction().IsNone() && Controller->IsKeyMapped(TEXT("Land"), EKeys::J));
			Overlay->BeginKeyCapture(TEXT("Land"));
			Overlay->HandleCapturedKey(EKeys::W);
			Test->TestTrue(TEXT("a movement key is refused with a reason"), Overlay->GetCaptureStatus().StartsWith(TEXT("Not changed")) && Controller->IsKeyMapped(TEXT("Land"), EKeys::J));
			// Audit F26: Deselect, whose default key is Escape, gets Escape back from the panel; a second click on an action's
			// key button cancels its capture (SRueMainOverlay::ClickKeyButton is what the button does).
			Overlay->ClickKeyButton(TEXT("Clear"));
			Overlay->HandleCapturedKey(EKeys::X);
			Test->TestTrue(TEXT("Deselect moved to X"), Controller->IsKeyMapped(TEXT("Clear"), EKeys::X) && !Controller->IsKeyMapped(TEXT("Clear"), EKeys::Escape));
			Overlay->ClickKeyButton(TEXT("Clear"));
			Overlay->HandleCapturedKey(EKeys::Escape);
			Test->TestTrue(TEXT("Escape gives Deselect its default key back"), Overlay->GetCapturingAction().IsNone()
				&& Overlay->GetCaptureStatus().StartsWith(TEXT("Deselect is now on")) && Controller->IsKeyMapped(TEXT("Clear"), EKeys::Escape)
				&& !Controller->IsKeyMapped(TEXT("Clear"), EKeys::X) && !Settings->Get().KeyBindings.Contains(TEXT("Clear")));
			Overlay->ClickKeyButton(TEXT("Land"));
			Overlay->ClickKeyButton(TEXT("Land"));
			Test->TestTrue(TEXT("a second click on the key button cancels"), Overlay->GetCapturingAction().IsNone()
				&& Overlay->GetCaptureStatus().Equals(TEXT("Rebinding cancelled.")) && Controller->IsKeyMapped(TEXT("Land"), EKeys::J));
		}
		Test->TestTrue(TEXT("rebinding saved"), Settings->Get().KeyFor(TEXT("Pause")) == EKeys::P && Settings->Get().KeyFor(TEXT("GalaxyMap")) == EKeys::K);
		FRueUserSettings Reset = Settings->Get();
		Reset.ResetKeyBindings();
		Settings->Set(Reset);
		Controller->ApplyUserSettings();
		Test->TestTrue(TEXT("reset keys: Space pauses again"), Controller->IsKeyMapped(TEXT("Pause"), EKeys::SpaceBar) && !Controller->IsKeyMapped(TEXT("Pause"), EKeys::P));
		Test->TestTrue(TEXT("reset keys: other settings kept"), Settings->Get().Quality == ERueQualityLevel::Low && FMath::IsNearlyEqual(Settings->Get().MovementSpeed, 3.0f));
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
		// Audit F92: the real-sky layer is drawn whole at every quality, on its own count (not inferred from the total).
		Test->TestEqual(TEXT("Low quality keeps the whole real-sky layer"), Galaxy ? Galaxy->GetStats().CatalogStarInstances : 0, 8785);
		// 4) A reload from the file gives the same settings (persistence); then delete the scratch file (the user's file is
		//    never re-read: the next scenario starts its own scratch file).
		URueUserSettingsSubsystem* Settings = Controller->GetGameInstance()->GetSubsystem<URueUserSettingsSubsystem>();
		const FRueUserSettings Saved = Settings->Get();
		Settings->SetFilePathForTesting(Settings->GetFilePath());
		Test->TestTrue(TEXT("settings persist across a reload"), Settings->Get() == Saved);
		Rue::Tests::EndRuntimeScenario(TEXT("test"));
		return true;
	}));
	return true;
}

#endif
