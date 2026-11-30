#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Simulation/RueEphemeris.h"
#include "RueSimulationSubsystem.generated.h"

/**
 * Simulation scheduler for a game world (TIME_GRAVITY_AND_ROTATION.md "Scheduling").
 * States are evaluated analytically and only when the simulation time changes or the catalog is
 * reloaded; nothing ticks per object. Consumers (rendering, UI) read the cached states.
 */
UCLASS()
class UNIVERSEEXPLORER_API URueSimulationSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	/** States at the current clock time (re-evaluated on demand when time or catalog changed). */
	const TArray<FRueBodyState>& GetStates();

	const FRueEphemeris& GetEphemeris();

	/** State of one body, or nullptr. */
	const FRueBodyState* FindState(const FRueObjectId& Id);

	/** Time of the cached states, seconds since J2000 (TDB). */
	double GetStatesTime() const { return StatesTime; }

	/** Number of evaluations performed (diagnostics / tests of the on-demand policy). */
	int32 GetEvaluationCount() const { return EvaluationCount; }

	/** Catalog revision the ephemeris was last built from (changes when catalogs are loaded). */
	uint32 GetCatalogRevision() const { return BuiltCatalogRevision; }

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	void Refresh();

	FRueEphemeris Ephemeris;
	TArray<FRueBodyState> States;
	uint32 BuiltCatalogRevision = MAX_uint32;
	double StatesTime = 0.0;
	bool bHasStates = false;
	int32 EvaluationCount = 0;
};
