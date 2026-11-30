#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Core/RueSimulationClock.h"
#include "RueClockSubsystem.generated.h"

/**
 * Owns the single authoritative simulation clock of a game world and advances it once per frame.
 * Celestial objects never tick themselves. Consumers read the time or listen for discontinuities.
 */
UCLASS()
class UNIVERSEEXPLORER_API URueClockSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnTimeDiscontinuity, double /*NewSecondsSinceJ2000*/);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	const FRueSimulationClock& GetClock() const { return Clock; }

	/**
	 * Runs a user-facing control on the clock, e.g.
	 *   Subsystem->ApplyControl(TEXT("Pause"), [](FRueSimulationClock& C) { C.Pause(); return ERueClockResult::Ok; });
	 * Rejected inputs and limit hits are logged, and discontinuities are broadcast.
	 */
	ERueClockResult ApplyControl(const TCHAR* ControlName, TFunctionRef<ERueClockResult(FRueSimulationClock&)> Control);

	/** Broadcast when time jumps (set, reset, limit reached) rather than flowing. */
	FOnTimeDiscontinuity OnTimeDiscontinuity;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	void HandleResult(const TCHAR* Context, ERueClockResult Result);

	FRueSimulationClock Clock;
	uint64 LastDiscontinuityCount = 0;
};
