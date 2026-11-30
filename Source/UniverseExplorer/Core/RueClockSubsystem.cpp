#include "Core/RueClockSubsystem.h"

#include "Core/RueSettings.h"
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
	UE_LOG(LogRue, Log, TEXT("Simulation clock started at %s, rate %.17g"),
		*FRueSimulationClock::FormatTdbCalendar(Clock.GetSecondsSinceJ2000()), Clock.GetRate());
}

void URueClockSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	HandleResult(TEXT("Tick"), Clock.Tick(static_cast<double>(DeltaTime)));
}

TStatId URueClockSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(URueClockSubsystem, STATGROUP_Tickables);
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
