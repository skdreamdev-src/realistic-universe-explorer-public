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
	// p(k) = e^-m m^k / k!, renormalised over 0..Max, drawn by walking the terms as Weighted does. Every star ID of the
	// galaxy depends on these draws, so they must stay those of the full Max + 1 term table, while a cell expecting
	// 0.01 stars should not compute 2049 terms. Past the mode the terms only fall: once the next one is below 2^-60
	// of the running total, it and every later one are below half an ulp of the total and leave it unchanged, so the
	// table stops there. Only when rounding carries the walk past the table (a uniform within a few ulps of 1) does it
	// continue through the remaining terms, computed and subtracted exactly as the full table would.
	constexpr double NegligibleFraction = 1.0 / 1152921504606846976.0; // 2^-60
	TArray<double, TInlineAllocator<64>> Weights;
	double Total = 0.0;
	double Term = std::exp(-Mean);
	int32 Next = 0; // index of Term
	while (Next <= Max)
	{
		Weights.Add(Term);
		Total += Term;
		Term *= Mean / static_cast<double>(Next + 1);
		++Next;
		if (Term == 0.0 || (static_cast<double>(Next) >= Mean && Term < Total * NegligibleFraction))
		{
			break;
		}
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
	for (; Next <= Max && Term != 0.0; ++Next)
	{
		Target -= Term;
		if (Target < 0.0)
		{
			return Next;
		}
		Term *= Mean / static_cast<double>(Next + 1);
	}
	return Max; // rounding at the very end of the range (the full table's last index)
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
