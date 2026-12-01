#pragma once

#include "CoreMinimal.h"

class FRueEphemeris;

/**
 * Selective N-body gravity (RUE-018, TIME_GRAVITY_AND_ROTATION.md phase 3; ADR-026).
 *
 * Integrated together, in the barycentric ecliptic-J2000 frame, with a fixed-step 4th-order
 * symplectic integrator (Yoshida 1990):
 * - the root star;
 * - its children that carry a sourced J2000 state vector (the planets' system barycentres, from JPL Horizons);
 * - their own children that carry a state vector (the Moon). A planet whose satellites are
 *   integrated is placed off its system barycentre by their GM-weighted offsets, so Earth and the
 *   Moon move as separate bodies (treating the Earth-Moon barycentre as one point costs ~4" in 27 years).
 * Other satellites keep their Kepler or tabulated models relative to their parent. Pure numerical
 * code: no Actors, no world.
 */
namespace Rue::NBody
{
	/** Positions (m) and velocities (m/s) of every integrated body, same order as the GM array. */
	struct FSystemState
	{
		TArray<FVector3d> PositionM;
		TArray<FVector3d> VelocityMPerS;
	};

	/**
	 * Accelerations (m/s^2): Newtonian pairwise gravity, plus, when bRelativity is set, the
	 * post-Newtonian (Schwarzschild) correction of body 0 (the star) on every other body:
	 * a = GM / (c^2 r^3) * ((4 GM / r - v^2) r + 4 (r . v) v), r and v relative to the star.
	 * The velocity in that term is taken at the middle of a kick of length KickS (v + a_N KickS / 2):
	 * in a drift-kick step the stored velocity lags the positions by half a kick, which otherwise
	 * builds a first-order error (Mercury drifts by ~1,000" in 27 years at a 0.25-day step).
	 * OutAccelerationMPerS2 must have one element per body.
	 */
	UNIVERSEEXPLORER_API void ComputeAccelerations(TConstArrayView<double> GmM3S2, const FSystemState& State, bool bRelativity, double KickS,
		TArrayView<FVector3d> OutAccelerationMPerS2);

	/** One 4th-order Yoshida (drift-kick) step of length Dt (s); Dt may be negative. */
	UNIVERSEEXPLORER_API void StepYoshida4(TConstArrayView<double> GmM3S2, FSystemState& State, double DtS, bool bRelativity);

	/** Newtonian total energy times G (m^5/s^4): sum 0.5 mu v^2 - sum mu_i mu_j / r_ij. */
	UNIVERSEEXPLORER_API double EnergyTimesG(TConstArrayView<double> GmM3S2, const FSystemState& State);
	/** Total angular momentum times G (m^5/s^2): sum mu r x v. */
	UNIVERSEEXPLORER_API FVector3d AngularMomentumTimesG(TConstArrayView<double> GmM3S2, const FSystemState& State);
}

/** Integration settings. The defaults are the shipped gravity mode (validated against Horizons). */
struct FRueNBodyConfig
{
	/** Fixed step (s): 0.125 d gives Mercury ~700 steps per orbit (~1" in 27 years against Horizons). */
	double StepS = 0.125 * 86400.0;
	/** A checkpoint is kept every N steps (10 d), so any time costs at most N steps from a checkpoint. */
	int32 StepsPerCheckpoint = 80;
	/** Supported span either side of the initial epoch (s): 500 Julian years. Outside it the Kepler model is used. */
	double MaxRangeS = 500.0 * 31557600.0;
	/** Include the star's post-Newtonian term (perihelion advance; 43"/century for Mercury). */
	bool bRelativity = true;
};

/**
 * N-body ephemeris over the catalog's planets (and the Moon). Results are a deterministic function of
 * time: the state at T is always reached by the same sequence of full steps from the epoch (through
 * cached checkpoints) plus one final partial step, whatever times were evaluated before.
 */
class UNIVERSEEXPLORER_API FRueNBodyEphemeris
{
public:
	/**
	 * Selects the root star (first primary star), its children with state vectors and their children
	 * with state vectors, all at a common epoch, and converts the states to the barycentre. Fails when
	 * no planet qualifies, GMs are missing or inconsistent, or epochs differ.
	 */
	bool Build(const FRueEphemeris& Ephemeris, const FRueNBodyConfig& Config, FString* OutError = nullptr);

	bool IsValid() const { return Gm.Num() >= 2; }

	/** True when T lies within the supported span. */
	bool IsInRange(double TimeSecondsSinceJ2000) const;

	/**
	 * States relative to each body's parent at T (the star's own entry is zero). Integrating to T may
	 * need many steps after a jump: MaxNewSteps bounds the steps taken by this call; when more are
	 * needed, progress is kept (checkpoints extend towards T) and false is returned, so a caller can
	 * use another model this frame. Also false outside the range or when invalid.
	 */
	bool Evaluate(double TimeSecondsSinceJ2000, TArray<FVector3d>& OutRelativePositionM, TArray<FVector3d>& OutRelativeVelocityMPerS,
		int64 MaxNewSteps = MAX_int64) const;

	/** Barycentric state at T (all bodies, star included); same budget rule as Evaluate. */
	bool EvaluateBarycentric(double TimeSecondsSinceJ2000, Rue::NBody::FSystemState& OutState, int64 MaxNewSteps = MAX_int64) const;

	/** Ephemeris index of integrated body i (0 = the star). */
	TConstArrayView<int32> GetEphemerisIndices() const { return EphemerisIndices; }
	/** Integrated parent of body i (INDEX_NONE for the star, 0 for planets). */
	TConstArrayView<int32> GetParentBodies() const { return ParentBodies; }
	/** GM of each integrated body; a planet with integrated satellites carries its own GM only. */
	TConstArrayView<double> GetGravitationalParameters() const { return Gm; }
	double GetEpochSecondsSinceJ2000() const { return EpochS; }
	const FRueNBodyConfig& GetConfig() const { return Config; }

	/** Diagnostics: total full steps integrated so far (cache misses cost steps). */
	int64 GetStepsIntegrated() const { return StepsIntegrated; }

private:
	/** Integrates to TargetStep within the budget; false (with progress kept) when it would exceed it. */
	bool AdvanceTo(int32 Direction, int64 TargetStep, int64 MaxNewSteps, Rue::NBody::FSystemState& OutState) const;

	FRueNBodyConfig Config;
	TArray<int32> EphemerisIndices;
	TArray<int32> ParentBodies;
	TArray<double> Gm;
	double EpochS = 0.0;
	Rue::NBody::FSystemState Initial;

	/** Checkpoints [0] = initial state, [k] = state after k * StepsPerCheckpoint steps, per direction (0 forward, 1 backward). */
	mutable TArray<Rue::NBody::FSystemState> Checkpoints[2];
	/** Last evaluated full-step state per direction (fast path for time moving one way). */
	mutable Rue::NBody::FSystemState Cursor[2];
	mutable int64 CursorStep[2] = { -1, -1 };
	mutable int64 StepsIntegrated = 0;
};
