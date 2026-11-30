// Developer console commands (M1). These are the interim time/selection controls until the M2 UI.
//   rue.Time.Pause | rue.Time.Resume | rue.Time.TogglePause
//   rue.Time.Rate <simSecondsPerWallSecond> | rue.Time.Faster | rue.Time.Slower | rue.Time.Reverse
//   rue.Time.Step <simSeconds> | rue.Time.Reset
//   rue.Select <id-or-name>   (no argument clears the selection)
//   rue.Debug.Print           (writes the overlay lines to the log)
//   rue.Catalog.Report        (writes catalog diagnostics to the log)
// M5 exploration:
//   rue.Save [slot] | rue.Load [slot]   (default slot: quicksave; files in Saved/SaveGames/<slot>.rue.json)
//   rue.Bookmark [name] | rue.Bookmark.Go <index> | rue.Ship | rue.Land | rue.Map
// M6 procedural systems:
//   rue.System.Generate [seed]   (decimal or 0x hex; random when omitted) | rue.System.Sol

#include "Core/RueClockSubsystem.h"
#include "Core/RueSelectionSubsystem.h"
#include "Core/RueUniverseSubsystem.h"
#include "Developer/RueDebugOverlay.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Exploration/RueExplorationSubsystem.h"
#include "Exploration/RuePlayerController.h"
#include "HAL/IConsoleManager.h"
#include "UniverseExplorer.h"

namespace
{
	URueClockSubsystem* GetClockSubsystem(UWorld* World)
	{
		URueClockSubsystem* Subsystem = World ? World->GetSubsystem<URueClockSubsystem>() : nullptr;
		if (!Subsystem)
		{
			UE_LOG(LogRue, Warning, TEXT("No simulation clock in this world (clock runs in game/PIE worlds only)"));
		}
		return Subsystem;
	}

	bool ParseDoubleArg(const TArray<FString>& Args, double& OutValue)
	{
		if (Args.Num() != 1 || !LexTryParseString(OutValue, *Args[0]) || !FMath::IsFinite(OutValue))
		{
			UE_LOG(LogRue, Warning, TEXT("Expected exactly one finite number argument"));
			return false;
		}
		return true;
	}

	void RunClockControl(UWorld* World, const TCHAR* Name, TFunctionRef<ERueClockResult(FRueSimulationClock&)> Control)
	{
		if (URueClockSubsystem* Subsystem = GetClockSubsystem(World))
		{
			const ERueClockResult Result = Subsystem->ApplyControl(Name, Control);
			const FRueSimulationClock& Clock = Subsystem->GetClock();
			UE_LOG(LogRue, Display, TEXT("rue.Time.%s -> %s | %s | rate %s | %s"), Name, LexToString(Result),
				*FRueSimulationClock::FormatTdbCalendar(Clock.GetSecondsSinceJ2000()),
				*Rue::Debug::FormatRate(Clock.GetRate()), Clock.IsPaused() ? TEXT("paused") : TEXT("running"));
		}
	}

	using FArgs = const TArray<FString>&;

	FAutoConsoleCommandWithWorldAndArgs PauseCommand(TEXT("rue.Time.Pause"), TEXT("Pause simulation time."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](FArgs, UWorld* World)
		{
			RunClockControl(World, TEXT("Pause"), [](FRueSimulationClock& Clock) { Clock.Pause(); return ERueClockResult::Ok; });
		}));

	FAutoConsoleCommandWithWorldAndArgs ResumeCommand(TEXT("rue.Time.Resume"), TEXT("Resume simulation time."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](FArgs, UWorld* World)
		{
			RunClockControl(World, TEXT("Resume"), [](FRueSimulationClock& Clock) { Clock.Resume(); return ERueClockResult::Ok; });
		}));

	FAutoConsoleCommandWithWorldAndArgs TogglePauseCommand(TEXT("rue.Time.TogglePause"), TEXT("Toggle pause."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](FArgs, UWorld* World)
		{
			RunClockControl(World, TEXT("TogglePause"), [](FRueSimulationClock& Clock) { Clock.TogglePause(); return ERueClockResult::Ok; });
		}));

	FAutoConsoleCommandWithWorldAndArgs RateCommand(TEXT("rue.Time.Rate"), TEXT("Set the rate in simulated seconds per wall second (negative = reverse)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](FArgs Args, UWorld* World)
		{
			double NewRate = 0.0;
			if (ParseDoubleArg(Args, NewRate))
			{
				RunClockControl(World, TEXT("Rate"), [NewRate](FRueSimulationClock& Clock) { return Clock.SetRate(NewRate); });
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs FasterCommand(TEXT("rue.Time.Faster"), TEXT("Next faster rate step."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](FArgs, UWorld* World)
		{
			RunClockControl(World, TEXT("Faster"), [](FRueSimulationClock& Clock) { return Clock.Faster(); });
		}));

	FAutoConsoleCommandWithWorldAndArgs SlowerCommand(TEXT("rue.Time.Slower"), TEXT("Next slower rate step."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](FArgs, UWorld* World)
		{
			RunClockControl(World, TEXT("Slower"), [](FRueSimulationClock& Clock) { return Clock.Slower(); });
		}));

	FAutoConsoleCommandWithWorldAndArgs ReverseCommand(TEXT("rue.Time.Reverse"), TEXT("Reverse the direction of time."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](FArgs, UWorld* World)
		{
			RunClockControl(World, TEXT("Reverse"), [](FRueSimulationClock& Clock) { return Clock.ReverseDirection(); });
		}));

	FAutoConsoleCommandWithWorldAndArgs StepCommand(TEXT("rue.Time.Step"), TEXT("Advance simulation time by N simulated seconds (works while paused)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](FArgs Args, UWorld* World)
		{
			double SimSeconds = 0.0;
			if (ParseDoubleArg(Args, SimSeconds))
			{
				RunClockControl(World, TEXT("Step"), [SimSeconds](FRueSimulationClock& Clock) { return Clock.Step(SimSeconds); });
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs ResetCommand(TEXT("rue.Time.Reset"), TEXT("Reset to the scenario start time."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](FArgs, UWorld* World)
		{
			RunClockControl(World, TEXT("Reset"), [](FRueSimulationClock& Clock) { Clock.ResetToScenarioStart(); return ERueClockResult::Ok; });
		}));

	FAutoConsoleCommandWithWorldAndArgs SelectCommand(TEXT("rue.Select"), TEXT("Select an object by stable ID or exact name; no argument clears."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](FArgs Args, UWorld* World)
		{
			URueSelectionSubsystem* Selection = World ? World->GetSubsystem<URueSelectionSubsystem>() : nullptr;
			const UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
			const URueUniverseSubsystem* Universe = GameInstance ? GameInstance->GetSubsystem<URueUniverseSubsystem>() : nullptr;
			if (!Selection || !Universe)
			{
				UE_LOG(LogRue, Warning, TEXT("rue.Select: selection is only available in game/PIE worlds"));
				return;
			}
			if (Args.IsEmpty())
			{
				Selection->ClearSelection();
				UE_LOG(LogRue, Display, TEXT("rue.Select: selection cleared"));
				return;
			}
			FRueObjectId Id;
			FString Error;
			if (!Universe->ResolveObject(FString::Join(Args, TEXT(" ")), Id, &Error) || !Selection->Select(Id, &Error))
			{
				UE_LOG(LogRue, Warning, TEXT("rue.Select: %s"), *Error);
				return;
			}
			UE_LOG(LogRue, Display, TEXT("rue.Select: selected %s"), *Id.ToString());
		}));

	FAutoConsoleCommandWithWorldAndArgs PrintOverlayCommand(TEXT("rue.Debug.Print"), TEXT("Write the developer overlay to the log."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](FArgs, UWorld* World)
		{
			for (const FString& Line : Rue::Debug::BuildOverlayLines(Rue::Debug::CaptureSnapshot(World)))
			{
				UE_LOG(LogRue, Display, TEXT("[overlay] %s"), *Line);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CatalogReportCommand(TEXT("rue.Catalog.Report"), TEXT("Write catalog diagnostics to the log."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](FArgs, UWorld* World)
		{
			const UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
			const URueUniverseSubsystem* Universe = GameInstance ? GameInstance->GetSubsystem<URueUniverseSubsystem>() : nullptr;
			if (!Universe)
			{
				UE_LOG(LogRue, Warning, TEXT("rue.Catalog.Report: no universe catalog in this world"));
				return;
			}
			UE_LOG(LogRue, Display, TEXT("Catalog: %d datasets, %d objects, %d errors, %d warnings"),
				Universe->GetCatalog().NumDatasets(), Universe->GetCatalog().NumObjects(), Universe->GetNumErrors(), Universe->GetNumWarnings());
			for (const FRueCatalogDiagnostic& Diagnostic : Universe->GetDiagnostics())
			{
				UE_LOG(LogRue, Display, TEXT("  %s"), *Diagnostic.ToString());
			}
		}));

	ARuePlayerController* GetRueController(UWorld* World)
	{
		ARuePlayerController* Controller = World ? Cast<ARuePlayerController>(World->GetFirstPlayerController()) : nullptr;
		if (!Controller)
		{
			UE_LOG(LogRue, Warning, TEXT("Exploration commands need a game/PIE world with the explorer controller"));
		}
		return Controller;
	}

	FString SlotArg(FArgs Args)
	{
		return Args.IsEmpty() ? FString(URueExplorationSubsystem::QuickSaveSlot) : Args[0];
	}

	FAutoConsoleCommandWithWorldAndArgs SaveCommand(TEXT("rue.Save"), TEXT("Save the exploration state: rue.Save [slot]."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](FArgs Args, UWorld* World)
		{
			if (ARuePlayerController* Controller = GetRueController(World))
			{
				Controller->SaveToSlot(SlotArg(Args));
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs LoadCommand(TEXT("rue.Load"), TEXT("Load an exploration state: rue.Load [slot]."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](FArgs Args, UWorld* World)
		{
			if (ARuePlayerController* Controller = GetRueController(World))
			{
				Controller->LoadFromSlot(SlotArg(Args));
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs BookmarkCommand(TEXT("rue.Bookmark"), TEXT("Bookmark the current view: rue.Bookmark [name]."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](FArgs Args, UWorld* World)
		{
			if (ARuePlayerController* Controller = GetRueController(World))
			{
				Controller->AddBookmark(FString::Join(Args, TEXT(" ")));
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs BookmarkGoCommand(TEXT("rue.Bookmark.Go"), TEXT("Jump to bookmark <index> (0-based)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](FArgs Args, UWorld* World)
		{
			int32 Index = INDEX_NONE;
			if (Args.Num() != 1 || !LexTryParseString(Index, *Args[0]))
			{
				UE_LOG(LogRue, Warning, TEXT("rue.Bookmark.Go expects one integer index"));
				return;
			}
			if (ARuePlayerController* Controller = GetRueController(World))
			{
				Controller->GoToBookmark(Index);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs ShipCommand(TEXT("rue.Ship"), TEXT("Enter or leave the spacecraft."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](FArgs, UWorld* World)
		{
			if (ARuePlayerController* Controller = GetRueController(World))
			{
				Controller->ToggleShip();
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs LandCommand(TEXT("rue.Land"), TEXT("Landing autopilot / cancel / lift-off."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](FArgs, UWorld* World)
		{
			if (ARuePlayerController* Controller = GetRueController(World))
			{
				Controller->ToggleLanding();
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs MapCommand(TEXT("rue.Map"), TEXT("Toggle the system map."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](FArgs, UWorld* World)
		{
			if (ARuePlayerController* Controller = GetRueController(World))
			{
				Controller->ToggleMapView();
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs GenerateSystemCommand(TEXT("rue.System.Generate"), TEXT("Visit a procedural star system: rue.System.Generate [seed] (decimal or 0x hex)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](FArgs Args, UWorld* World)
		{
			ARuePlayerController* Controller = GetRueController(World);
			if (!Controller)
			{
				return;
			}
			TOptional<uint64> Seed;
			if (!Args.IsEmpty())
			{
				const FString& Text = Args[0];
				uint64 Parsed = 0;
				const bool bHex = Text.StartsWith(TEXT("0x"), ESearchCase::IgnoreCase);
				const FString Digits = bHex ? Text.Mid(2) : Text;
				bool bValid = !Digits.IsEmpty() && Digits.Len() <= (bHex ? 16 : 20);
				for (const TCHAR Character : Digits)
				{
					bValid &= bHex ? FChar::IsHexDigit(Character) : FChar::IsDigit(Character);
				}
				if (bValid)
				{
					Parsed = FCString::Strtoui64(*Digits, nullptr, bHex ? 16 : 10);
				}
				if (!bValid)
				{
					UE_LOG(LogRue, Warning, TEXT("rue.System.Generate: '%s' is not a valid seed (decimal or 0x hex, 64-bit)"), *Text);
					return;
				}
				Seed = Parsed;
			}
			Controller->GenerateSystem(Seed);
		}));

	FAutoConsoleCommandWithWorldAndArgs SolCommand(TEXT("rue.System.Sol"), TEXT("Return to the solar system."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](FArgs, UWorld* World)
		{
			if (ARuePlayerController* Controller = GetRueController(World))
			{
				Controller->ReturnToSol();
			}
		}));
}