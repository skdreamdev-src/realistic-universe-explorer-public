#pragma once

#include "CoreMinimal.h"

/**
 * Deterministic pseudo-random numbers for procedural generation (M6, RUE-013).
 *
 * SplitMix64 (Steele, Lea & Flood 2014; reference outputs checked in the tests). The integer
 * sequence is fully specified and platform independent. Derived doubles use only IEEE arithmetic
 * plus std log/sqrt/cos/pow, so results are bit-identical for the same build and platform; across
 * compilers, transcendental functions may differ in the last bit (see ADR-022).
 *
 * Independent sub-streams (star, planet k, moon j of planet k, ...) are derived by hashing
 * (seed, purpose, index), so adding a planet never changes the ones generated before it.
 */
class UNIVERSEEXPLORER_API FRueRandom
{
public:
	explicit FRueRandom(uint64 InState) : State(InState) {}

	/** Next 64-bit output (SplitMix64). */
	uint64 NextUInt64();

	/** Uniform in [0, 1), 53-bit resolution. */
	double Uniform();
	/** Uniform in [Min, Max). */
	double Range(double Min, double Max);
	/** Log-uniform in [Min, Max) (Min > 0). */
	double LogUniform(double Min, double Max);
	/** Power-law density p(x) ~ x^-Alpha on [Min, Max) by inverse transform. */
	double PowerLaw(double Min, double Max, double Alpha);
	/** Rayleigh distribution with scale Sigma. */
	double Rayleigh(double Sigma);
	/** Bernoulli trial. */
	bool Chance(double Probability);
	/**
	 * Poisson(Mean) truncated to [0, Max] (inverse transform over the renormalised CDF). Only the terms that can
	 * change the total are tabulated (14 for Mean 0.3, 146 for Mean 63.999, rather than Max + 1), with the same draws
	 * as the full table.
	 */
	int32 PoissonTruncated(double Mean, int32 Max);
	/** Index drawn with probability proportional to Weights (all >= 0, sum > 0). */
	int32 Weighted(TConstArrayView<double> Weights);

	/** Seed of an independent sub-stream. */
	static uint64 DeriveSeed(uint64 Seed, uint64 Purpose, uint64 Index = 0);

	/** SplitMix64 finaliser (a good 64-bit mixing function). */
	static uint64 Mix(uint64 Value);

private:
	uint64 State;
};
