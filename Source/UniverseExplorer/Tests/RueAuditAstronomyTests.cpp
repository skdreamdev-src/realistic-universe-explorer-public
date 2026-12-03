// Regression tests for the astronomy findings of the multi-agent audit: UTC at the start of 1972 (F6), orbits and
// rotation poles held at the edges of their validity spans (F98, F100), synchronous spin of procedural moons (F9) and
// seed parsing for rue.System.Generate (F85). Pure unit tests (headless, -nullrhi). F3 (the clock's TwoSum under
// /fp:fast) is enforced at compile time in Core/RueSimulationClock.cpp.

#include "Tests/RueTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Astronomy/RueOrbit.h"
#include "Astronomy/RueRotation.h"
#include "Astronomy/RueUnits.h"
#include "Catalog/RueCatalog.h"
#include "Catalog/RueCatalogParser.h"
#include "Core/RueTimeScales.h"
#include "Misc/Paths.h"
#include "Procedural/RueGenerationProfile.h"
#include "Procedural/RueStarSystemGenerator.h"
#include "Simulation/RueEphemeris.h"

using Rue::Tests::NearlyEqualRelative;
using Rue::Tests::ValueMessage;

namespace
{
	/** Twenty Julian centuries (s): the rotation validity half-span the solar-system builder writes on poles with linear terms. */
	constexpr double AuditTwentyCenturiesS = 20.0 * 3155760000.0;

	FRueObjectId AuditOid(const TCHAR* Text)
	{
		FRueObjectId Id;
		FRueObjectId::TryParse(Text, Id);
		return Id;
	}

	/** TDB seconds since J2000 for a TT calendar instant (TT = TDB to < 2 ms). */
	double AuditTtSeconds(int32 Year, int32 Month, int32 Day, int32 Hour, int32 Minute, double Second)
	{
		const FTimespan Span = FDateTime(Year, Month, Day, Hour, Minute, 0) - FDateTime(2000, 1, 1, 12, 0, 0);
		return Span.GetTotalSeconds() + Second;
	}

	/** The first two IERS entries: TAI - UTC = 10 s from 1972-01-01 (MJD 41317), 11 s from 1972-07-01 (MJD 41499). */
	bool AuditParseEarlyLeapTable(FRueLeapSecondTable& OutTable)
	{
		return FRueLeapSecondTable::ParseJson(TEXT("{\"schema\":\"rue.leap-seconds\",\"schemaVersion\":1,\"entries\":")
			TEXT("[{\"mjd\":41317,\"taiMinusUtcS\":10},{\"mjd\":41499,\"taiMinusUtcS\":11}]}"), OutTable);
	}

	/** The shipped solar-system catalog, which must parse without any diagnostic. */
	bool AuditLoadSolarSystem(FAutomationTestBase& Test, FRueCatalog& Catalog, FRueEphemeris& Ephemeris)
	{
		FRueCatalogParseResult Result = Rue::Catalog::LoadDatasetFile(FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Data/Catalogs/solar_system.json")));
		for (const FRueCatalogDiagnostic& Diagnostic : Result.Diagnostics)
		{
			Test.AddError(Diagnostic.ToString());
		}
		TArray<FRueCatalogDiagnostic> Diagnostics;
		if (!Result.Dataset.IsSet() || !Result.Diagnostics.IsEmpty() || !Catalog.AddDataset(MoveTemp(*Result.Dataset), Diagnostics))
		{
			Test.AddError(TEXT("solar_system.json did not load cleanly"));
			return false;
		}
		Ephemeris.Build(Catalog);
		return true;
	}

	/**
	 * Elements whose a, e and i drift, with a validity span ending at 2e9 s: e would leave [0, 1) at 5e9 s, about
	 * 158 years after the epoch and 95 years after the span's end.
	 */
	FRueOrbitalElements AuditDriftingElements()
	{
		FRueOrbitalElements Elements;
		Elements.Model = TEXT("keplerian");
		Elements.ReferenceFrame = TEXT("ecliptic-j2000");
		Elements.SemiMajorAxisM = 1.0e11;
		Elements.Eccentricity = 0.05;
		Elements.InclinationRad = 0.1;
		Elements.LongitudeOfAscendingNodeRad = 1.0;
		Elements.ArgumentOfPeriapsisRad = 2.0;
		Elements.MeanAnomalyAtEpochRad = 0.5;
		Elements.SemiMajorAxisRateMPerS = 1.0;
		Elements.EccentricityRatePerS = -1.0e-11;
		Elements.InclinationRateRadPerS = 1.0e-12;
		Elements.LongitudeOfAscendingNodeRateRadPerS = 1.0e-10;
		Elements.ArgumentOfPeriapsisRateRadPerS = 2.0e-10;
		Elements.ValidFromSecondsSinceJ2000 = -1.0e9;
		Elements.ValidToSecondsSinceJ2000 = 2.0e9;
		return Elements;
	}

	/** Earth's linear IAU pole terms (-0.641 and -0.557 deg per Julian century), optionally with a +-20 century span. */
	FRueRotationElements AuditEarthLikeRotation(bool bWithSpan)
	{
		FRueRotationElements Rotation;
		Rotation.Model = TEXT("iau-linear");
		Rotation.ReferenceFrame = TEXT("icrf");
		Rotation.PoleRightAscensionRad = 0.0;
		Rotation.PoleRightAscensionRateRadPerS = FMath::DegreesToRadians(-0.641) / 3155760000.0;
		Rotation.PoleDeclinationRad = UE_DOUBLE_HALF_PI;
		Rotation.PoleDeclinationRateRadPerS = FMath::DegreesToRadians(-0.557) / 3155760000.0;
		Rotation.PrimeMeridianRad = 1.0;
		Rotation.RotationRateRadPerS = 7.292115e-5;
		if (bWithSpan)
		{
			Rotation.ValidFromSecondsSinceJ2000 = -AuditTwentyCenturiesS;
			Rotation.ValidToSecondsSinceJ2000 = AuditTwentyCenturiesS;
		}
		return Rotation;
	}

	/** A one-star schema-v2 dataset whose rotation block ends with SpanJson (e.g. ", \"validFromSecondsSinceJ2000\": 0"). */
	FString AuditRotationDataset(const TCHAR* SpanJson)
	{
		return FString::Printf(TEXT("{\"schemaVersion\": 2, \"datasetId\": \"test.rotation-span\", \"classification\": \"fictional\", \"objects\": [")
			TEXT("{\"id\": \"star-a\", \"name\": \"Star A\", \"objectType\": \"star\", \"parentId\": null, \"classification\": \"fictional\", ")
			TEXT("\"rotation\": {\"model\": \"iau-linear\", \"referenceFrame\": \"icrf\", \"epochSecondsSinceJ2000\": 0, \"poleRightAscensionRad\": 0.5, ")
			TEXT("\"poleDeclinationRad\": 1.0, \"primeMeridianRad\": 0, \"rotationRateRadPerS\": 1e-5%s, \"classification\": \"fictional\"}}]}"), SpanJson);
	}
}

BEGIN_DEFINE_SPEC(FRueAuditAstroTimeScalesSpec, "RUE.Audit.TimeScales", RUE_UNIT_TEST_FLAGS)
END_DEFINE_SPEC(FRueAuditAstroTimeScalesSpec)

void FRueAuditAstroTimeScalesSpec::Define()
{
	It(TEXT("reports TAI 1972-01-01 00:00:00-00:00:10 as before UTC, not as a UTC that repeats ten seconds"), [this]()
	{
		FRueLeapSecondTable Table;
		if (!TestTrue(TEXT("table parses"), AuditParseEarlyLeapTable(Table)))
		{
			return;
		}
		FDateTime Utc;
		// TT = TAI + 32.184 s. UTC began at 1972-01-01 00:00:00 UTC = TAI 00:00:10, so these instants have no UTC.
		for (const double TaiSecond : { 0.5, 5.0, 9.5 })
		{
			const double Tdb = AuditTtSeconds(1972, 1, 1, 0, 0, TaiSecond + FRueLeapSecondTable::TtMinusTaiS);
			const FString Label = FString::Printf(TEXT("TAI 1972-01-01 00:00:%04.1f"), TaiSecond);
			TestEqual(Label + TEXT(": status"), static_cast<int32>(Table.TdbToUtc(Tdb, Utc)), static_cast<int32>(ERueUtcStatus::BeforeUtc));
			TestTrue(Label + TEXT(": shown as TDB, got ") + Table.FormatUtc(Tdb), Table.FormatUtc(Tdb).EndsWith(TEXT("TDB")));
			double TtMinusUtc = 0.0;
			bool bEstimated = false;
			TestFalse(Label + TEXT(": no TT - UTC"), Table.TtMinusUtcS(Tdb, TtMinusUtc, bEstimated));
		}

		// From TAI 00:00:10 on, UTC is defined and starts at 1972-01-01 00:00:00.
		const double AfterStart = AuditTtSeconds(1972, 1, 1, 0, 0, 10.5 + FRueLeapSecondTable::TtMinusTaiS);
		TestEqual(TEXT("TAI 00:00:10.5: status"), static_cast<int32>(Table.TdbToUtc(AfterStart, Utc)), static_cast<int32>(ERueUtcStatus::Defined));
		TestEqual(TEXT("TAI 00:00:10.5 = UTC 00:00:00.5"), Table.FormatUtc(AfterStart), FString(TEXT("1972-01-01 00:00:00 UTC")));
		double AfterTtMinusUtc = 0.0;
		bool bAfterEstimated = true;
		TestTrue(TEXT("TT - UTC = 42.184 s after the start"), Table.TtMinusUtcS(AfterStart, AfterTtMinusUtc, bAfterEstimated)
			&& FMath::Abs(AfterTtMinusUtc - 42.184) < 1.0e-9 && !bAfterEstimated);

		// Unchanged elsewhere: before 1972, and the leap second at the end of 1972-06-30 (TAI - UTC 10 -> 11 s).
		TestEqual(TEXT("1971-12-31 23:59:59 TT"), static_cast<int32>(Table.TdbToUtc(AuditTtSeconds(1971, 12, 31, 23, 59, 59.0), Utc)),
			static_cast<int32>(ERueUtcStatus::BeforeUtc));
		TestEqual(TEXT("TAI 1972-07-01 00:00:11.5 = UTC 00:00:00.5"), Table.FormatUtc(AuditTtSeconds(1972, 7, 1, 0, 0, 11.5 + FRueLeapSecondTable::TtMinusTaiS)),
			FString(TEXT("1972-07-01 00:00:00 UTC")));
		TestEqual(TEXT("TAI 1972-07-01 00:00:09.5 = UTC 1972-06-30 23:59:59.5"), Table.FormatUtc(AuditTtSeconds(1972, 7, 1, 0, 0, 9.5 + FRueLeapSecondTable::TtMinusTaiS)),
			FString(TEXT("1972-06-30 23:59:59 UTC")));
	});
}

BEGIN_DEFINE_SPEC(FRueAuditAstroOrbitValiditySpec, "RUE.Audit.OrbitValidity", RUE_UNIT_TEST_FLAGS)
END_DEFINE_SPEC(FRueAuditAstroOrbitValiditySpec)

void FRueAuditAstroOrbitValiditySpec::Define()
{
	It(TEXT("holds a, e and i at the validity span's edges while the node, periapsis and mean anomaly keep running"), [this]()
	{
		const FRueOrbitalElements Elements = AuditDriftingElements();
		const double SunGM = 1.32712440041279419e20;

		// Inside the span: the linear rates apply as before.
		FRueInstantElements Instant;
		TestTrue(TEXT("inside: evaluated"), Rue::Orbit::ElementsAt(Elements, SunGM, 1.5e9, Instant));
		TestTrue(ValueMessage(TEXT("inside: e"), Instant.Eccentricity, 0.035), NearlyEqualRelative(Instant.Eccentricity, 0.035, 1.0e-12));

		// Far after the span e would be -9.95 with the rates applied: a, e and i stay at their values at the span's end.
		const double Far = 1.0e12;
		if (!TestTrue(TEXT("after: evaluated"), Rue::Orbit::ElementsAt(Elements, SunGM, Far, Instant)))
		{
			return;
		}
		TestTrue(ValueMessage(TEXT("after: a held"), Instant.SemiMajorAxisM, 1.02e11), NearlyEqualRelative(Instant.SemiMajorAxisM, 1.02e11, 1.0e-12));
		TestTrue(ValueMessage(TEXT("after: e held"), Instant.Eccentricity, 0.03), NearlyEqualRelative(Instant.Eccentricity, 0.03, 1.0e-12));
		TestTrue(ValueMessage(TEXT("after: i held"), Instant.InclinationRad, 0.102), NearlyEqualRelative(Instant.InclinationRad, 0.102, 1.0e-12));
		TestTrue(ValueMessage(TEXT("after: node keeps its rate"), Instant.LongitudeOfAscendingNodeRad, 101.0), NearlyEqualRelative(Instant.LongitudeOfAscendingNodeRad, 101.0, 1.0e-12));
		TestTrue(ValueMessage(TEXT("after: periapsis keeps its rate"), Instant.ArgumentOfPeriapsisRad, 202.0), NearlyEqualRelative(Instant.ArgumentOfPeriapsisRad, 202.0, 1.0e-12));

		FRueStateVector State;
		TestTrue(TEXT("after: propagates"), Rue::Orbit::Propagate(Elements, SunGM, Far, State) == ERueOrbitStatus::Ok);
		const double R = State.PositionM.Size();
		TestTrue(ValueMessage(TEXT("after: distance on the held ellipse"), R, Instant.SemiMajorAxisM),
			R >= Instant.SemiMajorAxisM * (1.0 - Instant.Eccentricity) * (1.0 - 1.0e-12) && R <= Instant.SemiMajorAxisM * (1.0 + Instant.Eccentricity) * (1.0 + 1.0e-12));
		TestFalse(TEXT("after: reported outside validity"), Rue::Orbit::IsWithinValidity(Elements, Far));

		// Before the span: held at its start.
		TestTrue(TEXT("before: evaluated"), Rue::Orbit::ElementsAt(Elements, SunGM, -Far, Instant));
		TestTrue(ValueMessage(TEXT("before: e held"), Instant.Eccentricity, 0.06), NearlyEqualRelative(Instant.Eccentricity, 0.06, 1.0e-12));

		// An epoch outside the span still reproduces the catalog elements at the epoch.
		FRueOrbitalElements LateSpan = Elements;
		LateSpan.ValidFromSecondsSinceJ2000 = 5.0e8;
		TestTrue(TEXT("epoch outside the span: evaluated"), Rue::Orbit::ElementsAt(LateSpan, SunGM, 0.0, Instant));
		TestTrue(ValueMessage(TEXT("epoch outside the span: e at epoch"), Instant.Eccentricity, 0.05), NearlyEqualRelative(Instant.Eccentricity, 0.05, 1.0e-12));

		// Without a span nothing is held: drifting elements are still rejected (unchanged behaviour).
		FRueOrbitalElements Unbounded = Elements;
		Unbounded.ValidFromSecondsSinceJ2000.Reset();
		Unbounded.ValidToSecondsSinceJ2000.Reset();
		TestTrue(TEXT("no span: e < 0 is invalid"), Rue::Orbit::Propagate(Unbounded, SunGM, Far, State) == ERueOrbitStatus::InvalidElements);

		// A non-finite span bound is invalid data.
		FRueOrbitalElements NonFinite = Elements;
		NonFinite.ValidToSecondsSinceJ2000 = Rue::Tests::NaN();
		TestFalse(TEXT("NaN span bound rejected"), Rue::Orbit::ValidateElements(NonFinite));
	});

	It(TEXT("keeps every shipped orbit a bound ellipse from -1e17 s to +1e17 s and flags it outside its span"), [this]()
	{
		FRueCatalog Catalog;
		FRueEphemeris Ephemeris;
		if (!AuditLoadSolarSystem(*this, Catalog, Ephemeris))
		{
			return;
		}
		TArray<FRueBodyState> States;
		int32 Checked = 0;
		for (const double Time : { -1.0e17, -1.0e15, -1.0e13, -1.0e12, -1.0e11, 1.0e11, 1.0e12, 1.0e13, 1.0e15, 1.0e17 })
		{
			Ephemeris.Evaluate(Time, States);
			for (int32 Index = 0; Index < Ephemeris.Num(); ++Index)
			{
				const FRueCelestialBodyRecord& Record = Ephemeris.GetRecord(Index);
				if (!Record.Orbit.IsSet() || Ephemeris.GetParentIndex(Index) == INDEX_NONE)
				{
					continue;
				}
				const FRueBodyState& State = States[Index];
				const FString Label = FString::Printf(TEXT("%s at %g s"), *Record.Id.ToString(), Time);
				FRueInstantElements Instant;
				const bool bElements = Rue::Orbit::ElementsAt(Record.Orbit->Value, Ephemeris.GetParentGravitationalParameter(Index), Time, Instant);
				const double R = State.PositionRelativeToParentM.Size();
				TestTrue(Label + TEXT(": evaluated (not placed at its parent)"), bElements && State.bOrbitEvaluated && !State.PositionM.ContainsNaN());
				TestTrue(Label + TEXT(": flagged outside the orbit's validity"), State.bOutsideOrbitValidity);
				TestTrue(Label + TEXT(": distance within a(1-e)..a(1+e)"),
					R >= Instant.SemiMajorAxisM * (1.0 - Instant.Eccentricity) * (1.0 - 1.0e-9) && R <= Instant.SemiMajorAxisM * (1.0 + Instant.Eccentricity) * (1.0 + 1.0e-9));
				++Checked;
			}
		}
		TestEqual(TEXT("orbits checked (8 planets and the Moon at 10 times)"), Checked, 90);
	});
}

BEGIN_DEFINE_SPEC(FRueAuditAstroRotationValiditySpec, "RUE.Audit.RotationValidity", RUE_UNIT_TEST_FLAGS)
END_DEFINE_SPEC(FRueAuditAstroRotationValiditySpec)

void FRueAuditAstroRotationValiditySpec::Define()
{
	It(TEXT("holds the linear pole terms at the validity span's edges while W keeps running"), [this]()
	{
		const FRueRotationElements Rotation = AuditEarthLikeRotation(true);
		const double Far = 3.0e11; // about 9.5 kyr
		TestTrue(TEXT("pole held at the span's end"), Rue::Tests::VectorNearlyEqual(Rue::Rotation::PoleIcrf(Rotation, Far), Rue::Rotation::PoleIcrf(Rotation, AuditTwentyCenturiesS), 1.0e-15));
		TestTrue(TEXT("pole held at the span's start"), Rue::Tests::VectorNearlyEqual(Rue::Rotation::PoleIcrf(Rotation, -Far), Rue::Rotation::PoleIcrf(Rotation, -AuditTwentyCenturiesS), 1.0e-15));

		// Inside the span the linear terms apply as before.
		const double Inside = 1.0e10;
		const double Alpha = Rotation.PoleRightAscensionRad + Rotation.PoleRightAscensionRateRadPerS * Inside;
		const double Delta = Rotation.PoleDeclinationRad + Rotation.PoleDeclinationRateRadPerS * Inside;
		const FVector3d Expected(FMath::Cos(Delta) * FMath::Cos(Alpha), FMath::Cos(Delta) * FMath::Sin(Alpha), FMath::Sin(Delta));
		const FVector3d PoleInside = Rue::Rotation::PoleIcrf(Rotation, Inside);
		TestTrue(ValueMessage(TEXT("pole inside the span"), PoleInside, Expected), Rue::Tests::VectorNearlyEqual(PoleInside, Expected, 1.0e-15));

		// W keeps its rate outside the span: one hour turns the body by rate x 3600 s.
		const double Turn = FMath::UnwindRadians(Rue::Rotation::PrimeMeridianAngleRad(Rotation, Far + 3600.0) - Rue::Rotation::PrimeMeridianAngleRad(Rotation, Far));
		TestTrue(ValueMessage(TEXT("W advances by rate x 1 h"), Turn, Rotation.RotationRateRadPerS * 3600.0), FMath::Abs(Turn - Rotation.RotationRateRadPerS * 3600.0) < 1.0e-6);

		TestTrue(TEXT("J2000 and the span's end are inside"), Rue::Rotation::IsWithinValidity(Rotation, 0.0) && Rue::Rotation::IsWithinValidity(Rotation, AuditTwentyCenturiesS));
		TestFalse(TEXT("after the span"), Rue::Rotation::IsWithinValidity(Rotation, Far));
		TestFalse(TEXT("before the span"), Rue::Rotation::IsWithinValidity(Rotation, -Far));

		// Without a span nothing is held (unchanged behaviour) and every time counts as within validity.
		const FRueRotationElements Unbounded = AuditEarthLikeRotation(false);
		TestFalse(TEXT("no span: the pole keeps drifting"), Rue::Tests::VectorNearlyEqual(Rue::Rotation::PoleIcrf(Unbounded, Far), Rue::Rotation::PoleIcrf(Unbounded, AuditTwentyCenturiesS), 1.0e-6));
		TestTrue(TEXT("no span: within validity"), Rue::Rotation::IsWithinValidity(Unbounded, Far));
	});

	It(TEXT("keeps Earth's axial tilt near 23.44 deg far from J2000 and flags those times (shipped catalog)"), [this]()
	{
		FRueCatalog Catalog;
		FRueEphemeris Ephemeris;
		if (!AuditLoadSolarSystem(*this, Catalog, Ephemeris))
		{
			return;
		}
		// Only a pole with linear (precession) terms gets a span: a constant pole has nothing to hold and is never flagged.
		int32 Spans = 0;
		for (const FRueCelestialBodyRecord* Record : Catalog.GetAllObjects())
		{
			if (!TestTrue(Record->Id.ToString() + TEXT(": has a rotation block"), Record->Rotation.IsSet()))
			{
				continue;
			}
			const FRueRotationElements& Block = Record->Rotation->Value;
			const bool bLinearPole = Block.PoleRightAscensionRateRadPerS != 0.0 || Block.PoleDeclinationRateRadPerS != 0.0;
			const bool bSpan = Block.ValidFromSecondsSinceJ2000.IsSet() && Block.ValidToSecondsSinceJ2000.IsSet();
			TestTrue(Record->Id.ToString() + (bLinearPole ? TEXT(": linear pole terms carry a validity span") : TEXT(": a constant pole carries no span")),
				bSpan == bLinearPole && Block.ValidFromSecondsSinceJ2000.IsSet() == Block.ValidToSecondsSinceJ2000.IsSet());
			Spans += bSpan ? 1 : 0;
		}
		TestEqual(TEXT("rotation blocks with a span (Mercury, Earth, Moon, Mars, Jupiter, Saturn)"), Spans, 6);
		const FRueCelestialBodyRecord* Venus = Catalog.FindById(AuditOid(TEXT("venus")));
		TestTrue(TEXT("Venus (constant pole) is within its rotation validity at 1e17 s"),
			Venus && Venus->Rotation.IsSet() && Rue::Rotation::IsWithinValidity(Venus->Rotation->Value, 1.0e17));

		const FRueCelestialBodyRecord* Earth = Catalog.FindById(AuditOid(TEXT("earth")));
		if (!TestTrue(TEXT("Earth with rotation and orbit"), Earth && Earth->Rotation.IsSet() && Earth->Orbit.IsSet()))
		{
			return;
		}
		const FRueRotationElements& Rotation = Earth->Rotation->Value;
		// Against Earth's J2000 orbit normal: a fixed reference, so only the pole can change the angle.
		const FVector3d Normal = Rue::Orbit::OrbitNormal(Earth->Orbit->Value.InclinationRad, Earth->Orbit->Value.LongitudeOfAscendingNodeRad);
		const double KyrS = 1000.0 * Rue::Units::SecondsPerJulianYear;
		for (const double Time : { -1.0e17, -20.0 * KyrS, -10.0 * KyrS, 10.0 * KyrS, 20.0 * KyrS, 1.0e17 })
		{
			const double TiltDeg = FMath::RadiansToDegrees(Rue::Rotation::ObliquityRad(Rotation, Normal, Time));
			TestTrue(ValueMessage(*FString::Printf(TEXT("Earth's axial tilt at %g s (deg)"), Time), TiltDeg, 23.44), FMath::Abs(TiltDeg - 23.44) < 0.1);
			TestFalse(FString::Printf(TEXT("outside the rotation model's validity at %g s"), Time), Rue::Rotation::IsWithinValidity(Rotation, Time));
		}
		TestTrue(TEXT("2026-11-30 lies inside the rotation span"), Rue::Rotation::IsWithinValidity(Rotation, 849268800.0));
		const double J2000TiltDeg = FMath::RadiansToDegrees(Rue::Rotation::ObliquityRad(Rotation, Normal, 0.0));
		TestTrue(ValueMessage(TEXT("J2000 tilt unchanged (deg)"), J2000TiltDeg, 23.44), FMath::Abs(J2000TiltDeg - 23.44) < 0.02);
	});

	It(TEXT("parses the optional rotation validity span and rejects an empty one"), [this]()
	{
		const FRueCatalogParseResult Bounded = Rue::Catalog::ParseDatasetJson(
			AuditRotationDataset(TEXT(", \"validFromSecondsSinceJ2000\": -1e10, \"validToSecondsSinceJ2000\": 2e10")), TEXT("test"));
		if (TestTrue(TEXT("span parses without diagnostics"), Bounded.Dataset.IsSet() && Bounded.Diagnostics.IsEmpty()
			&& Bounded.Dataset->Objects.Num() == 1 && Bounded.Dataset->Objects[0].Rotation.IsSet()))
		{
			const FRueRotationElements& Rotation = Bounded.Dataset->Objects[0].Rotation->Value;
			TestTrue(TEXT("span values"), Rotation.ValidFromSecondsSinceJ2000.Get(0.0) == -1.0e10 && Rotation.ValidToSecondsSinceJ2000.Get(0.0) == 2.0e10);
		}

		const FRueCatalogParseResult Unbounded = Rue::Catalog::ParseDatasetJson(AuditRotationDataset(TEXT("")), TEXT("test"));
		if (TestTrue(TEXT("no span parses"), Unbounded.Dataset.IsSet() && Unbounded.Dataset->Objects.Num() == 1 && Unbounded.Dataset->Objects[0].Rotation.IsSet()))
		{
			const FRueRotationElements& Rotation = Unbounded.Dataset->Objects[0].Rotation->Value;
			TestTrue(TEXT("no span: unbounded"), !Rotation.ValidFromSecondsSinceJ2000.IsSet() && !Rotation.ValidToSecondsSinceJ2000.IsSet()
				&& Rue::Rotation::IsWithinValidity(Rotation, 1.0e17));
		}

		const FRueCatalogParseResult Inverted = Rue::Catalog::ParseDatasetJson(
			AuditRotationDataset(TEXT(", \"validFromSecondsSinceJ2000\": 2e10, \"validToSecondsSinceJ2000\": -1e10")), TEXT("test"));
		bool bSpanError = false;
		for (const FRueCatalogDiagnostic& Diagnostic : Inverted.Diagnostics)
		{
			bSpanError |= Diagnostic.Severity == ERueDiagnosticSeverity::Error && Diagnostic.JsonPath == TEXT("$.objects[0].rotation");
		}
		TestTrue(TEXT("inverted span is an error on the rotation block"), bSpanError);
		TestFalse(TEXT("no dataset returned when there are errors"), Inverted.Dataset.IsSet());
	});
}

BEGIN_DEFINE_SPEC(FRueAuditAstroProceduralSystemsSpec, "RUE.Audit.ProceduralSystems", RUE_UNIT_TEST_FLAGS)
END_DEFINE_SPEC(FRueAuditAstroProceduralSystemsSpec)

void FRueAuditAstroProceduralSystemsSpec::Define()
{
	It(TEXT("spins synchronous moons at exactly the mean motion the propagator uses"), [this]()
	{
		FRueGenerationProfile Profile;
		TArray<FString> Errors;
		const bool bLoaded = Rue::Procedural::LoadProfileFile(FPaths::Combine(FPaths::ProjectContentDir(), Rue::Procedural::DefaultProfilePath), Profile, Errors);
		if (!TestTrue(TEXT("default profile loads: ") + FString::Join(Errors, TEXT("; ")), bLoaded))
		{
			return;
		}
		int32 MoonsChecked = 0;
		double WorstMismatch = 0.0;
		for (uint64 Seed = 1000; Seed < 1200; ++Seed)
		{
			const Rue::Procedural::FRueGeneratedSystem System = Rue::Procedural::GenerateSystem(Profile, Seed);
			FRueCatalogParseResult Result = Rue::Catalog::ParseDatasetJson(System.Json, FString::Printf(TEXT("seed %llu"), Seed));
			FRueCatalog Catalog;
			TArray<FRueCatalogDiagnostic> Diagnostics;
			if (!Result.Dataset.IsSet() || !Catalog.AddDataset(MoveTemp(*Result.Dataset), Diagnostics))
			{
				AddError(FString::Printf(TEXT("seed %llu: generated dataset not accepted"), Seed));
				continue;
			}
			FRueEphemeris Ephemeris;
			Ephemeris.Build(Catalog);
			for (int32 Index = 0; Index < Ephemeris.Num(); ++Index)
			{
				const FRueCelestialBodyRecord& Record = Ephemeris.GetRecord(Index);
				if (Record.ObjectType != ERueObjectType::Moon || !Record.Rotation.IsSet() || !Record.Orbit.IsSet())
				{
					continue;
				}
				const double OrbitRate = Rue::Orbit::ResolveMeanMotionRadPerS(Record.Orbit->Value, Ephemeris.GetParentGravitationalParameter(Index));
				if (!TestTrue(Record.Id.ToString() + TEXT(": orbit has a mean motion"), OrbitRate > 0.0))
				{
					continue;
				}
				WorstMismatch = FMath::Max(WorstMismatch, FMath::Abs(Record.Rotation->Value.RotationRateRadPerS / OrbitRate - 1.0));
				++MoonsChecked;
			}
		}
		AddInfo(FString::Printf(TEXT("%d moons; worst |spin / mean motion - 1| = %.3g"), MoonsChecked, WorstMismatch));
		TestTrue(TEXT("moons occur in seeds 1000-1199"), MoonsChecked >= 10);
		// The old spin, sqrt(G (M + m) / a^3), was faster by sqrt(1 + m / M): 5e-7 to 6e-3 for the profile's mass ratios.
		TestTrue(ValueMessage(TEXT("worst |spin / mean motion - 1|"), WorstMismatch, 0.0), WorstMismatch <= 1.0e-12);
	});

	It(TEXT("parses seeds as decimal or 0x hex and rejects values above 2^64 - 1 instead of saturating them"), [this]()
	{
		auto Parses = [](const TCHAR* Text, uint64 Expected)
		{
			uint64 Seed = 7;
			return Rue::Procedural::TryParseSeed(Text, Seed) && Seed == Expected;
		};
		auto Rejects = [](const TCHAR* Text)
		{
			uint64 Seed = 7;
			return !Rue::Procedural::TryParseSeed(Text, Seed) && Seed == 7;
		};
		TestTrue(TEXT("42"), Parses(TEXT("42"), 42));
		TestTrue(TEXT("0"), Parses(TEXT("0"), 0));
		TestTrue(TEXT("0x2a"), Parses(TEXT("0x2a"), 42));
		TestTrue(TEXT("0X2A"), Parses(TEXT("0X2A"), 42));
		TestTrue(TEXT("leading zeros"), Parses(TEXT("0000000000000000000000042"), 42));
		TestTrue(TEXT("2^64 - 1 in decimal"), Parses(TEXT("18446744073709551615"), MAX_uint64));
		TestTrue(TEXT("2^64 - 1 in hex"), Parses(TEXT("0xFFFFFFFFFFFFFFFF"), MAX_uint64));
		TestTrue(TEXT("2^64 is rejected (the CRT saturated it to 2^64 - 1)"), Rejects(TEXT("18446744073709551616")));
		TestTrue(TEXT("20 nines are rejected"), Rejects(TEXT("99999999999999999999")));
		TestTrue(TEXT("2^64 in hex is rejected"), Rejects(TEXT("0x10000000000000000")));
		TestTrue(TEXT("empty"), Rejects(TEXT("")));
		TestTrue(TEXT("bare 0x"), Rejects(TEXT("0x")));
		TestTrue(TEXT("sign"), Rejects(TEXT("-1")));
		TestTrue(TEXT("hex digit without 0x"), Rejects(TEXT("12a")));
		TestTrue(TEXT("non-hex digit"), Rejects(TEXT("0x12g")));
		TestTrue(TEXT("superscript two U+00B2 (non-ASCII digit)"), Rejects(TEXT("4\x00B2")));
		TestTrue(TEXT("full-width digits U+FF14 U+FF12"), Rejects(TEXT("\xFF14\xFF12")));
	});
}

#endif
