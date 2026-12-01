#include "UI/RueInspectorModel.h"

#include "Catalog/RueReliefMaps.h"
#include "Catalog/RueSurfaceMaps.h"

#include "Astronomy/RueGalacticFrame.h"
#include "Astronomy/RueRotation.h"
#include "Astronomy/RueUnits.h"
#include "Procedural/RueDeepSkyModels.h"
#include "Procedural/RueGalaxyModel.h"
#include "UI/RueFormat.h"

namespace
{
	FString SourceLine(const TOptional<FRueProvenance>& Source)
	{
		if (!Source.IsSet())
		{
			return TEXT("not provided");
		}
		const FString Date = Source->RetrievalDate.Left(10);
		return Date.IsEmpty() ? Source->SourceName : FString::Printf(TEXT("%s (retrieved %s)"), *Source->SourceName, *Date);
	}

	/** Right ascension as "hh h mm m ss.s s (ddd.dddd°)". */
	FString RightAscensionText(double Radians)
	{
		const double Hours = FMath::RadiansToDegrees(Radians) / 15.0;
		const int32 H = FMath::FloorToInt(Hours);
		const int32 M = FMath::FloorToInt((Hours - H) * 60.0);
		const double S = ((Hours - H) * 60.0 - M) * 60.0;
		return FString::Printf(TEXT("%02dh %02dm %04.1fs (%.4f°)"), H, M, S, FMath::RadiansToDegrees(Radians));
	}

	/** Declination as "+dd° mm' ss" (dd.dddd°)". */
	FString DeclinationText(double Radians)
	{
		const double Degrees = FMath::RadiansToDegrees(Radians);
		const double Abs = FMath::Abs(Degrees);
		const int32 D = FMath::FloorToInt(Abs);
		const int32 M = FMath::FloorToInt((Abs - D) * 60.0);
		const double S = ((Abs - D) * 60.0 - M) * 60.0;
		return FString::Printf(TEXT("%c%02d° %02d' %02.0f\" (%.4f°)"), Degrees < 0.0 ? TEXT('-') : TEXT('+'), D, M, S, Degrees);
	}
}

FRueInspectorModel Rue::Inspector::BuildDeepSky(const FRueCelestialBodyRecord& Record, const FRueCatalogDataset* Dataset, double CameraDistanceM,
	const FVector3d& GalactocentricPc)
{
	FRueInspectorModel Model;
	Model.Title = Record.Name;
	Model.Subtitle = FString::Printf(TEXT("%s · %s"), *Rue::Format::ObjectType(Record.ObjectType), *Rue::Format::Classification(Record.Classification));

	FRueInspectorSection& Identity = Model.Sections.AddDefaulted_GetRef();
	Identity.Title = TEXT("Identity");
	Identity.Rows.Add({ TEXT("Stable ID"), Record.Id.ToString() });
	Identity.Rows.Add({ TEXT("Type"), Rue::Format::ObjectType(Record.ObjectType) });
	if (Record.Morphology.IsSet())
	{
		Identity.Rows.Add({ TEXT("Form"), Rue::ToSerializedName(Record.Morphology->Value.Model) });
	}
	Identity.Rows.Add({ TEXT("Classification"), Rue::Format::Classification(Record.Classification) });
	if (Dataset)
	{
		Identity.Rows.Add({ TEXT("Dataset"), Dataset->DatasetId.ToString() });
	}

	if (Record.Astrometry.IsSet())
	{
		const FRueAstrometry& Astrometry = Record.Astrometry->Value;
		const FString Tag = Rue::Format::Classification(Record.Astrometry->Classification);
		FRueInspectorSection& Position = Model.Sections.AddDefaulted_GetRef();
		Position.Title = TEXT("Position");
		// M10: a star with a proper motion is drawn at the simulation date; the coordinates shown are the catalogue's, at its epoch.
		const FString Epoch = Astrometry.HasProperMotion()
			? FString::Printf(TEXT(", J%.2f"), 2000.0 + *Astrometry.PositionEpochSecondsSinceJ2000 / (365.25 * 86400.0)) : FString();
		Position.Rows.Add({ FString::Printf(TEXT("Right ascension (ICRS%s)"), *Epoch), RightAscensionText(Astrometry.RightAscensionRad), Tag });
		Position.Rows.Add({ FString::Printf(TEXT("Declination (ICRS%s)"), *Epoch), DeclinationText(Astrometry.DeclinationRad), Tag });
		if (Astrometry.HasProperMotion())
		{
			constexpr double MasPerYearPerRadPerS = (180.0 * 3.6e6 / UE_DOUBLE_PI) * (365.25 * 86400.0);
			Position.Rows.Add({ TEXT("Proper motion (RA cos Dec, Dec)"), FString::Printf(TEXT("%+.1f, %+.1f mas/yr"),
				*Astrometry.ProperMotionRaCosDecRadPerS * MasPerYearPerRadPerS, *Astrometry.ProperMotionDecRadPerS * MasPerYearPerRadPerS), Tag });
			Model.Notices.Add(TEXT("Drawn at the simulation date: the catalogue position moved by its proper motion (linear; no radial velocity)."));
		}
		double L = 0.0, B = 0.0;
		Rue::Galactic::GalacticLongitudeLatitude(Rue::Galactic::IcrsToGalactic().Apply(Rue::Galactic::IcrsDirection(Astrometry.RightAscensionRad, Astrometry.DeclinationRad)), L, B);
		Position.Rows.Add({ TEXT("Galactic l, b"), FString::Printf(TEXT("%.3f°, %+.3f°"), FMath::RadiansToDegrees(L), FMath::RadiansToDegrees(B)), TEXT("derived") });
		FString Distance = Rue::Format::Distance(Astrometry.DistanceM);
		if (Astrometry.DistanceUncertaintyM.IsSet())
		{
			Distance += FString::Printf(TEXT(" ± %.1f%%"), 100.0 * *Astrometry.DistanceUncertaintyM / Astrometry.DistanceM);
		}
		Position.Rows.Add({ TEXT("Distance from the Sun"), Distance, Tag });
		Position.Rows.Add({ TEXT("Distance from the camera"), Rue::Format::Distance(CameraDistanceM), TEXT("approximate") });
		Position.Rows.Add({ TEXT("Galactocentric x, y, z"), FString::Printf(TEXT("%.1f, %.1f, %.1f kpc"), GalactocentricPc.X / 1000.0, GalactocentricPc.Y / 1000.0, GalactocentricPc.Z / 1000.0), TEXT("derived") });
		if (!Astrometry.DistanceUncertaintyM.IsSet())
		{
			Model.Notices.Add(TEXT("The distance source states no uncertainty."));
		}
	}

	FRueInspectorSection& Size = Model.Sections.AddDefaulted_GetRef();
	Size.Title = TEXT("Size and brightness");
	if (Record.Morphology.IsSet())
	{
		const FRueMorphology& Morphology = Record.Morphology->Value;
		const FString Tag = Rue::Format::Classification(Record.Morphology->Classification);
		if (Morphology.AngularMajorAxisRad.IsSet())
		{
			const double Major = FMath::RadiansToDegrees(*Morphology.AngularMajorAxisRad) * 60.0;
			const double Minor = Morphology.AngularMinorAxisRad.IsSet() ? FMath::RadiansToDegrees(*Morphology.AngularMinorAxisRad) * 60.0 : Major;
			Size.Rows.Add({ TEXT("Apparent size"), FString::Printf(TEXT("%.1f' × %.1f'"), Major, Minor), TEXT("observed") });
		}
		if (Morphology.PositionAngleRad.IsSet())
		{
			Size.Rows.Add({ TEXT("Position angle"), Rue::Format::AngleDegrees(*Morphology.PositionAngleRad), TEXT("observed") });
		}
		Size.Rows.Add({ TEXT("Visual radius"), Rue::Format::Distance(Morphology.VisualRadiusM), Tag });
	}
	if (Record.Photometry.IsSet())
	{
		Size.Rows.Add({ TEXT("Apparent magnitude (V)"), FString::Printf(TEXT("%.2f"), Record.Photometry->Value.ApparentMagnitudeV),
			Rue::Format::Classification(Record.Photometry->Classification) });
		bool bSourced = false;
		const double Luminosity = Rue::DeepSky::TotalLuminositySolar(Record, bSourced);
		Size.Rows.Add({ TEXT("Luminosity (V, no extinction correction)"), Rue::Format::Scientific(Luminosity, TEXT("Lsun"), 3), TEXT("derived") });
	}

	FRueInspectorSection& Provenance = Model.Sections.AddDefaulted_GetRef();
	Provenance.Title = TEXT("Sources");
	if (Record.Astrometry.IsSet())
	{
		Provenance.Rows.Add({ TEXT("Position, distance"), SourceLine(Record.Astrometry->Source) });
		if (Record.Astrometry->Source.IsSet())
		{
			Provenance.Rows.Add({ TEXT("References"), Record.Astrometry->Source->SourceIdentifier });
		}
	}
	if (Record.Photometry.IsSet())
	{
		Provenance.Rows.Add({ TEXT("Magnitude"), SourceLine(Record.Photometry->Source) });
	}
	if (Record.Morphology.IsSet())
	{
		Provenance.Rows.Add({ TEXT("Size"), SourceLine(Record.Morphology->Source) });
	}
	if (Record.Astrometry.IsSet() && Record.Astrometry->Source.IsSet() && !Record.Astrometry->Source->License.IsEmpty())
	{
		Provenance.Rows.Add({ TEXT("Terms"), Record.Astrometry->Source->License });
	}

	if (Record.Id.ToString() == TEXT("milky-way"))
	{
		Model.Notices.Add(TEXT("Its stars and integrated light are a procedural model built from published structure (scale lengths, heights, bulge share, R0); stars brighter than V 6.5 from the Sun are the real Hipparcos stars."));
	}
	else if (Record.ObjectType == ERueObjectType::Star)
	{
		Model.Notices.Add(TEXT("A real star (Hipparcos): position at J1991.25 without proper motion, distance from parallax. Its size, planets and surface are not modelled; it is drawn as a point of its catalogue brightness."));
	}
	else
	{
		Model.Notices.Add(TEXT("Position, distance and size are catalog data; the imagery is an illustrative particle model inside that envelope, not mapped structure."));
	}
	if (Record.Morphology.IsSet() && Record.Morphology->Classification == ERueClassification::Fictional)
	{
		Model.Notices.Add(TEXT("No catalog size: the drawn extent is illustrative."));
	}
	return Model;
}

FRueInspectorModel Rue::Inspector::BuildGalaxyStar(const FRueGalaxyStar& Star, const FRueGalaxyProfile& Galaxy, double CameraDistanceM,
	double DistanceFromSunPc, bool bActive)
{
	FRueInspectorModel Model;
	Model.Title = Star.Name;
	const FString Stage = Rue::Procedural::StellarStageName(Star.Star.Stage);
	Model.Subtitle = Star.Star.IsEvolved()
		? FString::Printf(TEXT("Star · %s · class %s · procedural"), *Stage, *Star.Star.SpectralClass)
		: FString::Printf(TEXT("Star · class %s · procedural"), *Star.Star.SpectralClass);

	FRueInspectorSection& Identity = Model.Sections.AddDefaulted_GetRef();
	Identity.Title = TEXT("Identity");
	Identity.Rows.Add({ TEXT("Stable ID"), Star.Id.ToString() });
	Identity.Rows.Add({ TEXT("Spectral class"), Star.Star.SpectralClass + TEXT(" (") + Stage + TEXT(")"), TEXT("procedural") });
	Identity.Rows.Add({ TEXT("Galaxy model"), FString::Printf(TEXT("%s (%s %s)"), *Galaxy.Key(), Rue::Galaxy::GeneratorName, Rue::Galaxy::GeneratorVersion) });
	Identity.Rows.Add({ TEXT("System seed"), FString::Printf(TEXT("%llu"), Star.SystemSeed) });

	FRueInspectorSection& Physical = Model.Sections.AddDefaulted_GetRef();
	Physical.Title = TEXT("Physical");
	Physical.Rows.Add({ TEXT("Mass"), FString::Printf(TEXT("%.3f Msun"), Star.Star.MassSolar), TEXT("procedural") });
	Physical.Rows.Add({ TEXT("Luminosity"), Rue::Format::Scientific(Star.Star.LuminositySolar, TEXT("Lsun"), 3), TEXT("procedural") });
	Physical.Rows.Add({ TEXT("Radius"), FString::Printf(TEXT("%.3f Rsun"), Star.Star.RadiusSolar), TEXT("procedural") });
	Physical.Rows.Add({ TEXT("Effective temperature"), FString::Printf(TEXT("%.0f K"), Star.Star.TemperatureK), TEXT("procedural") });
	if (Star.Star.IsEvolved())
	{
		Physical.Rows.Add({ TEXT("Initial mass"), FString::Printf(TEXT("%.3f Msun (main-sequence progenitor)"), Star.Star.InitialMassSolar), TEXT("procedural") });
	}
	if (Star.Star.Stage == Rue::Procedural::ERueStellarStage::WhiteDwarf)
	{
		Physical.Rows.Add({ TEXT("Cooling age"), FString::Printf(TEXT("%.3g Gyr"), Star.Star.CoolingAgeYears / 1.0e9), TEXT("procedural") });
	}
	if (Star.Star.IsEvolved() && Star.Star.ClearedWithinAu > 0.0)
	{
		Physical.Rows.Add({ TEXT("Planets engulfed within"), FString::Printf(TEXT("%.3g au of the progenitor"), Star.Star.ClearedWithinAu), TEXT("approximate") });
	}

	FRueInspectorSection& Position = Model.Sections.AddDefaulted_GetRef();
	Position.Title = TEXT("Position");
	Position.Rows.Add({ TEXT("Distance from the Sun"), Rue::Format::Distance(DistanceFromSunPc * Rue::Units::MetersPerParsec), TEXT("procedural") });
	Position.Rows.Add({ TEXT("Distance from the camera"), Rue::Format::Distance(CameraDistanceM), TEXT("approximate") });
	Position.Rows.Add({ TEXT("Galactocentric x, y, z"), FString::Printf(TEXT("%.2f, %.2f, %.2f pc"), Star.PositionPc.X, Star.PositionPc.Y, Star.PositionPc.Z), TEXT("procedural") });

	Model.Notices.Add(TEXT("A procedural star of the procedural Milky Way (seeded from a published structure model): not an observed star."));
	Model.Notices.Add(bActive ? TEXT("Its system is loaded.") : TEXT("Visit generates its planets from its seed (the same system every time)."));
	return Model;
}

FRueInspectorModel Rue::Inspector::Build(const FRueEphemeris& Ephemeris, const TArray<FRueBodyState>& States, int32 Index,
	const FRueCatalogDataset* Dataset, double Time, const FRueSurfaceMap* SurfaceMap, const FRueReliefMap* ReliefMap)
{
	FRueInspectorModel Model;
	if (Index < 0 || Index >= Ephemeris.Num() || !States.IsValidIndex(Index))
	{
		Model.Title = TEXT("No selection");
		return Model;
	}
	const FRueCelestialBodyRecord& Record = Ephemeris.GetRecord(Index);
	const FRueBodyState& State = States[Index];
	const int32 ParentIndex = Ephemeris.GetParentIndex(Index);
	const FRueCelestialBodyRecord* Parent = ParentIndex != INDEX_NONE ? &Ephemeris.GetRecord(ParentIndex) : nullptr;

	Model.Title = Record.Name;
	Model.Subtitle = FString::Printf(TEXT("%s · %s"), *Rue::Format::ObjectType(Record.ObjectType), *Rue::Format::Classification(Record.Classification));

	FRueInspectorSection& Identity = Model.Sections.AddDefaulted_GetRef();
	Identity.Title = TEXT("Identity");
	Identity.Rows.Add({ TEXT("Stable ID"), Record.Id.ToString() });
	Identity.Rows.Add({ TEXT("Type"), Rue::Format::ObjectType(Record.ObjectType) });
	Identity.Rows.Add({ TEXT("Parent"), Parent ? FString::Printf(TEXT("%s (%s)"), *Parent->Name, *Parent->Id.ToString()) : FString(TEXT("none (root)")) });
	Identity.Rows.Add({ TEXT("Classification"), Rue::Format::Classification(Record.Classification) });
	if (Dataset)
	{
		Identity.Rows.Add({ TEXT("Dataset"), Dataset->DatasetId.ToString() });
	}
	if (!Record.Tags.IsEmpty())
	{
		Identity.Rows.Add({ TEXT("Tags"), FString::Join(Record.Tags, TEXT(", ")) });
	}

	FRueInspectorSection& Physical = Model.Sections.AddDefaulted_GetRef();
	Physical.Title = TEXT("Physical");
	if (Record.MeanRadiusM.IsSet())
	{
		Physical.Rows.Add({ TEXT("Mean radius"), Rue::Format::Distance(*Record.MeanRadiusM), TEXT("derived") });
	}
	if (Record.Radii.IsSet())
	{
		Physical.Rows.Add({ TEXT("Equatorial / polar radius"), FString::Printf(TEXT("%s / %s"),
			*Rue::Format::Distance(Record.Radii->EquatorialAM), *Rue::Format::Distance(Record.Radii->PolarM)) });
	}
	if (Record.GravitationalParameterM3S2.IsSet())
	{
		Physical.Rows.Add({ TEXT("GM"), Rue::Format::Scientific(*Record.GravitationalParameterM3S2, TEXT("m³/s²"), 8) });
	}
	Physical.Rows.Add({ TEXT("Mass"), Record.MassKg.IsSet() ? Rue::Format::Scientific(*Record.MassKg, TEXT("kg")) : FString(TEXT("unknown")),
		Record.GravitationalParameterM3S2.IsSet() ? TEXT("derived (GM/G)") : TEXT("") });
	if (Record.GravitationalParameterM3S2.IsSet() && Record.MeanRadiusM.IsSet())
	{
		const double Gravity = *Record.GravitationalParameterM3S2 / FMath::Square(*Record.MeanRadiusM);
		Physical.Rows.Add({ TEXT("Surface gravity (mean)"), FString::Printf(TEXT("%.3f m/s²"), Gravity), TEXT("derived") });
	}
	if (Record.Temperature.IsSet())
	{
		// M8: the design boards' "Avg Temp", from the sourced block only (never a presentation value).
		const FRueTemperature& Temperature = Record.Temperature->Value;
		Physical.Rows.Add({ Temperature.Kind == TEXT("effective") ? FString(TEXT("Effective temperature")) : FString(TEXT("Mean temperature")),
			FString::Printf(TEXT("%.0f °C (%.0f K, %s)"), Temperature.MeanK - 273.15, Temperature.MeanK, *Temperature.Kind),
			Rue::Format::Classification(Record.Temperature->Classification) });
	}
	if (Record.Rotation.IsSet())
	{
		const FRueRotationElements& Rotation = Record.Rotation->Value;
		const double Period = Rue::Rotation::SiderealPeriodS(Rotation);
		Physical.Rows.Add({ TEXT("Sidereal rotation"), Period > 0.0
			? Rue::Format::Duration(Period) + (Rotation.RotationRateRadPerS < 0.0 ? TEXT(" (retrograde)") : TEXT(""))
			: FString(TEXT("none")), Rue::Format::Classification(Record.Rotation->Classification) });
		if (Record.Orbit.IsSet())
		{
			const FRueOrbitalElements& Orbit = Record.Orbit->Value;
			const double Obliquity = Rue::Rotation::ObliquityRad(Rotation, Rue::Orbit::OrbitNormal(Orbit.InclinationRad, Orbit.LongitudeOfAscendingNodeRad), Time);
			Physical.Rows.Add({ TEXT("Axial tilt (to orbit)"), Rue::Format::AngleDegrees(Obliquity), TEXT("derived") });
		}
	}
	if (Record.Rings.IsSet())
	{
		Physical.Rows.Add({ TEXT("Main rings"), FString::Printf(TEXT("%s – %s"), *Rue::Format::Distance(Record.Rings->Value.InnerRadiusM),
			*Rue::Format::Distance(Record.Rings->Value.OuterRadiusM)), Rue::Format::Classification(Record.Rings->Classification) });
	}

	if (Record.Orbit.IsSet() || Parent)
	{
		FRueInspectorSection& OrbitSection = Model.Sections.AddDefaulted_GetRef();
		OrbitSection.Title = Parent ? FString::Printf(TEXT("Orbit around %s"), *Parent->Name) : FString(TEXT("Orbit"));
		if (Record.Orbit.IsSet())
		{
			const FRueOrbitalElements& Orbit = Record.Orbit->Value;
			const FString Tag = Rue::Format::Classification(Record.Orbit->Classification);
			OrbitSection.Rows.Add({ TEXT("Semi-major axis"), FString::Printf(TEXT("%s (%s km)"),
				*Rue::Format::Distance(Orbit.SemiMajorAxisM), *Rue::Format::Grouped(Orbit.SemiMajorAxisM / 1000.0)), Tag });
			OrbitSection.Rows.Add({ TEXT("Eccentricity"), FString::Printf(TEXT("%.6f"), Orbit.Eccentricity), Tag });
			OrbitSection.Rows.Add({ TEXT("Inclination (ecliptic)"), Rue::Format::AngleDegrees(Orbit.InclinationRad), Tag });
			const double MeanMotion = Rue::Orbit::ResolveMeanMotionRadPerS(Orbit, Ephemeris.GetParentGravitationalParameter(Index));
			if (MeanMotion > 0.0)
			{
				OrbitSection.Rows.Add({ TEXT("Anomalistic period"), Rue::Format::Duration(Rue::Orbit::PeriodS(MeanMotion)), TEXT("derived") });
			}
		}
		if (State.bOrbitEvaluated)
		{
			// M8: which model placed the body now (Kepler elements, N-body integration or a Horizons table).
			const TCHAR* PositionModel = State.StateSource == ERueStateSource::NBody ? TEXT("N-body integration (gravity mode)")
				: State.StateSource == ERueStateSource::Table ? TEXT("JPL Horizons table (interpolated)") : TEXT("Kepler elements (two-body)");
			const TCHAR* ModelTag = State.StateSource == ERueStateSource::Table ? TEXT("observed") : TEXT("approximate");
			OrbitSection.Rows.Add({ TEXT("Position model"), PositionModel, ModelTag });
			OrbitSection.Rows.Add({ TEXT("Distance to parent (now)"), Rue::Format::Distance(State.PositionRelativeToParentM.Size()), ModelTag });
			OrbitSection.Rows.Add({ TEXT("Orbital speed (now)"), Rue::Format::Speed(State.VelocityRelativeToParentMPerS.Size()), ModelTag });
		}
		if (Ephemeris.GetDepth(Index) >= 1)
		{
			OrbitSection.Rows.Add({ TEXT("Distance from system root"), Rue::Format::Distance(State.PositionM.Size()), TEXT("approximate") });
		}
	}

	if (Record.Classification == ERueClassification::Fictional)
	{
		Model.Notices.Add(TEXT("A fictional object (design boards): its design and orbit are invented; it is not a real spacecraft."));
	}

	FRueInspectorSection& Provenance = Model.Sections.AddDefaulted_GetRef();
	Provenance.Title = TEXT("Sources");
	Provenance.Rows.Add({ TEXT("Physical"), SourceLine(Record.Source) });
	if (Record.Orbit.IsSet())
	{
		Provenance.Rows.Add({ TEXT("Orbit"), SourceLine(Record.Orbit->Source) });
	}
	if (Record.Rotation.IsSet())
	{
		Provenance.Rows.Add({ TEXT("Rotation"), SourceLine(Record.Rotation->Source) });
	}
	if (Record.Rings.IsSet())
	{
		Provenance.Rows.Add({ TEXT("Rings"), SourceLine(Record.Rings->Source) });
	}
	if (Record.Temperature.IsSet())
	{
		Provenance.Rows.Add({ TEXT("Temperature"), SourceLine(Record.Temperature->Source) });
	}
	if (Record.Source.IsSet() && !Record.Source->License.IsEmpty())
	{
		Provenance.Rows.Add({ TEXT("Terms"), Record.Source->License });
	}

	if (State.bHasOrbit && !State.bOrbitEvaluated)
	{
		Model.Notices.Add(TEXT("Orbit could not be evaluated at this time (elements invalid); shown at its parent."));
	}
	if (State.bOutsideOrbitValidity)
	{
		Model.Notices.Add(TEXT("Simulation time is outside the orbit model's stated validity range; position accuracy degrades."));
	}
	if (Record.Classification == ERueClassification::Procedural || Record.Classification == ERueClassification::Fictional)
	{
		Model.Notices.Add(FString::Printf(TEXT("This object is %s, not an observed astronomical object."), *Rue::Format::Classification(Record.Classification)));
	}
	if (SurfaceMap)
	{
		Model.Notices.Add(FString::Printf(TEXT("Surface: %s imagery from %s (%s)."), *SurfaceMap->Colour, *SurfaceMap->SourceName,
			SurfaceMap->Classification == ERueClassification::Observed ? TEXT("observed") : TEXT("placement approximate")));
	}
	else if (Record.Presentation.IsSet())
	{
		Model.Notices.Add(TEXT("Surface colours and patterns are illustrative, not mapped imagery."));
	}
	if (ReliefMap)
	{
		// M13: say what the relief is and what it is measured from.
		Model.Notices.Add(FString::Printf(TEXT("Relief: %s, %.1f to %.1f km above the datum (%s); slopes shade the surface and landings follow the terrain."),
			*ReliefMap->Model, ReliefMap->MinHeightM / 1000.0, ReliefMap->MaxHeightM / 1000.0, *ReliefMap->Datum));
	}
	return Model;
}
