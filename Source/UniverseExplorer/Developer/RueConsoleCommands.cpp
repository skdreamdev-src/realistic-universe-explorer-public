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
//   rue.System.Generate [seed]   (decimal or 0x hex; random galaxy star near the camera when omitted) | rue.System.Sol
// M7 galaxy scale:
//   rue.Focus <id-or-name> | rue.Galaxy.Map | rue.Galaxy.Visit <star id | nearest> | rue.Galaxy.Report
// M8 advanced simulation:
//   rue.Gravity [kepler | nbody]   (no argument toggles) | rue.Eclipses [years] | rue.Eclipse.Go <index>

#include "Core/RueClockSubsystem.h"
#include "Exploration/RueExplorerPawn.h"
#include "Rendering/RueGalaxyView.h"
#include "Core/RueSelectionSubsystem.h"
#include "Core/RueTimeScales.h"
#include "Core/RueUniverseSubsystem.h"
#include "Developer/RueDebugOverlay.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Exploration/RueExplorationSubsystem.h"
#include "Exploration/RuePlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Procedural/RueStarSystemGenerator.h"
#include "Simulation/RueEclipseGround.h"
#include "Simulation/RueSimulationSubsystem.h"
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
				uint64 Parsed = 0;
				// Out-of-range values are rejected here, never saturated to 2^64 - 1.
				if (!Rue::Procedural::TryParseSeed(Args[0], Parsed))
				{
					UE_LOG(LogRue, Warning, TEXT("rue.System.Generate: '%s' is not a valid seed (decimal or 0x hex, 0 to 18446744073709551615)"), *Args[0]);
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

	// --- M7 galaxy scale ---

	URueUniverseSubsystem* GetUniverse(UWorld* World)
	{
		return World && World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<URueUniverseSubsystem>() : nullptr;
	}

	FAutoConsoleCommandWithWorldAndArgs FocusCommand(TEXT("rue.Focus"), TEXT("Select and fly to an object: rue.Focus <id-or-name> (system bodies, deep-sky objects, galaxy stars)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](FArgs Args, UWorld* World)
		{
			ARuePlayerController* Controller = GetRueController(World);
			URueUniverseSubsystem* Universe = GetUniverse(World);
			if (!Controller || !Universe || Args.IsEmpty())
			{
				UE_LOG(LogRue, Warning, TEXT("rue.Focus expects an ID or a name"));
				return;
			}
			FRueObjectId Id;
			FString Error;
			if (!Universe->ResolveObject(FString::Join(Args, TEXT(" ")), Id, &Error))
			{
				UE_LOG(LogRue, Warning, TEXT("rue.Focus: %s"), *Error);
				return;
			}
			Controller->SelectObject(Id);
			Controller->FocusOn(Id);
			UE_LOG(LogRue, Display, TEXT("rue.Focus: flying to %s"), *Id.ToString());
		}));

	FAutoConsoleCommandWithWorldAndArgs GalaxyMapCommand(TEXT("rue.Galaxy.Map"), TEXT("Toggle the galaxy map (the Milky Way face-on)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](FArgs, UWorld* World)
		{
			if (ARuePlayerController* Controller = GetRueController(World))
			{
				Controller->ToggleGalaxyMap();
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs GalaxyVisitCommand(TEXT("rue.Galaxy.Visit"), TEXT("Visit a galaxy star's system: rue.Galaxy.Visit <star id> | nearest."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](FArgs Args, UWorld* World)
		{
			ARuePlayerController* Controller = GetRueController(World);
			URueUniverseSubsystem* Universe = GetUniverse(World);
			const FRueGalaxyModel* Model = Universe ? Universe->GetGalaxyModel() : nullptr;
			if (!Controller || !Model || Args.Num() != 1)
			{
				UE_LOG(LogRue, Warning, TEXT("rue.Galaxy.Visit expects one star ID or 'nearest' (and a loaded galaxy model)"));
				return;
			}
			FRueObjectId Id;
			if (Args[0] == TEXT("nearest"))
			{
				TArray<FRueGalaxyStar> Near;
				const ARueExplorerPawn* Pawn = Controller->GetExplorerPawn();
				Model->StarsNear(Universe->SystemToGalactocentricPc(Pawn ? Pawn->GetCameraPositionM() : FVector3d::ZeroVector), 10.0, Near);
				for (const FRueGalaxyStar& Star : Near)
				{
					if (!Universe->GetActiveGalaxyStar().IsSet() || Universe->GetActiveGalaxyStar()->Id != Star.Id)
					{
						Id = Star.Id;
						break;
					}
				}
			}
			else
			{
				FRueObjectId::TryParse(Args[0], Id);
			}
			if (!Id.IsValid() || !Controller->VisitGalaxyStar(Id, true))
			{
				UE_LOG(LogRue, Warning, TEXT("rue.Galaxy.Visit: no such galaxy star '%s'"), *Args[0]);
				return;
			}
			UE_LOG(LogRue, Display, TEXT("rue.Galaxy.Visit: %s (%s)"), *Universe->GetActiveSystemName(), *Id.ToString());
		}));

	FAutoConsoleCommandWithWorldAndArgs GalaxyReportCommand(TEXT("rue.Galaxy.Report"), TEXT("Write the galaxy model, bands and the galaxy view's instance counts to the log."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](FArgs, UWorld* World)
		{
			URueUniverseSubsystem* Universe = GetUniverse(World);
			const FRueGalaxyModel* Model = Universe ? Universe->GetGalaxyModel() : nullptr;
			if (!Model)
			{
				UE_LOG(LogRue, Warning, TEXT("rue.Galaxy.Report: no galaxy model"));
				return;
			}
			UE_LOG(LogRue, Display, TEXT("Galaxy %s (%s %s): %.4g systems (thin %.3g, thick %.3g, bulge %.3g), mean L %.3f Lsun; active system %s at (%.2f, %.2f, %.2f) pc"),
				*Model->GetProfile().Key(), Rue::Galaxy::GeneratorName, Rue::Galaxy::GeneratorVersion, Model->GetTotalSystems(), Model->GetThinDiskSystems(),
				Model->GetThickDiskSystems(), Model->GetBulgeSystems(), Model->GetMeanLuminositySolar(), *Universe->GetActiveSystemName(),
				Universe->GetActiveSystemOriginPc().X, Universe->GetActiveSystemOriginPc().Y, Universe->GetActiveSystemOriginPc().Z);
			for (int32 Index = 0; Index < Model->GetBands().Num(); ++Index)
			{
				const FRueGalaxyBand& Band = Model->GetBands()[Index];
				UE_LOG(LogRue, Display, TEXT("  band %s (%s) %.3g-%.3g Lsun: fraction %.3g, radius %.1f pc, cell %.1f pc"), *Model->BandKey(Index),
					Rue::Galaxy::PopulationName(Band.Population), Band.LuminosityMinSolar, Band.LuminosityMaxSolar, Band.Fraction, Band.GenerationRadiusPc, Band.CellEdgePc);
			}
			UE_LOG(LogRue, Display, TEXT("  per main-sequence system: %.4g red giants, %.4g white dwarfs"),
				Model->GetPopulationFraction(ERueGalaxyPopulation::Giant), Model->GetPopulationFraction(ERueGalaxyPopulation::WhiteDwarf));
			if (ARuePlayerController* Controller = GetRueController(World))
			{
				if (const ARueGalaxyView* View = Controller->GetGalaxyView())
				{
					const FRueGalaxyViewStats& Stats = View->GetStats();
					UE_LOG(LogRue, Display, TEXT("  view: %d layers, %d star instances, %d particle instances, %d band rebuilds, %d pending; nearest star %.3f pc"),
						Stats.Layers, Stats.StarInstances, Stats.ParticleInstances, Stats.BandRebuilds, Stats.PendingBuilds, View->GetNearestStarDistancePc());
				}
			}
		}));
	/** Eclipses from the simulation date onwards (the list rue.Eclipse.Go indexes into). */
	TArray<FRueEclipse> UpcomingEclipses(UWorld* World, double Years)
	{
		URueSimulationSubsystem* Simulation = World ? World->GetSubsystem<URueSimulationSubsystem>() : nullptr;
		URueClockSubsystem* Clock = World ? World->GetSubsystem<URueClockSubsystem>() : nullptr;
		if (!Simulation || !Clock || !Simulation->GetEclipseSource().IsValid())
		{
			UE_LOG(LogRue, Warning, TEXT("Eclipse predictions need the solar system with its JPL Horizons Moon table (1950-2050)"));
			return {};
		}
		const double Now = Clock->GetClock().GetSecondsSinceJ2000();
		return Simulation->GetEclipseSource().Find(Now, Now + Years * 365.25 * 86400.0);
	}

	FAutoConsoleCommandWithWorldAndArgs GravityCommand(TEXT("rue.Gravity"), TEXT("Gravity model: rue.Gravity [kepler | nbody]; no argument toggles."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](FArgs Args, UWorld* World)
		{
			URueSimulationSubsystem* Simulation = World ? World->GetSubsystem<URueSimulationSubsystem>() : nullptr;
			ARuePlayerController* Controller = GetRueController(World);
			if (!Simulation || !Controller)
			{
				return;
			}
			const bool bWantNBody = Args.IsEmpty() ? Simulation->GetGravityMode() == ERueGravityMode::Kepler : Args[0].Equals(TEXT("nbody"), ESearchCase::IgnoreCase);
			if (!Args.IsEmpty() && !bWantNBody && !Args[0].Equals(TEXT("kepler"), ESearchCase::IgnoreCase))
			{
				UE_LOG(LogRue, Warning, TEXT("rue.Gravity expects 'kepler' or 'nbody'"));
				return;
			}
			if (bWantNBody != (Simulation->GetGravityMode() == ERueGravityMode::NBody))
			{
				Controller->ToggleGravityMode();
			}
			UE_LOG(LogRue, Display, TEXT("rue.Gravity: %s (N-body available: %s)"), LexToString(Simulation->GetGravityMode()), Simulation->IsNBodyAvailable() ? TEXT("yes") : TEXT("no"));
		}));

	FAutoConsoleCommandWithWorldAndArgs EclipsesCommand(TEXT("rue.Eclipses"), TEXT("List eclipses from the simulation date: rue.Eclipses [years, default 3]."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](FArgs Args, UWorld* World)
		{
			double Years = 3.0;
			if (!Args.IsEmpty() && (!LexTryParseString(Years, *Args[0]) || !(Years > 0.0) || Years > 100.0))
			{
				UE_LOG(LogRue, Warning, TEXT("rue.Eclipses expects a number of years in (0, 100]"));
				return;
			}
			const TArray<FRueEclipse> Eclipses = UpcomingEclipses(World, Years);
			URueSimulationSubsystem* Simulation = World ? World->GetSubsystem<URueSimulationSubsystem>() : nullptr;
			const URueUniverseSubsystem* Universe = GetUniverse(World);
			UE_LOG(LogRue, Display, TEXT("rue.Eclipses: %d in the next %.1f years"), Eclipses.Num(), Years);
			for (int32 Index = 0; Index < Eclipses.Num(); ++Index)
			{
				const FRueEclipse& E = Eclipses[Index];
				// FRueEclipse::Magnitude is Meeus' u for solar eclipses (umbral cone radius in Earth radii, negative when the umbra
				// reaches the fundamental plane), not a magnitude. The catalogue-comparable solar magnitude is the ground one (from 1972).
				FString Size;
				if (E.Kind == ERueEclipseKind::Solar)
				{
					const FRueSolarEclipseGround* Ground = Simulation ? &Simulation->GetSolarEclipseGround(E) : nullptr;
					if (Ground && Ground->bValid)
					{
						Size = FString::Printf(TEXT("magnitude %.4f, u %.4f"), Ground->Magnitude, E.Magnitude);
					}
					else
					{
						// Name the cause: before UTC began (1972) there is no UT1 for Earth's rotation. Otherwise the ground geometry
						// could not be computed (no leap-second table, or no Sun and Moon positions near the Moon table's ends).
						FDateTime Utc;
						const bool bBeforeUtc = Universe && Universe->GetLeapSeconds().IsValid()
							&& Universe->GetLeapSeconds().TdbToUtc(E.GreatestSecondsSinceJ2000, Utc) == ERueUtcStatus::BeforeUtc;
						Size = FString::Printf(TEXT("u %.4f (%s)"), E.Magnitude,
							bBeforeUtc ? TEXT("ground magnitude needs UTC, 1972 onward") : TEXT("ground magnitude unavailable"));
					}
				}
				else
				{
					Size = FString::Printf(TEXT("umbral magnitude %.4f, penumbral magnitude %.4f"), E.Magnitude, E.PenumbralMagnitude);
				}
				UE_LOG(LogRue, Display, TEXT("  [%d] %s %s %s gamma %.4f %s"), Index, *FRueSimulationClock::FormatTdbCalendar(E.GreatestSecondsSinceJ2000),
					LexToString(E.Type), LexToString(E.Kind), E.Gamma, *Size);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs EclipseGoCommand(TEXT("rue.Eclipse.Go"), TEXT("Jump to upcoming eclipse <index> (as listed by rue.Eclipses)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](FArgs Args, UWorld* World)
		{
			int32 Index = 0;
			if (Args.Num() != 1 || !LexTryParseString(Index, *Args[0]) || Index < 0)
			{
				UE_LOG(LogRue, Warning, TEXT("rue.Eclipse.Go expects one index >= 0"));
				return;
			}
			const TArray<FRueEclipse> Eclipses = UpcomingEclipses(World, 100.0);
			ARuePlayerController* Controller = GetRueController(World);
			if (!Controller || !Eclipses.IsValidIndex(Index))
			{
				UE_LOG(LogRue, Warning, TEXT("rue.Eclipse.Go: no upcoming eclipse %d"), Index);
				return;
			}
			Controller->GoToEclipse(Eclipses[Index]);
			UE_LOG(LogRue, Display, TEXT("rue.Eclipse.Go: %s %s at %s"), LexToString(Eclipses[Index].Type), LexToString(Eclipses[Index].Kind),
				*FRueSimulationClock::FormatTdbCalendar(Eclipses[Index].GreatestSecondsSinceJ2000));
		}));
}