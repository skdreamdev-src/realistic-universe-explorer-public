#pragma once

#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Core/RueClockSubsystem.h"
#include "Core/RueUserSettings.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Exploration/RueExplorerPawn.h"
#include "Exploration/RuePlayerController.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"

/**
 * Shared set-up of the runtime scenarios (RUE.Runtime.*). They run one after another, in name order, in one game session,
 * so each starts from a state it defines itself and leaves nothing in the user's files:
 * - User settings: every scenario works on a fresh scratch settings file, never the user's Saved/rue_user_settings.json
 *   (CLAUDE.md: "Tests and the gallery use scratch files, never the user's"); it asserts the switch and stops when it
 *   failed. No scenario depends on the user's quality, gravity mode, text size, speed or keys, and nothing a scenario
 *   changes (the gravity toggle, the gallery's quality presets) is saved to the user's file.
 * - Launch view: the first scenario of the session records the scene the session opened with, before it changes anything,
 *   so ExplorationScenario checks the launch itself and not the view an earlier scenario left behind.
 */
namespace Rue::Tests
{
	/** The game world of the session the runtime scenarios run in (null in an editor session). */
	inline UWorld* RuntimeScenarioWorld()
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

	/** Saved/rue_user_settings_<Name>.json: the scratch settings file of one runtime scenario. */
	inline FString ScratchUserSettingsPath(const TCHAR* Name)
	{
		return FPaths::Combine(FPaths::ProjectSavedDir(), FString::Printf(TEXT("rue_user_settings_%s.json"), Name));
	}

	/**
	 * Sets every value of Settings to its default except the display mode, which becomes DisplayMode. Whatever the file
	 * held is replaced; the file is written only when a value changes (Set saves changes only). Returns true when Settings
	 * then holds exactly these values.
	 */
	inline bool ResetToScratchDefaults(URueUserSettingsSubsystem& Settings, ERueDisplayMode DisplayMode)
	{
		FRueUserSettings Defaults;
		Defaults.DisplayMode = DisplayMode;
		if (!(Settings.Get() == Defaults))
		{
			Settings.Set(Defaults);
		}
		return Settings.Get() == Defaults;
	}

	/**
	 * Points Settings at ScratchPath with every value at its default, except the display mode, which keeps the session's:
	 * another one would resize the window and save the engine's GameUserSettings.ini. ScratchPath (left by an interrupted
	 * run) is deleted first, and the defaults are then set explicitly (ResetToScratchDefaults), so a stale file that could
	 * not be deleted does not carry its values over either. A session on the default (windowed) mode writes no scratch file
	 * until the scenario changes a setting. From here on every change is saved to ScratchPath; the file used before is not
	 * touched. Returns true when Settings works on ScratchPath with exactly these values.
	 */
	inline bool SwitchToScratchUserSettings(URueUserSettingsSubsystem& Settings, const FString& ScratchPath)
	{
		const ERueDisplayMode SessionDisplayMode = Settings.Get().DisplayMode;
		IFileManager::Get().Delete(*ScratchPath, false, true, true);
		Settings.SetFilePathForTesting(ScratchPath);
		return ResetToScratchDefaults(Settings, SessionDisplayMode) && Settings.GetFilePath() == ScratchPath;
	}

	/** The scene the session opened with, as the first runtime scenario found it before changing anything. */
	struct FRueLaunchView
	{
		/** False until a runtime scenario has started in this session. */
		bool bRecorded = false;
		/** Name of the scenario that recorded it. */
		FString RecordedBy;
		/** The player controller had placed its opening view (ARuePlayerController::HasInitialView). */
		bool bOpeningViewPlaced = false;
		FString SelectedId;
		FString FocusId;
		ERueCameraMode CameraMode = ERueCameraMode::Orbit;
		double OrbitDistanceM = 0.0;
		/** Simulation time of the record (TDB s since J2000): discoveries dated up to then were made from the opening view. */
		double SimulationSecondsSinceJ2000 = 0.0;
	};

	/** The session's launch view: one per process, as all runtime scenarios share one game session. */
	inline FRueLaunchView& SessionLaunchView()
	{
		static FRueLaunchView View;
		return View;
	}

	/** Records the launch view on the first call of the session; later calls change nothing. */
	inline void RecordLaunchView(UWorld* World, const TCHAR* Scenario)
	{
		FRueLaunchView& View = SessionLaunchView();
		const ARuePlayerController* Controller = World ? Cast<ARuePlayerController>(World->GetFirstPlayerController()) : nullptr;
		const ARueExplorerPawn* Pawn = Controller ? Controller->GetExplorerPawn() : nullptr;
		const URueClockSubsystem* Clock = World ? World->GetSubsystem<URueClockSubsystem>() : nullptr;
		if (View.bRecorded || !Pawn || !Clock)
		{
			return;
		}
		View.bRecorded = true;
		View.RecordedBy = Scenario;
		View.bOpeningViewPlaced = Controller->HasInitialView();
		View.SelectedId = Controller->GetSelectedId().ToString();
		View.FocusId = Pawn->GetFocusId().ToString();
		View.CameraMode = Pawn->GetCameraMode();
		View.OrbitDistanceM = Pawn->GetOrbitDistanceM();
		View.SimulationSecondsSinceJ2000 = Clock->GetClock().GetSecondsSinceJ2000();
	}

	/**
	 * First call of every runtime scenario, before it changes anything (after its check that the game session is there):
	 * records the session's launch view (first scenario only), then switches the game to the scenario's scratch settings
	 * file and applies it at once. Every value is its default (High quality, Kepler gravity, enhanced visibility, 100% text
	 * without high contrast, default look sensitivity, movement speed and keys) except the session's display mode.
	 * Returns false when that could not be done (no game world, settings subsystem or player controller, or settings that
	 * are not the scratch file's defaults). Every scenario asserts the result and stops on false, before it changes a
	 * setting: nothing it does can then reach the user's file.
	 */
	inline bool BeginRuntimeScenario(const TCHAR* Name)
	{
		UWorld* World = RuntimeScenarioWorld();
		RecordLaunchView(World, Name);
		UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
		URueUserSettingsSubsystem* Settings = GameInstance ? GameInstance->GetSubsystem<URueUserSettingsSubsystem>() : nullptr;
		if (!Settings)
		{
			return false;
		}
		const bool bSwitched = SwitchToScratchUserSettings(*Settings, ScratchUserSettingsPath(Name));
		ARuePlayerController* Controller = Cast<ARuePlayerController>(World->GetFirstPlayerController());
		if (Controller)
		{
			Controller->ApplyUserSettings(true);
		}
		return bSwitched && Controller != nullptr;
	}

	/**
	 * Last step of every runtime scenario: deletes its scratch settings file. The game is not switched back to the user's
	 * file, which would read it and apply its quality, gravity mode, speed and keys between two scenarios; the next
	 * scenario starts its own scratch file, and a session started for the tests ends with them.
	 */
	inline void EndRuntimeScenario(const TCHAR* Name)
	{
		IFileManager::Get().Delete(*ScratchUserSettingsPath(Name), false, true, true);
	}
}

#endif
