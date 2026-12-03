// M7 unit tests: galactic frames, the deep-sky catalog, the Milky Way model and its layered
// population, galaxy-star systems, integrated light and deep-sky particle imagery.

#include "Tests/RueTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Astronomy/RueGalacticFrame.h"
#include "Astronomy/RueUnits.h"
#include "Catalog/RueCatalog.h"
#include "Catalog/RueCatalogParser.h"
#include "Core/RueUniverseSubsystem.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Procedural/RueDeepSkyModels.h"
#include "Procedural/RueGalaxyModel.h"
#include "Procedural/RueGenerationProfile.h"
#include "UI/RueFormat.h"

using Rue::Tests::ValueMessage;

namespace
{
	FString DeepSkyPath() { return FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Data/Catalogs/deep_sky.json")); }
	FString GalaxyProfilePath() { return FPaths::Combine(FPaths::ProjectContentDir(), Rue::Galaxy::DefaultProfilePath); }

	double Deg(double Radians) { return FMath::RadiansToDegrees(Radians); }
	double Rad(double Degrees) { return FMath::DegreesToRadians(Degrees); }

	/** Angular difference in degrees, wrapping longitudes. */
	double AngleDiffDeg(double A, double B)
	{
		return FMath::Abs(FMath::UnwindDegrees(A - B));
	}

	struct FGalaxyFixture
	{
		FRueCatalogDataset DeepSky;
		FRueGalaxyProfile Galaxy;
		FRueGenerationProfile Stars;
		FRueGalacticFrame Frame;
		FRueGalaxyModel Model;
		bool bReady = false;

		const FRueCelestialBodyRecord* Find(const TCHAR* Id) const
		{
			return DeepSky.Objects.FindByPredicate([Id](const FRueCelestialBodyRecord& Record) { return Record.Id.ToString() == Id; });
		}
	};

	/** Loads the shipped data (catalog, galaxy profile, star profile) and builds the frame and model. */
	bool LoadFixture(FAutomationTestBase& Test, FGalaxyFixture& Out)
	{
		FRueCatalogParseResult Result = Rue::Catalog::LoadDatasetFile(DeepSkyPath());
		if (!Result.Dataset.IsSet())
		{
			Test.AddError(TEXT("deep-sky catalog failed to load"));
			return false;
		}
		Out.DeepSky = MoveTemp(Result.Dataset.GetValue());
		TArray<FString> Errors;
		if (!Rue::Galaxy::LoadProfileFile(GalaxyProfilePath(), Out.Galaxy, Errors)
			|| !Rue::Procedural::LoadProfileFile(FPaths::Combine(FPaths::ProjectContentDir(), Rue::Procedural::DefaultProfilePath), Out.Stars, Errors))
		{
			Test.AddError(TEXT("profiles: ") + FString::Join(Errors, TEXT("; ")));
			return false;
		}
		const FRueCelestialBodyRecord* Home = Out.Find(Rue::Galaxy::HomeGalaxyId);
		FString Error;
		if (!Home || !Home->Astrometry.IsSet() || !Out.Frame.Initialize(Home->Astrometry->Value.RightAscensionRad, Home->Astrometry->Value.DeclinationRad,
			Out.Galaxy.CentreDistancePc, Out.Galaxy.SunHeightPc, &Error) || !Out.Model.Initialize(Out.Galaxy, Out.Stars, Out.Frame.GetSunPositionPc(), &Error))
		{
			Test.AddError(TEXT("frame/model: ") + Error);
			return false;
		}
		Out.bReady = true;
		return true;
	}

	bool CatalogFailsAfter(FAutomationTestBase& Test, const FString& From, const FString& To, const TCHAR* Expected)
	{
		FString Text;
		FFileHelper::LoadFileToString(Text, *DeepSkyPath());
		Text.ReplaceInline(TEXT("\r\n"), TEXT("\n"));
		if (!Text.Contains(From))
		{
			Test.AddError(FString::Printf(TEXT("test setup: '%s' not in the catalog"), *From));
			return false;
		}
		const FRueCatalogParseResult Result = Rue::Catalog::ParseDatasetJson(Text.Replace(*From, *To), TEXT("mutated deep_sky.json"));
		FString All;
		for (const FRueCatalogDiagnostic& Diagnostic : Result.Diagnostics)
		{
			All += Diagnostic.ToString() + TEXT(" | ");
		}
		if (Result.NumErrors() == 0 || !All.Contains(Expected))
		{
			Test.AddError(FString::Printf(TEXT("'%s' -> '%s' should fail with '%s'; got: %s"), *From, *To, Expected, *All));
			return false;
		}
		return true;
	}

	uint64 HashParticles(const TArray<FRueGalaxyParticle>& Particles)
	{
		uint64 Hash = 1469598103934665603ull;
		auto Mix = [&Hash](double Value)
		{
			uint64 Bits = 0;
			FMemory::Memcpy(&Bits, &Value, sizeof(Bits));
			Hash = (Hash ^ Bits) * 1099511628211ull;
		};
		for (const FRueGalaxyParticle& Particle : Particles)
		{
			Mix(Particle.PositionPc.X);
			Mix(Particle.PositionPc.Y);
			Mix(Particle.PositionPc.Z);
			Mix(Particle.LuminositySolar);
			Mix(Particle.RadiusPc);
		}
		return Hash;
	}
}

BEGIN_DEFINE_SPEC(FRueGalaxySpec, "RUE.Galaxy", RUE_UNIT_TEST_FLAGS)
END_DEFINE_SPEC(FRueGalaxySpec)

void FRueGalaxySpec::Define()
{
	Describe(TEXT("Frames"), [this]()
	{
		It(TEXT("uses an orthonormal, right-handed ICRS -> Galactic rotation"), [this]()
		{
			const Rue::Galactic::FRueRotation3& M = Rue::Galactic::IcrsToGalactic();
			for (int32 I = 0; I < 3; ++I)
			{
				for (int32 J = 0; J < 3; ++J)
				{
					TestTrue(FString::Printf(TEXT("row %d . row %d"), I, J), FMath::Abs(M.Rows[I].Dot(M.Rows[J]) - (I == J ? 1.0 : 0.0)) < 1.0e-9);
				}
			}
			TestTrue(TEXT("determinant +1"), FMath::Abs(M.Rows[0].Cross(M.Rows[1]).Dot(M.Rows[2]) - 1.0) < 1.0e-9);
		});

		It(TEXT("maps the Hipparcos-defined pole and centre to b = 90 deg and (l, b) = (0, 0)"), [this]()
		{
			double L = 0.0, B = 0.0;
			Rue::Galactic::GalacticLongitudeLatitude(Rue::Galactic::IcrsToGalactic().Apply(Rue::Galactic::IcrsDirection(Rad(192.85948), Rad(27.12825))), L, B);
			TestTrue(ValueMessage(TEXT("NGP latitude (deg)"), Deg(B), 90.0), FMath::Abs(Deg(B) - 90.0) < 1.0e-5);
			Rue::Galactic::GalacticLongitudeLatitude(Rue::Galactic::IcrsToGalactic().Apply(Rue::Galactic::IcrsDirection(Rad(266.40500), Rad(-28.93617))), L, B);
			TestTrue(ValueMessage(TEXT("centre longitude (deg)"), Deg(L), 0.0), AngleDiffDeg(Deg(L), 0.0) < 1.0e-4);
			TestTrue(ValueMessage(TEXT("centre latitude (deg)"), Deg(B), 0.0), FMath::Abs(Deg(B)) < 1.0e-4);
		});

		It(TEXT("gives published Galactic coordinates for catalog objects"), [this]()
		{
			FGalaxyFixture F;
			if (!LoadFixture(*this, F))
			{
				return;
			}
			// Reference (l, b) in degrees, as listed by NED/SIMBAD for these positions.
			struct FCase { const TCHAR* Id; double L; double B; };
			const FCase Cases[] = { { TEXT("m31"), 121.1744, -21.5729 }, { TEXT("lmc"), 280.4652, -32.8884 }, { TEXT("milky-way"), 359.9442, -0.0462 } };
			for (const FCase& Case : Cases)
			{
				const FRueCelestialBodyRecord* Record = F.Find(Case.Id);
				if (!TestNotNull(Case.Id, Record) || !TestTrue(TEXT("astrometry"), Record->Astrometry.IsSet()))
				{
					continue;
				}
				double L = 0.0, B = 0.0;
				Rue::Galactic::GalacticLongitudeLatitude(Rue::Galactic::IcrsToGalactic().Apply(
					Rue::Galactic::IcrsDirection(Record->Astrometry->Value.RightAscensionRad, Record->Astrometry->Value.DeclinationRad)), L, B);
				TestTrue(ValueMessage(*FString::Printf(TEXT("%s l (deg)"), Case.Id), Deg(L), Case.L), AngleDiffDeg(Deg(L), Case.L) < 0.01);
				TestTrue(ValueMessage(*FString::Printf(TEXT("%s b (deg)"), Case.Id), Deg(B), Case.B), FMath::Abs(Deg(B) - Case.B) < 0.01);
			}
		});

		It(TEXT("puts Sgr A* at the galactocentric origin and the Sun at (-R0 cos t, 0, z_sun)"), [this]()
		{
			FGalaxyFixture F;
			if (!LoadFixture(*this, F))
			{
				return;
			}
			const FRueAstrometry& Centre = F.Find(Rue::Galaxy::HomeGalaxyId)->Astrometry->Value;
			const FVector3d Origin = F.Frame.SkyToGalactocentricPc(Centre.RightAscensionRad, Centre.DeclinationRad, F.Galaxy.CentreDistancePc);
			TestTrue(ValueMessage(TEXT("Sgr A* (pc)"), Origin, FVector3d::ZeroVector), Origin.Size() < 1.0e-9);
			const double SinT = F.Galaxy.SunHeightPc / F.Galaxy.CentreDistancePc;
			const FVector3d Expected(-F.Galaxy.CentreDistancePc * FMath::Sqrt(1.0 - SinT * SinT), 0.0, F.Galaxy.SunHeightPc);
			TestTrue(ValueMessage(TEXT("Sun (pc)"), F.Frame.GetSunPositionPc(), Expected), Rue::Tests::VectorNearlyEqual(F.Frame.GetSunPositionPc(), Expected, 1.0e-9));
			TestEqual(TEXT("R0 from GRAVITY 2019"), F.Galaxy.CentreDistancePc, 8178.0);
			TestEqual(TEXT("z_sun from Bennett & Bovy 2019"), F.Galaxy.SunHeightPc, 20.8);
		});

		It(TEXT("round-trips star-system and galactocentric coordinates at all scales"), [this]()
		{
			FGalaxyFixture F;
			if (!LoadFixture(*this, F))
			{
				return;
			}
			const FVector3d Origin = F.Frame.GetSunPositionPc();
			for (const double Meters : { 1.0e3, Rue::Units::MetersPerAstronomicalUnit, 3.0e16, 1.0e21, 3.0e23 })
			{
				const FVector3d Point = FVector3d(0.6, -0.48, 0.64) * Meters;
				const FVector3d Back = F.Frame.GalactocentricPcToSystemM(Origin, F.Frame.SystemToGalactocentricPc(Origin, Point));
				// The point is added to the Sun's galactocentric position (X ~ -8178 pc), whose rounding step is 9.1e-13 pc:
				// up to half of it (~14 km) per component. 2e-12 pc (~62 km) covers that, plus relative rounding of the point.
				const double Tolerance = 2.0e-12 * Rue::Units::MetersPerParsec + 1.0e-14 * Meters;
				TestTrue(ValueMessage(*FString::Printf(TEXT("round trip at %g m"), Meters), Back, Point), Rue::Tests::VectorNearlyEqual(Back, Point, Tolerance));
			}
			// Ecliptic north is tilted ~60 deg from the Galactic pole (the ecliptic pole lies at b = +29.8 deg).
			const FVector3d EclipticNorth = F.Frame.GetEclipticToGalactocentric().Apply(FVector3d(0.0, 0.0, 1.0));
			TestTrue(ValueMessage(TEXT("ecliptic pole latitude (deg)"), Deg(FMath::Asin(EclipticNorth.Z)), 29.8), FMath::Abs(Deg(FMath::Asin(EclipticNorth.Z)) - 29.8) < 0.3);
		});

		It(TEXT("rejects invalid frame parameters"), [this]()
		{
			FRueGalacticFrame Frame;
			TestFalse(TEXT("negative R0"), Frame.Initialize(1.0, -0.5, -8000.0, 20.0));
			TestFalse(TEXT("NaN"), Frame.Initialize(Rue::Tests::NaN(), -0.5, 8000.0, 20.0));
			TestFalse(TEXT("Sun height above 10% of R0"), Frame.Initialize(1.0, -0.5, 8000.0, 900.0));
			TestFalse(TEXT("left invalid"), Frame.IsValid());
		});
	});

	Describe(TEXT("DeepSkyCatalog"), [this]()
	{
		It(TEXT("loads cleanly with sourced astrometry for every object"), [this]()
		{
			const FRueCatalogParseResult Result = Rue::Catalog::LoadDatasetFile(DeepSkyPath());
			TestEqual(TEXT("errors"), Result.NumErrors(), 0);
			TestEqual(TEXT("warnings"), Result.NumWarnings(), 0);
			if (!TestTrue(TEXT("dataset"), Result.Dataset.IsSet()))
			{
				return;
			}
			const FRueCatalogDataset& Dataset = *Result.Dataset;
			TestEqual(TEXT("objects"), Dataset.Objects.Num(), 15);
			int32 Galaxies = 0, Nebulae = 0, Clusters = 0;
			for (const FRueCelestialBodyRecord& Record : Dataset.Objects)
			{
				TestTrue(Record.Id.ToString() + TEXT(": astrometry"), Record.Astrometry.IsSet() && Record.Astrometry->Source.IsSet()
					&& !Record.Astrometry->Source->SourceIdentifier.IsEmpty() && Record.Astrometry->Classification == ERueClassification::Observed);
				TestTrue(Record.Id.ToString() + TEXT(": morphology"), Record.Morphology.IsSet() && Record.Morphology->Value.VisualRadiusM > 0.0);
				Galaxies += Record.ObjectType == ERueObjectType::Galaxy;
				Nebulae += Record.ObjectType == ERueObjectType::Nebula;
				Clusters += Record.ObjectType == ERueObjectType::Cluster;
			}
			TestEqual(TEXT("galaxies"), Galaxies, 9);
			TestEqual(TEXT("nebulae"), Nebulae, 4);
			TestEqual(TEXT("clusters"), Clusters, 2);
			const FRueCelestialBodyRecord* M31 = Dataset.Objects.FindByPredicate([](const FRueCelestialBodyRecord& R) { return R.Id.ToString() == TEXT("m31"); });
			if (TestNotNull(TEXT("m31"), M31))
			{
				TestTrue(ValueMessage(TEXT("M31 distance (kpc)"), M31->Astrometry->Value.DistanceM / Rue::Units::MetersPerParsec / 1000.0, 761.0),
					Rue::Tests::NearlyEqualRelative(M31->Astrometry->Value.DistanceM / Rue::Units::MetersPerParsec, 761000.0, 1.0e-12));
				TestTrue(TEXT("M31 photometry V = 3.44"), M31->Photometry.IsSet() && M31->Photometry->Value.ApparentMagnitudeV == 3.44);
				TestTrue(TEXT("M31 source names the paper"), M31->Astrometry->Source->SourceIdentifier.Contains(TEXT("2021ApJ...920...84L")));
			}
		});

		It(TEXT("rejects invalid astrometry, photometry and morphology"), [this]()
		{
			CatalogFailsAfter(*this, TEXT("\"referenceFrame\": \"icrs\""), TEXT("\"referenceFrame\": \"fk4\""), TEXT("unsupported value 'fk4'"));
			CatalogFailsAfter(*this, TEXT("\"apparentMagnitudeV\": 3.44"), TEXT("\"apparentMagnitudeV\": 99.0"), TEXT("must lie in [-30, 40] mag"));
			CatalogFailsAfter(*this, TEXT("\"model\": \"spiral\""), TEXT("\"model\": \"pinwheel\""), TEXT("unknown model 'pinwheel'"));
			CatalogFailsAfter(*this, TEXT("\"objectType\": \"cluster\""), TEXT("\"objectType\": \"starcluster\""), TEXT("unknown objectType 'starcluster'"));
			// A sky-placed object cannot also orbit a parent.
			CatalogFailsAfter(*this, TEXT("\"id\": \"m31\",\n      \"name\": \"Andromeda Galaxy (M31)\",\n      \"objectType\": \"galaxy\",\n      \"parentId\": null"),
				TEXT("\"id\": \"m31\",\n      \"name\": \"Andromeda Galaxy (M31)\",\n      \"objectType\": \"galaxy\",\n      \"parentId\": \"m33\""),
				TEXT("cannot have an orbit or a parentId"));
		});
	});

	Describe(TEXT("Model"), [this]()
	{
		It(TEXT("parses the galaxy profile and rejects bad values"), [this]()
		{
			FString Text;
			FFileHelper::LoadFileToString(Text, *GalaxyProfilePath());
			Text.ReplaceInline(TEXT("\r\n"), TEXT("\n"));
			FRueGalaxyProfile Profile;
			TArray<FString> Errors;
			TestTrue(TEXT("shipped profile parses"), Rue::Galaxy::ParseProfileJson(Text, Profile, Errors));
			TestEqual(TEXT("key"), Profile.Key(), FString(TEXT("milkyway-v1")));
			TestEqual(TEXT("sourced parameters"), Profile.Parameters.Num(), 13);
			for (const FRueGalaxyParameter& Parameter : Profile.Parameters)
			{
				TestFalse(Parameter.Name + TEXT(" has a source"), Parameter.Source.IsEmpty());
			}
			// M11 evolved stars.
			TestTrue(TEXT("evolved populations enabled"), Profile.Evolved.IsEnabled());
			TestEqual(TEXT("evolved-star model parameters"), Profile.Evolved.Parameters.Num(), 11);
			for (const FRueGalaxyParameter& Parameter : Profile.Evolved.Parameters)
			{
				TestFalse(Parameter.Name + TEXT(" has a source"), Parameter.Source.IsEmpty());
			}
			TestTrue(TEXT("white-dwarf cooling rows"), Profile.Evolved.Cooling.Num() >= 20);
			TestTrue(TEXT("giant luminosity bins"), Profile.Evolved.GiantBins.Num() >= 5);
			Errors.Reset();
			TestFalse(TEXT("negative white-dwarf density rejected"), Rue::Galaxy::ParseProfileJson(Text.Replace(TEXT("\"value\": 0.00449"), TEXT("\"value\": -0.00449")), Profile, Errors));
			Errors.Reset();
			TestFalse(TEXT("IFMR above the Chandrasekhar mass rejected"), Rue::Galaxy::ParseProfileJson(Text.Replace(TEXT("\"value\": 0.394"), TEXT("\"value\": 0.79")), Profile, Errors));
			TestTrue(TEXT("error names the relation"), FString::Join(Errors, TEXT(" ")).Contains(TEXT("Chandrasekhar")));
			Errors.Reset();
			TestFalse(TEXT("giant bin with wrong bounds rejected"), Rue::Galaxy::ParseProfileJson(Text.Replace(TEXT("\"logLuminosityMaxSolar\": 1.75"), TEXT("\"logLuminosityMaxSolar\": 1.8")), Profile, Errors));
			Errors.Reset();
			FRueGalaxyProfile Plain;
			const int32 Cut = Text.Find(TEXT(",\n  \"evolvedStars\""));
			if (TestTrue(TEXT("test setup: evolvedStars section found"), Cut != INDEX_NONE))
			{
				TestTrue(TEXT("a profile without evolvedStars still parses"), Rue::Galaxy::ParseProfileJson(Text.Left(Cut) + TEXT("\n}\n"), Plain, Errors));
				TestFalse(TEXT("and has no evolved populations"), Plain.Evolved.IsEnabled());
			}
			Errors.Reset();
			TestFalse(TEXT("newer schema rejected"), Rue::Galaxy::ParseProfileJson(Text.Replace(TEXT("\"schemaVersion\": 1"), TEXT("\"schemaVersion\": 2")), Profile, Errors));
			Errors.Reset();
			TestFalse(TEXT("R0 out of range rejected"), Rue::Galaxy::ParseProfileJson(Text.Replace(TEXT("\"value\": 8178.0"), TEXT("\"value\": 81780.0")), Profile, Errors));
			TestTrue(TEXT("error names the field"), FString::Join(Errors, TEXT(" ")).Contains(TEXT("galacticCentreDistancePc")));
		});

		It(TEXT("reproduces the sourced local density, scale heights, scale lengths and bulge share"), [this]()
		{
			FGalaxyFixture F;
			if (!LoadFixture(*this, F))
			{
				return;
			}
			const FVector3d Sun = F.Model.GetSunPositionPc();
			const double Local = F.Model.ThinDiskDensity(Sun) + F.Model.ThickDiskDensity(Sun);
			TestTrue(ValueMessage(TEXT("disc density at the Sun (pc^-3)"), Local, F.Galaxy.LocalSystemDensityPerPc3),
				Rue::Tests::NearlyEqualRelative(Local, F.Galaxy.LocalSystemDensityPerPc3, 1.0e-9));
			TestTrue(TEXT("bulge negligible at the Sun"), F.Model.BulgeDensity(Sun) < 1.0e-3 * Local);
			const double ThickRatio = F.Model.ThickDiskDensity(Sun) / F.Model.ThinDiskDensity(Sun);
			TestTrue(ValueMessage(TEXT("thick / thin at the Sun"), ThickRatio, 0.04), Rue::Tests::NearlyEqualRelative(ThickRatio, 0.04, 1.0e-9));
			const FVector3d Up(0.0, 0.0, F.Galaxy.ThinDiskScaleHeightPc);
			TestTrue(TEXT("thin-disc e-folding height"), Rue::Tests::NearlyEqualRelative(F.Model.ThinDiskDensity(Sun + Up) / F.Model.ThinDiskDensity(Sun), FMath::Exp(-1.0), 1.0e-9));
			const FVector3d Out = FVector3d(Sun.X, Sun.Y, 0.0).GetSafeNormal() * F.Galaxy.ThickDiskScaleLengthPc;
			TestTrue(TEXT("thick-disc e-folding length"), Rue::Tests::NearlyEqualRelative(F.Model.ThickDiskDensity(Sun + Out) / F.Model.ThickDiskDensity(Sun), FMath::Exp(-1.0), 1.0e-9));
			TestTrue(ValueMessage(TEXT("arm factor at the Sun"), F.Model.ArmFactor(FVector2d(Sun.X, Sun.Y).Size(), FMath::Atan2(Sun.Y, Sun.X)), 1.0),
				FMath::Abs(F.Model.ArmFactor(FVector2d(Sun.X, Sun.Y).Size(), FMath::Atan2(Sun.Y, Sun.X)) - 1.0) < 1.0e-9);
			double Mean = 0.0;
			constexpr int32 Samples = 7200;
			for (int32 Index = 0; Index < Samples; ++Index)
			{
				Mean += F.Model.ArmFactor(6000.0, UE_DOUBLE_TWO_PI * (Index + 0.5) / Samples) / Samples;
			}
			TestTrue(ValueMessage(TEXT("azimuthal mean of the arm factor"), Mean, 1.0), FMath::Abs(Mean - 1.0) < 1.0e-6);
			TestTrue(ValueMessage(TEXT("bulge share"), F.Model.GetBulgeSystems() / F.Model.GetTotalSystems(), 0.3),
				Rue::Tests::NearlyEqualRelative(F.Model.GetBulgeSystems() / F.Model.GetTotalSystems(), 0.3, 1.0e-9));
			TestTrue(ValueMessage(TEXT("total star systems"), F.Model.GetTotalSystems(), 1.0e11), F.Model.GetTotalSystems() > 3.0e10 && F.Model.GetTotalSystems() < 3.0e11);
			// Bar near end in the first Galactic quadrant: towards l = +30 deg the bulge is denser than towards l = -30 deg at equal distance.
			const FVector3d TowardsPositiveL = FVector3d(-FMath::Cos(Rad(30.0)), FMath::Sin(Rad(30.0)), 0.0) * 2000.0;
			const FVector3d TowardsNegativeL = FVector3d(-FMath::Cos(Rad(30.0)), -FMath::Sin(Rad(30.0)), 0.0) * 2000.0;
			TestTrue(TEXT("bar near end at positive longitude"), F.Model.BulgeDensity(TowardsPositiveL) > 2.0 * F.Model.BulgeDensity(TowardsNegativeL));
		});

		It(TEXT("splits stars into luminosity bands that cover the profile"), [this]()
		{
			FGalaxyFixture F;
			if (!LoadFixture(*this, F))
			{
				return;
			}
			double Sum = 0.0;
			TSet<FString> Keys;
			for (int32 Index = 0; Index < F.Model.GetBands().Num(); ++Index)
			{
				const FRueGalaxyBand& Band = F.Model.GetBands()[Index];
				Sum += Band.Population == ERueGalaxyPopulation::MainSequence ? Band.Fraction : 0.0;
				TestTrue(TEXT("band ") + F.Model.BandKey(Index) + TEXT(" radius within limits"),
					Band.GenerationRadiusPc >= F.Galaxy.ProximityRadiusPc - 1.0e-9 && Band.GenerationRadiusPc <= F.Galaxy.MaxGenerationRadiusPc + 1.0e-9);
				TestTrue(TEXT("cell edge"), Band.CellEdgePc >= F.Galaxy.MinCellEdgePc);
				TestFalse(TEXT("band key unique: ") + F.Model.BandKey(Index), Keys.Contains(F.Model.BandKey(Index)));
				Keys.Add(F.Model.BandKey(Index));
			}
			TestTrue(ValueMessage(TEXT("main-sequence band fractions sum"), Sum, 1.0), FMath::Abs(Sum - 1.0) < 1.0e-9);
			// M11: the evolved populations add their sourced local densities on top of the main-sequence systems.
			const double Local = F.Galaxy.LocalSystemDensityPerPc3;
			const double Giants = F.Model.GetPopulationFraction(ERueGalaxyPopulation::Giant) * Local;
			const double Dwarfs = F.Model.GetPopulationFraction(ERueGalaxyPopulation::WhiteDwarf) * Local;
			TestTrue(ValueMessage(TEXT("red giants per pc^3 at the Sun"), Giants, F.Galaxy.Evolved.GiantLocalDensityPerPc3()),
				Rue::Tests::NearlyEqualRelative(Giants, F.Galaxy.Evolved.GiantLocalDensityPerPc3(), 1.0e-9));
			TestTrue(ValueMessage(TEXT("white dwarfs per pc^3 at the Sun (Hollands et al. 2018)"), Dwarfs, 4.49e-3),
				Rue::Tests::NearlyEqualRelative(Dwarfs, 4.49e-3, 1.0e-9));
			int32 Bands = 0;
			for (const FRueGalaxyBand& Band : F.Model.GetBands())
			{
				Bands += Band.Population == ERueGalaxyPopulation::Giant ? 1 : 0;
			}
			TestEqual(TEXT("one band per giant luminosity bin"), Bands, F.Galaxy.Evolved.GiantBins.Num());
			// A solar-luminosity star reaches bolometric magnitude 6.5 at 10 pc x 10^((6.5 - 4.74) / 5) = 22.5 pc.
			TestTrue(ValueMessage(TEXT("visibility distance (pc)"), Rue::Galaxy::VisibilityDistancePc(1.0, 6.5), 22.491),
				FMath::Abs(Rue::Galaxy::VisibilityDistancePc(1.0, 6.5) - 22.4905) < 1.0e-3);
		});

		It(TEXT("generates cells deterministically, independent of order, with round-tripping IDs"), [this]()
		{
			FGalaxyFixture F;
			if (!LoadFixture(*this, F))
			{
				return;
			}
			// A: the faintest band, a cell next to the Sun. B: the 100-1000 Lsun band, the cell holding the Sun.
			const int32 BrightBand = F.Model.GetBands().IndexOfByPredicate([](const FRueGalaxyBand& Band) { return Band.Exponent == 2; });
			if (!TestTrue(TEXT("band 1e2 exists"), BrightBand != INDEX_NONE))
			{
				return;
			}
			const double Edge = F.Model.GetBands()[BrightBand].CellEdgePc;
			const FVector3d Sun = F.Model.GetSunPositionPc();
			const FRueGalaxyCellKey A{ 0, FIntVector(-4100, 3, 10) };
			const FRueGalaxyCellKey B{ BrightBand, FIntVector(FMath::FloorToInt(Sun.X / Edge), FMath::FloorToInt(Sun.Y / Edge), FMath::FloorToInt(Sun.Z / Edge)) };
			TArray<FRueGalaxyStar> A1, B1, A2, B2;
			F.Model.GenerateCell(A, A1);
			F.Model.GenerateCell(B, B1);
			F.Model.GenerateCell(B, B2);
			F.Model.GenerateCell(A, A2);
			auto Same = [](const TArray<FRueGalaxyStar>& X, const TArray<FRueGalaxyStar>& Y)
			{
				if (X.Num() != Y.Num())
				{
					return false;
				}
				for (int32 Index = 0; Index < X.Num(); ++Index)
				{
					if (X[Index].Id != Y[Index].Id || X[Index].PositionPc != Y[Index].PositionPc || X[Index].SystemSeed != Y[Index].SystemSeed
						|| X[Index].Star.MassSolar != Y[Index].Star.MassSolar)
					{
						return false;
					}
				}
				return true;
			};
			TestTrue(TEXT("cell A repeatable"), Same(A1, A2));
			TestTrue(TEXT("cell B repeatable"), Same(B1, B2));
			TestTrue(TEXT("bright cell near the Sun has stars"), B1.Num() > 0);
			for (const FRueGalaxyStar& Star : B1)
			{
				FRueGalaxyCellKey Key;
				int32 Index = 0;
				FRueGalaxyStar Found;
				if (!TestTrue(TEXT("ID parses"), F.Model.TryParseStarId(Star.Id, Key, Index)) || !TestTrue(TEXT("star found by ID"), F.Model.FindStar(Star.Id, Found)))
				{
					break;
				}
				TestTrue(TEXT("same star"), Key == Star.Cell && Index == Star.Index && Found.PositionPc == Star.PositionPc);
				const FRueGalaxyBand& Band = F.Model.GetBands()[Key.Band];
				TestTrue(TEXT("luminosity inside its band"), Star.Star.LuminositySolar >= Band.LuminosityMinSolar * 0.98 && Star.Star.LuminositySolar <= Band.LuminosityMaxSolar * 1.02);
				const FVector3d Min = FVector3d(Key.Cell.X, Key.Cell.Y, Key.Cell.Z) * Band.CellEdgePc;
				TestTrue(TEXT("inside its cell"), FBox3d(Min, Min + FVector3d(Band.CellEdgePc)).IsInsideOrOn(Star.PositionPc));
				break; // one full check is enough; the loop above covers parse/find for the first star
			}
			FRueGalaxyCellKey Key;
			int32 Index = 0;
			FRueObjectId Bad;
			FRueObjectId::TryParse(TEXT("proc.milkyway-v1.b0.c01_2_3.k0"), Bad);
			TestFalse(TEXT("non-canonical ID rejected"), F.Model.TryParseStarId(Bad, Key, Index));
			FRueObjectId::TryParse(TEXT("proc.neighbourhood-v1.s000000000000002a"), Bad);
			TestFalse(TEXT("other prefix rejected"), F.Model.TryParseStarId(Bad, Key, Index));
		});

		It(TEXT("keeps the Sun's neighbourhood free of procedural stars and finds the nearest ones"), [this]()
		{
			FGalaxyFixture F;
			if (!LoadFixture(*this, F))
			{
				return;
			}
			TArray<FRueGalaxyStar> Near;
			F.Model.StarsNear(F.Model.GetSunPositionPc(), F.Galaxy.SunExclusionRadiusPc, Near);
			TestEqual(TEXT("stars within the exclusion radius"), Near.Num(), 0);
			F.Model.StarsNear(F.Model.GetSunPositionPc(), 5.0, Near);
			// 0.081 systems pc^-3 within 5 pc (minus the 1 pc exclusion): ~42 expected.
			TestTrue(FString::Printf(TEXT("stars within 5 pc: %d (expect 42 +/- 26)"), Near.Num()), Near.Num() >= 16 && Near.Num() <= 68);
			for (int32 Index = 1; Index < Near.Num(); ++Index)
			{
				TestTrue(TEXT("sorted by distance"), (Near[Index - 1].PositionPc - F.Model.GetSunPositionPc()).Size() <= (Near[Index].PositionPc - F.Model.GetSunPositionPc()).Size());
			}
		});

		It(TEXT("matches the expected counts statistically and stays within the rendering budget"), [this]()
		{
			FGalaxyFixture F;
			if (!LoadFixture(*this, F))
			{
				return;
			}
			int64 Generated = 0;
			int64 GeneratedByPopulation[3] = { 0, 0, 0 };
			int64 Drawn = 0;
			double Expected = 0.0;
			int32 Cells = 0;
			TArray<FIntVector> CellList;
			TArray<FRueGalaxyStar> Stars;
			for (int32 Band = 0; Band < F.Model.GetBands().Num(); ++Band)
			{
				F.Model.CellsAround(Band, F.Model.GetSunPositionPc(), CellList);
				for (const FIntVector& Cell : CellList)
				{
					const FRueGalaxyCellKey Key{ Band, Cell };
					F.Model.GenerateCell(Key, Stars);
					Generated += Stars.Num();
					GeneratedByPopulation[static_cast<int32>(F.Model.GetBands()[Band].Population)] += Stars.Num();
					for (const FRueGalaxyStar& Star : Stars)
					{
						Drawn += F.Model.IsReplacedByRealSky(Star) ? 0 : 1;
					}
					Expected += FMath::Min(F.Model.ExpectedStars(Key), static_cast<double>(FRueGalaxyModel::MaxStarsPerCell));
					++Cells;
				}
			}
			AddInfo(FString::Printf(TEXT("Around the Sun: %d cells, %lld stars generated (%lld main sequence, %lld red giants, %lld white dwarfs), %.0f expected; %lld drawn (the rest are replaced by the real sky)"),
				Cells, Generated, GeneratedByPopulation[0], GeneratedByPopulation[1], GeneratedByPopulation[2], Expected, Drawn));
			TestTrue(TEXT("count within 4 sigma of expectation (plus the exclusion zone)"), FMath::Abs(Generated - Expected) <= 4.0 * FMath::Sqrt(Expected) + 10.0);
			// Budgets: the M7 main-sequence budget is unchanged; the M11 evolved stars add their own (ADR-030).
			TestTrue(TEXT("rendering budget: at most 120,000 main-sequence stars around the Sun"), GeneratedByPopulation[0] <= 120000);
			TestTrue(TEXT("rendering budget: at most 160,000 stars of all populations around the Sun"), Generated <= 160000);
		});

		It(TEXT("generates a valid, deterministic system around a galaxy star"), [this]()
		{
			FGalaxyFixture F;
			if (!LoadFixture(*this, F))
			{
				return;
			}
			TArray<FRueGalaxyStar> Near;
			F.Model.StarsNear(F.Model.GetSunPositionPc(), 6.0, Near);
			if (!TestTrue(TEXT("a nearby star"), Near.Num() > 0))
			{
				return;
			}
			const FRueGalaxyStar& Star = Near[0];
			const Rue::Procedural::FRueGeneratedSystem System = F.Model.GenerateSystemFor(Star);
			TestTrue(TEXT("same JSON twice"), System.Json == F.Model.GenerateSystemFor(Star).Json);
			TestEqual(TEXT("dataset ID is the star ID"), System.DatasetId.ToString(), Star.Id.ToString());
			const FRueCatalogParseResult Result = Rue::Catalog::ParseDatasetJson(System.Json, TEXT("galaxy star system"));
			TestEqual(TEXT("parser errors"), Result.NumErrors(), 0);
			TestEqual(TEXT("parser warnings"), Result.NumWarnings(), 0);
			if (TestTrue(TEXT("dataset"), Result.Dataset.IsSet()))
			{
				const FRueCelestialBodyRecord& Root = Result.Dataset->Objects[0];
				TestEqual(TEXT("root is the star"), Root.Id.ToString(), Star.Id.ToString() + TEXT(".star"));
				TestTrue(TEXT("star mass equals the galaxy star's"), Root.MassKg.IsSet()
					&& Rue::Tests::NearlyEqualRelative(*Root.MassKg, Star.Star.MassSolar * (1.3271244e20 / Rue::Units::GravitationalConstant), 1.0e-12));
				TestTrue(TEXT("placement recorded"), Result.Dataset->Description.Contains(TEXT("procedural galaxy")));
			}
		});

		It(TEXT("samples integrated light deterministically with the model's bulge share"), [this]()
		{
			FGalaxyFixture F;
			if (!LoadFixture(*this, F))
			{
				return;
			}
			TArray<FRueGalaxyParticle> First, Second;
			F.Model.GenerateIntegratedLight(First);
			F.Model.GenerateIntegratedLight(Second);
			TestEqual(TEXT("count"), First.Num(), F.Galaxy.IntegratedLightParticles);
			TestTrue(TEXT("deterministic"), HashParticles(First) == HashParticles(Second));
			int32 Bulge = 0, Outside = 0;
			double Light = 0.0;
			for (const FRueGalaxyParticle& Particle : First)
			{
				Light += Particle.LuminositySolar;
				Bulge += Particle.Color.Equals(FLinearColor(1.0f, 0.78f, 0.55f)) ? 1 : 0;
				Outside += FVector2d(Particle.PositionPc.X, Particle.PositionPc.Y).Size() > F.Galaxy.DiskOuterRadiusPc ? 1 : 0;
			}
			const double BulgeShare = static_cast<double>(Bulge) / First.Num();
			TestTrue(ValueMessage(TEXT("bulge share of particles"), BulgeShare, 0.3), FMath::Abs(BulgeShare - 0.3) < 0.01);
			TestEqual(TEXT("particles beyond the disc edge"), Outside, 0);
			TestTrue(ValueMessage(TEXT("total light (Lsun)"), Light, F.Model.GetTotalSystems() * F.Model.GetMeanLuminositySolar()),
				Rue::Tests::NearlyEqualRelative(Light, F.Model.GetTotalSystems() * F.Model.GetMeanLuminositySolar(), 1.0e-6));
		});
	});

	Describe(TEXT("DeepSkyImagery"), [this]()
	{
		It(TEXT("generates every object's particles deterministically inside its envelope"), [this]()
		{
			FGalaxyFixture F;
			if (!LoadFixture(*this, F))
			{
				return;
			}
			for (const FRueCelestialBodyRecord& Record : F.DeepSky.Objects)
			{
				if (Record.Id.ToString() == Rue::Galaxy::HomeGalaxyId)
				{
					continue; // the Milky Way is drawn by the galaxy model
				}
				const uint64 Seed = Rue::DeepSky::SeedFor(Record.Id, F.Galaxy.Seed);
				TArray<FRueGalaxyParticle> First, Second;
				Rue::DeepSky::GenerateParticles(Record, F.Stars, Seed, First);
				Rue::DeepSky::GenerateParticles(Record, F.Stars, Seed, Second);
				TestEqual(Record.Id.ToString() + TEXT(": budget"), First.Num(), Rue::DeepSky::ParticleBudget(Record.Morphology->Value.Model));
				TestTrue(Record.Id.ToString() + TEXT(": deterministic"), HashParticles(First) == HashParticles(Second));
				const double RadiusPc = Record.Morphology->Value.VisualRadiusM / Rue::Units::MetersPerParsec;
				int32 Inside = 0;
				for (const FRueGalaxyParticle& Particle : First)
				{
					Inside += Particle.PositionPc.Size() <= 2.0 * RadiusPc ? 1 : 0;
				}
				TestTrue(FString::Printf(TEXT("%s: %d of %d particles within 2 visual radii"), *Record.Id.ToString(), Inside, First.Num()), Inside >= 0.95 * First.Num());
			}
		});

		It(TEXT("orients galaxies by the catalog position angle and axis ratio"), [this]()
		{
			FGalaxyFixture F;
			if (!LoadFixture(*this, F))
			{
				return;
			}
			const FRueCelestialBodyRecord* M31 = F.Find(TEXT("m31"));
			if (!TestNotNull(TEXT("m31"), M31))
			{
				return;
			}
			const Rue::Galactic::FRueRotation3 Axes = Rue::DeepSky::ObjectAxesInIcrs(*M31, 1);
			const FVector3d Sight = Rue::Galactic::IcrsDirection(M31->Astrometry->Value.RightAscensionRad, M31->Astrometry->Value.DeclinationRad);
			const FVector3d East = FVector3d(0.0, 0.0, 1.0).Cross(Sight).GetSafeNormal();
			const FVector3d North = Sight.Cross(East);
			const double Pa = Deg(FMath::Atan2(Axes.Rows[0].Dot(East), Axes.Rows[0].Dot(North)));
			TestTrue(ValueMessage(TEXT("major-axis position angle (deg)"), Pa, 35.0), FMath::Abs(Pa - 35.0) < 1.0e-6);
			TestTrue(TEXT("major axis in the plane of the sky"), FMath::Abs(Axes.Rows[0].Dot(Sight)) < 1.0e-12);
			const double Ratio = *M31->Morphology->Value.AngularMinorAxisRad / *M31->Morphology->Value.AngularMajorAxisRad;
			TestTrue(ValueMessage(TEXT("cos(inclination) = axis ratio"), FMath::Abs(Axes.Rows[2].Dot(Sight)), Ratio), FMath::Abs(FMath::Abs(Axes.Rows[2].Dot(Sight)) - Ratio) < 1.0e-12);
			bool bSourced = false;
			const double Luminosity = Rue::DeepSky::TotalLuminositySolar(*M31, bSourced);
			// V = 3.44 at 761 kpc: M_V = -20.97, L_V = 10^(-0.4 (M_V - 4.81)) = 2.0e10 Lsun.
			TestTrue(ValueMessage(TEXT("M31 L_V (Lsun)"), Luminosity, 2.0e10), bSourced && Luminosity > 1.8e10 && Luminosity < 2.2e10);
		});
	});

	Describe(TEXT("Interaction"), [this]()
	{
		It(TEXT("searches the star system and the galaxy catalog together"), [this]()
		{
			FRueCatalog System, Galaxy;
			TArray<FRueCatalogDiagnostic> Diagnostics;
			FRueCatalogParseResult Solar = Rue::Catalog::LoadDatasetFile(FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Data/Catalogs/solar_system.json")));
			FRueCatalogParseResult DeepSky = Rue::Catalog::LoadDatasetFile(DeepSkyPath());
			if (!TestTrue(TEXT("catalogs load"), Solar.Dataset.IsSet() && DeepSky.Dataset.IsSet()))
			{
				return;
			}
			System.AddDataset(MoveTemp(Solar.Dataset.GetValue()), Diagnostics);
			Galaxy.AddDataset(MoveTemp(DeepSky.Dataset.GetValue()), Diagnostics);
			const FRueCatalog* Both[] = { &System, &Galaxy };
			TArray<FRueSearchResult> Results = Rue::Search::Run(MakeArrayView(Both), TEXT("andromeda"), 5);
			TestTrue(TEXT("Andromeda found by name prefix"), !Results.IsEmpty() && Results[0].Id.ToString() == TEXT("m31"));
			Results = Rue::Search::Run(MakeArrayView(Both), TEXT("m42"), 5);
			TestTrue(TEXT("M42 found by ID"), !Results.IsEmpty() && Results[0].Name == TEXT("Orion Nebula (M42)") && Results[0].ObjectType == ERueObjectType::Nebula);
			Results = Rue::Search::Run(MakeArrayView(Both), TEXT("earth"), 5);
			TestTrue(TEXT("system bodies still found"), !Results.IsEmpty() && Results[0].Id.ToString() == TEXT("earth"));
		});

		It(TEXT("formats galactic and intergalactic distances"), [this]()
		{
			TestEqual(TEXT("1 ly"), Rue::Format::Distance(Rue::Units::MetersPerLightYear), FString(TEXT("1.000 ly")));
			TestEqual(TEXT("Pleiades"), Rue::Format::Distance(135.0 * Rue::Units::MetersPerParsec), FString(TEXT("440.311 ly")));
			TestEqual(TEXT("M31"), Rue::Format::Distance(761000.0 * Rue::Units::MetersPerParsec), FString(TEXT("2,482,050 ly (761.00 kpc)")));
			TestEqual(TEXT("M87"), Rue::Format::Distance(16.52e6 * Rue::Units::MetersPerParsec), FString(TEXT("53.88 million ly (16.52 Mpc)")));
		});
	});
}

#endif
