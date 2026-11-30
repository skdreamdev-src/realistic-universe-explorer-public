#include "Tests/RueTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Astronomy/RueOrbit.h"
#include "Astronomy/RueUnits.h"
#include "Catalog/RueCatalog.h"
#include "Catalog/RueCatalogParser.h"
#include "HAL/PlatformMisc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Procedural/RueGenerationProfile.h"
#include "Procedural/RueRandom.h"
#include "Procedural/RueStarSystemGenerator.h"
#include "Simulation/RueEphemeris.h"

using Rue::Tests::ValueMessage;

namespace
{
	constexpr double EarthMassKg = 3.986004e14 / Rue::Units::GravitationalConstant;
	constexpr double SolarMassKg = 1.3271244e20 / Rue::Units::GravitationalConstant;

	FString ProfilePath()
	{
		return FPaths::Combine(FPaths::ProjectContentDir(), Rue::Procedural::DefaultProfilePath);
	}

	FString FixturePath()
	{
		return FPaths::Combine(FPaths::ProjectDir(), TEXT("Data/TestVectors/procedural_neighbourhood-v1_seed42.json"));
	}

	bool LoadDefaultProfile(FAutomationTestBase& Test, FRueGenerationProfile& Out)
	{
		TArray<FString> Errors;
		const bool bLoaded = Rue::Procedural::LoadProfileFile(ProfilePath(), Out, Errors);
		if (!bLoaded)
		{
			Test.AddError(TEXT("default profile: ") + FString::Join(Errors, TEXT("; ")));
		}
		return bLoaded;
	}

	FString NormaliseLineEndings(const FString& Text)
	{
		return Text.Replace(TEXT("\r\n"), TEXT("\n"));
	}

	bool ProfileFailsAfter(FAutomationTestBase& Test, const TCHAR* From, const TCHAR* To, const TCHAR* Expected)
	{
		FString Text;
		FFileHelper::LoadFileToString(Text, *ProfilePath());
		if (!Text.Contains(From))
		{
			Test.AddError(FString::Printf(TEXT("test setup: '%s' not in the profile"), From));
			return false;
		}
		FRueGenerationProfile Profile;
		TArray<FString> Errors;
		const bool bParsed = Rue::Procedural::ParseProfileJson(Text.Replace(From, To), Profile, Errors);
		const FString All = FString::Join(Errors, TEXT(" | "));
		if (bParsed || !All.Contains(Expected))
		{
			Test.AddError(FString::Printf(TEXT("'%s' -> '%s' should fail with '%s'; got: %s"), From, To, Expected, *All));
			return false;
		}
		return true;
	}
}

BEGIN_DEFINE_SPEC(FRueProceduralSpec, "RUE.Procedural", RUE_UNIT_TEST_FLAGS)
END_DEFINE_SPEC(FRueProceduralSpec)

void FRueProceduralSpec::Define()
{
	Describe(TEXT("Random"), [this]()
	{
		It(TEXT("matches the SplitMix64 reference outputs (independent Python implementation)"), [this]()
		{
			FRueRandom Zero(0);
			TestTrue(TEXT("seed 0 #1"), Zero.NextUInt64() == 0xE220A8397B1DCDAFull);
			TestTrue(TEXT("seed 0 #2"), Zero.NextUInt64() == 0x6E789E6AA1B965F4ull);
			TestTrue(TEXT("seed 0 #3"), Zero.NextUInt64() == 0x06C45D188009454Full);
			FRueRandom FortyTwo(42);
			TestTrue(TEXT("seed 42 #1"), FortyTwo.NextUInt64() == 0xBDD732262FEB6E95ull);
			TestTrue(TEXT("seed 42 #2"), FortyTwo.NextUInt64() == 0x28EFE333B266F103ull);
			FRueRandom Unit(42);
			TestTrue(ValueMessage(TEXT("uniform double from seed 42"), Unit.Uniform(), 0.74156487877182331), Unit.Uniform() >= 0.0 && FRueRandom(42).Uniform() == 0.74156487877182331);
		});

		It(TEXT("produces sane distributions"), [this]()
		{
			FRueRandom Random(7);
			double Sum = 0.0, PoissonSum = 0.0;
			bool bInRange = true;
			constexpr int32 N = 100000;
			for (int32 Index = 0; Index < N; ++Index)
			{
				const double U = Random.Uniform();
				Sum += U;
				const double P = Random.PowerLaw(0.08, 0.45, 1.3);
				const int32 K = Random.PoissonTruncated(3.0, 8);
				PoissonSum += K;
				bInRange &= U >= 0.0 && U < 1.0 && P >= 0.08 && P <= 0.45 && K >= 0 && K <= 8;
			}
			TestTrue(TEXT("all draws in range"), bInRange);
			TestTrue(ValueMessage(TEXT("uniform mean"), Sum / N, 0.5), FMath::Abs(Sum / N - 0.5) < 0.005);
			// Truncation at 8 removes 0.4% of the Poisson(3) mass, lowering the mean by about 0.03.
			TestTrue(ValueMessage(TEXT("Poisson(3) truncated mean"), PoissonSum / N, 2.97), FMath::Abs(PoissonSum / N - 2.97) < 0.04);
			TestTrue(TEXT("sub-streams differ"), FRueRandom::DeriveSeed(42, 3, 0) != FRueRandom::DeriveSeed(42, 3, 1) && FRueRandom::DeriveSeed(42, 3, 0) != FRueRandom::DeriveSeed(43, 3, 0));
		});
	});

	Describe(TEXT("Profile"), [this]()
	{
		It(TEXT("loads the default profile with renormalised fractions"), [this]()
		{
			FRueGenerationProfile Profile;
			if (!LoadDefaultProfile(*this, Profile))
			{
				return;
			}
			TestEqual(TEXT("key"), Profile.Key(), FString(TEXT("neighbourhood-v1")));
			double Sum = 0.0;
			for (const FRueSpectralClassSpec& Spec : Profile.SpectralClasses)
			{
				Sum += Spec.Fraction;
			}
			TestTrue(ValueMessage(TEXT("spectral fractions sum to 1"), Sum, 1.0), FMath::Abs(Sum - 1.0) < 1.0e-12);
			TestEqual(TEXT("seven spectral classes"), Profile.SpectralClasses.Num(), 7);
			TestTrue(TEXT("documented assumptions"), Profile.Assumptions.Num() >= 5);
		});

		It(TEXT("rejects invalid profiles"), [this]()
		{
			ProfileFailsAfter(*this, TEXT("\"schemaVersion\": 1"), TEXT("\"schemaVersion\": 2"), TEXT("newer than supported"));
			ProfileFailsAfter(*this, TEXT("\"fraction\": 0.7645"), TEXT("\"fraction\": 0.5"), TEXT("must sum to 1"));
			ProfileFailsAfter(*this, TEXT("\"colorSrgb\": \"#FFCC6F\""), TEXT("\"colorSrgb\": \"orange\""), TEXT("#RRGGBB"));
			ProfileFailsAfter(*this, TEXT("\"massMinSolar\": 0.08"), TEXT("\"massMinSolar\": 0.5"), TEXT("must be below"));
			ProfileFailsAfter(*this, TEXT("\"countMax\": 8"), TEXT("\"countMax\": 99"), TEXT("outside"));
			ProfileFailsAfter(*this, TEXT("\"style\": \"rocky\""), TEXT("\"style\": \"lava\""), TEXT("unknown presentation style"));
		});
	});

	Describe(TEXT("Physics relations"), [this]()
	{
		It(TEXT("reproduce the Sun and stay continuous at the piecewise boundaries"), [this]()
		{
			TestTrue(TEXT("L(1 Msun) = 1"), Rue::Procedural::MainSequenceLuminositySolar(1.0) == 1.0);
			TestTrue(TEXT("R(1 Msun) = 1"), Rue::Procedural::MainSequenceRadiusSolar(1.0) == 1.0);
			for (const double Boundary : { 0.43, 2.0, 55.0 })
			{
				const double Below = Rue::Procedural::MainSequenceLuminositySolar(Boundary * (1.0 - 1.0e-9));
				const double Above = Rue::Procedural::MainSequenceLuminositySolar(Boundary);
				TestTrue(FString::Printf(TEXT("L continuous within 5%% at %g Msun (%.4g vs %.4g)"), Boundary, Below, Above), FMath::Abs(Below / Above - 1.0) < 0.05);
			}
			TestTrue(TEXT("R(1 Mearth) = 1.008"), FMath::IsNearlyEqual(Rue::Procedural::PlanetRadiusEarth(1.0), 1.008, 1.0e-12));
			for (const double Boundary : { 2.04, 132.0 })
			{
				const double Below = Rue::Procedural::PlanetRadiusEarth(Boundary * (1.0 - 1.0e-9));
				const double Above = Rue::Procedural::PlanetRadiusEarth(Boundary);
				TestTrue(FString::Printf(TEXT("planet R continuous within 1%% at %g Mearth"), Boundary), FMath::Abs(Below / Above - 1.0) < 0.01);
			}
		});
	});

	Describe(TEXT("Generator"), [this]()
	{
		It(TEXT("builds and parses stable dataset IDs"), [this]()
		{
			FRueGenerationProfile Profile;
			if (!LoadDefaultProfile(*this, Profile))
			{
				return;
			}
			const FRueObjectId Id = Rue::Procedural::MakeDatasetId(Profile, 42);
			TestEqual(TEXT("dataset ID"), Id.ToString(), FString(TEXT("proc.neighbourhood-v1.s000000000000002a")));
			FString Key;
			uint64 Seed = 0;
			TestTrue(TEXT("parses back"), Rue::Procedural::TryParseDatasetId(Id, Key, Seed) && Key == TEXT("neighbourhood-v1") && Seed == 42);
			const FRueObjectId Max = Rue::Procedural::MakeDatasetId(Profile, MAX_uint64);
			TestTrue(TEXT("max seed round trip"), Rue::Procedural::TryParseDatasetId(Max, Key, Seed) && Seed == MAX_uint64);
			FRueObjectId Other;
			FRueObjectId::TryParse(TEXT("rue.solar-system.jpl"), Other);
			TestFalse(TEXT("real dataset is not procedural"), Rue::Procedural::TryParseDatasetId(Other, Key, Seed));
			TestEqual(TEXT("system name"), Rue::Procedural::SystemName(42), FString(TEXT("PS-2A")));
		});

		It(TEXT("is reproducible: same seed gives byte-identical catalog JSON, independent of generation order"), [this]()
		{
			FRueGenerationProfile Profile;
			if (!LoadDefaultProfile(*this, Profile))
			{
				return;
			}
			const FString First = Rue::Procedural::GenerateSystem(Profile, 42).Json;
			Rue::Procedural::GenerateSystem(Profile, 41);
			Rue::Procedural::GenerateSystem(Profile, 7);
			const FString Again = Rue::Procedural::GenerateSystem(Profile, 42).Json;
			TestTrue(TEXT("identical text"), First.Equals(Again, ESearchCase::CaseSensitive));
			TestFalse(TEXT("another seed differs"), First.Equals(Rue::Procedural::GenerateSystem(Profile, 43).Json, ESearchCase::CaseSensitive));
		});

		It(TEXT("matches the golden fixture for seed 42 (set RUE_WRITE_FIXTURES=1 to regenerate after a version bump)"), [this]()
		{
			FRueGenerationProfile Profile;
			if (!LoadDefaultProfile(*this, Profile))
			{
				return;
			}
			const FString Json = NormaliseLineEndings(Rue::Procedural::GenerateSystem(Profile, 42).Json);
			if (FPlatformMisc::GetEnvironmentVariable(TEXT("RUE_WRITE_FIXTURES")) == TEXT("1"))
			{
				TestTrue(TEXT("fixture written"), FFileHelper::SaveStringToFile(Json, *FixturePath(), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
				AddInfo(TEXT("Wrote ") + FixturePath());
				return;
			}
			FString Fixture;
			if (!FFileHelper::LoadFileToString(Fixture, *FixturePath()))
			{
				AddError(TEXT("Missing fixture ") + FixturePath() + TEXT(" (run the tests once with RUE_WRITE_FIXTURES=1)"));
				return;
			}
			TestTrue(TEXT("generator output for seed 42 is unchanged (bump GeneratorVersion and regenerate the fixture on purpose)"),
				NormaliseLineEndings(Fixture).Equals(Json, ESearchCase::CaseSensitive));
		});

		It(TEXT("produces valid, fully labelled, dynamically spaced systems for 300 seeds"), [this]()
		{
			FRueGenerationProfile Profile;
			if (!LoadDefaultProfile(*this, Profile))
			{
				return;
			}
			int32 Systems = 0, Planets = 0, Moons = 0, Ringed = 0, Failures = 0;
			uint64 FirstRingedSeed = 0;
			for (uint64 Seed = 1000; Seed < 1300 && Failures < 5; ++Seed)
			{
				const Rue::Procedural::FRueGeneratedSystem System = Rue::Procedural::GenerateSystem(Profile, Seed);
				const FString Label = FString::Printf(TEXT("seed %llu"), Seed);
				FRueCatalogParseResult Result = Rue::Catalog::ParseDatasetJson(System.Json, Label);
				if (!Result.Dataset.IsSet() || Result.NumWarnings() > 0)
				{
					++Failures;
					AddError(Label + TEXT(": ") + (Result.Diagnostics.IsEmpty() ? FString(TEXT("no dataset")) : Result.Diagnostics[0].ToString()));
					continue;
				}
				const FRueCatalogDataset& Dataset = *Result.Dataset;
				TestTrue(Label + TEXT(": dataset classified procedural"), Dataset.Classification == ERueClassification::Procedural);
				TestEqual(Label + TEXT(": object count"), Dataset.Objects.Num(), 1 + System.NumPlanets + System.NumMoons);
				TMap<FRueObjectId, const FRueCelestialBodyRecord*> ById;
				for (const FRueCelestialBodyRecord& Record : Dataset.Objects)
				{
					ById.Add(Record.Id, &Record);
				}
				const FRueCelestialBodyRecord* Star = ById.FindRef(System.StarId);
				if (!TestNotNull(Label + TEXT(": star"), Star))
				{
					continue;
				}
				const double StarMassKg = *Star->MassKg;
				TArray<const FRueCelestialBodyRecord*> PlanetRecords;
				for (const FRueCelestialBodyRecord& Record : Dataset.Objects)
				{
					bool bLabelled = Record.Classification == ERueClassification::Procedural && Record.Id.ToString().StartsWith(System.DatasetId.ToString())
						&& Record.Name.StartsWith(TEXT("PS-")) && Record.Tags.Contains(TEXT("procedural")) && Record.Source.IsSet();
					bLabelled &= !Record.Orbit.IsSet() || Record.Orbit->Classification == ERueClassification::Procedural;
					bLabelled &= !Record.Rotation.IsSet() || (Record.Rotation->Classification == ERueClassification::Procedural && Record.Rotation->Value.RotationRateRadPerS > 0.0);
					if (!TestTrue(Label + TEXT(": labelled procedural: ") + Record.Id.ToString(), bLabelled))
					{
						++Failures;
					}
					if (Record.ObjectType == ERueObjectType::Planet)
					{
						PlanetRecords.Add(&Record);
					}
					if (Record.ObjectType == ERueObjectType::Moon)
					{
						const FRueCelestialBodyRecord* Planet = ById.FindRef(*Record.ParentId);
						const FRueOrbitalElements& PlanetOrbit = Planet->Orbit->Value;
						const double Hill = PlanetOrbit.SemiMajorAxisM * (1.0 - PlanetOrbit.Eccentricity) * FMath::Pow(*Planet->MassKg / (3.0 * StarMassKg), 1.0 / 3.0);
						const double A = Record.Orbit->Value.SemiMajorAxisM;
						if (!TestTrue(Label + TEXT(": moon between 3 planet radii and 0.4 Hill radii"), A >= 3.0 * *Planet->MeanRadiusM * (1.0 - 1.0e-12) && A <= 0.4 * Hill * (1.0 + 1.0e-12)))
						{
							++Failures;
						}
						++Moons;
					}
					Ringed += Record.Rings.IsSet() ? 1 : 0;
					FirstRingedSeed = FirstRingedSeed == 0 && Record.Rings.IsSet() ? Seed : FirstRingedSeed;
				}
				// Neighbouring planets keep >= K mutual Hill radii between apoapsis and periapsis.
				PlanetRecords.Sort([](const FRueCelestialBodyRecord& L, const FRueCelestialBodyRecord& R) { return L.Orbit->Value.SemiMajorAxisM < R.Orbit->Value.SemiMajorAxisM; });
				for (int32 Index = 1; Index < PlanetRecords.Num(); ++Index)
				{
					const FRueOrbitalElements& Inner = PlanetRecords[Index - 1]->Orbit->Value;
					const FRueOrbitalElements& Outer = PlanetRecords[Index]->Orbit->Value;
					const double H = FMath::Pow((*PlanetRecords[Index - 1]->MassKg + *PlanetRecords[Index]->MassKg) / (3.0 * StarMassKg), 1.0 / 3.0);
					const double Gap = Outer.SemiMajorAxisM * (1.0 - Outer.Eccentricity) - Inner.SemiMajorAxisM * (1.0 + Inner.Eccentricity);
					const double Required = Profile.MinSeparationMutualHill * H * (Inner.SemiMajorAxisM + Outer.SemiMajorAxisM) / 2.0;
					if (!TestTrue(FString::Printf(TEXT("%s: planets %d/%d separated (%.3g m >= %.3g m)"), *Label, Index - 1, Index, Gap, Required), Gap >= Required * (1.0 - 1.0e-9)))
					{
						++Failures;
					}
					TestTrue(Label + TEXT(": eccentricity within the profile bound"), Outer.Eccentricity <= Profile.EccentricityMax);
				}
				Planets += PlanetRecords.Num();

				// The simulation accepts it: finite states for every body.
				FRueCatalog Catalog;
				TArray<FRueCatalogDiagnostic> Diagnostics;
				if (TestTrue(Label + TEXT(": catalog accepts the dataset"), Catalog.AddDataset(MoveTemp(*Result.Dataset), Diagnostics)))
				{
					FRueEphemeris Ephemeris;
					Ephemeris.Build(Catalog);
					TArray<FRueBodyState> States;
					Ephemeris.Evaluate(849268800.0, States);
					bool bFinite = States.Num() == Catalog.NumObjects();
					for (const FRueBodyState& State : States)
					{
						bFinite &= !State.PositionM.ContainsNaN() && State.bOrbitEvaluated == State.bHasOrbit;
					}
					TestTrue(Label + TEXT(": finite, evaluated states"), bFinite);
				}
				++Systems;
			}
			AddInfo(FString::Printf(TEXT("%d systems, %d planets, %d moons, %d ringed bodies; first ringed seed %llu"), Systems, Planets, Moons, Ringed, FirstRingedSeed));
			TestEqual(TEXT("all systems generated"), Systems, 300);
			TestTrue(TEXT("planets, moons and rings all occur"), Planets > 300 && Moons > 50 && Ringed > 5);
		});

		It(TEXT("draws spectral classes with the profile's frequencies (20,000 stars)"), [this]()
		{
			FRueGenerationProfile Profile;
			if (!LoadDefaultProfile(*this, Profile))
			{
				return;
			}
			constexpr int32 N = 20000;
			TMap<FString, int32> Counts;
			bool bMassesInClass = true;
			for (int32 Seed = 0; Seed < N; ++Seed)
			{
				const Rue::Procedural::FRueGeneratedStar Star = Rue::Procedural::GenerateStar(Profile, static_cast<uint64>(Seed));
				Counts.FindOrAdd(Star.SpectralClass)++;
				const FRueSpectralClassSpec* Spec = Profile.SpectralClasses.FindByPredicate([&Star](const FRueSpectralClassSpec& S) { return S.Class == Star.SpectralClass; });
				bMassesInClass &= Spec && Star.MassSolar >= Spec->MassMinSolar && Star.MassSolar <= Spec->MassMaxSolar && FMath::IsFinite(Star.TemperatureK);
			}
			TestTrue(TEXT("every mass lies in its class range"), bMassesInClass);
			for (const FRueSpectralClassSpec& Spec : Profile.SpectralClasses)
			{
				const double Expected = Spec.Fraction * N;
				const double Sigma = FMath::Sqrt(N * Spec.Fraction * (1.0 - Spec.Fraction));
				const int32 Observed = Counts.FindRef(Spec.Class);
				TestTrue(FString::Printf(TEXT("class %s: %d observed vs %.1f expected (4 sigma = %.1f)"), *Spec.Class, Observed, Expected, 4.0 * Sigma + 1.0),
					FMath::Abs(Observed - Expected) <= 4.0 * Sigma + 1.0);
			}
		});
	});
}

#endif
