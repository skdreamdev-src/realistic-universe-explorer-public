#include "Procedural/RueStellarEvolution.h"

#include "Astronomy/RueUnits.h"
#include "Procedural/RueRandom.h"
#include "Procedural/RueStarSystemGenerator.h"

#include <cmath>

namespace
{
	constexpr double SunTemperatureK = 5772.0;      // IAU 2015 Resolution B3
	constexpr double SolarMassParameter = 1.3271244e20; // IAU 2015 Resolution B3 (m^3 s^-2)
	constexpr double SolarRadiusM = 6.957e8;        // IAU 2015 Resolution B3
	constexpr int32 MaxRedraws = 16;

	/** Standard normal deviate (Box-Muller; two uniforms). */
	double Gaussian(FRueRandom& Random)
	{
		const double U1 = FMath::Max(Random.Uniform(), 1.0e-300);
		const double U2 = Random.Uniform();
		return std::sqrt(-2.0 * std::log(U1)) * std::cos(UE_DOUBLE_TWO_PI * U2);
	}

	/** Integral of m^-Alpha over [A, B]. */
	double PowerLawIntegral(double A, double B, double Alpha)
	{
		if (!(B > A))
		{
			return 0.0;
		}
		if (FMath::IsNearlyEqual(Alpha, 1.0))
		{
			return std::log(B / A);
		}
		return (std::pow(B, 1.0 - Alpha) - std::pow(A, 1.0 - Alpha)) / (1.0 - Alpha);
	}

	/** Segment i of the cooling table with Age(i) <= AgeGyr <= Age(i + 1), clamped to the ends. */
	int32 Segment(const TArray<FRueWhiteDwarfCoolingRow>& Rows, double AgeGyr)
	{
		int32 Lo = 0;
		int32 Hi = Rows.Num() - 1;
		if (AgeGyr <= Rows[0].AgeGyr)
		{
			return 0;
		}
		if (AgeGyr >= Rows[Hi].AgeGyr)
		{
			return Hi - 1;
		}
		while (Hi - Lo > 1)
		{
			const int32 Mid = (Lo + Hi) / 2;
			if (Rows[Mid].AgeGyr <= AgeGyr)
			{
				Lo = Mid;
			}
			else
			{
				Hi = Mid;
			}
		}
		return Lo;
	}

	/** A row field interpolated linearly in log age (clamped to the table). */
	template <typename FieldType>
	double Interpolate(const TArray<FRueWhiteDwarfCoolingRow>& Rows, double AgeGyr, FieldType Field)
	{
		const int32 I = Segment(Rows, AgeGyr);
		const double X0 = std::log(Rows[I].AgeGyr);
		const double X1 = std::log(Rows[I + 1].AgeGyr);
		const double T = FMath::Clamp((std::log(FMath::Max(AgeGyr, 1.0e-300)) - X0) / (X1 - X0), 0.0, 1.0);
		return Field(Rows[I]) + (Field(Rows[I + 1]) - Field(Rows[I])) * T;
	}

	/** Zero-temperature mass-radius shape [(M/Mch)^(-2/3) - (M/Mch)^(2/3)]^(1/2) (Nauenberg 1972). */
	double NauenbergShape(double MassSolar, double ChandrasekharMassSolar)
	{
		const double X = std::pow(MassSolar / ChandrasekharMassSolar, 2.0 / 3.0);
		return std::sqrt(FMath::Max(1.0 / X - X, 0.0));
	}

	/** Cooling ages (Gyr) a white dwarf from progenitor M can have today: the table start to (disc age - end of its giant phases). */
	bool CoolingSpan(const FRueEvolvedStarsProfile& Model, double InitialMassSolar, double& OutMinGyr, double& OutMaxGyr)
	{
		OutMinGyr = Model.Cooling[0].AgeGyr;
		const double Formed = (1.0 + Model.PostMainSequenceLifetimeFraction) * Rue::Evolution::MainSequenceLifetimeGyr(Model, InitialMassSolar);
		OutMaxGyr = FMath::Min(Model.DiskAgeGyr - Formed, Model.Cooling.Last().AgeGyr);
		return OutMaxGyr > OutMinGyr;
	}

	/** The part of CoolingSpan where log L lies in [LogLMin, LogLMax) (luminosity falls with age). */
	bool BandSpan(const FRueEvolvedStarsProfile& Model, double InitialMassSolar, double LogLMin, double LogLMax, double& OutMinGyr, double& OutMaxGyr)
	{
		double Min = 0.0, Max = 0.0;
		if (!CoolingSpan(Model, InitialMassSolar, Min, Max))
		{
			return false;
		}
		const double FinalMass = Rue::Evolution::WhiteDwarfMassSolar(Model, InitialMassSolar);
		OutMinGyr = FMath::Max(Min, Rue::Evolution::WhiteDwarfCoolingAgeGyr(Model, FinalMass, LogLMax));
		OutMaxGyr = FMath::Min(Max, Rue::Evolution::WhiteDwarfCoolingAgeGyr(Model, FinalMass, LogLMin));
		return OutMaxGyr > OutMinGyr;
	}

	/** Log-spaced progenitor cells over [MinProgenitorMassSolar, max progenitor], weighted by IMF x Span(cell centre). */
	template <typename SpanType>
	Rue::Evolution::FRueMassCells MakeCells(const FRueEvolvedStarsProfile& Model, SpanType Span)
	{
		Rue::Evolution::FRueMassCells Cells;
		const double LogLo = std::log(Rue::Evolution::MinProgenitorMassSolar);
		const double LogHi = std::log(Model.MaxWhiteDwarfProgenitorMassSolar);
		for (int32 Index = 0; Index < Rue::Evolution::ProgenitorCells; ++Index)
		{
			const double A = std::exp(LogLo + (LogHi - LogLo) * Index / Rue::Evolution::ProgenitorCells);
			const double B = std::exp(LogLo + (LogHi - LogLo) * (Index + 1) / Rue::Evolution::ProgenitorCells);
			const double Weight = PowerLawIntegral(A, B, Model.ImfSlope) * FMath::Max(Span(std::sqrt(A * B)), 0.0);
			if (Weight > 0.0)
			{
				Cells.MinSolar.Add(A);
				Cells.MaxSolar.Add(B);
				Cells.Weights.Add(Weight);
			}
		}
		return Cells;
	}
}

double FRueEvolvedStarsProfile::GiantLocalDensityPerPc3() const
{
	double Sum = 0.0;
	for (const FRueGiantLuminosityBin& Bin : GiantBins)
	{
		Sum += Bin.DensityPerPc3;
	}
	return Sum;
}

double Rue::Evolution::FRueMassCells::Total() const
{
	double Sum = 0.0;
	for (const double Weight : Weights)
	{
		Sum += Weight;
	}
	return Sum;
}

double Rue::Evolution::MainSequenceLifetimeGyr(const FRueEvolvedStarsProfile& Model, double MassSolar)
{
	return Model.SunMainSequenceLifetimeGyr * MassSolar / Rue::Procedural::MainSequenceLuminositySolar(MassSolar);
}

double Rue::Evolution::WhiteDwarfMassSolar(const FRueEvolvedStarsProfile& Model, double InitialMassSolar)
{
	return Model.InitialFinalMassSlope * InitialMassSolar + Model.InitialFinalMassInterceptSolar;
}

double Rue::Evolution::WhiteDwarfLogLuminositySolar(const FRueEvolvedStarsProfile& Model, double MassSolar, double CoolingAgeGyr)
{
	return Interpolate(Model.Cooling, CoolingAgeGyr, [](const FRueWhiteDwarfCoolingRow& Row) { return Row.LogLuminositySolar; })
		+ std::log10(MassSolar / Model.CoolingMassSolar);
}

double Rue::Evolution::WhiteDwarfCoolingAgeGyr(const FRueEvolvedStarsProfile& Model, double MassSolar, double LogLuminositySolar)
{
	const TArray<FRueWhiteDwarfCoolingRow>& Rows = Model.Cooling;
	const double Target = LogLuminositySolar - std::log10(MassSolar / Model.CoolingMassSolar);
	if (Target >= Rows[0].LogLuminositySolar)
	{
		return Rows[0].AgeGyr;
	}
	if (Target <= Rows.Last().LogLuminositySolar)
	{
		return Rows.Last().AgeGyr;
	}
	for (int32 I = 0; I + 1 < Rows.Num(); ++I)
	{
		if (Target <= Rows[I].LogLuminositySolar && Target > Rows[I + 1].LogLuminositySolar)
		{
			const double Fraction = (Rows[I].LogLuminositySolar - Target) / (Rows[I].LogLuminositySolar - Rows[I + 1].LogLuminositySolar);
			return std::exp(std::log(Rows[I].AgeGyr) + Fraction * (std::log(Rows[I + 1].AgeGyr) - std::log(Rows[I].AgeGyr)));
		}
	}
	return Rows.Last().AgeGyr;
}

double Rue::Evolution::WhiteDwarfRadiusSolar(const FRueEvolvedStarsProfile& Model, double MassSolar, double CoolingAgeGyr)
{
	const double LogG = Interpolate(Model.Cooling, CoolingAgeGyr, [](const FRueWhiteDwarfCoolingRow& Row) { return Row.LogSurfaceGravityCgs; });
	const double GravitySi = std::pow(10.0, LogG) * 1.0e-2;
	const double ReferenceRadiusSolar = std::sqrt(SolarMassParameter * Model.CoolingMassSolar / GravitySi) / SolarRadiusM;
	return ReferenceRadiusSolar * NauenbergShape(MassSolar, Model.ChandrasekharMassSolar) / NauenbergShape(Model.CoolingMassSolar, Model.ChandrasekharMassSolar);
}

Rue::Evolution::FRueMassCells Rue::Evolution::GiantProgenitorCells(const FRueEvolvedStarsProfile& Model)
{
	return MakeCells(Model, [&Model](double Mass)
	{
		const double Start = MainSequenceLifetimeGyr(Model, Mass);
		const double End = FMath::Min(Model.DiskAgeGyr, (1.0 + Model.PostMainSequenceLifetimeFraction) * Start);
		return End - Start;
	});
}

Rue::Evolution::FRueMassCells Rue::Evolution::WhiteDwarfProgenitorCells(const FRueEvolvedStarsProfile& Model, double LogLuminosityMin, double LogLuminosityMax)
{
	return MakeCells(Model, [&Model, LogLuminosityMin, LogLuminosityMax](double Mass)
	{
		double Min = 0.0, Max = 0.0;
		return BandSpan(Model, Mass, LogLuminosityMin, LogLuminosityMax, Min, Max) ? Max - Min : 0.0;
	});
}

Rue::Procedural::FRueGeneratedStar Rue::Evolution::SampleGiant(const FRueEvolvedStarsProfile& Model, const FRueGiantLuminosityBin& Bin,
	TConstArrayView<double> CellMinSolar, TConstArrayView<double> CellMaxSolar, TConstArrayView<double> CellWeights, FRueRandom& Random)
{
	Rue::Procedural::FRueGeneratedStar Star;
	Star.Stage = Rue::Procedural::ERueStellarStage::Giant;
	const double LogL = Random.Range(Bin.LogLuminosityMinSolar, Bin.LogLuminosityMaxSolar);
	double LogT = Bin.LogTemperatureMeanK;
	if (Bin.LogTemperatureSigma > 0.0)
	{
		for (int32 Attempt = 0; Attempt < MaxRedraws; ++Attempt)
		{
			const double Z = Gaussian(Random);
			if (FMath::Abs(Z) <= 3.0)
			{
				LogT += Bin.LogTemperatureSigma * Z;
				break;
			}
		}
	}
	const int32 Cell = Random.Weighted(CellWeights);
	const double Mass = Random.LogUniform(CellMinSolar[Cell], CellMaxSolar[Cell]);
	Star.LuminositySolar = std::pow(10.0, LogL);
	Star.TemperatureK = std::pow(10.0, LogT);
	Star.RadiusSolar = std::sqrt(Star.LuminositySolar) * FMath::Square(SunTemperatureK / Star.TemperatureK);
	Star.MassSolar = Mass;
	Star.InitialMassSolar = Mass;
	Star.ClearedWithinAu = Model.GiantEngulfmentStellarRadii * Star.RadiusSolar * SolarRadiusM / Rue::Units::MetersPerAstronomicalUnit;
	Star.OrbitExpansionFactor = 1.0;
	return Star;
}

Rue::Procedural::FRueGeneratedStar Rue::Evolution::SampleWhiteDwarf(const FRueEvolvedStarsProfile& Model,
	TConstArrayView<double> CellMinSolar, TConstArrayView<double> CellMaxSolar, TConstArrayView<double> CellWeights,
	double LogLuminosityMin, double LogLuminosityMax, FRueRandom& Random)
{
	const int32 Cell = Random.Weighted(CellWeights);
	double InitialMass = Random.LogUniform(CellMinSolar[Cell], CellMaxSolar[Cell]);
	double MinAge = 0.0, MaxAge = 0.0;
	if (!BandSpan(Model, InitialMass, LogLuminosityMin, LogLuminosityMax, MinAge, MaxAge))
	{
		// The cell's weight came from its centre, which has a span; its edges may not.
		InitialMass = std::sqrt(CellMinSolar[Cell] * CellMaxSolar[Cell]);
		BandSpan(Model, InitialMass, LogLuminosityMin, LogLuminosityMax, MinAge, MaxAge);
	}
	const double AgeGyr = Random.Range(MinAge, MaxAge);
	Rue::Procedural::FRueGeneratedStar Star;
	Star.Stage = Rue::Procedural::ERueStellarStage::WhiteDwarf;
	Star.SpectralClass = TEXT("D");
	Star.InitialMassSolar = InitialMass;
	Star.MassSolar = WhiteDwarfMassSolar(Model, InitialMass);
	Star.CoolingAgeYears = AgeGyr * 1.0e9;
	Star.LuminositySolar = std::pow(10.0, WhiteDwarfLogLuminositySolar(Model, Star.MassSolar, AgeGyr));
	Star.RadiusSolar = WhiteDwarfRadiusSolar(Model, Star.MassSolar, AgeGyr);
	Star.TemperatureK = SunTemperatureK * std::pow(Star.LuminositySolar / (Star.RadiusSolar * Star.RadiusSolar), 0.25);
	Star.ClearedWithinAu = Model.WhiteDwarfClearedRadiusAu;
	Star.OrbitExpansionFactor = InitialMass / Star.MassSolar;
	return Star;
}
