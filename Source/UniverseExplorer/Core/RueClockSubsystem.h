#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineBaseTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "Core/RueSimulationClock.h"
#include "RueClockSubsystem.generated.h"

/**
 * Owns the single authoritative simulation clock of a game world and advances it once per frame.
 * Celestial objects never tick themselves. Consumers read the time or listen for discontinuities.
 *
 * The clock advances before any actor ticks (FWorldDelegates::OnWorldPreActorTick), so the camera pawn
 * (TG_PrePhysics) and the views (TG_PostUpdateWork) place everything at the same time within a frame.
 * Until M15 it was a tickable subsystem: those tick between TG_PostPhysics and TG_PostUpdateWork, so the
 * pawn placed the camera and the ship one clock step before the views drew the bodies. At 1 s/s that left
 * a landed ship about 1.5 km off the Moon's drawn terrain (the Moon moves about 30 km/s), and at high
 * rates orbit views were off-centre by a body's motion per frame.
 */
UCLASS()
class UNIVERSEEXPLORER_API URueClockSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnTimeDiscontinuity, double /*NewSecondsSinceJ2000*/);
	DECLARE_MULTICAST_DELEGATE(FOnClockTicked);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	const FRueSimulationClock& GetClock() const { return Clock; }

	/**
	 * Runs a user-facing control on the clock, e.g.
	 *   Subsystem->ApplyControl(TEXT("Pause"), [](FRueSimulationClock& C) { C.Pause(); return ERueClockResult::Ok; });
	 * Rejected inputs and limit hits are logged, and discontinuities are broadcast.
	 */
	ERueClockResult ApplyControl(const TCHAR* ControlName, TFunctionRef<ERueClockResult(FRueSimulationClock&)> Control);

	/** Broadcast when time jumps (set, reset, limit reached) rather than flowing. */
	FOnTimeDiscontinuity OnTimeDiscontinuity;

	/**
	 * Broadcast once per world tick right after the clock's step (also while the clock is paused), before any actor ticks.
	 * Input handlers run in the player controller's tick: a listener that places things from the states (the camera pawn)
	 * brings them to the frame's time here, so those handlers never read the previous frame's pose.
	 */
	FOnClockTicked OnClockTicked;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	void HandleResult(const TCHAR* Context, ERueClockResult Result);
	/** Advances the clock by the world's (clamped, dilated) frame time, then broadcasts OnClockTicked; not called while the world is paused. */
	void HandlePreActorTick(UWorld* TickedWorld, ELevelTick TickType, float DeltaSeconds);

	FRueSimulationClock Clock;
	FDelegateHandle PreActorTickHandle;
	uint64 LastDiscontinuityCount = 0;
};
