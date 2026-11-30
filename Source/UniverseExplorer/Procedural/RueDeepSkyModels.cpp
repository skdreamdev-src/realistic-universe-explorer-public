#include "Procedural/RueDeepSkyModels.h"

#include "Astronomy/RueUnits.h"
#include "Procedural/RueRandom.h"

#include <cmath>

namespace
{
	using Rue::Galactic::FRueRotation3;

	// Illustrative colours (linear RGB).
	const FLinearColor OldStars(1.0f, 0.80f, 0.58f);
	const FLinearColor DiskStars(1.0f, 0.92f, 0.82f);
	const FLinearColor YoungStars(0.65f, 0.75f, 1.0f);
	const FLinearColor StarForming(1.0f, 0.45f, 0.60f);
	const FLinearColor HydrogenAlpha(1.0f, 0.25f, 0.35f);
	const FLinearColor OxygenIII(0.30f, 0.85f, 0.85f);
	const FLinearColor PinkWhite(1.0f, 0.70f, 0.80f);
	const FLinearColor Synchrotron(0.55f, 0.65f, 1.0f);
	const FLinearColor Filament(1.0f, 0.45f, 0.25f);
	const FLinearColor ReflectionBlue(0.55f, 0.65f, 1.0f);
	const FLinearColor RedGiant(1.0f, 0.60f, 0.40f);

	constexpr uint64 PurposeDeepSky = 201;

	double Gaussian(FRueRandom& Random)
	{
		const double U1 = FMath::Max(Random.Uniform(), 1.0e-300);
		const double U2 = Random.Uniform();
		return std::sqrt(-2.0 * std::log(U1)) * std::cos(UE_DOUBLE_TWO_PI * U2);
	}

	FVector3d UnitVector(FRueRandom& Random)
	{
		const double Z = Random.Range(-1.0, 1.0);
		const double Phi = Random.Range(0.0, UE_DOUBLE_TWO_PI);
		const double S = std::sqrt(FMath::Max(0.0, 1.0 - Z * Z));
		return FVector3d(S * std::cos(Phi), S * std::sin(Phi), Z);
	}

	/** Hernquist profile radius (cumulative mass r^2 / (r + a)^2), truncated at MaxRadius. */
	double HernquistRadius(FRueRandom& Random, double ScaleRadius, double MaxRadius)
	{
		for (int32 Attempt = 0; Attempt < 32; ++Attempt)
		{
			const double S = std::sqrt(FMath::Clamp(Random.Uniform(), 1.0e-12, 1.0 - 1.0e-12));
			const double R = ScaleRadius * S / (1.0 - S);
			if (R <= MaxRadius)
			{
				return R;
			}
		}
		return MaxRadius * Random.Uniform();
	}

	/** Plummer sphere radius, truncated at MaxRadius. */
	double PlummerRadius(FRueRandom& Random, double ScaleRadius, double MaxRadius)
	{
		for (int32 Attempt = 0; Attempt < 32; ++Attempt)
		{
			const double U = FMath::Clamp(Random.Uniform(), 1.0e-9, 1.0 - 1.0e-9);
			const double R = ScaleRadius / std::sqrt(std::pow(U, -2.0 / 3.0) - 1.0);
			if (R <= MaxRadius)
			{
				return R;
			}
		}
		return MaxRadius * Random.Uniform();
	}

	/** Exponential-disc radius (Gamma(2, h)) truncated at MaxRadius. */
	double DiskRadius(FRueRandom& Random, double ScaleLength, double MaxRadius)
	{
		for (int32 Attempt = 0; Attempt < 64; ++Attempt)
		{
			const double R = -ScaleLength * std::log(FMath::Max(Random.Uniform() * Random.Uniform(), 1.0e-300));
			if (R <= MaxRadius)
			{
				return R;
			}
		}
		return MaxRadius * Random.Uniform();
	}

	struct FBuilder
	{
		TArray<FRueGalaxyParticle>& Out;
		void Add(const FVector3d& Position, double Luminosity, double Radius, const FLinearColor& Color)
		{
			FRueGalaxyParticle& Particle = Out.AddDefaulted_GetRef();
			Particle.PositionPc = Position;
			Particle.LuminositySolar = Luminosity;
			Particle.RadiusPc = Radius;
			Particle.Color = Color;
		}
	};

	void SpiralModel(FRueRandom& Random, FBuilder& Builder, double R, double Flattening, int32 Count, double Luminosity, bool bBarred, bool bLenticular)
	{
		const double BulgeShare = bLenticular ? 0.55 : (bBarred ? 0.2 : 0.15);
		const double BarShare = bBarred ? 0.1 : 0.0;
		const double Each = Luminosity / Count;
		constexpr double ShapeMean = 231.0 / 1024.0; // mean of ((1 + cos x) / 2)^6
		const double Pitch = FMath::DegreesToRadians(18.0);
		const double Phase = Random.Range(0.0, UE_DOUBLE_TWO_PI);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const double Pick = Random.Uniform();
			if (Pick < BulgeShare)
			{
				const double Radius = HernquistRadius(Random, (bLenticular ? 0.10 : 0.06) * R, 0.6 * R);
				FVector3d P = UnitVector(Random) * Radius;
				P.Z *= bLenticular ? 0.75 : 0.7;
				Builder.Add(P, Each, 0.018 * R, OldStars);
			}
			else if (Pick < BulgeShare + BarShare)
			{
				Builder.Add(FVector3d(Random.Range(-0.3, 0.3) * R, Gaussian(Random) * 0.05 * R, Gaussian(Random) * 0.02 * R), Each, 0.022 * R, OldStars);
			}
			else
			{
				// Lenticular discs carry a bright ring; spirals a two-armed logarithmic pattern (illustrative).
				double Radius = DiskRadius(Random, R / (bLenticular ? 3.5 : 4.0), R);
				double Phi = Random.Range(0.0, UE_DOUBLE_TWO_PI);
				double ArmWeight = 0.0;
				if (bLenticular)
				{
					if (Random.Uniform() < 0.4)
					{
						Radius = FMath::Clamp(R * (0.6 + 0.08 * Gaussian(Random)), 0.0, R);
					}
				}
				else
				{
					for (int32 Attempt = 0; Attempt < 32; ++Attempt)
					{
						Phi = Random.Range(0.0, UE_DOUBLE_TWO_PI);
						const double Psi = 2.0 * (Phi - std::log(FMath::Max(Radius, 1.0e-3 * R) / (0.25 * R)) / std::tan(Pitch)) - Phase;
						ArmWeight = std::pow(0.5 * (1.0 + std::cos(Psi)), 6.0) / ShapeMean;
						if (Random.Uniform() * (0.25 + 0.75 / ShapeMean) <= 0.25 + 0.75 * ArmWeight)
						{
							break;
						}
					}
				}
				const FVector3d P(Radius * std::cos(Phi), Radius * std::sin(Phi), Gaussian(Random) * 0.02 * R * Flattening);
				const FLinearColor Color = bLenticular ? DiskStars : (ArmWeight > 2.5 ? (Random.Uniform() < 0.08 ? StarForming : YoungStars) : DiskStars);
				Builder.Add(P, Each, 0.038 * R, Color);
			}
		}
	}

	void EllipticalModel(FRueRandom& Random, FBuilder& Builder, double R, double AxisRatio, int32 Count, double Luminosity)
	{
		for (int32 Index = 0; Index < Count; ++Index)
		{
			FVector3d P = UnitVector(Random) * HernquistRadius(Random, 0.12 * R, 1.5 * R);
			P.Z *= AxisRatio;
			Builder.Add(P, Luminosity / Count, 0.028 * R, OldStars);
		}
	}

	void IrregularModel(FRueRandom& Random, FBuilder& Builder, double R, int32 Count, double Luminosity)
	{
		const int32 Clumps = 10 + static_cast<int32>(Random.Uniform() * 7.0);
		TArray<FVector3d> Centres;
		TArray<double> Sizes;
		for (int32 Clump = 0; Clump < Clumps; ++Clump)
		{
			const double Radius = 0.8 * R * std::sqrt(Random.Uniform());
			const double Phi = Random.Range(0.0, UE_DOUBLE_TWO_PI);
			Centres.Add(FVector3d(Radius * std::cos(Phi), Radius * std::sin(Phi), Gaussian(Random) * 0.05 * R));
			Sizes.Add(Random.Range(0.04, 0.12) * R);
		}
		const double BarOffset = 0.1 * R;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const double Pick = Random.Uniform();
			if (Pick < 0.4)
			{
				const double Radius = DiskRadius(Random, R / 3.0, R);
				const double Phi = Random.Range(0.0, UE_DOUBLE_TWO_PI);
				Builder.Add(FVector3d(Radius * std::cos(Phi), Radius * std::sin(Phi), Gaussian(Random) * 0.12 * R), Luminosity / Count, 0.042 * R, DiskStars);
			}
			else if (Pick < 0.55)
			{
				Builder.Add(FVector3d(Random.Range(-0.4, 0.4) * R + BarOffset, Gaussian(Random) * 0.06 * R, Gaussian(Random) * 0.05 * R), Luminosity / Count, 0.028 * R, OldStars);
			}
			else
			{
				const int32 Clump = FMath::Min(static_cast<int32>(Random.Uniform() * Clumps), Clumps - 1);
				const FVector3d P = Centres[Clump] + FVector3d(Gaussian(Random), Gaussian(Random), 0.5 * Gaussian(Random)) * Sizes[Clump];
				Builder.Add(P, Luminosity / Count, 0.028 * R, Random.Uniform() < 0.25 ? StarForming : YoungStars);
			}
		}
	}

	void EmissionNebulaModel(FRueRandom& Random, FBuilder& Builder, double R, int32 Count, double Luminosity)
	{
		const int32 Clumps = 10 + static_cast<int32>(Random.Uniform() * 5.0);
		TArray<FVector3d> Centres;
		TArray<double> Sizes;
		for (int32 Clump = 0; Clump < Clumps; ++Clump)
		{
			Centres.Add(FVector3d(Gaussian(Random), Gaussian(Random), Gaussian(Random)) * 0.35 * R);
			Sizes.Add(Random.Range(0.12, 0.3) * R);
		}
		const int32 Gas = Count - 6;
		for (int32 Index = 0; Index < Gas; ++Index)
		{
			const int32 Clump = FMath::Min(static_cast<int32>(Random.Uniform() * Clumps), Clumps - 1);
			const FVector3d P = Centres[Clump] + FVector3d(Gaussian(Random), Gaussian(Random), Gaussian(Random)) * Sizes[Clump];
			const double Pick = Random.Uniform();
			Builder.Add(P, 0.9 * Luminosity / Gas, 0.15 * R, Pick < 0.55 ? HydrogenAlpha : (Pick < 0.8 ? OxygenIII : PinkWhite));
		}
		// The young stars that ionise the gas, as points near the core.
		for (int32 Index = 0; Index < 6; ++Index)
		{
			Builder.Add(FVector3d(Gaussian(Random), Gaussian(Random), Gaussian(Random)) * 0.05 * R, 0.1 * Luminosity / 6.0, 0.0, YoungStars);
		}
	}

	void PlanetaryNebulaModel(FRueRandom& Random, FBuilder& Builder, double R, int32 Count, double Luminosity)
	{
		for (int32 Index = 0; Index < Count - 1; ++Index)
		{
			const FVector3d Direction = UnitVector(Random);
			const double Shell = 0.65 + 0.35 * Random.Uniform();
			const FVector3d P(Direction.X * R * Shell, Direction.Y * 0.8 * R * Shell, Direction.Z * 0.8 * R * Shell);
			Builder.Add(P, 0.95 * Luminosity / (Count - 1), 0.14 * R, Shell < 0.8 ? OxygenIII : HydrogenAlpha);
		}
		Builder.Add(FVector3d::ZeroVector, 0.05 * Luminosity, 0.0, FLinearColor(0.85f, 0.9f, 1.0f)); // central white dwarf
	}

	void SupernovaRemnantModel(FRueRandom& Random, FBuilder& Builder, double R, int32 Count, double Luminosity)
	{
		const int32 FilamentParticles = static_cast<int32>(0.7 * Count);
		constexpr int32 Filaments = 50;
		for (int32 Index = 0; Index < FilamentParticles; ++Index)
		{
			// Each filament is an arc of a random great circle at a random radius inside the ellipsoid.
			FRueRandom FilamentRandom(FRueRandom::DeriveSeed(0xC4AB, 1, Index % Filaments));
			const FVector3d Axis = UnitVector(FilamentRandom);
			const FVector3d U = Axis.Cross(FMath::Abs(Axis.Z) < 0.9 ? FVector3d(0.0, 0.0, 1.0) : FVector3d(1.0, 0.0, 0.0)).GetSafeNormal();
			const FVector3d V = Axis.Cross(U);
			const double Radius = FilamentRandom.Range(0.5, 1.0);
			const double Start = FilamentRandom.Range(0.0, UE_DOUBLE_TWO_PI);
			const double Angle = Start + Random.Range(0.0, 1.2);
			FVector3d P = (U * std::cos(Angle) + V * std::sin(Angle)) * Radius + FVector3d(Gaussian(Random), Gaussian(Random), Gaussian(Random)) * 0.02;
			P = FVector3d(P.X * R, P.Y * 0.7 * R, P.Z * 0.7 * R);
			Builder.Add(P, 0.6 * Luminosity / FilamentParticles, 0.05 * R, Filament);
		}
		const int32 Diffuse = Count - FilamentParticles - 1;
		for (int32 Index = 0; Index < Diffuse; ++Index)
		{
			Builder.Add(FVector3d(Gaussian(Random), 0.7 * Gaussian(Random), 0.7 * Gaussian(Random)) * 0.35 * R, 0.38 * Luminosity / Diffuse, 0.18 * R, Synchrotron);
		}
		Builder.Add(FVector3d::ZeroVector, 0.02 * Luminosity, 0.0, FLinearColor(0.8f, 0.85f, 1.0f)); // pulsar
	}

	void OpenClusterModel(FRueRandom& Random, FBuilder& Builder, const FRueGenerationProfile& Stars, double R, int32 Count)
	{
		// A young cluster keeps its initial mass function: Kroupa (2001) slopes 1.3 below 0.5 Msun and 2.3
		// above, from 0.1 to 6 Msun (the cap stands for the cluster's age; illustrative). Unlike the field,
		// a few percent of the members are luminous B stars.
		constexpr double MinMassSolar = 0.1, BreakMassSolar = 0.5, MaxMassSolar = 6.0;
		const double LowWeight = (FMath::Pow(MinMassSolar, -0.3) - FMath::Pow(BreakMassSolar, -0.3)) / 0.3;
		const double HighWeight = BreakMassSolar * (FMath::Pow(BreakMassSolar, -1.3) - FMath::Pow(MaxMassSolar, -1.3)) / 1.3; // continuous at the break
		double StarLight = 0.0;
		const int32 StarCount = Count - 60;
		for (int32 Index = 0; Index < StarCount; ++Index)
		{
			const bool bHigh = Random.Uniform() * (LowWeight + HighWeight) >= LowWeight;
			const double Mass = bHigh ? Random.PowerLaw(BreakMassSolar, MaxMassSolar, 2.3) : Random.PowerLaw(MinMassSolar, BreakMassSolar, 1.3);
			const double Luminosity = Rue::Procedural::MainSequenceLuminositySolar(Mass);
			const FRueSpectralClassSpec* Spec = Stars.SpectralClasses.FindByPredicate([Mass](const FRueSpectralClassSpec& S) { return Mass >= S.MassMinSolar && Mass < S.MassMaxSolar; });
			StarLight += Luminosity;
			Builder.Add(UnitVector(Random) * PlummerRadius(Random, 0.5 * R, 2.0 * R), Luminosity, 0.0, FLinearColor::FromSRGBColor(Spec ? Spec->Color : FColor::White));
		}
		for (int32 Index = 0; Index < 60; ++Index)
		{
			Builder.Add(FVector3d(Gaussian(Random), Gaussian(Random), Gaussian(Random)) * 0.6 * R, 0.05 * StarLight / 60.0, 0.3 * R, ReflectionBlue);
		}
	}

	void GlobularClusterModel(FRueRandom& Random, FBuilder& Builder, double R, int32 Count, double Luminosity)
	{
		const double GiantShare = 0.05;
		const double Weight = (1.0 - GiantShare) + GiantShare * 20.0;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const bool bGiant = Random.Uniform() < GiantShare;
			const double Each = Luminosity / Count * (bGiant ? 20.0 : 1.0) / Weight;
			Builder.Add(UnitVector(Random) * PlummerRadius(Random, 0.15 * R, R), Each, 0.0, bGiant ? RedGiant : OldStars);
		}
	}
}

int32 Rue::DeepSky::ParticleBudget(ERueMorphologyModel Model)
{
	switch (Model)
	{
	case ERueMorphologyModel::BarredSpiral:
	case ERueMorphologyModel::Spiral: return 10000;
	case ERueMorphologyModel::Lenticular: return 8000;
	case ERueMorphologyModel::Elliptical:
	case ERueMorphologyModel::Irregular: return 6000;
	case ERueMorphologyModel::EmissionNebula: return 3000;
	case ERueMorphologyModel::PlanetaryNebula: return 2000;
	case ERueMorphologyModel::SupernovaRemnant: return 2500;
	case ERueMorphologyModel::OpenCluster: return 460;
	case ERueMorphologyModel::GlobularCluster: return 4000;
	}
	return 1000;
}

double Rue::DeepSky::TotalLuminositySolar(const FRueCelestialBodyRecord& Record, bool& bOutSourced)
{
	bOutSourced = false;
	if (Record.Photometry.IsSet() && Record.Astrometry.IsSet())
	{
		const double DistancePc = Record.Astrometry->Value.DistanceM / Rue::Units::MetersPerParsec;
		const double AbsoluteMagnitude = Record.Photometry->Value.ApparentMagnitudeV - 5.0 * std::log10(DistancePc / 10.0);
		bOutSourced = true;
		return std::pow(10.0, -0.4 * (AbsoluteMagnitude - SunAbsoluteMagnitudeV));
	}
	// Illustrative totals (no sourced integrated brightness): order-of-magnitude presentation values.
	const ERueMorphologyModel Model = Record.Morphology.IsSet() ? Record.Morphology->Value.Model : ERueMorphologyModel::Spiral;
	switch (Model)
	{
	case ERueMorphologyModel::EmissionNebula: return 1.0e4;
	case ERueMorphologyModel::PlanetaryNebula: return 50.0;
	case ERueMorphologyModel::SupernovaRemnant: return 5.0e3;
	case ERueMorphologyModel::OpenCluster: return 0.0; // the sum of its generated stars
	case ERueMorphologyModel::GlobularCluster: return 1.0e6;
	default: return 1.0e10;
	}
}

uint64 Rue::DeepSky::SeedFor(const FRueObjectId& Id, uint64 GalaxySeed)
{
	uint64 Hash = 1469598103934665603ull; // FNV-1a over the ID text: stable across runs and platforms
	for (const TCHAR Character : Id.ToString())
	{
		Hash ^= static_cast<uint64>(Character);
		Hash *= 1099511628211ull;
	}
	return FRueRandom::DeriveSeed(GalaxySeed, PurposeDeepSky, Hash);
}

FRueRotation3 Rue::DeepSky::ObjectAxesInIcrs(const FRueCelestialBodyRecord& Record, uint64 Seed)
{
	FRueRotation3 Axes;
	if (!Record.Astrometry.IsSet())
	{
		return Axes;
	}
	const FRueAstrometry& Astrometry = Record.Astrometry->Value;
	const FVector3d Sight = Rue::Galactic::IcrsDirection(Astrometry.RightAscensionRad, Astrometry.DeclinationRad);
	FVector3d East = FVector3d(0.0, 0.0, 1.0).Cross(Sight).GetSafeNormal();
	if (East.IsNearlyZero())
	{
		East = FVector3d(0.0, 1.0, 0.0);
	}
	const FVector3d North = Sight.Cross(East);

	const FRueMorphology* Morphology = Record.Morphology.IsSet() ? &Record.Morphology->Value : nullptr;
	if (Morphology && Morphology->PositionAngleRad.IsSet())
	{
		const double Pa = *Morphology->PositionAngleRad;
		const FVector3d Major = North * std::cos(Pa) + East * std::sin(Pa);
		const FVector3d Minor = East * std::cos(Pa) - North * std::sin(Pa);
		const double AxisRatio = (Morphology->AngularMajorAxisRad.IsSet() && Morphology->AngularMinorAxisRad.IsSet() && *Morphology->AngularMajorAxisRad > 0.0)
			? FMath::Clamp(*Morphology->AngularMinorAxisRad / *Morphology->AngularMajorAxisRad, 0.0, 1.0) : 1.0;
		const double Inclination = std::acos(AxisRatio);
		const FVector3d Normal = (Sight * std::cos(Inclination) + Minor * std::sin(Inclination)).GetSafeNormal();
		Axes.Rows[0] = Major;
		Axes.Rows[2] = Normal;
		Axes.Rows[1] = Normal.Cross(Major);
		return Axes;
	}
	// No position angle: an illustrative orientation from the seed.
	FRueRandom Random(Seed);
	const FVector3d Z = UnitVector(Random);
	const FVector3d X = Z.Cross(FMath::Abs(Z.Z) < 0.9 ? FVector3d(0.0, 0.0, 1.0) : FVector3d(1.0, 0.0, 0.0)).GetSafeNormal();
	Axes.Rows[0] = X;
	Axes.Rows[2] = Z;
	Axes.Rows[1] = Z.Cross(X);
	return Axes;
}

void Rue::DeepSky::GenerateParticles(const FRueCelestialBodyRecord& Record, const FRueGenerationProfile& Stars, uint64 Seed, TArray<FRueGalaxyParticle>& OutParticles)
{
	OutParticles.Reset();
	if (!Record.Morphology.IsSet())
	{
		return;
	}
	const FRueMorphology& Morphology = Record.Morphology->Value;
	const double R = Morphology.VisualRadiusM / Rue::Units::MetersPerParsec;
	const int32 Count = ParticleBudget(Morphology.Model);
	OutParticles.Reserve(Count);
	bool bSourced = false;
	const double Luminosity = TotalLuminositySolar(Record, bSourced);
	const double AxisRatio = (Morphology.AngularMajorAxisRad.IsSet() && Morphology.AngularMinorAxisRad.IsSet() && *Morphology.AngularMajorAxisRad > 0.0)
		? FMath::Clamp(*Morphology.AngularMinorAxisRad / *Morphology.AngularMajorAxisRad, 0.2, 1.0) : 1.0;
	FRueRandom Random(Seed);
	FBuilder Builder{ OutParticles };
	switch (Morphology.Model)
	{
	case ERueMorphologyModel::BarredSpiral: SpiralModel(Random, Builder, R, 1.0, Count, Luminosity, true, false); break;
	case ERueMorphologyModel::Spiral: SpiralModel(Random, Builder, R, 1.0, Count, Luminosity, false, false); break;
	case ERueMorphologyModel::Lenticular: SpiralModel(Random, Builder, R, 1.0, Count, Luminosity, false, true); break;
	case ERueMorphologyModel::Elliptical: EllipticalModel(Random, Builder, R, AxisRatio, Count, Luminosity); break;
	case ERueMorphologyModel::Irregular: IrregularModel(Random, Builder, R, Count, Luminosity); break;
	case ERueMorphologyModel::EmissionNebula: EmissionNebulaModel(Random, Builder, R, Count, Luminosity); break;
	case ERueMorphologyModel::PlanetaryNebula: PlanetaryNebulaModel(Random, Builder, R, Count, Luminosity); break;
	case ERueMorphologyModel::SupernovaRemnant: SupernovaRemnantModel(Random, Builder, R, Count, Luminosity); break;
	case ERueMorphologyModel::OpenCluster: OpenClusterModel(Random, Builder, Stars, R, Count); break;
	case ERueMorphologyModel::GlobularCluster: GlobularClusterModel(Random, Builder, R, Count, Luminosity); break;
	}
}
