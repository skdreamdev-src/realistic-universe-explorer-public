// M8 unit tests: time scales (UTC from the IERS table), the temperature and state-vector catalog
// blocks, the selective N-body integrator (stability, reversibility, determinism, accuracy against
// JPL Horizons) and the tabulated Moon ephemeris.

#include "Tests/RueTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Astronomy/RueOrbit.h"
#include "Astronomy/RueUnits.h"
#include "Catalog/RueCatalog.h"
#include "Catalog/RueCatalogParser.h"
#include "Catalog/RueStarCatalog.h"
#include "Procedural/RueGalaxyModel.h"
#include "Procedural/RueGenerationProfile.h"
#include "Core/RueTimeScales.h"
#include "Dom/JsonObject.h"
#include "HAL/PlatformTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Simulation/RueEclipses.h"
#include "Simulation/RueEphemeris.h"
#include "Simulation/RueEphemerisTable.h"
#include "Simulation/RueNBody.h"
#include "UI/RueInspectorModel.h"

using Rue::Tests::ValueMessage;

namespace
{
	FRueObjectId Oid(const TCHAR* Text)
	{
		FRueObjectId Id;
		FRueObjectId::TryParse(Text, Id);
		return Id;
	}

	FString ContentFile(const TCHAR* Relative) { return FPaths::Combine(FPaths::ProjectContentDir(), Relative); }
	FString SolarSystemPath() { return ContentFile(TEXT("Data/Catalogs/solar_system.json")); }
	FString LeapSecondPath() { return ContentFile(TEXT("Data/Time/leap_seconds.json")); }
	FString MoonTablePath() { return ContentFile(TEXT("Data/Ephemerides/moon_geocentric_1950_2050.json")); }

	/** TDB seconds since J2000 for a TT calendar instant (TT = TDB to < 2 ms). */
	double TtSeconds(int32 Year, int32 Month, int32 Day, int32 Hour, int32 Minute, double Second)
	{
		const FTimespan Span = FDateTime(Year, Month, Day, Hour, Minute, 0) - FDateTime(2000, 1, 1, 12, 0, 0);
		return Span.GetTotalSeconds() + Second;
	}

	bool LoadSolarSystem(FAutomationTestBase& Test, FRueCatalog& Catalog, FRueEphemeris& Ephemeris)
	{
		FRueCatalogParseResult Result = Rue::Catalog::LoadDatasetFile(SolarSystemPath());
		if (!Result.Dataset.IsSet() || Result.NumErrors() > 0)
		{
			Test.AddError(TEXT("solar_system.json failed to load"));
			return false;
		}
		TArray<FRueCatalogDiagnostic> Diagnostics;
		Catalog.AddDataset(MoveTemp(Result.Dataset.GetValue()), Diagnostics);
		Ephemeris.Build(Catalog);
		return true;
	}

	bool CatalogFailsAfter(FAutomationTestBase& Test, const FString& From, const FString& To, const TCHAR* Expected)
	{
		FString Text;
		FFileHelper::LoadFileToString(Text, *SolarSystemPath());
		Text.ReplaceInline(TEXT("\r\n"), TEXT("\n"));
		if (!Text.Contains(From))
		{
			Test.AddError(FString::Printf(TEXT("test setup: '%s' not in the catalog"), *From));
			return false;
		}
		const FRueCatalogParseResult Result = Rue::Catalog::ParseDatasetJson(Text.Replace(*From, *To), TEXT("mutated solar_system.json"));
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

	struct FHorizonsVector
	{
		FString CatalogId;
		double T = 0.0;
		bool bGeocentric = false;
		FVector3d Truth;
		FVector3d KeplerReference;
	};

	TArray<FHorizonsVector> LoadHorizonsVectors()
	{
		TArray<FHorizonsVector> Out;
		FString Text;
		FFileHelper::LoadFileToString(Text, *FPaths::Combine(FPaths::ProjectDir(), TEXT("Data/TestVectors/horizons_state_vectors.json")));
		TSharedPtr<FJsonObject> Root;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
		{
			return Out;
		}
		auto Vec = [](const TSharedPtr<FJsonObject>& Object, const TCHAR* Key)
		{
			const TArray<TSharedPtr<FJsonValue>>& A = Object->GetArrayField(FStringView(Key));
			return FVector3d(A[0]->AsNumber(), A[1]->AsNumber(), A[2]->AsNumber());
		};
		for (const TSharedPtr<FJsonValue>& Value : Root->GetArrayField(FStringView(TEXT("vectors"))))
		{
			const TSharedPtr<FJsonObject> Object = Value->AsObject();
			FHorizonsVector& V = Out.AddDefaulted_GetRef();
			V.CatalogId = Object->GetStringField(FStringView(TEXT("catalogId")));
			V.T = Object->GetNumberField(FStringView(TEXT("secondsSinceJ2000")));
			V.bGeocentric = Object->GetStringField(FStringView(TEXT("horizonsCenter"))) == TEXT("500@399");
			V.Truth = Vec(Object, TEXT("positionM"));
			V.KeplerReference = Vec(Object, TEXT("referenceModelPositionM"));
		}
		return Out;
	}

	/** Angle between two heliocentric directions, arcseconds. */
	double AngleArcsec(const FVector3d& A, const FVector3d& B)
	{
		const double Cosine = FMath::Clamp(FVector3d::DotProduct(A.GetSafeNormal(), B.GetSafeNormal()), -1.0, 1.0);
		return FMath::RadiansToDegrees(FMath::Atan2(FVector3d::CrossProduct(A.GetSafeNormal(), B.GetSafeNormal()).Size(), Cosine)) * 3600.0;
	}
}

BEGIN_DEFINE_SPEC(FRueAdvancedSimulationSpec, "RUE.Advanced", RUE_UNIT_TEST_FLAGS)
END_DEFINE_SPEC(FRueAdvancedSimulationSpec)

void FRueAdvancedSimulationSpec::Define()
{
	Describe(TEXT("TimeScales"), [this]()
	{
		It(TEXT("loads the IERS leap-second table"), [this]()
		{
			FRueLeapSecondTable Table;
			FString Error;
			if (!TestTrue(TEXT("loads: ") + Error, Table.LoadFile(LeapSecondPath(), &Error)))
			{
				return;
			}
			TestEqual(TEXT("entries"), Table.GetEntries().Num(), 28);
			TestEqual(TEXT("first offset (1972)"), Table.GetEntries()[0].TaiMinusUtcS, 10);
			TestEqual(TEXT("last offset (2017)"), Table.GetEntries().Last().TaiMinusUtcS, 37);
			TestEqual(TEXT("expiry"), Table.GetExpiry().ToIso8601(), FDateTime(2027, 6, 28).ToIso8601());
			TestEqual(TEXT("TAI-UTC on 2026-11-30"), Table.TaiMinusUtcAt(FDateTime(2026, 11, 30).GetModifiedJulianDay()), 37);
			TestEqual(TEXT("TAI-UTC on 1999-01-01"), Table.TaiMinusUtcAt(FDateTime(1999, 1, 1).GetModifiedJulianDay()), 32);
			TestEqual(TEXT("TAI-UTC on 1998-12-31"), Table.TaiMinusUtcAt(FDateTime(1998, 12, 31).GetModifiedJulianDay()), 31);
		});

		It(TEXT("converts TDB to UTC, including across a leap second"), [this]()
		{
			FRueLeapSecondTable Table;
			if (!TestTrue(TEXT("loads"), Table.LoadFile(LeapSecondPath())))
			{
				return;
			}
			FDateTime Utc;
			// J2000.0 (2000-01-01 12:00:00 TT) = 11:58:55.816 UTC (TAI - UTC = 32 s).
			TestEqual(TEXT("J2000 status"), static_cast<int32>(Table.TdbToUtc(0.0, Utc)), static_cast<int32>(ERueUtcStatus::Defined));
			TestEqual(TEXT("J2000 in UTC"), Utc.ToIso8601(), FDateTime(2000, 1, 1, 11, 58, 55, 816).ToIso8601());
			// The leap second at the end of 2016: TT - UTC goes from 68.184 s to 69.184 s.
			Table.TdbToUtc(TtSeconds(2017, 1, 1, 0, 1, 7.184), Utc);
			TestEqual(TEXT("2016-12-31 23:59:59 UTC"), Utc.ToIso8601(), FDateTime(2016, 12, 31, 23, 59, 59).ToIso8601());
			Table.TdbToUtc(TtSeconds(2017, 1, 1, 0, 1, 9.184), Utc);
			TestEqual(TEXT("2017-01-01 00:00:00 UTC"), Utc.ToIso8601(), FDateTime(2017, 1, 1, 0, 0, 0).ToIso8601());
			// The scenario start: 2026-11-30 00:00:00 TDB = 2026-11-29 23:58:50.816 UTC.
			TestEqual(TEXT("scenario start text"), Table.FormatUtc(849268800.0), FString(TEXT("2026-11-29 23:58:50 UTC")));
			TestEqual(TEXT("before 1972 shows TDB"), static_cast<int32>(Table.TdbToUtc(TtSeconds(1960, 1, 1, 0, 0, 0.0), Utc)), static_cast<int32>(ERueUtcStatus::BeforeUtc));
			TestTrue(TEXT("before 1972 text is TDB"), Table.FormatUtc(TtSeconds(1960, 1, 1, 0, 0, 0.0)).EndsWith(TEXT("TDB")));
			TestEqual(TEXT("after expiry is an estimate"), static_cast<int32>(Table.TdbToUtc(TtSeconds(2030, 1, 1, 0, 0, 0.0), Utc)), static_cast<int32>(ERueUtcStatus::Estimated));
			TestTrue(TEXT("estimate is labelled"), Table.FormatUtc(TtSeconds(2030, 1, 1, 0, 0, 0.0)).EndsWith(TEXT("(estimate)")));
			TestEqual(TEXT("non-finite time"), static_cast<int32>(Table.TdbToUtc(Rue::Tests::NaN(), Utc)), static_cast<int32>(ERueUtcStatus::BeforeUtc));
			TestEqual(TEXT("empty table"), static_cast<int32>(FRueLeapSecondTable().TdbToUtc(0.0, Utc)), static_cast<int32>(ERueUtcStatus::BeforeUtc));
		});

		It(TEXT("rejects malformed leap-second tables"), [this]()
		{
			const FString Header = TEXT("{\"schema\":\"rue.leap-seconds\",\"schemaVersion\":1,\"entries\":");
			FRueLeapSecondTable Table;
			FString Error;
			TestFalse(TEXT("wrong schema"), FRueLeapSecondTable::ParseJson(TEXT("{\"schema\":\"x\",\"schemaVersion\":1,\"entries\":[]}"), Table, &Error));
			TestFalse(TEXT("no entries"), FRueLeapSecondTable::ParseJson(Header + TEXT("[]}"), Table, &Error));
			TestFalse(TEXT("decreasing offset"), FRueLeapSecondTable::ParseJson(Header + TEXT("[{\"mjd\":41317,\"taiMinusUtcS\":10},{\"mjd\":41499,\"taiMinusUtcS\":9}]}"), Table, &Error));
			TestTrue(TEXT("message names the rule"), Error.Contains(TEXT("must increase")));
			TestFalse(TEXT("fractional offset"), FRueLeapSecondTable::ParseJson(Header + TEXT("[{\"mjd\":41317,\"taiMinusUtcS\":10.5}]}"), Table, &Error));
			TestFalse(TEXT("does not start in 1972"), FRueLeapSecondTable::ParseJson(Header + TEXT("[{\"mjd\":41499,\"taiMinusUtcS\":11}]}"), Table, &Error));
			TestFalse(TEXT("bad expiry"), FRueLeapSecondTable::ParseJson(Header + TEXT("[{\"mjd\":41317,\"taiMinusUtcS\":10}],\"expires\":\"soon\"}"), Table, &Error));
			TestTrue(TEXT("minimal valid table"), FRueLeapSecondTable::ParseJson(Header + TEXT("[{\"mjd\":41317,\"taiMinusUtcS\":10}]}"), Table, &Error));
		});
	});

	Describe(TEXT("CatalogBlocks"), [this]()
	{
		It(TEXT("carries sourced mean temperatures and J2000 state vectors"), [this]()
		{
			FRueCatalog Catalog;
			FRueEphemeris Ephemeris;
			if (!LoadSolarSystem(*this, Catalog, Ephemeris))
			{
				return;
			}
			int32 WithTemperature = 0, WithState = 0;
			for (const FRueCelestialBodyRecord* Record : Catalog.GetAllObjects())
			{
				if (Record->Temperature.IsSet())
				{
					++WithTemperature;
					TestTrue(Record->Id.ToString() + TEXT(": temperature source"), Record->Temperature->Source.IsSet() && !Record->Temperature->Source->SourceUrl.IsEmpty());
				}
				if (Record->StateVector.IsSet())
				{
					++WithState;
					TestTrue(Record->Id.ToString() + TEXT(": state centre is the parent"), Record->ParentId.IsSet() && Record->StateVector->Value.Center == *Record->ParentId);
					TestTrue(Record->Id.ToString() + TEXT(": system GM >= body GM"), Record->StateVector->Value.SystemGravitationalParameterM3S2 >= Record->GravitationalParameterM3S2.Get(0.0));
				}
			}
			TestEqual(TEXT("bodies with a temperature"), WithTemperature, 10);
			TestEqual(TEXT("bodies with a state vector (8 planets and the Moon)"), WithState, 9);
			const FRueCelestialBodyRecord* Jupiter = Catalog.FindById(Oid(TEXT("jupiter")));
			if (TestNotNull(TEXT("jupiter"), Jupiter) && TestTrue(TEXT("jupiter temperature"), Jupiter->Temperature.IsSet()))
			{
				// NSSDC: -110 degC at the 1-bar level.
				TestEqual(TEXT("Jupiter mean temperature (K)"), Jupiter->Temperature->Value.MeanK, 163.15);
				TestEqual(TEXT("kind"), Jupiter->Temperature->Value.Kind, FString(TEXT("1-bar level")));
				TestEqual(TEXT("Jupiter system GM (BODY5_GM)"), Jupiter->StateVector->Value.SystemGravitationalParameterM3S2, 1.2671276409999998e+17);
			}
			const FRueCelestialBodyRecord* Earth = Catalog.FindById(Oid(TEXT("earth")));
			const FRueCelestialBodyRecord* Moon = Catalog.FindById(Oid(TEXT("moon")));
			if (TestNotNull(TEXT("earth"), Earth) && TestNotNull(TEXT("moon"), Moon))
			{
				// The Earth-Moon barycentre's GM is the sum of Earth's and the Moon's.
				TestTrue(TEXT("EMB GM = Earth + Moon"), Rue::Tests::NearlyEqualRelative(Earth->StateVector->Value.SystemGravitationalParameterM3S2,
					*Earth->GravitationalParameterM3S2 + *Moon->GravitationalParameterM3S2, 1.0e-12));
			}
		});

		It(TEXT("shows the board's Avg Temp row in the inspector with its source"), [this]()
		{
			FRueCatalog Catalog;
			FRueEphemeris Ephemeris;
			if (!LoadSolarSystem(*this, Catalog, Ephemeris))
			{
				return;
			}
			TArray<FRueBodyState> States;
			Ephemeris.Evaluate(849268800.0, States);
			auto Rows = [&](const TCHAR* Id)
			{
				const FRueInspectorModel Model = Rue::Inspector::Build(Ephemeris, States, Ephemeris.FindIndex(Oid(Id)), Catalog.FindDatasetContaining(Oid(Id)), 849268800.0);
				FString All;
				for (const FRueInspectorSection& Section : Model.Sections)
				{
					for (const FRueInspectorRow& Row : Section.Rows)
					{
						All += Row.Label + TEXT("=") + Row.Value + TEXT(" [") + Row.Classification + TEXT("]\n");
					}
				}
				return All;
			};
			const FString Jupiter = Rows(TEXT("jupiter"));
			TestTrue(TEXT("Jupiter: -110 C at 1 bar, observed: ") + Jupiter, Jupiter.Contains(TEXT("Mean temperature=-110 °C (163 K, 1-bar level) [observed]")));
			TestTrue(TEXT("Jupiter: temperature source cited"), Jupiter.Contains(TEXT("Temperature=NSSDCA Planetary Fact Sheet")));
			TestTrue(TEXT("Jupiter: position model shown"), Jupiter.Contains(TEXT("Position model=Kepler elements (two-body)")));
			const FString Earth = Rows(TEXT("earth"));
			TestTrue(TEXT("Earth: 15 C surface"), Earth.Contains(TEXT("Mean temperature=15 °C (288 K, surface)")));
			const FString Sun = Rows(TEXT("sol"));
			TestTrue(TEXT("Sun: effective temperature 5772 K"), Sun.Contains(TEXT("Effective temperature=5499 °C (5772 K, effective)")));
		});

		It(TEXT("rejects invalid temperature and state-vector blocks"), [this]()
		{
			CatalogFailsAfter(*this, TEXT("\"meanK\": 163.15"), TEXT("\"meanK\": -5.0"), TEXT("must lie in (0, 1e9) K"));
			CatalogFailsAfter(*this, TEXT("\"kind\": \"1-bar level\""), TEXT("\"kind\": \"average\""), TEXT("unsupported value 'average'"));
			CatalogFailsAfter(*this, TEXT("\"center\": \"sol\""), TEXT("\"center\": \"earth\""), TEXT("must be the object's parentId"));
			CatalogFailsAfter(*this, TEXT("\"systemGravitationalParameterM3S2\": 1.2671276409999998e+17"), TEXT("\"systemGravitationalParameterM3S2\": 0"), TEXT("must be positive"));
			CatalogFailsAfter(*this, TEXT("\"referenceFrame\": \"ecliptic-j2000\",\n        \"center\""), TEXT("\"referenceFrame\": \"icrf\",\n        \"center\""), TEXT("unsupported value 'icrf'"));
		});
	});

	Describe(TEXT("NBody"), [this]()
	{
		It(TEXT("reproduces a two-body Kepler orbit"), [this]()
		{
			// Sun-like primary and a planet on an e = 0.2 orbit; after one period both return.
			const double Mu0 = 1.32712440018e20, Mu1 = 1.26686534e17;
			const double A = 7.78e11, E = 0.2;
			const double MuTotal = Mu0 + Mu1;
			const double Rp = A * (1.0 - E);
			const double Vp = FMath::Sqrt(MuTotal * (1.0 + E) / Rp);
			Rue::NBody::FSystemState State;
			// Barycentric initial conditions.
			State.PositionM = { FVector3d(-Rp * Mu1 / MuTotal, 0, 0), FVector3d(Rp * Mu0 / MuTotal, 0, 0) };
			State.VelocityMPerS = { FVector3d(0, -Vp * Mu1 / MuTotal, 0), FVector3d(0, Vp * Mu0 / MuTotal, 0) };
			const TArray<double> Gm = { Mu0, Mu1 };
			const double Period = UE_DOUBLE_TWO_PI * FMath::Sqrt(A * A * A / MuTotal);
			const int32 Steps = 4000;
			const FVector3d Start = State.PositionM[1] - State.PositionM[0];
			const double Energy0 = Rue::NBody::EnergyTimesG(Gm, State);
			for (int32 Step = 0; Step < Steps; ++Step)
			{
				Rue::NBody::StepYoshida4(Gm, State, Period / Steps, false);
			}
			const FVector3d End = State.PositionM[1] - State.PositionM[0];
			const double Error = FVector3d::Distance(Start, End);
			TestTrue(ValueMessage(TEXT("return after one period (m)"), Error, 0.0), Error < 1.0e-6 * A);
			const double Drift = FMath::Abs(Rue::NBody::EnergyTimesG(Gm, State) / Energy0 - 1.0);
			TestTrue(ValueMessage(TEXT("relative energy error"), Drift, 0.0), Drift < 1.0e-10);
			// Half a period later the planet is at apoapsis, a (1 + e) from the primary.
			for (int32 Step = 0; Step < Steps / 2; ++Step)
			{
				Rue::NBody::StepYoshida4(Gm, State, Period / Steps, false);
			}
			const double Apoapsis = FVector3d::Distance(State.PositionM[1], State.PositionM[0]);
			TestTrue(ValueMessage(TEXT("apoapsis (m)"), Apoapsis, A * (1.0 + E)), Rue::Tests::NearlyEqualRelative(Apoapsis, A * (1.0 + E), 1.0e-8));
		});

		It(TEXT("conserves energy and angular momentum and is time-reversible"), [this]()
		{
			FRueCatalog Catalog;
			FRueEphemeris Ephemeris;
			FRueNBodyEphemeris NBody;
			FString Error;
			FRueNBodyConfig Config;
			Config.bRelativity = false; // the Newtonian integrals are exact invariants
			if (!LoadSolarSystem(*this, Catalog, Ephemeris) || !TestTrue(TEXT("builds: ") + Error, NBody.Build(Ephemeris, Config, &Error)))
			{
				return;
			}
			TestEqual(TEXT("bodies (Sun, 8 planets, the Moon)"), NBody.GetGravitationalParameters().Num(), 10);
			Rue::NBody::FSystemState Start, Later, Back;
			NBody.EvaluateBarycentric(0.0, Start);
			const double Century = 100.0 * Rue::Units::SecondsPerJulianYear;
			NBody.EvaluateBarycentric(Century, Later);
			const double E0 = Rue::NBody::EnergyTimesG(NBody.GetGravitationalParameters(), Start);
			const double E1 = Rue::NBody::EnergyTimesG(NBody.GetGravitationalParameters(), Later);
			const FVector3d L0 = Rue::NBody::AngularMomentumTimesG(NBody.GetGravitationalParameters(), Start);
			const FVector3d L1 = Rue::NBody::AngularMomentumTimesG(NBody.GetGravitationalParameters(), Later);
			const double EnergyDrift = FMath::Abs(E1 / E0 - 1.0);
			const double MomentumDrift = (L1 - L0).Size() / L0.Size();
			AddInfo(FString::Printf(TEXT("100 yr: |dE/E| = %.3e, |dL|/|L| = %.3e"), EnergyDrift, MomentumDrift));
			TestTrue(ValueMessage(TEXT("relative energy change over 100 yr"), EnergyDrift, 0.0), EnergyDrift < 1.0e-9);
			TestTrue(ValueMessage(TEXT("relative angular-momentum change over 100 yr"), MomentumDrift, 0.0), MomentumDrift < 1.0e-12);

			// Reversibility: integrate 20 years forward from the J2000 state, then 20 years back.
			Rue::NBody::FSystemState State = Start;
			const double Step = Config.StepS;
			const int32 Steps = static_cast<int32>(20.0 * Rue::Units::SecondsPerJulianYear / Step);
			for (int32 Index = 0; Index < Steps; ++Index)
			{
				Rue::NBody::StepYoshida4(NBody.GetGravitationalParameters(), State, Step, false);
			}
			for (int32 Index = 0; Index < Steps; ++Index)
			{
				Rue::NBody::StepYoshida4(NBody.GetGravitationalParameters(), State, -Step, false);
			}
			double WorstM = 0.0;
			for (int32 Body = 0; Body < State.PositionM.Num(); ++Body)
			{
				WorstM = FMath::Max(WorstM, FVector3d::Distance(State.PositionM[Body], Start.PositionM[Body]));
			}
			AddInfo(FString::Printf(TEXT("20 yr forward and back: worst return error %.3f m"), WorstM));
			TestTrue(ValueMessage(TEXT("return error after 20 yr forward and back (m)"), WorstM, 0.0), WorstM < 100.0);
		});

		It(TEXT("is a deterministic function of time, whatever was evaluated before"), [this]()
		{
			FRueCatalog Catalog;
			FRueEphemeris Ephemeris;
			if (!LoadSolarSystem(*this, Catalog, Ephemeris))
			{
				return;
			}
			FRueNBodyEphemeris Fresh, Used;
			Fresh.Build(Ephemeris, FRueNBodyConfig());
			Used.Build(Ephemeris, FRueNBodyConfig());
			const double T = 849268800.0 + 1234.5;
			// Visit other times (forward, backward, beyond T) before T on one model only.
			TArray<FVector3d> P, V, PFresh, VFresh;
			Used.Evaluate(9.0e8, P, V);
			Used.Evaluate(-3.0e8, P, V);
			Used.Evaluate(T + 5.0e6, P, V);
			Used.Evaluate(T - 86400.0 * 3.3, P, V);
			Used.Evaluate(T, P, V);
			Fresh.Evaluate(T, PFresh, VFresh);
			bool bIdentical = P.Num() == PFresh.Num();
			for (int32 Index = 0; bIdentical && Index < P.Num(); ++Index)
			{
				bIdentical = P[Index] == PFresh[Index] && V[Index] == VFresh[Index];
			}
			TestTrue(TEXT("bit-identical states"), bIdentical);
			TestTrue(TEXT("epoch state equals the catalog state"), Fresh.Evaluate(0.0, P, V)
				&& Rue::Tests::VectorNearlyEqual(P[1], Catalog.FindById(Oid(TEXT("mercury")))->StateVector->Value.PositionM, 1.0e-3));
			TestFalse(TEXT("outside +-500 yr"), Fresh.Evaluate(600.0 * Rue::Units::SecondsPerJulianYear, P, V));
			TestFalse(TEXT("non-finite time"), Fresh.Evaluate(Rue::Tests::NaN(), P, V));

			// A step budget defers a long jump (progress is kept) and ends at the same bit-identical state.
			FRueNBodyEphemeris Budgeted;
			Budgeted.Build(Ephemeris, FRueNBodyConfig());
			const double Far = 30.0 * Rue::Units::SecondsPerJulianYear + 777.0;
			int32 Calls = 1;
			while (!Budgeted.Evaluate(Far, P, V, 5000) && Calls < 100)
			{
				++Calls;
			}
			Fresh.Evaluate(Far, PFresh, VFresh);
			AddInfo(FString::Printf(TEXT("30-year jump with a 5000-step budget: %d calls"), Calls));
			TestTrue(TEXT("budget splits the jump over several calls"), Calls > 10 && Calls < 100);
			TestTrue(TEXT("budgeted result identical"), P.Num() == PFresh.Num() && P[3] == PFresh[3] && V[9] == VFresh[9]);
		});

		It(TEXT("matches JPL Horizons in 1950, 2026 and 2050 better than the Kepler model"), [this]()
		{
			FRueCatalog Catalog;
			FRueEphemeris Ephemeris;
			FRueNBodyEphemeris NBody;
			if (!LoadSolarSystem(*this, Catalog, Ephemeris) || !TestTrue(TEXT("builds"), NBody.Build(Ephemeris, FRueNBodyConfig())))
			{
				return;
			}
			const TArray<FHorizonsVector> Vectors = LoadHorizonsVectors();
			TestEqual(TEXT("vectors"), Vectors.Num(), 36);
			// Horizons gives the Earth-Moon barycentre (body 3); the N-body integrates Earth and the Moon apart.
			const int32 EarthBody = NBody.GetEphemerisIndices().Find(Ephemeris.FindIndex(Oid(TEXT("earth"))));
			const int32 MoonBody = NBody.GetEphemerisIndices().Find(Ephemeris.FindIndex(Oid(TEXT("moon"))));
			if (!TestTrue(TEXT("Earth and Moon integrated"), EarthBody != INDEX_NONE && MoonBody != INDEX_NONE && NBody.GetParentBodies()[MoonBody] == EarthBody))
			{
				return;
			}
			const double MoonFraction = NBody.GetGravitationalParameters()[MoonBody] / (NBody.GetGravitationalParameters()[EarthBody] + NBody.GetGravitationalParameters()[MoonBody]);
			const double StartTime = FPlatformTime::Seconds();
			double WorstNBodyArcsec = 0.0, WorstKeplerArcsec = 0.0;
			int32 Compared = 0;
			TArray<FVector3d> P, V;
			for (const FHorizonsVector& Vector : Vectors)
			{
				if (Vector.T == 0.0)
				{
					continue;
				}
				if (Vector.bGeocentric)
				{
					if (NBody.Evaluate(Vector.T, P, V))
					{
						const double MoonErrorKm = FVector3d::Distance(P[MoonBody], Vector.Truth) / 1000.0;
						AddInfo(FString::Printf(TEXT("moon     %+.0f yr: N-body %.0f km (Kepler fit %.0f km)"), Vector.T / Rue::Units::SecondsPerJulianYear,
							MoonErrorKm, FVector3d::Distance(Vector.KeplerReference, Vector.Truth) / 1000.0));
						// Point masses only (no Earth oblateness or tides): the Horizons table is the Moon's model where it exists.
						TestTrue(TEXT("N-body Moon within 2,500 km of Horizons"), MoonErrorKm < 2500.0);
						TestTrue(TEXT("N-body Moon better than the fitted Kepler Moon"), MoonErrorKm * 1000.0 < FVector3d::Distance(Vector.KeplerReference, Vector.Truth));
					}
					continue;
				}
				const int32 EphemerisIndex = Ephemeris.FindIndex(Oid(*Vector.CatalogId));
				const int32 Body = NBody.GetEphemerisIndices().Find(EphemerisIndex);
				if (!TestTrue(Vector.CatalogId + TEXT(" integrated"), Body != INDEX_NONE) || !NBody.Evaluate(Vector.T, P, V))
				{
					continue;
				}
				const FVector3d Model = Body == EarthBody ? P[Body] + P[MoonBody] * MoonFraction : P[Body];
				const double NBodyArcsec = AngleArcsec(Model, Vector.Truth);
				const double KeplerArcsec = AngleArcsec(Vector.KeplerReference, Vector.Truth);
				const double NBodyDistanceKm = (Model.Size() - Vector.Truth.Size()) / 1000.0;
				AddInfo(FString::Printf(TEXT("%-8s %+.0f yr: N-body %.3f\" (%+.0f km radial), Kepler %.1f\""), *Vector.CatalogId,
					Vector.T / Rue::Units::SecondsPerJulianYear, NBodyArcsec, NBodyDistanceKm, KeplerArcsec));
				WorstNBodyArcsec = FMath::Max(WorstNBodyArcsec, NBodyArcsec);
				WorstKeplerArcsec = FMath::Max(WorstKeplerArcsec, KeplerArcsec);
				TestTrue(Vector.CatalogId + TEXT(": N-body at least as accurate as Kepler"), NBodyArcsec <= KeplerArcsec);
				++Compared;
			}
			AddInfo(FString::Printf(TEXT("worst N-body %.3f\", worst Kepler %.1f\"; integration took %.2f s"), WorstNBodyArcsec, WorstKeplerArcsec, FPlatformTime::Seconds() - StartTime));
			TestEqual(TEXT("planet-epoch pairs compared"), Compared, 24);
			TestTrue(ValueMessage(TEXT("worst N-body heliocentric direction error (arcsec)"), WorstNBodyArcsec, 0.0), WorstNBodyArcsec < 3.0);
		});
	});

	Describe(TEXT("MoonTable"), [this]()
	{
		It(TEXT("loads the Horizons table and interpolates to within 10 km"), [this]()
		{
			FRueEphemerisTable Table;
			FString Error;
			if (!TestTrue(TEXT("loads: ") + Error, Table.LoadFile(MoonTablePath(), &Error)))
			{
				return;
			}
			TestEqual(TEXT("samples (daily 1950-2050)"), Table.Num(), 36526);
			TestTrue(TEXT("body / centre"), Table.GetBody() == Oid(TEXT("moon")) && Table.GetCenter() == Oid(TEXT("earth")));
			int32 Checked = 0;
			for (const FHorizonsVector& Vector : LoadHorizonsVectors())
			{
				if (Vector.CatalogId != TEXT("moon"))
				{
					continue;
				}
				FVector3d Position, Velocity;
				if (TestTrue(TEXT("in range"), Table.Evaluate(Vector.T, Position, Velocity)))
				{
					// J2000.0 is mid-interval (samples are at 0h TDB): a true interpolation test.
					const double ErrorM = FVector3d::Distance(Position, Vector.Truth);
					AddInfo(FString::Printf(TEXT("Moon at %+.0f yr: table error %.0f m"), Vector.T / Rue::Units::SecondsPerJulianYear, ErrorM));
					TestTrue(ValueMessage(TEXT("Moon table error (m)"), ErrorM, 0.0), ErrorM < 10000.0);
					++Checked;
				}
			}
			TestEqual(TEXT("Moon vectors checked"), Checked, 4);
			// Velocity is the derivative of the interpolant: compare with a central difference.
			FVector3d P0, P1, P2, V1, Unused;
			const double T = 12345678.0, H = 60.0;
			Table.Evaluate(T - H, P0, Unused);
			Table.Evaluate(T, P1, V1);
			Table.Evaluate(T + H, P2, Unused);
			TestTrue(TEXT("velocity consistent with positions"), Rue::Tests::VectorNearlyEqual((P2 - P0) / (2.0 * H), V1, 1.0e-3));
			FVector3d Position, Velocity;
			TestFalse(TEXT("before 1950"), Table.Evaluate(-1.6e9, Position, Velocity));
			TestFalse(TEXT("after 2050"), Table.Evaluate(1.6e9, Position, Velocity));
		});

		It(TEXT("replaces the Kepler Moon through ephemeris overrides, with children following"), [this]()
		{
			FRueCatalog Catalog;
			FRueEphemeris Ephemeris;
			FRueEphemerisTable Table;
			if (!LoadSolarSystem(*this, Catalog, Ephemeris) || !TestTrue(TEXT("table"), Table.LoadFile(MoonTablePath())))
			{
				return;
			}
			const int32 Moon = Ephemeris.FindIndex(Oid(TEXT("moon")));
			const int32 Earth = Ephemeris.FindIndex(Oid(TEXT("earth")));
			const double T = 849268800.0;
			FRueStateOverride Override;
			Override.Index = Moon;
			Override.Source = ERueStateSource::Table;
			Table.Evaluate(T, Override.PositionRelativeToParentM, Override.VelocityRelativeToParentMPerS);
			TArray<FRueBodyState> Kepler, Tabulated;
			Ephemeris.Evaluate(T, Kepler);
			Ephemeris.Evaluate(T, Tabulated, MakeArrayView(&Override, 1));
			TestEqual(TEXT("Kepler source by default"), static_cast<int32>(Kepler[Moon].StateSource), static_cast<int32>(ERueStateSource::Kepler));
			TestEqual(TEXT("table source with the override"), static_cast<int32>(Tabulated[Moon].StateSource), static_cast<int32>(ERueStateSource::Table));
			TestTrue(TEXT("absolute position follows the parent"), Rue::Tests::VectorNearlyEqual(Tabulated[Moon].PositionM,
				Tabulated[Earth].PositionM + Override.PositionRelativeToParentM, 1.0e-3));
			const double DifferenceKm = FVector3d::Distance(Kepler[Moon].PositionRelativeToParentM, Tabulated[Moon].PositionRelativeToParentM) / 1000.0;
			AddInfo(FString::Printf(TEXT("Kepler vs table Moon on 2026-11-30: %.0f km"), DifferenceKm));
			TestTrue(TEXT("Kepler Moon within its documented 25,000 km bound of the table"), DifferenceKm < 25000.0);
			TestTrue(TEXT("other bodies unchanged"), Kepler[Earth].PositionM == Tabulated[Earth].PositionM);
			// An override for a root (no parent) is ignored.
			Override.Index = Ephemeris.FindIndex(Oid(TEXT("sol")));
			Ephemeris.Evaluate(T, Tabulated, MakeArrayView(&Override, 1));
			TestTrue(TEXT("root override ignored"), Tabulated[Override.Index].PositionM.IsZero());
		});
	});

	Describe(TEXT("Eclipses"), [this]()
	{
		It(TEXT("finds every NASA eclipse of 2021-2030 with its type and time"), [this]()
		{
			FRueCatalog Catalog;
			FRueEphemeris Ephemeris;
			FRueEphemerisTable Table;
			if (!LoadSolarSystem(*this, Catalog, Ephemeris) || !TestTrue(TEXT("Moon table"), Table.LoadFile(MoonTablePath())))
			{
				return;
			}
			FRueEclipseSource Source;
			FString Error;
			if (!TestTrue(TEXT("eclipse source: ") + Error, Source.Initialize(Ephemeris, Table, &Error)))
			{
				return;
			}
			TestEqual(TEXT("Moon radius from the catalog (m)"), Source.GetBodies().MoonRadiusM, 1737400.0);
			const double From = TtSeconds(2021, 1, 1, 0, 0, 0.0), To = TtSeconds(2031, 1, 1, 0, 0, 0.0);
			const double StartTime = FPlatformTime::Seconds();
			const TArray<FRueEclipse> Found = Source.Find(From, To);
			AddInfo(FString::Printf(TEXT("search 2021-2030: %d eclipses in %.2f s"), Found.Num(), FPlatformTime::Seconds() - StartTime));

			FString Text;
			FFileHelper::LoadFileToString(Text, *FPaths::Combine(FPaths::ProjectDir(), TEXT("Data/TestVectors/nasa_eclipses_2021_2030.json")));
			TSharedPtr<FJsonObject> Root;
			if (!TestTrue(TEXT("NASA vectors"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) && Root.IsValid()))
			{
				return;
			}
			int32 Expected = 0, Matched = 0, TypeMatches = 0;
			double WorstSeconds = 0.0;
			for (const TCHAR* Group : { TEXT("solar"), TEXT("lunar") })
			{
				const ERueEclipseKind Kind = FCString::Strcmp(Group, TEXT("solar")) == 0 ? ERueEclipseKind::Solar : ERueEclipseKind::Lunar;
				for (const TSharedPtr<FJsonValue>& Value : Root->GetArrayField(FStringView(Group)))
				{
					const TSharedPtr<FJsonObject> Event = Value->AsObject();
					const double T = Event->GetNumberField(FStringView(TEXT("secondsSinceJ2000Td")));
					const FString Type = Event->GetStringField(FStringView(TEXT("kind")));
					++Expected;
					const FRueEclipse* Match = Found.FindByPredicate([&](const FRueEclipse& E) { return E.Kind == Kind && FMath::Abs(E.GreatestSecondsSinceJ2000 - T) < 6.0 * 3600.0; });
					if (!TestNotNull(FString::Printf(TEXT("%s eclipse %s found"), Group, *Event->GetStringField(FStringView(TEXT("dateTd")))), Match))
					{
						continue;
					}
					++Matched;
					const double Seconds = FMath::Abs(Match->GreatestSecondsSinceJ2000 - T);
					WorstSeconds = FMath::Max(WorstSeconds, Seconds);
					const bool bType = FString(LexToString(Match->Type)).Equals(Type, ESearchCase::IgnoreCase);
					TypeMatches += bType;
					if (!bType || Seconds > 60.0)
					{
						AddInfo(FString::Printf(TEXT("%s %s: NASA %s, found %s (gamma %.4f, mag %.4f), %+.0f s"), Group, *Event->GetStringField(FStringView(TEXT("dateTd"))),
							*Type, LexToString(Match->Type), Match->Gamma, Match->Magnitude, Match->GreatestSecondsSinceJ2000 - T));
					}
				}
			}
			AddInfo(FString::Printf(TEXT("matched %d/%d, types %d/%d, worst greatest-eclipse time %.0f s"), Matched, Expected, TypeMatches, Expected, WorstSeconds));
			TestEqual(TEXT("NASA eclipses 2021-2030"), Expected, 44);
			TestEqual(TEXT("all found"), Matched, Expected);
			TestEqual(TEXT("no extra eclipses"), Found.Num(), Expected);
			TestEqual(TEXT("types agree"), TypeMatches, Expected);
			TestTrue(ValueMessage(TEXT("worst greatest-eclipse time error (s)"), WorstSeconds, 0.0), WorstSeconds < 60.0);
			TestEqual(TEXT("no eclipses outside the Moon table"), Source.Find(-2.0e9, -1.9e9).Num(), 0);
		});
	});
	Describe(TEXT("RealSky"), [this]()
	{
		It(TEXT("loads the Hipparcos naked-eye sky with brightness and distance from the catalogue"), [this]()
		{
			FRueStarCatalog Catalog;
			FString Error;
			if (!TestTrue(TEXT("loads: ") + Error, Catalog.LoadFile(ContentFile(TEXT("Data/Catalogs/bright_stars.json")), &Error)))
			{
				return;
			}
			TestEqual(TEXT("stars brighter than V 6.5"), Catalog.GetStars().Num(), 8785);
			const FRueCatalogStar* Sirius = Catalog.GetStars().FindByPredicate([](const FRueCatalogStar& S) { return S.Hip == 32349; });
			if (TestNotNull(TEXT("Sirius (HIP 32349)"), Sirius))
			{
				TestTrue(ValueMessage(TEXT("Sirius distance (pc)"), Sirius->DistancePc, 1000.0 / 379.21), FMath::IsNearlyEqual(Sirius->DistancePc, 1000.0 / 379.21, 1.0e-9));
				const double L = FRueStarCatalog::LuminositySolarV(Sirius->ApparentMagnitudeV, Sirius->DistancePc);
				TestTrue(ValueMessage(TEXT("Sirius L_V (Lsun)"), L, 23.5), L > 22.0 && L < 25.0);
				const FLinearColor Color = FRueStarCatalog::ColorFromBV(Sirius->ColorIndexBV);
				TestTrue(TEXT("Sirius is blue-white (B >= R)"), Color.B >= Color.R);
			}
			const FRueCatalogStar* Polaris = Catalog.GetStars().FindByPredicate([](const FRueCatalogStar& S) { return S.Hip == 11767; });
			if (TestNotNull(TEXT("Polaris"), Polaris))
			{
				TestTrue(TEXT("Polaris within 0.75 deg of the celestial pole"), FMath::RadiansToDegrees(Polaris->DeclinationRad) > 89.25);
				const FLinearColor Color = FRueStarCatalog::ColorFromBV(Polaris->ColorIndexBV);
				TestTrue(TEXT("Polaris is yellowish (R >= B)"), Color.R >= Color.B);
			}
			// The luminosity round-trips to the catalogue magnitude at the catalogue distance.
			for (const double V : { -1.44, 0.03, 6.49 })
			{
				const double L = FRueStarCatalog::LuminositySolarV(V, 42.0);
				const double Back = 4.83 - 2.5 * FMath::LogX(10.0, L) + 5.0 * FMath::LogX(10.0, 42.0 / 10.0);
				TestTrue(ValueMessage(TEXT("V round trip"), Back, V), FMath::IsNearlyEqual(Back, V, 1.0e-9));
			}
			int32 Fallback = 0;
			for (const FRueCatalogStar& Star : Catalog.GetStars())
			{
				Fallback += !Star.bDistanceFromParallax;
			}
			AddInfo(FString::Printf(TEXT("%d stars without a positive parallax are placed at %.0f pc"), Fallback, FRueStarCatalog::FallbackDistancePc));
			TestTrue(TEXT("few stars need the fallback distance"), Fallback < 100);

			const FString Head = TEXT("{\"schema\":\"rue.star-catalog\",\"schemaVersion\":1,\"columns\":[\"hip\",\"raDeg\",\"decDeg\",\"vmag\",\"parallaxMas\",\"parallaxErrorMas\",\"bv\"],\"rows\":");
			FRueStarCatalog Bad;
			TestTrue(TEXT("minimal valid catalogue"), FRueStarCatalog::ParseJson(Head + TEXT("[[1,10.0,20.0,3.0,null,null,null]]}"), Bad, &Error));
			TestTrue(TEXT("null parallax -> fallback distance"), Bad.GetStars().Num() == 1 && Bad.GetStars()[0].DistancePc == FRueStarCatalog::FallbackDistancePc
				&& !Bad.GetStars()[0].bDistanceFromParallax);
			TestFalse(TEXT("RA out of range"), FRueStarCatalog::ParseJson(Head + TEXT("[[1,360.0,20.0,3.0,null,null,null]]}"), Bad, &Error));
			TestFalse(TEXT("declination out of range"), FRueStarCatalog::ParseJson(Head + TEXT("[[1,10.0,91.0,3.0,null,null,null]]}"), Bad, &Error));
			TestFalse(TEXT("short row"), FRueStarCatalog::ParseJson(Head + TEXT("[[1,10.0,20.0,3.0]]}"), Bad, &Error));
			TestFalse(TEXT("wrong columns"), FRueStarCatalog::ParseJson(TEXT("{\"schema\":\"rue.star-catalog\",\"schemaVersion\":1,\"columns\":[\"hip\"],\"rows\":[[1]]}"), Bad, &Error));
		});

		It(TEXT("loads the IAU-named stars as a clean schema-v2 dataset"), [this]()
		{
			const FRueCatalogParseResult Result = Rue::Catalog::LoadDatasetFile(ContentFile(TEXT("Data/Catalogs/named_stars.json")));
			TestEqual(TEXT("errors"), Result.NumErrors(), 0);
			TestEqual(TEXT("warnings"), Result.NumWarnings(), 0);
			if (!TestTrue(TEXT("dataset"), Result.Dataset.IsSet()))
			{
				return;
			}
			TestEqual(TEXT("named stars"), Result.Dataset->Objects.Num(), 338);
			const FRueCelestialBodyRecord* Vega = Result.Dataset->Objects.FindByPredicate([](const FRueCelestialBodyRecord& R) { return R.Id.ToString() == TEXT("hip.91262"); });
			if (TestNotNull(TEXT("Vega"), Vega))
			{
				TestEqual(TEXT("name"), Vega->Name, FString(TEXT("Vega")));
				TestTrue(TEXT("Vega at 7.76 pc"), Vega->Astrometry.IsSet() && FMath::IsNearlyEqual(Vega->Astrometry->Value.DistanceM / Rue::Units::MetersPerParsec, 1000.0 / 128.93, 1.0e-6));
				TestTrue(TEXT("Vega V = 0.03"), Vega->Photometry.IsSet() && Vega->Photometry->Value.ApparentMagnitudeV == 0.03);
			}
			// Audit F50: every named star carries its IAU constellation as its fourth tag, also the ten abbreviations with an
			// inner capital (CMa, UMa, UMi, ...) that build_m8_data.py used to drop.
			const auto ConstellationOf = [&Result](const TCHAR* Id) -> FString
			{
				const FRueCelestialBodyRecord* Record = Result.Dataset->Objects.FindByPredicate([Id](const FRueCelestialBodyRecord& Each) { return Each.Id.ToString() == Id; });
				return Record && Record->Tags.Num() == 4 ? Record->Tags[3] : FString();
			};
			TestEqual(TEXT("Sirius constellation tag"), ConstellationOf(TEXT("hip.32349")), FString(TEXT("cma")));
			TestEqual(TEXT("Dubhe constellation tag"), ConstellationOf(TEXT("hip.54061")), FString(TEXT("uma")));
			TestEqual(TEXT("Polaris constellation tag"), ConstellationOf(TEXT("hip.11767")), FString(TEXT("umi")));
			TestTrue(TEXT("every named star has a constellation tag"),
				Result.Dataset->Objects.FindByPredicate([](const FRueCelestialBodyRecord& Each) { return Each.Tags.Num() != 4; }) == nullptr);
		});

		It(TEXT("leaves out procedural stars that would be naked-eye from the Sun, keeping every other ID"), [this]()
		{
			FRueGalaxyProfile Galaxy;
			FRueGenerationProfile Stars;
			TArray<FString> Errors;
			if (!TestTrue(TEXT("profiles"), Rue::Galaxy::LoadProfileFile(ContentFile(Rue::Galaxy::DefaultProfilePath), Galaxy, Errors)
				&& Rue::Procedural::LoadProfileFile(ContentFile(Rue::Procedural::DefaultProfilePath), Stars, Errors)))
			{
				return;
			}
			TestEqual(TEXT("profile replaces the sky to V 6.5"), Galaxy.RealSkyLimitingMagnitude, 6.5);
			// Sun position from the profile: (-R0 cos t, 0, z) with t = asin(z / R0).
			const double Theta = FMath::Asin(Galaxy.SunHeightPc / Galaxy.CentreDistancePc);
			const FVector3d Sun(-Galaxy.CentreDistancePc * FMath::Cos(Theta), 0.0, Galaxy.SunHeightPc);
			FRueGalaxyModel Model;
			FString Error;
			if (!TestTrue(TEXT("model: ") + Error, Model.Initialize(Galaxy, Stars, Sun, &Error)))
			{
				return;
			}
			// From the brightest band down: generated stars include replaced ones; none survives in StarsNear.
			int32 Generated = 0, Replaced = 0;
			FRueObjectId ReplacedId;
			TArray<FRueGalaxyStar> Cell;
			for (int32 Band = Model.GetBands().Num() - 1; Band >= 0 && Replaced == 0; --Band)
			{
				TArray<FIntVector> Cells;
				Model.CellsAround(Band, Sun, Cells);
				for (const FIntVector& Key : Cells)
				{
					Model.GenerateCell(FRueGalaxyCellKey{ Band, Key }, Cell);
					for (const FRueGalaxyStar& Star : Cell)
					{
						++Generated;
						if (Model.IsReplacedByRealSky(Star))
						{
							++Replaced;
							ReplacedId = Star.Id;
						}
					}
				}
			}
			AddInfo(FString::Printf(TEXT("brightest band with replacements: %d generated, %d replaced by the real sky"), Generated, Replaced));
			TestTrue(TEXT("some procedural stars are replaced"), Replaced > 0);
			FRueGalaxyStar Found;
			TestFalse(TEXT("a replaced star cannot be found by ID"), Model.FindStar(ReplacedId, Found));
			TArray<FRueGalaxyStar> Near;
			Model.StarsNear(Sun, 15.0, Near);
			bool bAnyVisible = false;
			for (const FRueGalaxyStar& Star : Near)
			{
				bAnyVisible |= FVector3d::Distance(Star.PositionPc, Sun) < Rue::Galaxy::VisibilityDistancePc(Star.Star.LuminositySolar, 6.5);
			}
			TestFalse(TEXT("no naked-eye procedural star within 15 pc"), bAnyVisible);
			TestTrue(TEXT("fainter procedural stars remain"), Near.Num() > 0);
		});
	});
	Describe(TEXT("Station"), [this]()
	{
		It(TEXT("loads the fictional station after the solar system, and only then"), [this]()
		{
			const FString StationPath = ContentFile(TEXT("Data/Catalogs/fictional_station.json"));
			FRueCatalogParseResult Station = Rue::Catalog::LoadDatasetFile(StationPath);
			TestEqual(TEXT("station parse errors"), Station.NumErrors(), 0);
			TestEqual(TEXT("station parse warnings"), Station.NumWarnings(), 0);
			if (!TestTrue(TEXT("station dataset"), Station.Dataset.IsSet()))
			{
				return;
			}
			TestTrue(TEXT("external parent declared"), Station.Dataset->ExternalParents.Contains(Oid(TEXT("earth"))));
			// Alone, the dataset is refused: its parent is not loaded.
			{
				FRueCatalog Alone;
				TArray<FRueCatalogDiagnostic> Diagnostics;
				FRueCatalogDataset Copy = *Station.Dataset;
				TestFalse(TEXT("refused without Earth"), Alone.AddDataset(MoveTemp(Copy), Diagnostics));
				TestTrue(TEXT("diagnostic names the missing parent"), Diagnostics.ContainsByPredicate([](const FRueCatalogDiagnostic& D) { return D.Message.Contains(TEXT("external parent 'earth'")); }));
			}
			FRueCatalog Catalog;
			FRueEphemeris Ephemeris;
			if (!LoadSolarSystem(*this, Catalog, Ephemeris))
			{
				return;
			}
			TArray<FRueCatalogDiagnostic> Diagnostics;
			TestTrue(TEXT("accepted after the solar system"), Catalog.AddDataset(MoveTemp(Station.Dataset.GetValue()), Diagnostics));
			Ephemeris.Build(Catalog);
			const int32 Index = Ephemeris.FindIndex(Oid(TEXT("fictional.tessera-station")));
			if (!TestTrue(TEXT("station in the ephemeris"), Index != INDEX_NONE))
			{
				return;
			}
			const FRueCelestialBodyRecord& Record = Ephemeris.GetRecord(Index);
			TestTrue(TEXT("spacecraft, fictional, labelled"), Record.ObjectType == ERueObjectType::Spacecraft && Record.Classification == ERueClassification::Fictional
				&& Record.Name.Contains(TEXT("(fictional)")));
			TestEqual(TEXT("parent is Earth"), Ephemeris.GetRecord(Ephemeris.GetParentIndex(Index)).Id.ToString(), FString(TEXT("earth")));
			TArray<FRueBodyState> States;
			for (const double T : { 849268800.0, 849268800.0 + 2000.0, 849268800.0 + 86400.0 * 30.0 })
			{
				Ephemeris.Evaluate(T, States);
				const double AltitudeKm = (States[Index].PositionRelativeToParentM.Size() - 6378137.0) / 1000.0;
				TestTrue(ValueMessage(TEXT("altitude (km)"), AltitudeKm, 600.0), AltitudeKm > 595.0 && AltitudeKm < 605.0);
			}
			// Two-body period from Earth's GM: 2 pi sqrt(a^3 / GM) = 96.7 min.
			const double MeanMotion = Rue::Orbit::ResolveMeanMotionRadPerS(Record.Orbit->Value, Ephemeris.GetParentGravitationalParameter(Index));
			const double PeriodMin = UE_DOUBLE_TWO_PI / MeanMotion / 60.0;
			TestTrue(ValueMessage(TEXT("orbital period (min)"), PeriodMin, 96.7), FMath::Abs(PeriodMin - 96.7) < 0.2);
			// The equatorial inclination is the invented 47 degrees: angle between the orbit normal and Earth's pole.
			Ephemeris.Evaluate(849268800.0, States);
			const FVector3d Normal = FVector3d::CrossProduct(States[Index].PositionRelativeToParentM, States[Index].VelocityRelativeToParentMPerS).GetSafeNormal();
			const FVector3d EarthPole = States[Ephemeris.FindIndex(Oid(TEXT("earth")))].BodyToEcliptic.RotateVector(FVector3d(0.0, 0.0, 1.0));
			const double InclinationDeg = FMath::RadiansToDegrees(FMath::Acos(FVector3d::DotProduct(Normal, EarthPole)));
			TestTrue(ValueMessage(TEXT("inclination to Earth's equator (deg)"), InclinationDeg, 47.0), FMath::Abs(InclinationDeg - 47.0) < 0.5);
			const FRueInspectorModel Model = Rue::Inspector::Build(Ephemeris, States, Index, Catalog.FindDatasetContaining(Record.Id), 849268800.0);
			TestTrue(TEXT("inspector states it is fictional"), Model.Notices.ContainsByPredicate([](const FString& N) { return N.Contains(TEXT("fictional object")); }));
		});

		It(TEXT("rejects a parent that is neither in the dataset nor declared external"), [this]()
		{
			FString Text;
			FFileHelper::LoadFileToString(Text, *ContentFile(TEXT("Data/Catalogs/fictional_station.json")));
			Text.ReplaceInline(TEXT("\r\n"), TEXT("\n"));
			const FString Mutated = Text.Replace(TEXT("\"externalParents\": [\n    \"earth\"\n  ]"), TEXT("\"externalParents\": []"));
			TestTrue(TEXT("test setup: externalParents found"), Mutated != Text);
			const FRueCatalogParseResult Result = Rue::Catalog::ParseDatasetJson(Mutated, TEXT("mutated fictional_station.json"));
			TestTrue(TEXT("undeclared parent is an error"), Result.Diagnostics.ContainsByPredicate([](const FRueCatalogDiagnostic& D) { return D.Message.Contains(TEXT("nor listed in externalParents")); }));
		});
	});
}

#endif
