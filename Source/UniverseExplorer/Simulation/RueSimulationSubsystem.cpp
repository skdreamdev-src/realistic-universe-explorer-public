#include "Simulation/RueSimulationSubsystem.h"

#include "Simulation/RueEclipseGround.h"

#include "CoreGlobals.h"

#include "Core/RueClockSubsystem.h"
#include "Core/RueUniverseSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Simulation/RueEphemerisTable.h"
#include "UniverseExplorer.h"

const TCHAR* LexToString(ERueGravityMode Mode)
{
	return Mode == ERueGravityMode::NBody ? TEXT("N-body") : TEXT("Kepler");
}

bool URueSimulationSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void URueSimulationSubsystem::Refresh()
{
	UWorld* World = GetWorld();
	const UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	const URueUniverseSubsystem* Universe = GameInstance ? GameInstance->GetSubsystem<URueUniverseSubsystem>() : nullptr;
	const URueClockSubsystem* Clock = World ? World->GetSubsystem<URueClockSubsystem>() : nullptr;
	if (!Universe || !Clock)
	{
		return;
	}

	bool bRebuilt = false;
	if (Universe->GetCatalog().GetRevision() != BuiltCatalogRevision)
	{
		TArray<FString> Warnings;
		Ephemeris.Build(Universe->GetCatalog(), &Warnings);
		for (const FString& Warning : Warnings)
		{
			UE_LOG(LogRue, Warning, TEXT("Ephemeris: %s"), *Warning);
		}
		BuiltCatalogRevision = Universe->GetCatalog().GetRevision();
		bRebuilt = true;

		// N-body: only systems whose planets carry sourced state vectors (the Solar System).
		FString Error;
		if (!NBody.Build(Ephemeris, FRueNBodyConfig(), &Error))
		{
			UE_LOG(LogRue, Verbose, TEXT("N-body unavailable for this system: %s"), *Error);
		}
		// Tables bind to a body whose parent is the table's centre.
		TableBindings.Reset();
		for (const FRueEphemerisTable& Table : Universe->GetEphemerisTables())
		{
			const int32 Index = Ephemeris.FindIndex(Table.GetBody());
			const int32 Parent = Index != INDEX_NONE ? Ephemeris.GetParentIndex(Index) : INDEX_NONE;
			if (Parent != INDEX_NONE && Ephemeris.GetRecord(Parent).Id == Table.GetCenter())
			{
				TableBindings.Emplace(Index, &Table);
			}
		}
		EclipseSource = FRueEclipseSource();
		EclipseGrounds.Reset();
		ActivePathSearchFromS = 1.0;
		ActivePathSearchToS = 0.0;
		ActivePathCandidates.Reset();
		for (const TPair<int32, const FRueEphemerisTable*>& Binding : TableBindings)
		{
			if (EclipseSource.Initialize(Ephemeris, *Binding.Value))
			{
				break;
			}
		}
	}

	const double Now = Clock->GetClock().GetSecondsSinceJ2000();
	// While the N-body model catches up, progress once per engine frame (several callers read states
	// each frame; each would otherwise spend a full step budget).
	const bool bCatchUpDue = bNBodyCatchingUp && GFrameCounter != LastEvaluationFrame;
	if (bRebuilt || !bHasStates || Now != StatesTime || StatesMode != GravityMode || bCatchUpDue)
	{
		LastEvaluationFrame = GFrameCounter;
		TArray<FRueStateOverride> Overrides;
		BuildOverrides(Now, Overrides, &bStatesFromNBody, NBodyStepBudgetPerEvaluation, &bNBodyCatchingUp);
		Ephemeris.Evaluate(Now, States, Overrides);
		StatesMode = GravityMode;
		StatesTime = Now;
		bHasStates = true;
		++EvaluationCount;
	}
}

void URueSimulationSubsystem::BuildOverrides(double TimeSecondsSinceJ2000, TArray<FRueStateOverride>& OutOverrides, bool* bOutNBodyUsed,
	int64 MaxNBodySteps, bool* bOutNBodyCatchingUp)
{
	OutOverrides.Reset();
	bool bNBodyUsed = false;
	bool bCatchingUp = false;
	TArray<FVector3d> Positions, Velocities;
	if (GravityMode == ERueGravityMode::NBody && NBody.IsInRange(TimeSecondsSinceJ2000))
	{
		if (NBody.Evaluate(TimeSecondsSinceJ2000, Positions, Velocities, MaxNBodySteps))
		{
			const TConstArrayView<int32> Indices = NBody.GetEphemerisIndices();
			for (int32 Body = 1; Body < Indices.Num(); ++Body)
			{
				OutOverrides.Add({ Indices[Body], Positions[Body], Velocities[Body], ERueStateSource::NBody });
			}
			bNBodyUsed = true;
		}
		else
		{
			bCatchingUp = true;
		}
	}
	// Tables are added last: the ephemeris applies the last override for a body.
	for (const TPair<int32, const FRueEphemerisTable*>& Binding : TableBindings)
	{
		FRueStateOverride& Override = OutOverrides.AddDefaulted_GetRef();
		if (Binding.Value->Evaluate(TimeSecondsSinceJ2000, Override.PositionRelativeToParentM, Override.VelocityRelativeToParentMPerS))
		{
			Override.Index = Binding.Key;
			Override.Source = ERueStateSource::Table;
		}
		else
		{
			OutOverrides.Pop();
		}
	}
	if (bOutNBodyUsed)
	{
		*bOutNBodyUsed = bNBodyUsed;
	}
	if (bOutNBodyCatchingUp)
	{
		*bOutNBodyCatchingUp = bCatchingUp;
	}
}

void URueSimulationSubsystem::SetGravityMode(ERueGravityMode Mode)
{
	if (Mode != GravityMode)
	{
		GravityMode = Mode;
		UE_LOG(LogRue, Log, TEXT("Gravity mode: %s"), LexToString(Mode));
	}
}

bool URueSimulationSubsystem::IsNBodyAvailable()
{
	Refresh();
	return NBody.IsValid();
}

const FRueNBodyEphemeris& URueSimulationSubsystem::GetNBody()
{
	Refresh();
	return NBody;
}

const FRueEclipseSource& URueSimulationSubsystem::GetEclipseSource()
{
	Refresh();
	return EclipseSource;
}

const FRueSolarEclipseGround& URueSimulationSubsystem::GetSolarEclipseGround(const FRueEclipse& Eclipse)
{
	Refresh();
	const int64 Key = FMath::RoundToInt64(Eclipse.GreatestSecondsSinceJ2000);
	if (const FRueSolarEclipseGround* Cached = EclipseGrounds.Find(Key))
	{
		return *Cached;
	}
	FRueSolarEclipseGround Ground;
	const UGameInstance* GameInstance = GetWorld() ? GetWorld()->GetGameInstance() : nullptr;
	const URueUniverseSubsystem* Universe = GameInstance ? GameInstance->GetSubsystem<URueUniverseSubsystem>() : nullptr;
	if (Universe && EclipseSource.IsValid() && Eclipse.Kind == ERueEclipseKind::Solar)
	{
		const FRueLeapSecondTable& Leap = Universe->GetLeapSeconds();
		Ground = Rue::EclipseGround::Compute(Eclipse,
			[this](double T, FVector3d& Sun, FVector3d& Moon) { return EclipseSource.GetApparentPositions(T, Sun, Moon); },
			[&Leap](double Tdb, double& OutUt1, bool& bOutEstimated)
			{
				double TtMinusUtc = 0.0;
				if (!Leap.TtMinusUtcS(Tdb, TtMinusUtc, bOutEstimated))
				{
					return false;
				}
				OutUt1 = Tdb - TtMinusUtc; // UT1 ~ UTC (|UT1 - UTC| < 0.9 s)
				return true;
			},
			EclipseSource.GetBodies());
	}
	return EclipseGrounds.Add(Key, MoveTemp(Ground));
}

const FRueSolarEclipseGround* URueSimulationSubsystem::FindActiveEclipsePath(double Time)
{
	Refresh();
	if (!EclipseSource.IsValid() || !FMath::IsFinite(Time))
	{
		return nullptr;
	}
	if (Time < ActivePathSearchFromS || Time > ActivePathSearchToS)
	{
		// Search a window of whole days around Time once; within it, only the cached candidates are checked. Every search
		// samples the whole days from J2000.0 (Rue::Eclipses::Find), so this one finds the greatest instants the EVENTS tab
		// and rue.Eclipses list and shares the ground circumstances cached under them: Go on an eclipse computes no second
		// ground track (F103).
		constexpr double DayS = 86400.0;
		ActivePathSearchFromS = FMath::FloorToDouble(Time / DayS) * DayS - DayS;
		ActivePathSearchToS = ActivePathSearchFromS + 3.0 * DayS;
		ActivePathCandidates.Reset();
		for (const FRueEclipse& Eclipse : EclipseSource.Find(ActivePathSearchFromS - DayS, ActivePathSearchToS + DayS))
		{
			if (Eclipse.Kind == ERueEclipseKind::Solar && GetSolarEclipseGround(Eclipse).bCentral)
			{
				ActivePathCandidates.Add(FMath::RoundToInt64(Eclipse.GreatestSecondsSinceJ2000));
			}
		}
	}
	for (const int64 Key : ActivePathCandidates)
	{
		const FRueSolarEclipseGround* Ground = EclipseGrounds.Find(Key);
		if (Ground && Ground->CentralLineTimes.Num() > 1 && Time >= Ground->CentralLineTimes[0] - 1800.0 && Time <= Ground->CentralLineTimes.Last() + 1800.0)
		{
			return Ground;
		}
	}
	return nullptr;
}

const FRueEphemerisTable* URueSimulationSubsystem::FindTableFor(int32 EphemerisIndex)
{
	Refresh();
	for (const TPair<int32, const FRueEphemerisTable*>& Binding : TableBindings)
	{
		if (Binding.Key == EphemerisIndex)
		{
			return Binding.Value;
		}
	}
	return nullptr;
}

const TArray<FRueBodyState>& URueSimulationSubsystem::GetStates()
{
	Refresh();
	return States;
}

const FRueEphemeris& URueSimulationSubsystem::GetEphemeris()
{
	Refresh();
	return Ephemeris;
}

const FRueBodyState* URueSimulationSubsystem::FindState(const FRueObjectId& Id)
{
	Refresh();
	const int32 Index = Ephemeris.FindIndex(Id);
	return States.IsValidIndex(Index) ? &States[Index] : nullptr;
}
