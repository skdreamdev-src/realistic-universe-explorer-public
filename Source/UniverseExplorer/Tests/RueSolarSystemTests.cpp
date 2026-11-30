// Tests against the generated solar-system catalog and the JPL Horizons validation vectors.
// Catalog: Content/Data/Catalogs/solar_system.json; vectors: Data/TestVectors/horizons_state_vectors.json
// (both produced by Tools/Data/build_solar_system_catalog.py from Data/Sources).

#include "Tests/RueTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Astronomy/RueRotation.h"
#include "Astronomy/RueUnits.h"
#include "Catalog/RueCatalogParser.h"
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Simulation/RueEphemeris.h"

using Rue::Tests::NearlyEqualRelative;
using Rue::Tests::ValueMessage;

namespace
{
	FRueObjectId Oid(const TCHAR* Text)
	{
		FRueObjectId Id;
		FRueObjectId::TryParse(Text, Id);
		return Id;
	}

	FString CatalogPath()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("Data/Catalogs/solar_system.json"));
	}

	FVector3d ReadVector(const TSharedPtr<FJsonObject>& Object, const TCHAR* Key)
	{
		const TArray<TSharedPtr<FJsonValue>>& Values = Object->GetArrayField(FStringView(Key));
		return FVector3d(Values[0]->AsNumber(), Values[1]->AsNumber(), Values[2]->AsNumber());
	}

	double DegreesBetween(const FVector3d& A, const FVector3d& B)
	{
		return FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(A.GetSafeNormal().Dot(B.GetSafeNormal()), -1.0, 1.0)));
	}
}

BEGIN_DEFINE_SPEC(FRueSolarSystemSpec, "RUE.SolarSystem", RUE_UNIT_TEST_FLAGS)
	FRueCatalog Catalog;
	FRueEphemeris Ephemeris;
	bool bLoaded = false;

	void LoadOnce()
	{
		if (bLoaded)
		{
			return;
		}
		FRueCatalogParseResult Result = Rue::Catalog::LoadDatasetFile(CatalogPath());
		TArray<FRueCatalogDiagnostic> Diagnostics;
		if (TestTrue(TEXT("solar-system catalog parses"), Result.Dataset.IsSet() && Result.Diagnostics.IsEmpty()))
		{
			Catalog.AddDataset(MoveTemp(Result.Dataset.GetValue()), Diagnostics);
			Ephemeris.Build(Catalog);
		}
		else
		{
			for (const FRueCatalogDiagnostic& Diagnostic : Result.Diagnostics)
			{
				AddError(Diagnostic.ToString());
			}
		}
		bLoaded = true;
	}

	const FRueCelestialBodyRecord* Body(const TCHAR* Id) { return Catalog.FindById(Oid(Id)); }
END_DEFINE_SPEC(FRueSolarSystemSpec)

void FRueSolarSystemSpec::Define()
{
	BeforeEach([this]() { LoadOnce(); });

	It(TEXT("loads the Sun, eight planets and the Moon with provenance on every science block"), [this]()
	{
		TestEqual(TEXT("objects"), Catalog.NumObjects(), 10);
		for (const FRueCelestialBodyRecord* Record : Catalog.GetAllObjects())
		{
			TestTrue(Record->Name + TEXT(": physical source"), Record->Source.IsSet() && !Record->Source->SourceUrl.IsEmpty());
			TestTrue(Record->Name + TEXT(": rotation with source"), Record->Rotation.IsSet() && Record->Rotation->Source.IsSet());
			TestTrue(Record->Name + TEXT(": GM"), Record->GravitationalParameterM3S2.IsSet());
			TestTrue(Record->Name + TEXT(": presentation"), Record->Presentation.IsSet());
			if (Record->ParentId.IsSet())
			{
				TestTrue(Record->Name + TEXT(": orbit with source"), Record->Orbit.IsSet() && Record->Orbit->Source.IsSet());
			}
		}
		const FRueCelestialBodyRecord* Saturn = Body(TEXT("saturn"));
		TestTrue(TEXT("Saturn rings C/B/A"), Saturn && Saturn->Rings.IsSet() && Saturn->Rings->Value.Bands.Num() == 3);
	});

	It(TEXT("matches JPL Horizons state vectors (implementation fidelity and accuracy bounds)"), [this]()
	{
		FString Text;
		const FString VectorsPath = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Data/TestVectors/horizons_state_vectors.json"));
		if (!TestTrue(TEXT("vectors file readable: ") + VectorsPath, FFileHelper::LoadFileToString(Text, *VectorsPath)))
		{
			return;
		}
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
		if (!TestTrue(TEXT("vectors JSON"), FJsonSerializer::Deserialize(Reader, Root) && Root.IsValid()))
		{
			return;
		}

		int32 Checked = 0;
		double WorstFidelityM = 0.0;
		double WorstAccuracyRatio = 0.0;
		TArray<FRueBodyState> States;
		for (const TSharedPtr<FJsonValue>& Value : Root->GetArrayField(FStringView(TEXT("vectors"))))
		{
			const TSharedPtr<FJsonObject> Vector = Value->AsObject();
			const FString CatalogId = Vector->GetStringField(FStringView(TEXT("catalogId")));
			const double T = Vector->GetNumberField(FStringView(TEXT("secondsSinceJ2000")));
			const int32 Index = Ephemeris.FindIndex(Oid(*CatalogId));
			if (!TestTrue(TEXT("body in ephemeris: ") + CatalogId, Index != INDEX_NONE))
			{
				continue;
			}
			Ephemeris.Evaluate(T, States);
			const bool bGeocentric = Vector->GetStringField(FStringView(TEXT("horizonsCenter"))) == TEXT("500@399");
			const FVector3d Model = bGeocentric ? States[Index].PositionRelativeToParentM : States[Index].PositionM;
			const FVector3d Reference = ReadVector(Vector, TEXT("referenceModelPositionM"));
			const FVector3d Truth = ReadVector(Vector, TEXT("positionM"));
			const FString Label = FString::Printf(TEXT("%s at %+.0f s"), *CatalogId, T);

			// 1) The C++ propagator reproduces the independent Python reference implementation.
			const double FidelityError = (Model - Reference).Size();
			WorstFidelityM = FMath::Max(WorstFidelityM, FidelityError);
			TestTrue(FString::Printf(TEXT("%s: C++ vs reference model %.3f m"), *Label, FidelityError), FidelityError <= 1.0e-9 * Reference.Size() + 1.0);

			// 2) Accuracy against DE441, within the documented bounds of the approximate model.
			const TSharedPtr<FJsonObject> Tolerance = Vector->GetObjectField(FStringView(TEXT("tolerance")));
			double PositionBound = 0.0;
			if (Tolerance->TryGetNumberField(FStringView(TEXT("positionM")), PositionBound))
			{
				const double Error = (Model - Truth).Size();
				WorstAccuracyRatio = FMath::Max(WorstAccuracyRatio, Error / PositionBound);
				TestTrue(FString::Printf(TEXT("%s: |error| %.0f km <= %.0f km"), *Label, Error / 1e3, PositionBound / 1e3), Error <= PositionBound);
			}
			else
			{
				const double LonError = FMath::Abs(FMath::UnwindRadians(FMath::Atan2(Model.Y, Model.X) - FMath::Atan2(Truth.Y, Truth.X))) * 206264.806;
				const double LatError = FMath::Abs(FMath::Asin(Model.Z / Model.Size()) - FMath::Asin(Truth.Z / Truth.Size())) * 206264.806;
				const double DistError = FMath::Abs(Model.Size() - Truth.Size());
				const double LonBound = Tolerance->GetNumberField(FStringView(TEXT("lonArcsec")));
				const double LatBound = Tolerance->GetNumberField(FStringView(TEXT("latArcsec")));
				const double DistBound = Tolerance->GetNumberField(FStringView(TEXT("distanceM")));
				WorstAccuracyRatio = FMath::Max3(WorstAccuracyRatio, LonError / LonBound, FMath::Max(LatError / LatBound, DistError / DistBound));
				TestTrue(FString::Printf(TEXT("%s: lon %.1f\" <= %.0f\", lat %.2f\" <= %.0f\", dist %.0f km <= %.0f km"), *Label,
					LonError, LonBound, LatError, LatBound, DistError / 1e3, DistBound / 1e3),
					LonError <= LonBound && LatError <= LatBound && DistError <= DistBound);
			}
			++Checked;
		}
		TestEqual(TEXT("vectors checked"), Checked, 36);
		AddInfo(FString::Printf(TEXT("Horizons validation: %d vectors, worst C++/reference difference %.3f m, worst error/bound %.2f"),
			Checked, WorstFidelityM, WorstAccuracyRatio));
	});

	It(TEXT("reproduces published obliquities and rotation periods from the IAU rotation model"), [this]()
	{
		struct FExpected { const TCHAR* Id; double ObliquityDeg; double ToleranceDeg; };
		// NASA NSSDCA planetary fact sheet obliquities (independent of the IAU pole data used here).
		const FExpected Expected[] = {
			{ TEXT("mercury"), 0.034, 0.1 }, { TEXT("venus"), 177.4, 0.3 }, { TEXT("earth"), 23.44, 0.02 }, { TEXT("mars"), 25.19, 0.2 },
			{ TEXT("jupiter"), 3.13, 0.2 }, { TEXT("saturn"), 26.73, 0.2 }, { TEXT("uranus"), 97.77, 0.3 }, { TEXT("neptune"), 28.32, 0.3 } };
		const double T = 0.0;
		for (const FExpected& Entry : Expected)
		{
			const FRueCelestialBodyRecord* Record = Body(Entry.Id);
			if (!TestTrue(FString(Entry.Id) + TEXT(" present"), Record && Record->Rotation.IsSet() && Record->Orbit.IsSet()))
			{
				continue;
			}
			const FRueOrbitalElements& Orbit = Record->Orbit->Value;
			const FVector3d Normal = Rue::Orbit::OrbitNormal(Orbit.InclinationRad, Orbit.LongitudeOfAscendingNodeRad);
			const double Obliquity = FMath::RadiansToDegrees(Rue::Rotation::ObliquityRad(Record->Rotation->Value, Normal, T));
			TestTrue(ValueMessage(*FString::Printf(TEXT("%s obliquity (deg)"), Entry.Id), Obliquity, Entry.ObliquityDeg),
				FMath::Abs(Obliquity - Entry.ObliquityDeg) <= Entry.ToleranceDeg);
		}

		const FRueCelestialBodyRecord* Earth = Body(TEXT("earth"));
		const double EarthDay = Rue::Rotation::SiderealPeriodS(Earth->Rotation->Value);
		TestTrue(ValueMessage(TEXT("Earth sidereal day (s)"), EarthDay, 86164.0905), FMath::Abs(EarthDay - 86164.0905) < 0.01);
		TestTrue(TEXT("Earth W(J2000) = 190.147 deg"), FMath::Abs(FMath::RadiansToDegrees(Rue::Rotation::PrimeMeridianAngleRad(Earth->Rotation->Value, 0.0)) - 190.147) < 1.0e-9);
		TestTrue(TEXT("Venus rotates retrograde (W rate < 0)"), Body(TEXT("venus"))->Rotation->Value.RotationRateRadPerS < 0.0);
		const double VenusDays = Rue::Rotation::SiderealPeriodS(Body(TEXT("venus"))->Rotation->Value) / 86400.0;
		TestTrue(ValueMessage(TEXT("Venus sidereal period (d)"), VenusDays, 243.02), FMath::Abs(VenusDays - 243.02) < 0.05);
	});

	It(TEXT("keeps the Moon tidally locked: rotation rate equals mean orbital motion"), [this]()
	{
		const FRueCelestialBodyRecord* Moon = Body(TEXT("moon"));
		if (!TestTrue(TEXT("moon"), Moon && Moon->Rotation.IsSet() && Moon->Orbit.IsSet() && Moon->Orbit->Value.MeanMotionRadPerS.IsSet()))
		{
			return;
		}
		const double Spin = Moon->Rotation->Value.RotationRateRadPerS;
		const double Orbit = *Moon->Orbit->Value.MeanMotionRadPerS + Moon->Orbit->Value.ArgumentOfPeriapsisRateRadPerS + Moon->Orbit->Value.LongitudeOfAscendingNodeRateRadPerS;
		TestTrue(ValueMessage(TEXT("spin / mean-longitude rate"), Spin / Orbit, 1.0), FMath::Abs(Spin / Orbit - 1.0) < 1.0e-3);
	});

	It(TEXT("maps ICRF to the J2000 ecliptic and aligns Earth's body +Z with its pole"), [this]()
	{
		const FVector3d PoleEcliptic = Rue::Rotation::IcrfToEclipticJ2000().RotateVector(FVector3d(0.0, 0.0, 1.0));
		TestTrue(ValueMessage(TEXT("ICRF +Z -> ecliptic (0, sin e, cos e)"), PoleEcliptic,
			FVector3d(0.0, FMath::Sin(Rue::Rotation::EclipticObliquityJ2000Rad), FMath::Cos(Rue::Rotation::EclipticObliquityJ2000Rad))),
			Rue::Tests::VectorNearlyEqual(PoleEcliptic, FVector3d(0.0, FMath::Sin(Rue::Rotation::EclipticObliquityJ2000Rad), FMath::Cos(Rue::Rotation::EclipticObliquityJ2000Rad)), 1.0e-15));
		TestTrue(TEXT("ICRF +X (vernal equinox) unchanged"), Rue::Tests::VectorNearlyEqual(Rue::Rotation::IcrfToEclipticJ2000().RotateVector(FVector3d(1, 0, 0)), FVector3d(1, 0, 0), 1.0e-15));
		const FQuat4d EarthBody = Rue::Rotation::BodyFixedToEclipticJ2000(Body(TEXT("earth"))->Rotation->Value, 0.0);
		TestTrue(TEXT("Earth body +Z = Earth pole"), DegreesBetween(EarthBody.RotateVector(FVector3d(0, 0, 1)), PoleEcliptic) < 1.0e-6);
	});

	It(TEXT("places the Moon about 384,000 km from Earth and Earth about 1 au from the Sun"), [this]()
	{
		TArray<FRueBodyState> States;
		Ephemeris.Evaluate(849268800.0, States); // 2026-11-30 00:00 TDB
		const FRueBodyState& Moon = States[Ephemeris.FindIndex(Oid(TEXT("moon")))];
		const FRueBodyState& Earth = States[Ephemeris.FindIndex(Oid(TEXT("earth")))];
		TestTrue(TEXT("Moon distance 356,000-407,000 km"), FMath::IsWithin(Moon.PositionRelativeToParentM.Size(), 3.56e8, 4.07e8));
		TestTrue(TEXT("Moon absolute = Earth + relative"), Moon.PositionM.Equals(Earth.PositionM + Moon.PositionRelativeToParentM, 1.0e-3));
		TestTrue(TEXT("Earth 0.983-1.017 au"), FMath::IsWithin(Earth.PositionM.Size() / Rue::Units::MetersPerAstronomicalUnit, 0.983, 1.017));
		TestTrue(TEXT("orbits evaluated, inside validity"), Earth.bOrbitEvaluated && !Earth.bOutsideOrbitValidity);
		TestTrue(TEXT("Sun is the primary star"), Ephemeris.GetPrimaryStarIndex() == Ephemeris.FindIndex(Oid(TEXT("sol"))));
		Ephemeris.Evaluate(-7.0e9, States); // 1778: before the 1800-2050 validity window
		TestTrue(TEXT("flags evaluation outside validity"), States[Ephemeris.FindIndex(Oid(TEXT("earth")))].bOutsideOrbitValidity);
	});
}

#endif
