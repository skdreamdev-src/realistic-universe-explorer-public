#include "Procedural/RueRandom.h"

#include <cmath>

uint64 FRueRandom::Mix(uint64 Value)
{
	Value = (Value ^ (Value >> 30)) * 0xBF58476D1CE4E5B9ull;
	Value = (Value ^ (Value >> 27)) * 0x94D049BB133111EBull;
	return Value ^ (Value >> 31);
}

uint64 FRueRandom::NextUInt64()
{
	State += 0x9E3779B97F4A7C15ull;
	return Mix(State);
}

double FRueRandom::Uniform()
{
	return static_cast<double>(NextUInt64() >> 11) * (1.0 / 9007199254740992.0); // 2^-53
}

double FRueRandom::Range(double Min, double Max)
{
	return Min + (Max - Min) * Uniform();
}

double FRueRandom::LogUniform(double Min, double Max)
{
	return Min * std::exp(std::log(Max / Min) * Uniform());
}

double FRueRandom::PowerLaw(double Min, double Max, double Alpha)
{
	const double U = Uniform();
	if (std::abs(Alpha - 1.0) < 1.0e-12)
	{
		return Min * std::exp(std::log(Max / Min) * U);
	}
	const double OneMinusAlpha = 1.0 - Alpha;
	const double A = std::pow(Min, OneMinusAlpha);
	const double B = std::pow(Max, OneMinusAlpha);
	return std::pow(A + U * (B - A), 1.0 / OneMinusAlpha);
}

double FRueRandom::Rayleigh(double Sigma)
{
	return Sigma * std::sqrt(-2.0 * std::log(1.0 - Uniform()));
}

bool FRueRandom::Chance(double Probability)
{
	return Uniform() < Probability;
}

int32 FRueRandom::PoissonTruncated(double Mean, int32 Max)
{
	if (Max <= 0 || !(Mean > 0.0))
	{
		return 0;
	}
	// p(k) = e^-m m^k / k!, renormalised over 0..Max.
	TArray<double, TInlineAllocator<32>> Weights;
	double Term = std::exp(-Mean);
	for (int32 K = 0; K <= Max; ++K)
	{
		Weights.Add(Term);
		Term *= Mean / static_cast<double>(K + 1);
	}
	return Weighted(Weights);
}

int32 FRueRandom::Weighted(TConstArrayView<double> Weights)
{
	double Total = 0.0;
	for (const double Weight : Weights)
	{
		Total += Weight;
	}
	double Target = Uniform() * Total;
	for (int32 Index = 0; Index < Weights.Num(); ++Index)
	{
		Target -= Weights[Index];
		if (Target < 0.0)
		{
			return Index;
		}
	}
	return Weights.Num() - 1; // rounding at the very end of the range
}

uint64 FRueRandom::DeriveSeed(uint64 Seed, uint64 Purpose, uint64 Index)
{
	return Mix(Mix(Seed ^ 0x5851F42D4C957F2Dull) ^ Mix(Purpose * 0xD6E8FEB86659FD93ull + Index));
}
