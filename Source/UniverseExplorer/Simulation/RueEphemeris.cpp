#include "Simulation/RueEphemeris.h"

#include "Astronomy/RueRotation.h"
#include "Astronomy/RueUnits.h"

namespace
{
	double GravitationalParameterOf(const FRueCelestialBodyRecord& Record)
	{
		if (Record.GravitationalParameterM3S2.IsSet())
		{
			return *Record.GravitationalParameterM3S2;
		}
		if (Record.MassKg.IsSet())
		{
			return *Record.MassKg * Rue::Units::GravitationalConstant; // derived; GM is usually known far better than G
		}
		return 0.0;
	}
}

void FRueEphemeris::Build(const FRueCatalog& Catalog, TArray<FString>* OutWarnings)
{
	Entries.Reset();
	IndexById.Reset();
	PrimaryStarIndex = INDEX_NONE;

	TArray<const FRueCelestialBodyRecord*> Pending = Catalog.GetAllObjects();

	// Parents first: repeatedly add every record whose parent is already placed (or that is a root).
	bool bProgress = true;
	while (!Pending.IsEmpty() && bProgress)
	{
		bProgress = false;
		for (int32 PendingIndex = 0; PendingIndex < Pending.Num();)
		{
			const FRueCelestialBodyRecord* Record = Pending[PendingIndex];
			const int32* ParentIndex = Record->ParentId.IsSet() ? IndexById.Find(*Record->ParentId) : nullptr;
			if (!Record->ParentId.IsSet() || ParentIndex)
			{
				FEntry& Entry = Entries.AddDefaulted_GetRef();
				Entry.Record = Record;
				Entry.ParentIndex = ParentIndex ? *ParentIndex : INDEX_NONE;
				Entry.Depth = ParentIndex ? Entries[*ParentIndex].Depth + 1 : 0;
				Entry.ParentGravitationalParameterM3S2 = ParentIndex ? GravitationalParameterOf(*Entries[*ParentIndex].Record) : 0.0;
				IndexById.Add(Record->Id, Entries.Num() - 1);
				Pending.RemoveAt(PendingIndex);
				bProgress = true;
			}
			else
			{
				++PendingIndex;
			}
		}
	}

	// Parents missing from the catalog (the parser prevents this within one dataset): treat as roots.
	for (const FRueCelestialBodyRecord* Record : Pending)
	{
		if (OutWarnings)
		{
			OutWarnings->Add(FString::Printf(TEXT("'%s': parent '%s' is not loaded; treated as a root"),
				*Record->Id.ToString(), *Record->ParentId->ToString()));
		}
		FEntry& Entry = Entries.AddDefaulted_GetRef();
		Entry.Record = Record;
		IndexById.Add(Record->Id, Entries.Num() - 1);
	}

	for (int32 Index = 0; Index < Entries.Num(); ++Index)
	{
		if (Entries[Index].ParentIndex == INDEX_NONE && Entries[Index].Record->ObjectType == ERueObjectType::Star)
		{
			PrimaryStarIndex = Index;
			break;
		}
	}
}

void FRueEphemeris::Evaluate(double TimeSecondsSinceJ2000, TArray<FRueBodyState>& OutStates, TConstArrayView<FRueStateOverride> Overrides) const
{
	OutStates.SetNum(Entries.Num());
	TArray<int32, TInlineAllocator<32>> OverrideOf;
	if (!Overrides.IsEmpty())
	{
		OverrideOf.Init(INDEX_NONE, Entries.Num());
		for (int32 OverrideIndex = 0; OverrideIndex < Overrides.Num(); ++OverrideIndex)
		{
			if (OverrideOf.IsValidIndex(Overrides[OverrideIndex].Index) && Entries[Overrides[OverrideIndex].Index].ParentIndex != INDEX_NONE)
			{
				OverrideOf[Overrides[OverrideIndex].Index] = OverrideIndex;
			}
		}
	}
	for (int32 Index = 0; Index < Entries.Num(); ++Index)
	{
		const FEntry& Entry = Entries[Index];
		const FRueCelestialBodyRecord& Record = *Entry.Record;
		FRueBodyState& State = OutStates[Index];
		State = FRueBodyState();
		State.ParentIndex = Entry.ParentIndex;

		const int32 OverrideIndex = OverrideOf.IsEmpty() ? INDEX_NONE : OverrideOf[Index];
		if (OverrideIndex != INDEX_NONE)
		{
			const FRueStateOverride& Override = Overrides[OverrideIndex];
			State.bHasOrbit = true;
			State.bOrbitEvaluated = true;
			State.StateSource = Override.Source;
			State.PositionRelativeToParentM = Override.PositionRelativeToParentM;
			State.VelocityRelativeToParentMPerS = Override.VelocityRelativeToParentMPerS;
		}
		else if (Record.Orbit.IsSet() && Entry.ParentIndex != INDEX_NONE)
		{
			State.bHasOrbit = true;
			State.StateSource = ERueStateSource::Kepler;
			const FRueOrbitalElements& Elements = Record.Orbit->Value;
			FRueStateVector Relative;
			if (Rue::Orbit::Propagate(Elements, Entry.ParentGravitationalParameterM3S2, TimeSecondsSinceJ2000, Relative) == ERueOrbitStatus::Ok)
			{
				State.bOrbitEvaluated = true;
				State.PositionRelativeToParentM = Relative.PositionM;
				State.VelocityRelativeToParentMPerS = Relative.VelocityMPerS;
			}
			State.bOutsideOrbitValidity = !Rue::Orbit::IsWithinValidity(Elements, TimeSecondsSinceJ2000);
		}

		// Parents precede children, so the parent's absolute state is already final.
		if (Entry.ParentIndex != INDEX_NONE)
		{
			const FRueBodyState& Parent = OutStates[Entry.ParentIndex];
			State.PositionM = Parent.PositionM + State.PositionRelativeToParentM;
			State.VelocityMPerS = Parent.VelocityMPerS + State.VelocityRelativeToParentMPerS;
		}
		else
		{
			State.PositionM = State.PositionRelativeToParentM;
			State.VelocityMPerS = State.VelocityRelativeToParentMPerS;
		}

		if (Record.Rotation.IsSet())
		{
			State.bHasRotation = true;
			State.BodyToEcliptic = Rue::Rotation::BodyFixedToEclipticJ2000(Record.Rotation->Value, TimeSecondsSinceJ2000);
		}
	}
}

int32 FRueEphemeris::FindIndex(const FRueObjectId& Id) const
{
	const int32* Index = IndexById.Find(Id);
	return Index ? *Index : INDEX_NONE;
}
