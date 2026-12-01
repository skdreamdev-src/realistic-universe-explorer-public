#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Simulation/RueEphemeris.h"
#include "Simulation/RueEclipseGround.h"
#include "Simulation/RueEclipses.h"
#include "Simulation/RueNBody.h"
#include "RueSimulationSubsystem.generated.h"

class FRueEphemerisTable;

/** How the planets move (design board "Simulation settings: gravity mode"; ADR-026). */
enum class ERueGravityMode : uint8
{
	/** Two-body Kepler orbits from the catalog ("Normal"). */
	Kepler,
	/** Selective N-body: the star and planets integrated together (RUE-018). */
	NBody
};

UNIVERSEEXPLORER_API const TCHAR* LexToString(ERueGravityMode Mode);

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

	/** Selects the gravity model; states are re-evaluated on the next read. */
	void SetGravityMode(ERueGravityMode Mode);
	ERueGravityMode GetGravityMode() const { return GravityMode; }

	/** True when the loaded system can be integrated (its planets carry sourced state vectors). */
	bool IsNBodyAvailable();
	/** True when the cached states came from the N-body model (mode on, system supported, time in range). */
	bool AreStatesFromNBody() const { return bStatesFromNBody; }
	/** True when N-body mode is on and in range but the integrator is still catching up after a time jump (Kepler shown meanwhile). */
	bool IsNBodyCatchingUp() const { return bNBodyCatchingUp; }

	/** Integration steps allowed per state evaluation (frame) before falling back to Kepler for that frame (~10 ms). */
	static constexpr int64 NBodyStepBudgetPerEvaluation = 3000;
	/** The N-body model for the loaded system (invalid when unavailable). */
	const FRueNBodyEphemeris& GetNBody();

	/** Eclipse predictions for the loaded system (invalid when it has no tabulated moon, e.g. procedural systems). */
	const FRueEclipseSource& GetEclipseSource();

	/**
	 * M10: where a solar eclipse is seen on the ground (greatest-eclipse point, magnitude, central
	 * duration, path width, central line); computed once per eclipse. Invalid (bValid false) for lunar
	 * eclipses and before 1972 (no UTC, so no UT1 for Earth's rotation).
	 */
	const FRueSolarEclipseGround& GetSolarEclipseGround(const FRueEclipse& Eclipse);
	/** M10: the central eclipse whose shadow is on the ground at Time (within its central line, +/- 30 min), or nullptr. */
	const FRueSolarEclipseGround* FindActiveEclipsePath(double TimeSecondsSinceJ2000);

	/** Tabulated ephemeris bound to a body of the loaded system, or nullptr. */
	const FRueEphemerisTable* FindTableFor(int32 EphemerisIndex);

	/**
	 * Parent-relative overrides for any time: N-body states when the mode is on (within MaxNBodySteps),
	 * then tabulated ephemerides, which take precedence inside their span. Used by Refresh and event searches.
	 */
	void BuildOverrides(double TimeSecondsSinceJ2000, TArray<FRueStateOverride>& OutOverrides, bool* bOutNBodyUsed = nullptr,
		int64 MaxNBodySteps = MAX_int64, bool* bOutNBodyCatchingUp = nullptr);

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	void Refresh();

	FRueEphemeris Ephemeris;
	FRueNBodyEphemeris NBody;
	/** Ephemeris index -> table (game-instance owned, stable for the session). */
	TArray<TPair<int32, const FRueEphemerisTable*>> TableBindings;
	FRueEclipseSource EclipseSource;
	/** M10: ground circumstances per eclipse (key: greatest instant, whole seconds), and the window last searched for an active path. */
	TMap<int64, FRueSolarEclipseGround> EclipseGrounds;
	double ActivePathSearchFromS = 1.0;
	double ActivePathSearchToS = 0.0;
	TArray<int64> ActivePathCandidates;
	ERueGravityMode GravityMode = ERueGravityMode::Kepler;
	ERueGravityMode StatesMode = ERueGravityMode::Kepler;
	bool bStatesFromNBody = false;
	bool bNBodyCatchingUp = false;
	uint64 LastEvaluationFrame = MAX_uint64;
	TArray<FRueBodyState> States;
	uint32 BuiltCatalogRevision = MAX_uint32;
	double StatesTime = 0.0;
	bool bHasStates = false;
	int32 EvaluationCount = 0;
};
