#include "Core/RueClockSubsystem.h"

#include "Core/RueSettings.h"
#include "Engine/World.h"
#include "UniverseExplorer.h"

void URueClockSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	FString ConfigError;
	if (!Clock.Configure(GetDefault<URueSettings>()->MakeClockConfig(), &ConfigError))
	{
		UE_LOG(LogRue, Error, TEXT("Invalid clock settings (%s); using built-in defaults"), *ConfigError);
	}
	LastDiscontinuityCount = Clock.GetDiscontinuityCount();
	PreActorTickHandle = FWorldDelegates::OnWorldPreActorTick.AddUObject(this, &URueClockSubsystem::HandlePreActorTick);
	UE_LOG(LogRue, Log, TEXT("Simulation clock started at %s, rate %.17g"),
		*FRueSimulationClock::FormatTdbCalendar(Clock.GetSecondsSinceJ2000()), Clock.GetRate());
}

void URueClockSubsystem::Deinitialize()
{
	FWorldDelegates::OnWorldPreActorTick.Remove(PreActorTickHandle);
	PreActorTickHandle.Reset();
	Super::Deinitialize();
}

void URueClockSubsystem::HandlePreActorTick(UWorld* TickedWorld, ELevelTick TickType, float DeltaSeconds)
{
	if (TickedWorld != GetWorld() || TickType == LEVELTICK_TimeOnly)
	{
		return;
	}
	HandleResult(TEXT("Tick"), Clock.Tick(static_cast<double>(DeltaSeconds)));
	OnClockTicked.Broadcast();
}

ERueClockResult URueClockSubsystem::ApplyControl(const TCHAR* ControlName, TFunctionRef<ERueClockResult(FRueSimulationClock&)> Control)
{
	const ERueClockResult Result = Control(Clock);
	HandleResult(ControlName, Result);
	return Result;
}

bool URueClockSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void URueClockSubsystem::HandleResult(const TCHAR* Context, ERueClockResult Result)
{
	if (Result == ERueClockResult::ReachedTimeLimit)
	{
		UE_LOG(LogRue, Warning, TEXT("Clock %s: reached the supported time limit at %s; clock paused"),
			Context, *FRueSimulationClock::FormatTdbCalendar(Clock.GetSecondsSinceJ2000()));
	}
	else if (Result != ERueClockResult::Ok)
	{
		UE_LOG(LogRue, Warning, TEXT("Clock %s rejected: %s"), Context, LexToString(Result));
	}

	if (Clock.GetDiscontinuityCount() != LastDiscontinuityCount)
	{
		LastDiscontinuityCount = Clock.GetDiscontinuityCount();
		OnTimeDiscontinuity.Broadcast(Clock.GetSecondsSinceJ2000());
	}
}
