#include "Developer/RueDebugOverlay.h"

#include "Astronomy/RueUnits.h"
#include "Core/RueClockSubsystem.h"
#include "Core/RueSelectionSubsystem.h"
#include "Core/RueSimulationClock.h"
#include "Core/RueUniverseSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Exploration/RueExplorerPawn.h"
#include "GameFramework/PlayerController.h"
#include "Rendering/RueGalaxyView.h"

FRueDebugSnapshot Rue::Debug::CaptureSnapshot(const UWorld* World)
{
	FRueDebugSnapshot Snapshot;
	if (!World)
	{
		return Snapshot;
	}

	if (const URueClockSubsystem* ClockSubsystem = World->GetSubsystem<URueClockSubsystem>())
	{
		const FRueSimulationClock& Clock = ClockSubsystem->GetClock();
		Snapshot.bClockAvailable = true;
		Snapshot.SecondsSinceJ2000 = Clock.GetSecondsSinceJ2000();
		Snapshot.Rate = Clock.GetRate();
		Snapshot.bPaused = Clock.IsPaused();
	}

	const UGameInstance* GameInstance = World->GetGameInstance();
	const URueUniverseSubsystem* Universe = GameInstance ? GameInstance->GetSubsystem<URueUniverseSubsystem>() : nullptr;
	if (Universe)
	{
		Snapshot.bCatalogAvailable = true;
		Snapshot.NumObjects = Universe->GetCatalog().NumObjects();
		Snapshot.NumCatalogErrors = Universe->GetNumErrors();
		Snapshot.NumCatalogWarnings = Universe->GetNumWarnings();
	}

	if (const URueSelectionSubsystem* Selection = World->GetSubsystem<URueSelectionSubsystem>())
	{
		if (Selection->HasSelection())
		{
			Snapshot.SelectedId = Selection->GetSelected().ToString();
			const FRueCelestialBodyRecord* Record = Universe ? Universe->FindRecordAnywhere(Selection->GetSelected()) : nullptr;
			Snapshot.SelectedName = Record ? Record->Name : FString();
		}
	}

	// M7: where the camera is in the galaxy, and what the galaxy view draws.
	const APlayerController* Controller = World->GetFirstPlayerController();
	const ARueExplorerPawn* Pawn = Controller ? Cast<ARueExplorerPawn>(Controller->GetPawn()) : nullptr;
	if (Universe && Pawn && Universe->GetGalacticFrame().IsValid())
	{
		Snapshot.bGalaxyAvailable = true;
		Snapshot.CameraGalactocentricPc = Universe->SystemToGalactocentricPc(Pawn->GetCameraPositionM());
		Snapshot.ActiveSystemName = Universe->GetActiveSystemName();
		for (TActorIterator<ARueGalaxyView> It(const_cast<UWorld*>(World)); It; ++It)
		{
			Snapshot.StarInstances = It->GetStats().StarInstances;
			Snapshot.ParticleInstances = It->GetStats().ParticleInstances;
			Snapshot.DrawnInstances = It->GetStats().DrawnInstances;
			Snapshot.PendingBandBuilds = It->GetStats().PendingBuilds;
			break;
		}
	}
	return Snapshot;
}

TArray<FString> Rue::Debug::BuildOverlayLines(const FRueDebugSnapshot& Snapshot)
{
	TArray<FString> Lines;
	Lines.Add(TEXT("Realistic Universe Explorer | developer overlay"));

	if (Snapshot.bClockAvailable)
	{
		const double Seconds = Snapshot.SecondsSinceJ2000;
		const FString Offset = FMath::Abs(Seconds) < 1.0e9
			? FString::Printf(TEXT("%+.3f s"), Seconds)
			: FString::Printf(TEXT("%+.6e s"), Seconds);
		Lines.Add(FString::Printf(TEXT("Sim time: %s  (J2000 %s)"), *FRueSimulationClock::FormatTdbCalendar(Seconds), *Offset));
		Lines.Add(FString::Printf(TEXT("Rate: %s  [%s]"), *FormatRate(Snapshot.Rate), Snapshot.bPaused ? TEXT("PAUSED") : TEXT("running")));
	}
	else
	{
		Lines.Add(TEXT("Sim time: unavailable (no game-world clock)"));
	}

	if (Snapshot.SelectedId.IsEmpty())
	{
		Lines.Add(TEXT("Selected: none"));
	}
	else
	{
		Lines.Add(FString::Printf(TEXT("Selected: %s (%s)"), *Snapshot.SelectedId,
			Snapshot.SelectedName.IsEmpty() ? TEXT("unnamed") : *Snapshot.SelectedName));
	}

	if (Snapshot.bCatalogAvailable)
	{
		Lines.Add(FString::Printf(TEXT("Catalog: %d objects | %d errors | %d warnings"),
			Snapshot.NumObjects, Snapshot.NumCatalogErrors, Snapshot.NumCatalogWarnings));
	}
	else
	{
		Lines.Add(TEXT("Catalog: unavailable"));
	}
	if (Snapshot.bGalaxyAvailable)
	{
		const FVector3d& P = Snapshot.CameraGalactocentricPc;
		Lines.Add(FString::Printf(TEXT("Galactocentric camera: (%.1f, %.1f, %.1f) pc | system: %s"), P.X, P.Y, P.Z, *Snapshot.ActiveSystemName));
		Lines.Add(FString::Printf(TEXT("Galaxy view: %d drawn of %d star + %d particle instances | band builds pending: %d"),
			Snapshot.DrawnInstances, Snapshot.StarInstances, Snapshot.ParticleInstances, Snapshot.PendingBandBuilds));
	}
	return Lines;
}

FString Rue::Debug::FormatRate(double Rate)
{
	struct FRateUnit
	{
		double Seconds;
		const TCHAR* Label;
	};
	static const FRateUnit RateUnits[] = {
		{ Rue::Units::SecondsPerJulianYear, TEXT("yr") },
		{ Rue::Units::SecondsPerDay, TEXT("d") },
		{ 3600.0, TEXT("h") },
		{ 60.0, TEXT("min") },
		{ 1.0, TEXT("s") },
	};

	const double Magnitude = FMath::Abs(Rate);
	const FRateUnit* Chosen = &RateUnits[UE_ARRAY_COUNT(RateUnits) - 1];
	for (const FRateUnit& Unit : RateUnits)
	{
		if (Magnitude >= Unit.Seconds)
		{
			Chosen = &Unit;
			break;
		}
	}
	return FString::Printf(TEXT("%s%g %s/s"), Rate < 0.0 ? TEXT("-") : TEXT(""), Magnitude / Chosen->Seconds, Chosen->Label);
}
