// Audit regression tests for the object inspector and its value formatting (findings F99, F87, F59, F42, F40):
// the axial tilt against the orbit plane of date, the named-star notice, sky coordinates whose seconds round up
// to 60, the classification tags of procedural and fictional rows, and values from 1,000 to 99,999 printed with
// three significant digits.

#include "Tests/RueTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Astronomy/RueCelestialBody.h"
#include "Astronomy/RueUnits.h"
#include "Catalog/RueCatalog.h"
#include "Catalog/RueCatalogParser.h"
#include "Misc/Paths.h"
#include "Procedural/RueGenerationProfile.h"
#include "Procedural/RueStarSystemGenerator.h"
#include "Simulation/RueEphemeris.h"
#include "UI/RueFormat.h"
#include "UI/RueInspectorModel.h"

using Rue::Tests::ValueMessage;

namespace
{
	/** Config/DefaultGame.ini ScenarioStartSecondsSinceJ2000 (2026-11-30). */
	constexpr double DefaultStartS = 849268800.0;

	FRueObjectId Oid(const TCHAR* Text)
	{
		FRueObjectId Id;
		FRueObjectId::TryParse(Text, Id);
		return Id;
	}

	/** Adds Content/Data/Catalogs/<Name> to Catalog; reports an error and returns false when it does not load. */
	bool AddCatalogFile(FAutomationTestBase& Test, FRueCatalog& Catalog, const TCHAR* Name)
	{
		FRueCatalogParseResult Result = Rue::Catalog::LoadDatasetFile(FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Data/Catalogs"), Name));
		TArray<FRueCatalogDiagnostic> Diagnostics;
		if (!Result.Dataset.IsSet() || !Catalog.AddDataset(MoveTemp(Result.Dataset.GetValue()), Diagnostics))
		{
			Test.AddError(FString::Printf(TEXT("%s did not load"), Name));
			return false;
		}
		return true;
	}

	/** The first row whose label starts with Prefix ("Declination" finds "Declination (ICRS, J1991.25)"), or nullptr. */
	const FRueInspectorRow* FindInspectorRow(const FRueInspectorModel& Model, const TCHAR* Prefix)
	{
		for (const FRueInspectorSection& Section : Model.Sections)
		{
			for (const FRueInspectorRow& Row : Section.Rows)
			{
				if (Row.Label.StartsWith(Prefix, ESearchCase::CaseSensitive))
				{
					return &Row;
				}
			}
		}
		return nullptr;
	}

	/** Value of the first row whose label starts with Prefix; empty when there is none. */
	FString InspectorRowValue(const FRueInspectorModel& Model, const TCHAR* Prefix)
	{
		const FRueInspectorRow* Row = FindInspectorRow(Model, Prefix);
		return Row ? Row->Value : FString();
	}

	/** Classification tag of the first row whose label starts with Prefix; "(no row)" when there is none. */
	FString InspectorRowTag(const FRueInspectorModel& Model, const TCHAR* Prefix)
	{
		const FRueInspectorRow* Row = FindInspectorRow(Model, Prefix);
		return Row ? Row->Classification : FString(TEXT("(no row)"));
	}

	/** Every row as "label=value [tag]", one per line, as the other inspector tests print them. */
	FString InspectorRowsText(const FRueInspectorModel& Model)
	{
		FString All;
		for (const FRueInspectorSection& Section : Model.Sections)
		{
			for (const FRueInspectorRow& Row : Section.Rows)
			{
				All += Row.Label + TEXT("=") + Row.Value + TEXT(" [") + Row.Classification + TEXT("]\n");
			}
		}
		return All;
	}

	/** The inspector of one ephemeris body at a time. */
	FRueInspectorModel InspectBody(const FRueCatalog& Catalog, const FRueEphemeris& Ephemeris, const FRueObjectId& BodyId, double TimeS)
	{
		TArray<FRueBodyState> States;
		Ephemeris.Evaluate(TimeS, States);
		return Rue::Inspector::Build(Ephemeris, States, Ephemeris.FindIndex(BodyId), Catalog.FindDatasetContaining(BodyId), TimeS);
	}

	/** The inspector of a galaxy-catalog record, as the overlay builds it (no dataset, camera at the origin). */
	FRueInspectorModel InspectSkyObject(const FRueCelestialBodyRecord& Record)
	{
		return Rue::Inspector::BuildDeepSky(Record, nullptr, 0.0, FVector3d::ZeroVector);
	}

	/** A galaxy-catalog star at the given ICRS position, 10 pc away, without proper motion. */
	FRueCelestialBodyRecord MakeSkyStar(double RightAscensionRad, double DeclinationRad)
	{
		FRueCelestialBodyRecord Record;
		Record.Id = Oid(TEXT("test.audit-star"));
		Record.Name = TEXT("Audit test star");
		Record.ObjectType = ERueObjectType::Star;
		Record.Classification = ERueClassification::Observed;
		TRueSourced<FRueAstrometry>& Astrometry = Record.Astrometry.Emplace();
		Astrometry.Classification = ERueClassification::Derived;
		Astrometry.Value.ReferenceFrame = TEXT("icrs");
		Astrometry.Value.RightAscensionRad = RightAscensionRad;
		Astrometry.Value.DeclinationRad = DeclinationRad;
		Astrometry.Value.DistanceM = 10.0 * Rue::Units::MetersPerParsec;
		return Record;
	}

	/** Right ascension in radians from hours, minutes and seconds of time. */
	double RaRad(double Hours, double Minutes, double Seconds)
	{
		return FMath::DegreesToRadians((Hours + Minutes / 60.0 + Seconds / 3600.0) * 15.0);
	}

	/** Declination in radians from a sign (+1 or -1), degrees, arcminutes and arcseconds. */
	double DecRad(double Sign, double Degrees, double Arcminutes, double Arcseconds)
	{
		return Sign * FMath::DegreesToRadians(Degrees + Arcminutes / 60.0 + Arcseconds / 3600.0);
	}
}

BEGIN_DEFINE_SPEC(FRueAuditInspectorSpec, "RUE.Audit.Inspector", RUE_UNIT_TEST_FLAGS)
END_DEFINE_SPEC(FRueAuditInspectorSpec)

void FRueAuditInspectorSpec::Define()
{
	// F99: the pole was evaluated at the simulation time but the orbit normal came from the J2000 elements.
	Describe(TEXT("AxialTilt"), [this]()
	{
		It(TEXT("measures the Moon against its orbit plane of date, 6.68 deg (NSSDC) in 2026 and in 2009"), [this]()
		{
			FRueCatalog Catalog;
			if (!AddCatalogFile(*this, Catalog, TEXT("solar_system.json")))
			{
				return;
			}
			FRueEphemeris Ephemeris;
			Ephemeris.Build(Catalog);
			// The node regresses 19.35 deg/yr and the IAU pole follows it. Against the J2000 plane these two dates
			// read 3.741 and 3.605 deg; against the plane of date 6.682 and 6.708 deg.
			for (const double TimeS : { DefaultStartS, 293485680.0 })
			{
				const FString Tilt = InspectorRowValue(InspectBody(Catalog, Ephemeris, Oid(TEXT("moon")), TimeS), TEXT("Axial tilt (to orbit)"));
				const double TiltDeg = FCString::Atod(*Tilt);
				TestTrue(ValueMessage(*FString::Printf(TEXT("Moon axial tilt at %.0f s (deg), row '%s'"), TimeS, *Tilt), TiltDeg, 6.68),
					FMath::Abs(TiltDeg - 6.68) < 0.05);
			}
		});
	});

	// F87: since M10 every named star moves by its proper motion, yet its notice said "without proper motion".
	Describe(TEXT("StarNotice"), [this]()
	{
		It(TEXT("never calls a named star that moves by its proper motion static"), [this]()
		{
			FRueCatalog Catalog;
			if (!AddCatalogFile(*this, Catalog, TEXT("named_stars.json")))
			{
				return;
			}
			int32 Moving = 0;
			for (const FRueCelestialBodyRecord* Star : Catalog.GetAllObjects())
			{
				if (Star->ObjectType != ERueObjectType::Star || !Star->Astrometry.IsSet() || !Star->Astrometry->Value.HasProperMotion())
				{
					continue;
				}
				++Moving;
				const FString Notices = FString::Join(InspectSkyObject(*Star).Notices, TEXT(" | "));
				const bool bConsistent = !Notices.Contains(TEXT("without proper motion")) && Notices.Contains(TEXT("moved by its proper motion"))
					&& Notices.Contains(TEXT("A real star (Hipparcos): catalogue position at J"));
				if (!TestTrue(Star->Name + TEXT(": notices agree that it moves: ") + Notices, bConsistent))
				{
					break; // one failing star says enough
				}
			}
			TestTrue(FString::Printf(TEXT("named stars with a proper motion checked: %d"), Moving), Moving > 300);

			const FRueCelestialBodyRecord* Sirius = Catalog.FindById(Oid(TEXT("hip.32349")));
			if (TestNotNull(TEXT("Sirius (HIP 32349)"), Sirius))
			{
				const FString Notices = FString::Join(InspectSkyObject(*Sirius).Notices, TEXT(" | "));
				TestTrue(TEXT("Sirius: catalogue epoch from its data: ") + Notices, Notices.Contains(TEXT("catalogue position at J1991.25, distance from parallax")));
			}
		});

		It(TEXT("keeps the static wording for a star without proper motion"), [this]()
		{
			const FString Notices = FString::Join(InspectSkyObject(MakeSkyStar(RaRad(6.0, 45.0, 8.9), DecRad(-1.0, 16.0, 42.0, 58.0))).Notices, TEXT(" | "));
			TestTrue(TEXT("static star: position without proper motion: ") + Notices, Notices.Contains(TEXT("position at J1991.25 without proper motion")));
			TestFalse(TEXT("static star: not drawn at the simulation date: ") + Notices, Notices.Contains(TEXT("Drawn at the simulation date")));
		});
	});

	// F59: degrees and minutes were floored and the leftover seconds rounded, so 59.6 arcsec printed as 60.
	Describe(TEXT("SkyCoordinates"), [this]()
	{
		It(TEXT("carries seconds that round to 60 into the minute and wraps 24h to 0h"), [this]()
		{
			auto ExpectRow = [this](double RightAscensionRad, double DeclinationRad, const TCHAR* Prefix, const TCHAR* Expected)
			{
				const FString Text = InspectorRowValue(InspectSkyObject(MakeSkyStar(RightAscensionRad, DeclinationRad)), Prefix);
				TestTrue(FString::Printf(TEXT("%s should start with '%s': '%s'"), Prefix, Expected, *Text), Text.StartsWith(Expected, ESearchCase::CaseSensitive));
			};
			const double AnyRightAscensionRad = RaRad(3.0, 0.0, 0.0);
			const double AnyDeclinationRad = DecRad(1.0, 20.0, 0.0, 0.0);
			ExpectRow(RaRad(23.0, 59.0, 59.96), AnyDeclinationRad, TEXT("Right ascension"), TEXT("00h 00m 00.0s"));
			ExpectRow(RaRad(5.0, 59.0, 59.97), AnyDeclinationRad, TEXT("Right ascension"), TEXT("06h 00m 00.0s"));
			ExpectRow(RaRad(6.0, 45.0, 8.9), AnyDeclinationRad, TEXT("Right ascension"), TEXT("06h 45m 08.9s"));
			ExpectRow(AnyRightAscensionRad, DecRad(1.0, 57.0, 48.0, 59.6), TEXT("Declination"), TEXT("+57° 49' 00\""));
			ExpectRow(AnyRightAscensionRad, DecRad(-1.0, 15.0, 37.0, 59.7), TEXT("Declination"), TEXT("-15° 38' 00\""));
			ExpectRow(AnyRightAscensionRad, DecRad(1.0, 89.0, 59.0, 59.7), TEXT("Declination"), TEXT("+90° 00' 00\""));
			ExpectRow(AnyRightAscensionRad, DecRad(-1.0, 16.0, 42.0, 58.0), TEXT("Declination"), TEXT("-16° 42' 58\""));
		});

		It(TEXT("shows the declination of Achird rounded up to the next arcminute"), [this]()
		{
			FRueCatalog Catalog;
			if (!AddCatalogFile(*this, Catalog, TEXT("named_stars.json")))
			{
				return;
			}
			const FRueCelestialBodyRecord* Achird = Catalog.FindById(Oid(TEXT("hip.3821")));
			if (TestNotNull(TEXT("Achird (HIP 3821)"), Achird))
			{
				// +57.81655 deg = +57 deg 48 min 59.57 arcsec: it used to read 48' 60".
				const FString Text = InspectorRowValue(InspectSkyObject(*Achird), TEXT("Declination"));
				TestTrue(TEXT("Achird: ") + Text, Text.StartsWith(TEXT("+57° 49' 00\""), ESearchCase::CaseSensitive));
			}
		});
	});

	// F42: "Mean radius" was always "derived" and "Mass" always "derived (GM/G)", also for generated and invented values.
	Describe(TEXT("RowTags"), [this]()
	{
		It(TEXT("tags a procedural system's radius, mass and the values calculated from them procedural"), [this]()
		{
			FRueGenerationProfile Profile;
			TArray<FString> Errors;
			if (!TestTrue(TEXT("default profile loads"), Rue::Procedural::LoadProfileFile(FPaths::Combine(FPaths::ProjectContentDir(), Rue::Procedural::DefaultProfilePath), Profile, Errors)))
			{
				return;
			}
			const Rue::Procedural::FRueGeneratedSystem System = Rue::Procedural::GenerateSystem(Profile, 42);
			FRueCatalogParseResult Result = Rue::Catalog::ParseDatasetJson(System.Json, TEXT("seed 42"));
			if (!TestTrue(TEXT("seed 42 parses"), Result.Dataset.IsSet()))
			{
				return;
			}
			FRueObjectId PlanetId;
			for (const FRueCelestialBodyRecord& Record : Result.Dataset->Objects)
			{
				if (Record.ObjectType == ERueObjectType::Planet && !PlanetId.IsValid())
				{
					PlanetId = Record.Id;
				}
			}
			FRueCatalog Catalog;
			TArray<FRueCatalogDiagnostic> Diagnostics;
			if (!TestTrue(TEXT("seed 42 has a planet"), PlanetId.IsValid()) || !TestTrue(TEXT("seed 42 is added"), Catalog.AddDataset(MoveTemp(Result.Dataset.GetValue()), Diagnostics)))
			{
				return;
			}
			FRueEphemeris Ephemeris;
			Ephemeris.Build(Catalog);
			for (const FRueObjectId& BodyId : { System.StarId, PlanetId })
			{
				const FRueInspectorModel Model = InspectBody(Catalog, Ephemeris, BodyId, DefaultStartS);
				const FString Rows = InspectorRowsText(Model);
				TestEqual(*FString::Printf(TEXT("%s: mean radius tag"), *BodyId.ToString()), InspectorRowTag(Model, TEXT("Mean radius")), FString(TEXT("procedural")));
				TestEqual(*FString::Printf(TEXT("%s: mass tag"), *BodyId.ToString()), InspectorRowTag(Model, TEXT("Mass")), FString(TEXT("procedural")));
				TestEqual(*FString::Printf(TEXT("%s: surface gravity tag"), *BodyId.ToString()), InspectorRowTag(Model, TEXT("Surface gravity")), FString(TEXT("procedural")));
				TestFalse(BodyId.ToString() + TEXT(": no row claims derived:\n") + Rows, Rows.Contains(TEXT("[derived")));
			}
		});

		It(TEXT("tags the fictional station's radius and period fictional and keeps Earth's derived tags"), [this]()
		{
			FRueCatalog Catalog;
			if (!AddCatalogFile(*this, Catalog, TEXT("solar_system.json")) || !AddCatalogFile(*this, Catalog, TEXT("fictional_station.json")))
			{
				return;
			}
			FRueEphemeris Ephemeris;
			Ephemeris.Build(Catalog);
			const FRueInspectorModel Station = InspectBody(Catalog, Ephemeris, Oid(TEXT("fictional.tessera-station")), DefaultStartS);
			const FString StationRows = InspectorRowsText(Station);
			TestTrue(TEXT("Tessera Station: invented radius:\n") + StationRows, StationRows.Contains(TEXT("Mean radius=38 m [fictional]")));
			TestEqual(TEXT("Tessera Station: period of an invented orbit"), InspectorRowTag(Station, TEXT("Anomalistic period")), FString(TEXT("fictional")));
			TestFalse(TEXT("Tessera Station: no row claims derived:\n") + StationRows, StationRows.Contains(TEXT("[derived")));

			const FRueInspectorModel Earth = InspectBody(Catalog, Ephemeris, Oid(TEXT("earth")), DefaultStartS);
			const FString EarthRows = InspectorRowsText(Earth);
			TestTrue(TEXT("Earth: mean radius derived:\n") + EarthRows, EarthRows.Contains(TEXT("Mean radius=6,371 km [derived]")));
			TestEqual(TEXT("Earth: mass derived from GM"), InspectorRowTag(Earth, TEXT("Mass")), FString(TEXT("derived (GM/G)")));
			TestEqual(TEXT("Earth: surface gravity derived"), InspectorRowTag(Earth, TEXT("Surface gravity")), FString(TEXT("derived")));
			TestEqual(TEXT("Earth: axial tilt derived"), InspectorRowTag(Earth, TEXT("Axial tilt")), FString(TEXT("derived")));
			TestEqual(TEXT("Earth: anomalistic period derived"), InspectorRowTag(Earth, TEXT("Anomalistic period")), FString(TEXT("derived")));
		});
	});

	// F40: "%.*g" switched to C e-notation ("3.99e+04") from 10^SignificantDigits up to the 10^5 limit of the plain range.
	Describe(TEXT("ScientificFormat"), [this]()
	{
		It(TEXT("prints 1,000 to 99,999 at three digits as a power of ten, never in C e-notation"), [this]()
		{
			TestEqual(TEXT("Rigel-like 39,937 Lsun"), Rue::Format::Scientific(39936.97, TEXT("Lsun"), 3), FString(TEXT("3.99 × 10^4 Lsun")));
			TestEqual(TEXT("Alnilam-like 29,977 Lsun keeps its zeros"), Rue::Format::Scientific(29976.95, TEXT("Lsun"), 3), FString(TEXT("3.00 × 10^4 Lsun")));
			TestEqual(TEXT("12,345 Lsun"), Rue::Format::Scientific(12345.0, TEXT("Lsun"), 3), FString(TEXT("1.23 × 10^4 Lsun")));
			TestEqual(TEXT("1,000 Lsun"), Rue::Format::Scientific(1000.0, TEXT("Lsun"), 3), FString(TEXT("1.00 × 10^3 Lsun")));
			TestEqual(TEXT("negative"), Rue::Format::Scientific(-39936.97, TEXT("Lsun"), 3), FString(TEXT("-3.99 × 10^4 Lsun")));
		});

		It(TEXT("takes the exponent after rounding, so the mantissa never reads 10"), [this]()
		{
			TestEqual(TEXT("999.7 rounds up to 10^3"), Rue::Format::Scientific(999.7, TEXT("Lsun"), 3), FString(TEXT("1.00 × 10^3 Lsun")));
			TestEqual(TEXT("99,960 rounds up to 10^5"), Rue::Format::Scientific(99960.0, TEXT("Lsun"), 3), FString(TEXT("1.00 × 10^5 Lsun")));
			TestEqual(TEXT("999,600 rounds up to 10^6"), Rue::Format::Scientific(9.996e5, TEXT("Lsun"), 3), FString(TEXT("1.00 × 10^6 Lsun")));
			TestEqual(TEXT("99,999.7 kg at five digits"), Rue::Format::Scientific(99999.7, TEXT("kg")), FString(TEXT("1.0000 × 10^5 kg")));
			TestEqual(TEXT("exact power of ten"), Rue::Format::Scientific(1.0e24, TEXT("kg")), FString(TEXT("1.0000 × 10^24 kg")));
		});

		It(TEXT("keeps the plain and power-of-ten forms of the other ranges"), [this]()
		{
			TestEqual(TEXT("Earth's mass"), Rue::Format::Scientific(5.9722e24, TEXT("kg")), FString(TEXT("5.9722 × 10^24 kg")));
			TestEqual(TEXT("123 Lsun"), Rue::Format::Scientific(123.4, TEXT("Lsun"), 3), FString(TEXT("123 Lsun")));
			TestEqual(TEXT("0.00123 Lsun"), Rue::Format::Scientific(0.0012345, TEXT("Lsun"), 3), FString(TEXT("0.00123 Lsun")));
			TestEqual(TEXT("below 10^-3"), Rue::Format::Scientific(0.00012345, TEXT("kg"), 3), FString(TEXT("1.23 × 10^-4 kg")));
			TestEqual(TEXT("five digits below 10^5"), Rue::Format::Scientific(12345.678, TEXT("kg")), FString(TEXT("12346 kg")));
			TestEqual(TEXT("Deimos-like GM at eight digits"), Rue::Format::Scientific(96155.83, TEXT("m³/s²"), 8), FString(TEXT("96155.83 m³/s²")));
			TestEqual(TEXT("zero"), Rue::Format::Scientific(0.0, TEXT("kg")), FString(TEXT("0 kg")));
			TestEqual(TEXT("not finite"), Rue::Format::Scientific(Rue::Tests::NaN(), TEXT("kg")), FString(TEXT("unknown")));
		});

		It(TEXT("prints no named star's luminosity in C e-notation"), [this]()
		{
			FRueCatalog Catalog;
			if (!AddCatalogFile(*this, Catalog, TEXT("named_stars.json")))
			{
				return;
			}
			int32 Checked = 0;
			for (const FRueCelestialBodyRecord* Star : Catalog.GetAllObjects())
			{
				const FString Luminosity = InspectorRowValue(InspectSkyObject(*Star), TEXT("Luminosity"));
				if (Luminosity.IsEmpty())
				{
					continue;
				}
				++Checked;
				if (!TestFalse(Star->Name + TEXT(": ") + Luminosity, Luminosity.Contains(TEXT("e+")) || Luminosity.Contains(TEXT("e-"))))
				{
					break; // one failing star says enough
				}
			}
			TestTrue(FString::Printf(TEXT("named-star luminosities checked: %d"), Checked), Checked > 300);

			const FRueCelestialBodyRecord* Rigel = Catalog.FindById(Oid(TEXT("hip.24436")));
			if (TestNotNull(TEXT("Rigel (HIP 24436)"), Rigel))
			{
				// About 4 x 10^4 Lsun (V, no extinction correction): it used to read "3.99e+04 Lsun".
				const FString Luminosity = InspectorRowValue(InspectSkyObject(*Rigel), TEXT("Luminosity"));
				TestTrue(TEXT("Rigel: ") + Luminosity, Luminosity.EndsWith(TEXT(" × 10^4 Lsun"), ESearchCase::CaseSensitive));
			}
		});
	});
}

#endif
