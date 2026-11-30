#include "Simulation/RueSimulationSubsystem.h"

#include "Core/RueClockSubsystem.h"
#include "Core/RueUniverseSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "UniverseExplorer.h"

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
	}

	const double Now = Clock->GetClock().GetSecondsSinceJ2000();
	if (bRebuilt || !bHasStates || Now != StatesTime)
	{
		Ephemeris.Evaluate(Now, States);
		StatesTime = Now;
		bHasStates = true;
		++EvaluationCount;
	}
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
