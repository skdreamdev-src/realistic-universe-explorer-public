// M11 unit tests: the evolved-star populations of the procedural galaxy (red giants from the Hipparcos
// luminosity function, white dwarfs from the Gaia density, the Kalirai initial-final mass relation and the
// Montreal cooling sequence) and the planetary systems around them (ADR-030).

#include "Tests/RueTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Astronomy/RueGalacticFrame.h"
#include "Astronomy/RueUnits.h"
#include "Catalog/RueCatalogParser.h"
#include "Core/RueUniverseSubsystem.h"
#include "Misc/Paths.h"
#include "Procedural/RueGalaxyModel.h"
#include "Procedural/RueGenerationProfile.h"
#include "Procedural/RueRandom.h"
#include "Procedural/RueStarSystemGenerator.h"
#include "Procedural/RueStellarEvolution.h"

using Rue::Procedural::ERueStellarStage;
using Rue::Procedural::FRueGeneratedStar;
using Rue::Tests::ValueMessage;

namespace
{
	constexpr double SunTemperatureK = 5772.0;
	constexpr double SolarRadiusM = 6.957e8;

	struct FPopulationFixture
	{
		FRueGalaxyProfile Galaxy;
		FRueGenerationProfile Stars;
		FRueGalacticFrame Frame;
		FRueGalaxyModel Model;
	};

	/** The shipped profiles and frame; bWithEvolved = false drops the M11 section (generator 1.1.0 behaviour). */
	bool LoadPopulationFixture(FAutomationTestBase& Test, FPopulationFixture& Out, bool bWithEvolved = true)
	{
		FRueCatalogParseResult DeepSky = Rue::Catalog::LoadDatasetFile(FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Data/Catalogs/deep_sky.json")));
		TArray<FString> Errors;
		if (!DeepSky.Dataset.IsSet()
			|| !Rue::Galaxy::LoadProfileFile(FPaths::Combine(FPaths::ProjectContentDir(), Rue::Galaxy::DefaultProfilePath), Out.Galaxy, Errors)
			|| !Rue::Procedural::LoadProfileFile(FPaths::Combine(FPaths::ProjectContentDir(), Rue::Procedural::DefaultProfilePath), Out.Stars, Errors))
		{
			Test.AddError(TEXT("data: ") + FString::Join(Errors, TEXT("; ")));
			return false;
		}
		if (!bWithEvolved)
		{
			Out.Galaxy.Evolved = FRueEvolvedStarsProfile();
		}
		const FRueCelestialBodyRecord* Home = DeepSky.Dataset->Objects.FindByPredicate([](const FRueCelestialBodyRecord& R) { return R.Id.ToString() == Rue::Galaxy::HomeGalaxyId; });
		FString Error;
		if (!Home || !Home->Astrometry.IsSet() || !Out.Frame.Initialize(Home->Astrometry->Value.RightAscensionRad, Home->Astrometry->Value.DeclinationRad,
			Out.Galaxy.CentreDistancePc, Out.Galaxy.SunHeightPc, &Error) || !Out.Model.Initialize(Out.Galaxy, Out.Stars, Out.Frame.GetSunPositionPc(), &Error))
		{
			Test.AddError(TEXT("frame/model: ") + Error);
			return false;
		}
		return true;
	}

	int32 FindBand(const FRueGalaxyModel& Model, ERueGalaxyPopulation Population, bool bLargestFraction)
	{
		int32 Best = INDEX_NONE;
		for (int32 Index = 0; Index < Model.GetBands().Num(); ++Index)
		{
			const FRueGalaxyBand& Band = Model.GetBands()[Index];
			if (Band.Population == Population && (Best == INDEX_NONE || (bLargestFraction && Band.Fraction > Model.GetBands()[Best].Fraction)))
			{
				Best = Index;
			}
		}
		return Best;
	}

	FIntVector CellOf(const FRueGalaxyBand& Band, const FVector3d& Pc)
	{
		return FIntVector(FMath::FloorToInt(Pc.X / Band.CellEdgePc), FMath::FloorToInt(Pc.Y / Band.CellEdgePc), FMath::FloorToInt(Pc.Z / Band.CellEdgePc));
	}

	/** Stars of the population from cells around the Sun, scanning outwards until at least MinStars are found. */
	TArray<FRueGalaxyStar> StarsOfPopulation(const FRueGalaxyModel& Model, int32 BandIndex, int32 MinStars)
	{
		TArray<FRueGalaxyStar> Found;
		const FRueGalaxyBand& Band = Model.GetBands()[BandIndex];
		const FIntVector Centre = CellOf(Band, Model.GetSunPositionPc());
		TArray<FRueGalaxyStar> Cell;
		for (int32 Radius = 0; Radius <= 12 && Found.Num() < MinStars; ++Radius)
		{
			for (int32 X = -Radius; X <= Radius; ++X)
			{
				for (int32 Y = -Radius; Y <= Radius; ++Y)
				{
					for (int32 Z = -Radius; Z <= Radius; ++Z)
					{
						if (FMath::Max3(FMath::Abs(X), FMath::Abs(Y), FMath::Abs(Z)) != Radius)
						{
							continue; // the shell only
						}
						Model.GenerateCell(FRueGalaxyCellKey{ BandIndex, Centre + FIntVector(X, Y, Z) }, Cell);
						Found.Append(Cell);
					}
				}
			}
		}
		return Found;
	}

	/** The planets of a generated system, parsed by the catalog parser, in file order. */
	TArray<FRueCelestialBodyRecord> ParsedPlanets(FAutomationTestBase& Test, const FString& Json, const TCHAR* Label, FRueCelestialBodyRecord* OutStar = nullptr)
	{
		TArray<FRueCelestialBodyRecord> Planets;
		const FRueCatalogParseResult Result = Rue::Catalog::ParseDatasetJson(Json, Label);
		if (Result.NumErrors() != 0 || Result.NumWarnings() != 0 || !Result.Dataset.IsSet())
		{
			FString All;
			for (const FRueCatalogDiagnostic& Diagnostic : Result.Diagnostics)
			{
				All += Diagnostic.ToString() + TEXT(" | ");
			}
			Test.AddError(FString::Printf(TEXT("%s does not parse cleanly: %s"), Label, *All));
			return Planets;
		}
		for (const FRueCelestialBodyRecord& Record : Result.Dataset->Objects)
		{
			if (Record.ObjectType == ERueObjectType::Planet)
			{
				Planets.Add(Record);
			}
			else if (Record.ObjectType == ERueObjectType::Star && OutStar)
			{
				*OutStar = Record;
			}
		}
		return Planets;
	}
}

BEGIN_DEFINE_SPEC(FRueStellarPopulationSpec, "RUE.Populations", RUE_UNIT_TEST_FLAGS)
END_DEFINE_SPEC(FRueStellarPopulationSpec)

void FRueStellarPopulationSpec::Define()
{
	Describe(TEXT("Relations"), [this]()
	{
		It(TEXT("follows the lifetimes, the initial-final mass relation and the Montreal cooling sequence"), [this]()
		{
			FPopulationFixture F;
			if (!LoadPopulationFixture(*this, F))
			{
				return;
			}
			const FRueEvolvedStarsProfile& E = F.Galaxy.Evolved;
			TestTrue(TEXT("t(1 Msun) = t_sun"), Rue::Tests::NearlyEqualRelative(Rue::Evolution::MainSequenceLifetimeGyr(E, 1.0), E.SunMainSequenceLifetimeGyr, 1.0e-12));
			TestTrue(TEXT("t(1.5 Msun) = t_sun 1.5 / 1.5^4"), Rue::Tests::NearlyEqualRelative(Rue::Evolution::MainSequenceLifetimeGyr(E, 1.5), E.SunMainSequenceLifetimeGyr / FMath::Pow(1.5, 3.0), 1.0e-12));
			// Kalirai et al. (2008) abstract: M_initial = 1.16 Msun stars form M_final = 0.53 Msun white dwarfs.
			const double Final = Rue::Evolution::WhiteDwarfMassSolar(E, 1.16);
			TestTrue(ValueMessage(TEXT("IFMR at 1.16 Msun vs the measured 0.53 Msun"), Final, 0.53), FMath::Abs(Final - 0.53) < 0.02);

			// The cooling sequence is reproduced at its own mass, and the age lookup inverts the luminosity.
			for (const FRueWhiteDwarfCoolingRow& Row : E.Cooling)
			{
				const double LogL = Rue::Evolution::WhiteDwarfLogLuminositySolar(E, E.CoolingMassSolar, Row.AgeGyr);
				if (!TestTrue(ValueMessage(TEXT("log L at a table age"), LogL, Row.LogLuminositySolar), FMath::Abs(LogL - Row.LogLuminositySolar) < 1.0e-9))
				{
					break;
				}
			}
			for (int32 I = 0; I + 1 < E.Cooling.Num(); I += 7)
			{
				const double Age = FMath::Sqrt(E.Cooling[I].AgeGyr * E.Cooling[I + 1].AgeGyr);
				const double Back = Rue::Evolution::WhiteDwarfCoolingAgeGyr(E, 0.8, Rue::Evolution::WhiteDwarfLogLuminositySolar(E, 0.8, Age));
				TestTrue(ValueMessage(TEXT("age from luminosity round trip (Gyr)"), Back, Age), Rue::Tests::NearlyEqualRelative(Back, Age, 1.0e-9, 0.0));
			}
			// Montreal 0.60 Msun row: Teff = 10000 K at 0.6328 Gyr (Mbol 11.821, log g 8.000).
			const double Age = 0.6328;
			const double L = FMath::Pow(10.0, Rue::Evolution::WhiteDwarfLogLuminositySolar(E, 0.6, Age));
			const double R = Rue::Evolution::WhiteDwarfRadiusSolar(E, 0.6, Age);
			const double Teff = SunTemperatureK * FMath::Pow(L / (R * R), 0.25);
			TestTrue(ValueMessage(TEXT("Teff of the 0.6 Msun white dwarf at 0.6328 Gyr (K)"), Teff, 10000.0), FMath::Abs(Teff - 10000.0) < 100.0);
			TestTrue(ValueMessage(TEXT("radius of a 0.6 Msun white dwarf (Rsun)"), R, 0.0128), R > 0.012 && R < 0.0135);
			// Other masses: L ~ M at fixed age (Mestel), R by the Nauenberg relation (smaller when heavier).
			TestTrue(TEXT("Mestel mass scaling"), FMath::Abs(Rue::Evolution::WhiteDwarfLogLuminositySolar(E, 1.0, 2.0) - Rue::Evolution::WhiteDwarfLogLuminositySolar(E, 0.6, 2.0) - FMath::LogX(10.0, 1.0 / 0.6)) < 1.0e-12);
			const double Shape06 = FMath::Sqrt(FMath::Pow(0.6 / 1.44, -2.0 / 3.0) - FMath::Pow(0.6 / 1.44, 2.0 / 3.0));
			const double Shape10 = FMath::Sqrt(FMath::Pow(1.0 / 1.44, -2.0 / 3.0) - FMath::Pow(1.0 / 1.44, 2.0 / 3.0));
			TestTrue(TEXT("Nauenberg radius ratio"), Rue::Tests::NearlyEqualRelative(Rue::Evolution::WhiteDwarfRadiusSolar(E, 1.0, 2.0) / Rue::Evolution::WhiteDwarfRadiusSolar(E, 0.6, 2.0), Shape10 / Shape06, 1.0e-12));
		});
	});

	Describe(TEXT("Galaxy"), [this]()
	{
		It(TEXT("leaves every main-sequence star of generator 1.1.0 unchanged"), [this]()
		{
			FPopulationFixture With, Without;
			if (!LoadPopulationFixture(*this, With) || !LoadPopulationFixture(*this, Without, false))
			{
				return;
			}
			int32 MainBands = 0;
			for (const FRueGalaxyBand& Band : Without.Model.GetBands())
			{
				MainBands += Band.Population == ERueGalaxyPopulation::MainSequence ? 1 : 0;
			}
			TestEqual(TEXT("without the section: main sequence only"), MainBands, Without.Model.GetBands().Num());
			TestTrue(TEXT("with it: more bands"), With.Model.GetBands().Num() > MainBands);
			const FVector3d Sun = With.Model.GetSunPositionPc();
			int32 Compared = 0;
			for (int32 Band = 0; Band < MainBands; ++Band)
			{
				TestTrue(TEXT("same band"), With.Model.GetBands()[Band].Population == ERueGalaxyPopulation::MainSequence
					&& With.Model.GetBands()[Band].Exponent == Without.Model.GetBands()[Band].Exponent && With.Model.GetBands()[Band].Fraction == Without.Model.GetBands()[Band].Fraction);
				const FIntVector Centre = CellOf(With.Model.GetBands()[Band], Sun);
				for (const FIntVector& Offset : { FIntVector(0, 0, 0), FIntVector(1, -1, 0), FIntVector(-3, 2, 1), FIntVector(40, 7, -2) })
				{
					TArray<FRueGalaxyStar> A, B;
					With.Model.GenerateCell(FRueGalaxyCellKey{ Band, Centre + Offset }, A);
					Without.Model.GenerateCell(FRueGalaxyCellKey{ Band, Centre + Offset }, B);
					bool bSame = A.Num() == B.Num();
					for (int32 I = 0; bSame && I < A.Num(); ++I)
					{
						bSame = A[I].Id == B[I].Id && A[I].PositionPc == B[I].PositionPc && A[I].SystemSeed == B[I].SystemSeed && A[I].Star.MassSolar == B[I].Star.MassSolar
							&& A[I].Star.LuminositySolar == B[I].Star.LuminositySolar && A[I].Color == B[I].Color && A[I].Star.Stage == ERueStellarStage::MainSequence;
					}
					TestTrue(TEXT("identical main-sequence cell ") + With.Model.BandKey(Band), bSame);
					Compared += A.Num();
				}
			}
			AddInfo(FString::Printf(TEXT("%d main-sequence stars compared"), Compared));
			TestTrue(TEXT("stars compared"), Compared > 100);
		});

		It(TEXT("generates red giants from the luminosity function, with round-tripping IDs"), [this]()
		{
			FPopulationFixture F;
			if (!LoadPopulationFixture(*this, F))
			{
				return;
			}
			const int32 BandIndex = FindBand(F.Model, ERueGalaxyPopulation::Giant, true);
			if (!TestTrue(TEXT("a giant band"), BandIndex != INDEX_NONE))
			{
				return;
			}
			const FRueGalaxyBand& Band = F.Model.GetBands()[BandIndex];
			const FRueGiantLuminosityBin& Bin = F.Galaxy.Evolved.GiantBins[Band.GiantBin];
			const TArray<FRueGalaxyStar> Giants = StarsOfPopulation(F.Model, BandIndex, 50);
			if (!TestTrue(FString::Printf(TEXT("giants of band %s around the Sun: %d"), *F.Model.BandKey(BandIndex), Giants.Num()), Giants.Num() >= 50))
			{
				return;
			}
			int32 Found = 0;
			for (const FRueGalaxyStar& Star : Giants)
			{
				const FRueGeneratedStar& S = Star.Star;
				const double LogL = FMath::LogX(10.0, S.LuminositySolar);
				const double LogT = FMath::LogX(10.0, S.TemperatureK);
				const bool bOk = S.Stage == ERueStellarStage::Giant && Star.Id.ToString().Contains(TEXT(".g") + FString::FromInt(Bin.Index) + TEXT(".c"))
					&& LogL >= Bin.LogLuminosityMinSolar - 1.0e-12 && LogL <= Bin.LogLuminosityMaxSolar + 1.0e-12
					&& FMath::Abs(LogT - Bin.LogTemperatureMeanK) <= 3.0 * Bin.LogTemperatureSigma + 1.0e-12
					&& Rue::Tests::NearlyEqualRelative(S.RadiusSolar, FMath::Sqrt(S.LuminositySolar) * FMath::Square(SunTemperatureK / S.TemperatureK), 1.0e-12)
					&& S.MassSolar >= Rue::Evolution::MinProgenitorMassSolar && S.MassSolar <= F.Galaxy.Evolved.MaxWhiteDwarfProgenitorMassSolar && S.InitialMassSolar == S.MassSolar
					&& Rue::Tests::NearlyEqualRelative(S.ClearedWithinAu, 3.0 * S.RadiusSolar * SolarRadiusM / Rue::Units::MetersPerAstronomicalUnit, 1.0e-12)
					&& S.SpectralClass.EndsWith(TEXT(" III"));
				if (!TestTrue(TEXT("giant ") + Star.Id.ToString() + FString::Printf(TEXT(" (L %.3g, Teff %.0f, M %.3g, class %s)"), S.LuminositySolar, S.TemperatureK, S.MassSolar, *S.SpectralClass), bOk))
				{
					break;
				}
				FRueGalaxyCellKey Key;
				int32 Index = 0;
				TestTrue(TEXT("giant ID parses back to its cell"), F.Model.TryParseStarId(Star.Id, Key, Index) && Key == Star.Cell && Index == Star.Index);
				FRueGalaxyStar Again;
				if (!F.Model.IsReplacedByRealSky(Star) && F.Model.FindStar(Star.Id, Again))
				{
					++Found;
					TestTrue(TEXT("found by ID"), Again.PositionPc == Star.PositionPc && Again.Star.TemperatureK == Star.Star.TemperatureK);
				}
			}
			TestTrue(TEXT("some giants are drawn (not replaced by Hipparcos) and found by ID"), Found > 0);
		});

		It(TEXT("generates white dwarfs that follow the cooling sequence, with round-tripping IDs"), [this]()
		{
			FPopulationFixture F;
			if (!LoadPopulationFixture(*this, F))
			{
				return;
			}
			const int32 BandIndex = FindBand(F.Model, ERueGalaxyPopulation::WhiteDwarf, true);
			if (!TestTrue(TEXT("a white-dwarf band"), BandIndex != INDEX_NONE))
			{
				return;
			}
			const FRueGalaxyBand& Band = F.Model.GetBands()[BandIndex];
			const TArray<FRueGalaxyStar> Dwarfs = StarsOfPopulation(F.Model, BandIndex, 20);
			if (!TestTrue(FString::Printf(TEXT("white dwarfs of band %s near the Sun: %d"), *F.Model.BandKey(BandIndex), Dwarfs.Num()), Dwarfs.Num() >= 20))
			{
				return;
			}
			const FRueEvolvedStarsProfile& E = F.Galaxy.Evolved;
			for (const FRueGalaxyStar& Star : Dwarfs)
			{
				const FRueGeneratedStar& S = Star.Star;
				const double LogL = FMath::LogX(10.0, S.LuminositySolar);
				const bool bOk = S.Stage == ERueStellarStage::WhiteDwarf && Star.Id.ToString().Contains(TEXT(".") + F.Model.BandKey(BandIndex) + TEXT(".c"))
					&& LogL >= Band.Exponent - 1.0e-6 && LogL <= Band.Exponent + 1.0 + 1.0e-6
					&& Rue::Tests::NearlyEqualRelative(S.MassSolar, Rue::Evolution::WhiteDwarfMassSolar(E, S.InitialMassSolar), 1.0e-12)
					&& S.MassSolar < E.ChandrasekharMassSolar && S.CoolingAgeYears > 0.0 && S.CoolingAgeYears <= E.DiskAgeGyr * 1.0e9
					&& Rue::Tests::NearlyEqualRelative(S.LuminositySolar, S.RadiusSolar * S.RadiusSolar * FMath::Pow(S.TemperatureK / SunTemperatureK, 4.0), 1.0e-9)
					&& Rue::Tests::NearlyEqualRelative(S.OrbitExpansionFactor, S.InitialMassSolar / S.MassSolar, 1.0e-12)
					&& S.ClearedWithinAu == E.WhiteDwarfClearedRadiusAu && S.SpectralClass == TEXT("D");
				if (!TestTrue(TEXT("white dwarf ") + Star.Id.ToString() + FString::Printf(TEXT(" (L %.3g, M %.3g from %.3g, %.3g Gyr)"), S.LuminositySolar, S.MassSolar, S.InitialMassSolar, S.CoolingAgeYears / 1.0e9), bOk))
				{
					break;
				}
				FRueGalaxyCellKey Key;
				int32 Index = 0;
				FRueGalaxyStar Again;
				TestTrue(TEXT("white-dwarf ID round trip"), F.Model.TryParseStarId(Star.Id, Key, Index) && F.Model.FindStar(Star.Id, Again) && Again.Star.MassSolar == S.MassSolar);
			}
		});

		It(TEXT("reproduces the population statistics (luminosity function, white-dwarf masses and luminosities)"), [this]()
		{
			FPopulationFixture F;
			if (!LoadPopulationFixture(*this, F))
			{
				return;
			}
			const FRueEvolvedStarsProfile& E = F.Galaxy.Evolved;
			TArray<double> GiantWeights, DwarfWeights;
			TArray<int32> GiantBands, DwarfBands;
			for (int32 Index = 0; Index < F.Model.GetBands().Num(); ++Index)
			{
				const FRueGalaxyBand& Band = F.Model.GetBands()[Index];
				if (Band.Population == ERueGalaxyPopulation::Giant)
				{
					GiantWeights.Add(Band.Fraction);
					GiantBands.Add(Index);
				}
				else if (Band.Population == ERueGalaxyPopulation::WhiteDwarf)
				{
					DwarfWeights.Add(Band.Fraction);
					DwarfBands.Add(Index);
				}
			}
			const Rue::Evolution::FRueMassCells GiantCells = Rue::Evolution::GiantProgenitorCells(E);
			constexpr int32 Samples = 20000;
			FRueRandom Random(FRueRandom::DeriveSeed(2026, 11));
			TArray<int32> PerBin;
			PerBin.Init(0, GiantBands.Num());
			double GiantMass = 0.0;
			for (int32 Sample = 0; Sample < Samples; ++Sample)
			{
				const int32 Pick = Random.Weighted(GiantWeights);
				++PerBin[Pick];
				const FRueGalaxyBand& Band = F.Model.GetBands()[GiantBands[Pick]];
				GiantMass += Rue::Evolution::SampleGiant(E, E.GiantBins[Band.GiantBin], GiantCells.MinSolar, GiantCells.MaxSolar, GiantCells.Weights, Random).MassSolar / Samples;
			}
			double TotalDensity = E.GiantLocalDensityPerPc3();
			for (int32 Index = 0; Index < GiantBands.Num(); ++Index)
			{
				const double P = E.GiantBins[F.Model.GetBands()[GiantBands[Index]].GiantBin].DensityPerPc3 / TotalDensity;
				const double Sigma = FMath::Sqrt(Samples * P * (1.0 - P));
				TestTrue(FString::Printf(TEXT("bin %s: %d of %d (expected %.0f)"), *F.Model.BandKey(GiantBands[Index]), PerBin[Index], Samples, Samples * P),
					FMath::Abs(PerBin[Index] - Samples * P) <= 4.0 * Sigma + 2.0);
			}
			AddInfo(FString::Printf(TEXT("mean red-giant mass %.3f Msun"), GiantMass));
			TestTrue(ValueMessage(TEXT("mean red-giant mass (Msun)"), GiantMass, 1.4), GiantMass > 1.0 && GiantMass < 2.0);

			double DwarfMass = 0.0, MinTeff = 1.0e9, MaxAge = 0.0;
			int32 Faint = 0;
			for (int32 Sample = 0; Sample < Samples; ++Sample)
			{
				const FRueGalaxyBand& Band = F.Model.GetBands()[DwarfBands[Random.Weighted(DwarfWeights)]];
				const FRueGeneratedStar S = Rue::Evolution::SampleWhiteDwarf(E, Band.ProgenitorMassMinSolar, Band.ProgenitorMassMaxSolar, Band.ProgenitorWeights,
					Band.Exponent, Band.Exponent + 1.0, Random);
				DwarfMass += S.MassSolar / Samples;
				MinTeff = FMath::Min(MinTeff, S.TemperatureK);
				MaxAge = FMath::Max(MaxAge, S.CoolingAgeYears / 1.0e9);
				Faint += S.LuminositySolar < 1.0e-3 ? 1 : 0;
			}
			AddInfo(FString::Printf(TEXT("white dwarfs: mean mass %.3f Msun, %.1f%% fainter than 1e-3 Lsun, coolest %.0f K, oldest %.2f Gyr"),
				DwarfMass, 100.0 * Faint / Samples, MinTeff, MaxAge));
			// The relation maps 1-8 Msun progenitors to 0.50-1.27 Msun, weighted to low masses by the IMF; most white dwarfs are old and faint.
			TestTrue(ValueMessage(TEXT("mean white-dwarf mass (Msun)"), DwarfMass, 0.68), DwarfMass > 0.55 && DwarfMass < 0.75);
			TestTrue(TEXT("most white dwarfs are fainter than 1e-3 Lsun"), Faint > Samples / 2);
			TestTrue(TEXT("no white dwarf older than the disc"), MaxAge <= E.DiskAgeGyr);
			TestTrue(ValueMessage(TEXT("coolest white dwarf (K)"), MinTeff, 4000.0), MinTeff > 3000.0 && MinTeff < 5500.0);
		});
	});

	Describe(TEXT("Systems"), [this]()
	{
		It(TEXT("lays out planets around red giants and white dwarfs from their progenitors"), [this]()
		{
			FPopulationFixture F;
			if (!LoadPopulationFixture(*this, F))
			{
				return;
			}
			TestEqual(TEXT("galaxy generator version"), FString(Rue::Galaxy::GeneratorVersion), FString(TEXT("1.2.0")));
			// 1.2.0 (audit F9): moons spin at the propagated mean motion; star generation and planet layout are as in 1.1.0.
			TestEqual(TEXT("system generator version"), FString(Rue::Procedural::GeneratorVersion), FString(TEXT("1.2.0")));
			const FRueEvolvedStarsProfile& E = F.Galaxy.Evolved;
			const Rue::Evolution::FRueMassCells GiantCells = Rue::Evolution::GiantProgenitorCells(E);
			const FRueGalaxyBand& DwarfBand = F.Model.GetBands()[FindBand(F.Model, ERueGalaxyPopulation::WhiteDwarf, true)];
			FRueRandom Random(FRueRandom::DeriveSeed(30, 11));
			int32 Removed = 0, Kept = 0, Systems = 0;
			for (int32 Seed = 1; Seed <= 120; ++Seed)
			{
				FRueGeneratedStar Evolved = (Seed % 2 == 0)
					? Rue::Evolution::SampleGiant(E, E.GiantBins[Seed % E.GiantBins.Num()], GiantCells.MinSolar, GiantCells.MaxSolar, GiantCells.Weights, Random)
					: Rue::Evolution::SampleWhiteDwarf(E, DwarfBand.ProgenitorMassMinSolar, DwarfBand.ProgenitorMassMaxSolar, DwarfBand.ProgenitorWeights,
						DwarfBand.Exponent, DwarfBand.Exponent + 1.0, Random);
				if (Evolved.Stage == ERueStellarStage::Giant)
				{
					Evolved.SpectralClass = TEXT("K III");
				}
				FRueGeneratedStar Progenitor = Rue::Procedural::MakeStar(F.Stars, INDEX_NONE, Evolved.InitialMassSolar);
				Progenitor.SpectralClass = TEXT("G");
				FRueObjectId DatasetId;
				FRueObjectId::TryParse(FString::Printf(TEXT("proc.test-v1.s%016llx"), static_cast<uint64>(Seed)), DatasetId);
				const FString EvolvedJson = Rue::Procedural::GenerateSystemAroundStar(F.Stars, Seed, Evolved, DatasetId, TEXT("PS-T"), TEXT("test")).Json;
				const FString ProgenitorJson = Rue::Procedural::GenerateSystemAroundStar(F.Stars, Seed, Progenitor, DatasetId, TEXT("PS-T"), TEXT("test")).Json;
				FRueCelestialBodyRecord StarRecord;
				const TArray<FRueCelestialBodyRecord> After = ParsedPlanets(*this, EvolvedJson, TEXT("evolved system"), &StarRecord);
				const TArray<FRueCelestialBodyRecord> Before = ParsedPlanets(*this, ProgenitorJson, TEXT("progenitor system"));
				const TCHAR* StageTag = Evolved.Stage == ERueStellarStage::Giant ? TEXT("red-giant") : TEXT("white-dwarf");
				if (!TestTrue(TEXT("star record tagged ") + FString(StageTag), StarRecord.Tags.Contains(StageTag))
					|| !TestTrue(TEXT("star mass is the present mass"), StarRecord.MassKg.IsSet()
						&& Rue::Tests::NearlyEqualRelative(*StarRecord.MassKg * Rue::Units::GravitationalConstant / 1.3271244e20, Evolved.MassSolar, 1.0e-12)))
				{
					break;
				}
				// Survivors are the progenitor's planets outside the cleared radius, in order, with orbits scaled.
				int32 Next = 0;
				bool bMatch = true;
				for (const FRueCelestialBodyRecord& Planet : Before)
				{
					const double A = Planet.Orbit->Value.SemiMajorAxisM;
					const double Periapsis = A * (1.0 - Planet.Orbit->Value.Eccentricity);
					if (Periapsis < Evolved.ClearedWithinAu * Rue::Units::MetersPerAstronomicalUnit)
					{
						++Removed;
						continue;
					}
					++Kept;
					bMatch = bMatch && After.IsValidIndex(Next) && Rue::Tests::NearlyEqualRelative(After[Next].Orbit->Value.SemiMajorAxisM, A * Evolved.OrbitExpansionFactor, 1.0e-12, 0.0)
						&& After[Next].Orbit->Value.Eccentricity == Planet.Orbit->Value.Eccentricity && After[Next].MassKg == Planet.MassKg;
					++Next;
				}
				bMatch = bMatch && Next == After.Num();
				if (!TestTrue(FString::Printf(TEXT("seed %d (%s, %.3g Msun from %.3g): survivors match the progenitor's planets"), Seed, Rue::Procedural::StellarStageName(Evolved.Stage),
					Evolved.MassSolar, Evolved.InitialMassSolar), bMatch))
				{
					break;
				}
				for (int32 Index = 0; Index < After.Num(); ++Index)
				{
					const FString Letter = After[Index].Id.ToString().RightChop(After[Index].Id.ToString().Len() - 1);
					TestEqual(TEXT("consecutive planet letters"), Letter, FString::Chr(static_cast<TCHAR>(TEXT('b') + Index)));
				}
				++Systems;
			}
			AddInfo(FString::Printf(TEXT("%d systems: %d planets engulfed, %d survived"), Systems, Removed, Kept));
			TestTrue(TEXT("some planets engulfed and some survive"), Removed > 0 && Kept > 0);
		});
	});
}

#endif
