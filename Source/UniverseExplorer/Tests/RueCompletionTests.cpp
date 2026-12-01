// M10 (completion) unit tests: proper motion of the real-sky stars, validated against independent
// SIMBAD J2000 positions; the astrometry and star-catalogue schema checks for proper motion.

#include "Tests/RueTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Astronomy/RueCelestialBody.h"
#include "Astronomy/RueGalacticFrame.h"
#include "Astronomy/RueUnits.h"
#include "Catalog/RueCatalog.h"
#include "Catalog/RueCatalogParser.h"
#include "Core/RueTimeScales.h"
#include "Simulation/RueEclipseGround.h"
#include "Simulation/RueEclipses.h"
#include "Simulation/RueEphemeris.h"
#include "Simulation/RueEphemerisTable.h"
#include "Catalog/RueStarCatalog.h"
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

using Rue::Tests::ValueMessage;

namespace
{
	FString ContentFile(const TCHAR* Relative) { return FPaths::Combine(FPaths::ProjectContentDir(), Relative); }

	constexpr double SecondsPerJulianYear = 365.25 * 86400.0;
	constexpr double ArcsecPerRad = 180.0 * 3600.0 / UE_DOUBLE_PI;

	double SeparationArcsec(const FVector3d& A, const FVector3d& B)
	{
		const FVector3d UA = A.GetSafeNormal(), UB = B.GetSafeNormal();
		return FMath::Atan2(UA.Cross(UB).Size(), UA.Dot(UB)) * ArcsecPerRad;
	}

	double DegreesBetween(double LatA, double LonA, double LatB, double LonB)
	{
		const FVector3d A(FMath::Cos(LatA) * FMath::Cos(LonA), FMath::Cos(LatA) * FMath::Sin(LonA), FMath::Sin(LatA));
		const FVector3d B(FMath::Cos(LatB) * FMath::Cos(LonB), FMath::Cos(LatB) * FMath::Sin(LonB), FMath::Sin(LatB));
		return FMath::RadiansToDegrees(FMath::Atan2(A.Cross(B).Size(), A.Dot(B)));
	}

	/** Parses a mutated named_stars.json and returns all diagnostics as one string (empty when clean). */
	FString NamedStarsDiagnostics(const FString& From, const FString& To, int32& OutErrors)
	{
		FString Text;
		FFileHelper::LoadFileToString(Text, *ContentFile(TEXT("Data/Catalogs/named_stars.json")));
		Text.ReplaceInline(TEXT("\r\n"), TEXT("\n"));
		const FRueCatalogParseResult Result = Rue::Catalog::ParseDatasetJson(Text.Replace(*From, *To), TEXT("mutated named_stars.json"));
		FString All;
		for (const FRueCatalogDiagnostic& Diagnostic : Result.Diagnostics)
		{
			All += Diagnostic.ToString() + TEXT(" | ");
		}
		OutErrors = Result.NumErrors();
		return All;
	}
}

BEGIN_DEFINE_SPEC(FRueCompletionSpec, "RUE.Completion", RUE_UNIT_TEST_FLAGS)
END_DEFINE_SPEC(FRueCompletionSpec)

void FRueCompletionSpec::Define()
{
	Describe(TEXT("EclipseGround"), [this]()
	{
		It(TEXT("turns ecliptic J2000 into Earth-fixed coordinates (textbook sidereal time and precession)"), [this]()
		{
			// Meeus, Astronomical Algorithms (2nd ed.), example 12.a: 1987 April 10, 0h UT -> GMST 13h10m46.3668s.
			const double Ut1 = (2446895.5 - 2451545.0) * 86400.0;
			const double Gmst = FMath::RadiansToDegrees(Rue::EclipseGround::GreenwichMeanSiderealTimeRad(Ut1));
			TestTrue(ValueMessage(TEXT("GMST (deg)"), Gmst, 197.693195), FMath::IsNearlyEqual(Gmst, 197.693195, 2.0e-6));
			// Meeus example 21.b: theta Persei, J2000 (41.054063, 49.227750) deg precessed to 2028 Nov 13.19 TD -> (41.547214, 49.348483).
			const double Tt = (2462088.69 - 2451545.0) * 86400.0;
			const FVector3d OfDate = Rue::EclipseGround::PrecessionFromJ2000(Tt).Apply(
				Rue::Galactic::IcrsDirection(FMath::DegreesToRadians(41.054063), FMath::DegreesToRadians(49.227750)));
			double Ra = 0.0, Dec = 0.0;
			Rue::Galactic::RightAscensionDeclination(OfDate, Ra, Dec);
			TestTrue(ValueMessage(TEXT("precessed RA (deg)"), FMath::RadiansToDegrees(Ra), 41.547214), FMath::IsNearlyEqual(FMath::RadiansToDegrees(Ra), 41.547214, 2.0e-6));
			TestTrue(ValueMessage(TEXT("precessed Dec (deg)"), FMath::RadiansToDegrees(Dec), 49.348483), FMath::IsNearlyEqual(FMath::RadiansToDegrees(Dec), 49.348483, 2.0e-6));
			// Geodetic <-> Earth-fixed on the WGS 84 surface.
			const FRueEarthEllipsoid Earth;
			for (const double LatitudeDeg : { -89.0, -45.0, 0.0, 37.5, 81.0 })
			{
				const FVector3d Point = Rue::EclipseGround::EarthFixedFromGeodetic(FMath::DegreesToRadians(LatitudeDeg), FMath::DegreesToRadians(-67.0), Earth);
				double Lat = 0.0, Lon = 0.0;
				Rue::EclipseGround::GeodeticFromEarthFixed(Point, Earth, Lat, Lon);
				TestTrue(FString::Printf(TEXT("geodetic round trip at %g deg"), LatitudeDeg),
					FMath::IsNearlyEqual(FMath::RadiansToDegrees(Lat), LatitudeDeg, 1.0e-9) && FMath::IsNearlyEqual(FMath::RadiansToDegrees(Lon), -67.0, 1.0e-9));
			}
			TestTrue(TEXT("polar radius"), FMath::IsNearlyEqual(Rue::EclipseGround::EarthFixedFromGeodetic(UE_DOUBLE_HALF_PI, 0.0, Earth).Z, 6356752.314, 1.0e-3));
		});

		It(TEXT("puts every solar eclipse of 2021-2030 where NASA does: point, gamma, magnitude, width, duration"), [this]()
		{
			FRueCatalogParseResult Result = Rue::Catalog::LoadDatasetFile(ContentFile(TEXT("Data/Catalogs/solar_system.json")));
			FRueEphemerisTable Table;
			FRueLeapSecondTable Leap;
			if (!TestTrue(TEXT("solar system"), Result.Dataset.IsSet() && Result.NumErrors() == 0)
				|| !TestTrue(TEXT("Moon table"), Table.LoadFile(ContentFile(TEXT("Data/Ephemerides/moon_geocentric_1950_2050.json"))))
				|| !TestTrue(TEXT("leap seconds"), Leap.LoadFile(ContentFile(TEXT("Data/Time/leap_seconds.json")))))
			{
				return;
			}
			FRueCatalog Catalog;
			TArray<FRueCatalogDiagnostic> Diagnostics;
			Catalog.AddDataset(MoveTemp(Result.Dataset.GetValue()), Diagnostics);
			FRueEphemeris Ephemeris;
			Ephemeris.Build(Catalog);
			FRueEclipseSource Source;
			if (!TestTrue(TEXT("eclipse source"), Source.Initialize(Ephemeris, Table)))
			{
				return;
			}
			FString Text;
			TSharedPtr<FJsonObject> Root;
			const TArray<TSharedPtr<FJsonValue>>* Vectors = nullptr;
			if (!TestTrue(TEXT("NASA ground vectors"), FFileHelper::LoadFileToString(Text, *FPaths::Combine(FPaths::ProjectDir(), TEXT("Data/TestVectors/nasa_solar_eclipse_ground_2021_2030.json")))
				&& FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) && Root.IsValid() && Root->TryGetArrayField(TEXT("vectors"), Vectors) && Vectors->Num() > 0))
			{
				return;
			}
			const TArray<FRueEclipse> Found = Source.Find((*Vectors)[0]->AsObject()->GetNumberField(TEXT("secondsSinceJ2000Td")) - 86400.0,
				(*Vectors)[Vectors->Num() - 1]->AsObject()->GetNumberField(TEXT("secondsSinceJ2000Td")) + 86400.0);
			auto Positions = [&Source](double T, FVector3d& Sun, FVector3d& Moon) { return Source.GetApparentPositions(T, Sun, Moon); };
			auto Ut1 = [&Leap](double Tdb, double& OutUt1, bool& bOutEstimated)
			{
				double TtMinusUtc = 0.0;
				if (!Leap.TtMinusUtcS(Tdb, TtMinusUtc, bOutEstimated))
				{
					return false;
				}
				OutUt1 = Tdb - TtMinusUtc;
				return true;
			};
			double WorstGamma = 0.0, WorstMagnitude = 0.0, WorstPointDeg = 0.0, WorstAltitudeDeg = 0.0, WorstWidth = 0.0, WorstDurationS = 0.0;
			int32 Checked = 0;
			for (const TSharedPtr<FJsonValue>& Value : *Vectors)
			{
				const TSharedPtr<FJsonObject> V = Value->AsObject();
				const double T = V->GetNumberField(TEXT("secondsSinceJ2000Td"));
				const FString Date = V->GetStringField(TEXT("dateTd"));
				const FRueEclipse* Eclipse = Found.FindByPredicate([T](const FRueEclipse& E) { return E.Kind == ERueEclipseKind::Solar && FMath::Abs(E.GreatestSecondsSinceJ2000 - T) < 600.0; });
				if (!TestNotNull(TEXT("found ") + Date, Eclipse))
				{
					continue;
				}
				const FRueSolarEclipseGround Ground = Rue::EclipseGround::Compute(*Eclipse, Positions, Ut1, Source.GetBodies());
				if (!TestTrue(TEXT("ground geometry ") + Date, Ground.bValid))
				{
					continue;
				}
				++Checked;
				const bool bNasaCentral = V->HasField(TEXT("pathWidthKm"));
				TestEqual(TEXT("central path or not: ") + Date, Ground.bCentral, bNasaCentral);
				const double DGamma = FMath::Abs(Ground.Gamma - V->GetNumberField(TEXT("gamma")));
				const double DMagnitude = FMath::Abs(Ground.Magnitude - V->GetNumberField(TEXT("magnitude")));
				const double DPoint = DegreesBetween(Ground.LatitudeRad, Ground.LongitudeRad,
					FMath::DegreesToRadians(V->GetNumberField(TEXT("latitudeDeg"))), FMath::DegreesToRadians(V->GetNumberField(TEXT("longitudeDeg"))));
				const double DAltitude = FMath::Abs(FMath::RadiansToDegrees(Ground.SunAltitudeRad) - V->GetNumberField(TEXT("sunAltitudeDeg")));
				FString Line = FString::Printf(TEXT("%s %s: gamma %+.4f (NASA %+.4f), magnitude %.4f (%.4f), point %.1f%s %.1f%s, %.2f deg from NASA, Sun altitude %.1f (%d)"),
					*Date, *V->GetStringField(TEXT("type")), Ground.Gamma, V->GetNumberField(TEXT("gamma")), Ground.Magnitude, V->GetNumberField(TEXT("magnitude")),
					FMath::Abs(FMath::RadiansToDegrees(Ground.LatitudeRad)), Ground.LatitudeRad >= 0.0 ? TEXT("N") : TEXT("S"),
					FMath::Abs(FMath::RadiansToDegrees(Ground.LongitudeRad)), Ground.LongitudeRad >= 0.0 ? TEXT("E") : TEXT("W"), DPoint,
					FMath::RadiansToDegrees(Ground.SunAltitudeRad), static_cast<int32>(V->GetNumberField(TEXT("sunAltitudeDeg"))));
				WorstGamma = FMath::Max(WorstGamma, DGamma);
				WorstMagnitude = FMath::Max(WorstMagnitude, DMagnitude);
				WorstPointDeg = FMath::Max(WorstPointDeg, DPoint);
				WorstAltitudeDeg = FMath::Max(WorstAltitudeDeg, DAltitude);
				if (bNasaCentral && Ground.bCentral)
				{
					const double WidthKm = Ground.PathWidthM / 1000.0, NasaWidthKm = V->GetNumberField(TEXT("pathWidthKm"));
					const double NasaDurationS = V->GetNumberField(TEXT("centralDurationS"));
					Line += FString::Printf(TEXT(", width %.0f km (%.0f), duration %.1f s (%.0f), central line %d points"), WidthKm, NasaWidthKm,
						Ground.CentralDurationS, NasaDurationS, Ground.CentralLineTimes.Num());
					WorstWidth = FMath::Max(WorstWidth, FMath::Abs(WidthKm - NasaWidthKm) / NasaWidthKm);
					WorstDurationS = FMath::Max(WorstDurationS, FMath::Abs(Ground.CentralDurationS - NasaDurationS));
					// Width and duration scale with the umbra's size, i.e. with |Moon/Sun diameter ratio - 1|, so a small
					// difference in the adopted solar and lunar radii (NASA: Auwers' Sun and its own lunar k values; here
					// the IAU nominal Sun and the catalogue's mean Moon) is amplified by 1 / |magnitude - 1|. The
					// tolerance allows a 0.12% ratio difference (the magnitudes above agree to about 0.08%).
					const double Amplification = 0.0012 / FMath::Abs(V->GetNumberField(TEXT("magnitude")) - 1.0);
					TestTrue(FString::Printf(TEXT("width %s within %.1f%% + 2 km"), *Date, Amplification * 100.0), FMath::Abs(WidthKm - NasaWidthKm) <= 2.0 + NasaWidthKm * Amplification);
					TestTrue(FString::Printf(TEXT("duration %s within %.1f%% + 1 s"), *Date, Amplification * 100.0),
						FMath::Abs(Ground.CentralDurationS - NasaDurationS) <= 1.0 + NasaDurationS * Amplification);
					TestTrue(TEXT("central line has points ") + Date, Ground.CentralLineTimes.Num() > 10);
				}
				AddInfo(Line);
			}
			TestEqual(TEXT("all 22 eclipses checked"), Checked, 22);
			AddInfo(FString::Printf(TEXT("Worst vs NASA: gamma %.4f, magnitude %.4f, point %.2f deg, Sun altitude %.1f deg, width %.1f%%, duration %.1f s"),
				WorstGamma, WorstMagnitude, WorstPointDeg, WorstAltitudeDeg, WorstWidth * 100.0, WorstDurationS));
			TestTrue(TEXT("gamma within 0.003"), WorstGamma < 0.003);
			TestTrue(TEXT("magnitude within 0.003"), WorstMagnitude < 0.003);
			TestTrue(TEXT("greatest-eclipse point within 1 deg (NASA rounds to whole degrees)"), WorstPointDeg < 1.0);
			TestTrue(TEXT("Sun altitude within 1 deg (NASA rounds to whole degrees)"), WorstAltitudeDeg < 1.0);
			TestTrue(TEXT("path width within 7% everywhere (the hybrid's umbra is the most sensitive)"), WorstWidth < 0.07);
			TestTrue(TEXT("central duration within 10 s everywhere"), WorstDurationS < 10.0);
		});
	});

	Describe(TEXT("ProperMotion"), [this]()
	{
		It(TEXT("is linear space motion: zero motion stays, forward and back returns, tangential speed is right"), [this]()
		{
			const double Ra = 1.2, Dec = -0.4, DistancePc = 12.5;
			const FVector3d Still = Rue::Galactic::PropagateIcrsPc(Ra, Dec, DistancePc, 0.0, 0.0, 1.0e10);
			TestTrue(TEXT("no motion -> catalogue position"), Rue::Tests::VectorNearlyEqual(Still, Rue::Galactic::IcrsDirection(Ra, Dec) * DistancePc, 1.0e-12));
			// 1 arcsec/yr in each component for 100 years: sqrt(2) * 100 arcsec of arc, at constant distance to first order.
			const double OneArcsecPerYear = 1.0 / ArcsecPerRad / SecondsPerJulianYear;
			const FVector3d Moved = Rue::Galactic::PropagateIcrsPc(Ra, Dec, DistancePc, OneArcsecPerYear, OneArcsecPerYear, 100.0 * SecondsPerJulianYear);
			const double Shift = SeparationArcsec(Moved, Still);
			TestTrue(ValueMessage(TEXT("shift over 100 yr (arcsec)"), Shift, 100.0 * UE_DOUBLE_SQRT_2), FMath::IsNearlyEqual(Shift, 100.0 * UE_DOUBLE_SQRT_2, 1.0e-3));
			TestTrue(TEXT("distance unchanged to first order"), FMath::Abs(Moved.Size() / DistancePc - 1.0) < 1.0e-6);
			double MovedRa = 0.0, MovedDec = 0.0;
			Rue::Galactic::RightAscensionDeclination(Moved, MovedRa, MovedDec);
			TestTrue(TEXT("positive mu_alpha* increases RA; positive mu_delta increases Dec"), MovedRa > Ra && MovedDec > Dec);
			const FVector3d Back = Rue::Galactic::PropagateIcrsPc(Ra, Dec, DistancePc, OneArcsecPerYear, OneArcsecPerYear, -100.0 * SecondsPerJulianYear);
			TestTrue(TEXT("backwards is the mirror image"), Rue::Tests::VectorNearlyEqual((Moved + Back) * 0.5, Still, 1.0e-9));

			FRueAstrometry Astrometry;
			Astrometry.RightAscensionRad = Ra;
			Astrometry.DeclinationRad = Dec;
			Astrometry.DistanceM = DistancePc * Rue::Units::MetersPerParsec;
			TestTrue(TEXT("astrometry without motion is static"), Rue::Tests::VectorNearlyEqual(Rue::Galactic::AstrometryIcrsPc(Astrometry, 1.0e10), Still, 1.0e-9));
			Astrometry.ProperMotionRaCosDecRadPerS = OneArcsecPerYear;
			Astrometry.ProperMotionDecRadPerS = OneArcsecPerYear;
			Astrometry.PositionEpochSecondsSinceJ2000 = -100.0 * SecondsPerJulianYear;
			TestTrue(TEXT("astrometry propagates from its own epoch"), Rue::Tests::VectorNearlyEqual(Rue::Galactic::AstrometryIcrsPc(Astrometry, 0.0), Moved, 1.0e-9));
		});

		It(TEXT("moves the Hipparcos stars onto their independent SIMBAD J2000 positions"), [this]()
		{
			FRueStarCatalog Catalog;
			FString Error;
			if (!TestTrue(TEXT("bright stars load: ") + Error, Catalog.LoadFile(ContentFile(TEXT("Data/Catalogs/bright_stars.json")), &Error)))
			{
				return;
			}
			TestTrue(ValueMessage(TEXT("catalogue epoch (yr from J2000)"), Catalog.GetPositionEpochSecondsSinceJ2000() / SecondsPerJulianYear, -8.75),
				FMath::IsNearlyEqual(Catalog.GetPositionEpochSecondsSinceJ2000() / SecondsPerJulianYear, -8.75, 1.0e-12));
			FString Text;
			TSharedPtr<FJsonObject> Root;
			const TArray<TSharedPtr<FJsonValue>>* Vectors = nullptr;
			if (!TestTrue(TEXT("test vectors"), FFileHelper::LoadFileToString(Text, *FPaths::Combine(FPaths::ProjectDir(), TEXT("Data/TestVectors/simbad_high_pm_j2000.json")))
				&& FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) && Root.IsValid() && Root->TryGetArrayField(TEXT("vectors"), Vectors)))
			{
				return;
			}
			TestEqual(TEXT("six SIMBAD stars"), Vectors->Num(), 6);
			double Worst = 0.0;
			for (const TSharedPtr<FJsonValue>& Value : *Vectors)
			{
				const TSharedPtr<FJsonObject> Vector = Value->AsObject();
				const int32 Hip = static_cast<int32>(Vector->GetNumberField(TEXT("hip")));
				const FVector3d Simbad = Rue::Galactic::IcrsDirection(FMath::DegreesToRadians(Vector->GetNumberField(TEXT("raDegJ2000"))),
					FMath::DegreesToRadians(Vector->GetNumberField(TEXT("decDegJ2000"))));
				const FRueCatalogStar* Star = Catalog.GetStars().FindByPredicate([Hip](const FRueCatalogStar& S) { return S.Hip == Hip; });
				if (!TestNotNull(FString::Printf(TEXT("HIP %d in the catalogue"), Hip), Star))
				{
					continue;
				}
				const double Propagated = SeparationArcsec(Catalog.IcrsPositionPcAt(*Star, 0.0), Simbad);
				const double Static = SeparationArcsec(Rue::Galactic::IcrsDirection(Star->RightAscensionRad, Star->DeclinationRad), Simbad);
				AddInfo(FString::Printf(TEXT("HIP %d (%s): %.3f arcsec from SIMBAD at J2000 with proper motion, %.1f arcsec without"), Hip,
					*Vector->GetStringField(TEXT("simbadId")), Propagated, Static));
				Worst = FMath::Max(Worst, Propagated);
				// SIMBAD's J2000 coordinates are mostly Gaia (J2016) positions moved back with Gaia's proper motion, so a
				// disagreement between the Hipparcos and Gaia motions accumulates over up to 24.75 years. mu Cas, an
				// astrometric binary, has the largest (58 mas/yr). The tolerance is 0.1 arcsec plus that drift.
				const double DeltaPmMasPerYr = FMath::Sqrt(FMath::Square(Vector->GetNumberField(TEXT("simbadPmRaCosDecMasPerYr")) - Vector->GetNumberField(TEXT("hipparcosPmRaCosDecMasPerYr")))
					+ FMath::Square(Vector->GetNumberField(TEXT("simbadPmDecMasPerYr")) - Vector->GetNumberField(TEXT("hipparcosPmDecMasPerYr"))));
				const double Tolerance = 0.1 + DeltaPmMasPerYr * 24.75 / 1000.0;
				TestTrue(FString::Printf(TEXT("HIP %d within %.2f arcsec of SIMBAD (catalogue motions differ by %.1f mas/yr)"), Hip, Tolerance, DeltaPmMasPerYr), Propagated < Tolerance);
				TestTrue(FString::Printf(TEXT("HIP %d: the unpropagated position is clearly off (> 5 arcsec)"), Hip), Static > 5.0);
			}
			AddInfo(FString::Printf(TEXT("Worst proper-motion residual at J2000: %.3f arcsec"), Worst));
		});

		It(TEXT("gives the named stars the same motion as their catalogue rows"), [this]()
		{
			const FRueCatalogParseResult Result = Rue::Catalog::LoadDatasetFile(ContentFile(TEXT("Data/Catalogs/named_stars.json")));
			FRueStarCatalog Catalog;
			if (!TestTrue(TEXT("dataset"), Result.Dataset.IsSet()) || !TestTrue(TEXT("catalogue"), Catalog.LoadFile(ContentFile(TEXT("Data/Catalogs/bright_stars.json")))))
			{
				return;
			}
			int32 Moving = 0;
			double WorstPc = 0.0;
			for (const FRueCelestialBodyRecord& Record : Result.Dataset->Objects)
			{
				if (!Record.Astrometry.IsSet() || !Record.Astrometry->Value.HasProperMotion())
				{
					continue;
				}
				++Moving;
				int32 Hip = 0;
				LexFromString(Hip, *Record.Id.ToString().RightChop(4)); // "hip.<n>"
				const FRueCatalogStar* Star = Catalog.GetStars().FindByPredicate([Hip](const FRueCatalogStar& S) { return S.Hip == Hip; });
				if (Star && Star->bDistanceFromParallax)
				{
					for (const double T : { -500.0 * SecondsPerJulianYear, 0.0, 26.0 * SecondsPerJulianYear, 500.0 * SecondsPerJulianYear })
					{
						WorstPc = FMath::Max(WorstPc, (Rue::Galactic::AstrometryIcrsPc(Record.Astrometry->Value, T) - Catalog.IcrsPositionPcAt(*Star, T)).Size());
					}
				}
			}
			TestEqual(TEXT("every named star moves"), Moving, Result.Dataset->Objects.Num());
			TestTrue(ValueMessage(TEXT("named star vs sprite, worst over +/-500 yr (pc)"), WorstPc, 0.0), WorstPc < 1.0e-9);
		});

		It(TEXT("rejects incomplete or implausible proper motions"), [this]()
		{
			int32 Errors = 0;
			FString All = NamedStarsDiagnostics(TEXT("\"positionEpochSecondsSinceJ2000\""), TEXT("\"positionEpoch\""), Errors);
			TestTrue(TEXT("motion without an epoch is an error: ") + All.Left(300), Errors > 0 && All.Contains(TEXT("positionEpochSecondsSinceJ2000")));
			All = NamedStarsDiagnostics(TEXT("\"properMotionDecRadPerS\": "), TEXT("\"properMotionDecRadPerS\": 2.0e-11, \"ignored\": "), Errors);
			TestTrue(TEXT("130 arcsec/yr is refused: ") + All.Left(300), Errors > 0 && All.Contains(TEXT("not plausible")));
			All = NamedStarsDiagnostics(TEXT("\"schemaVersion\": 2"), TEXT("\"schemaVersion\": 2"), Errors);
			TestEqual(TEXT("the unmodified dataset is clean: ") + All.Left(600), Errors, 0);

			auto V2 = [](const TCHAR* Epoch, const TCHAR* PmRa)
			{
				return FString(TEXT("{\"schema\":\"rue.star-catalog\",\"schemaVersion\":2,")) + Epoch
					+ TEXT("\"columns\":[\"hip\",\"raDeg\",\"decDeg\",\"vmag\",\"parallaxMas\",\"parallaxErrorMas\",\"bv\",\"pmRaCosDecMasPerYr\",\"pmDecMasPerYr\"],\"rows\":[[1,10.0,20.0,3.0,100.0,null,null,")
					+ PmRa + TEXT(",-50.0]]}");
			};
			FRueStarCatalog Parsed;
			FString Error;
			TestTrue(TEXT("v2 with an epoch parses"), FRueStarCatalog::ParseJson(V2(TEXT("\"positionEpochSecondsSinceJ2000\":-276129000.0,"), TEXT("120.0")), Parsed, &Error));
			TestTrue(TEXT("mas/yr converted to rad/s"), Parsed.GetStars().Num() == 1
				&& FMath::IsNearlyEqual(Parsed.GetStars()[0].ProperMotionRaCosDecRadPerS * ArcsecPerRad * 1000.0 * SecondsPerJulianYear, 120.0, 1.0e-9));
			TestFalse(TEXT("v2 without an epoch fails"), FRueStarCatalog::ParseJson(V2(TEXT(""), TEXT("120.0")), Parsed, &Error));
			TestFalse(TEXT("70 arcsec/yr fails"), FRueStarCatalog::ParseJson(V2(TEXT("\"positionEpochSecondsSinceJ2000\":0,"), TEXT("70000.0")), Parsed, &Error));
			TestTrue(TEXT("null proper motion is static"), FRueStarCatalog::ParseJson(V2(TEXT("\"positionEpochSecondsSinceJ2000\":0,"), TEXT("null")), Parsed, &Error)
				&& Parsed.GetStars()[0].ProperMotionRaCosDecRadPerS == 0.0 && Parsed.GetStars()[0].ProperMotionDecRadPerS == 0.0);
		});
	});
}

#endif
