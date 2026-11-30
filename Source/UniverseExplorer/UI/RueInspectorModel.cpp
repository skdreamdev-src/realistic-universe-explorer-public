#include "UI/RueInspectorModel.h"

#include "Astronomy/RueRotation.h"
#include "Astronomy/RueUnits.h"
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
}

FRueInspectorModel Rue::Inspector::Build(const FRueEphemeris& Ephemeris, const TArray<FRueBodyState>& States, int32 Index,
	const FRueCatalogDataset* Dataset, double Time)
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
			OrbitSection.Rows.Add({ TEXT("Distance to parent (now)"), Rue::Format::Distance(State.PositionRelativeToParentM.Size()), TEXT("approximate") });
			OrbitSection.Rows.Add({ TEXT("Orbital speed (now)"), Rue::Format::Speed(State.VelocityRelativeToParentMPerS.Size()), TEXT("approximate") });
		}
		if (Ephemeris.GetDepth(Index) >= 1)
		{
			OrbitSection.Rows.Add({ TEXT("Distance from system root"), Rue::Format::Distance(State.PositionM.Size()), TEXT("approximate") });
		}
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
	if (Record.Presentation.IsSet())
	{
		Model.Notices.Add(TEXT("Surface colours and patterns are illustrative, not mapped imagery."));
	}
	return Model;
}
