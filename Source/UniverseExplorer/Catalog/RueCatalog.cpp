#include "Catalog/RueCatalog.h"

bool FRueCatalog::AddDataset(FRueCatalogDataset&& Dataset, TArray<FRueCatalogDiagnostic>& OutDiagnostics)
{
	auto AddError = [&OutDiagnostics, &Dataset](const FString& Path, const FString& Message)
	{
		FRueCatalogDiagnostic& Diagnostic = OutDiagnostics.AddDefaulted_GetRef();
		Diagnostic.Severity = ERueDiagnosticSeverity::Error;
		Diagnostic.SourceLabel = Dataset.SourceLabel;
		Diagnostic.JsonPath = Path;
		Diagnostic.Message = Message;
	};

	bool bConflict = false;
	if (!Dataset.DatasetId.IsValid())
	{
		AddError(TEXT("$.datasetId"), TEXT("dataset has no valid ID"));
		bConflict = true;
	}
	else if (const FRueCatalogDataset* Existing = FindDataset(Dataset.DatasetId))
	{
		AddError(TEXT("$.datasetId"), FString::Printf(TEXT("dataset '%s' is already loaded from %s"),
			*Dataset.DatasetId.ToString(), *Existing->SourceLabel));
		bConflict = true;
	}

	TSet<FRueObjectId> IncomingIds;
	for (int32 Index = 0; Index < Dataset.Objects.Num(); ++Index)
	{
		const FRueObjectId& Id = Dataset.Objects[Index].Id;
		const FString Path = FString::Printf(TEXT("$.objects[%d].id"), Index);
		bool bDuplicateInDataset = false;
		IncomingIds.Add(Id, &bDuplicateInDataset);
		if (!Id.IsValid() || bDuplicateInDataset)
		{
			AddError(Path, TEXT("dataset was not validated: invalid or duplicate ID"));
			bConflict = true;
		}
		else if (const FObjectLocation* Location = ObjectIndex.Find(Id))
		{
			AddError(Path, FString::Printf(TEXT("ID '%s' already exists in dataset '%s'"),
				*Id.ToString(), *Datasets[Location->DatasetIndex].DatasetId.ToString()));
			bConflict = true;
		}
	}

	// External parents (schema v2, M8) must already be loaded from another dataset.
	for (int32 Index = 0; Index < Dataset.ExternalParents.Num(); ++Index)
	{
		const FRueObjectId& ParentId = Dataset.ExternalParents[Index];
		if (IncomingIds.Contains(ParentId) || !ObjectIndex.Contains(ParentId))
		{
			AddError(FString::Printf(TEXT("$.externalParents[%d]"), Index), FString::Printf(
				TEXT("external parent '%s' is not loaded from another dataset (load that catalog first)"), *ParentId.ToString()));
			bConflict = true;
		}
	}

	if (bConflict)
	{
		return false;
	}

	const int32 DatasetIndex = Datasets.Add(new FRueCatalogDataset(MoveTemp(Dataset)));
	const FRueCatalogDataset& Added = Datasets[DatasetIndex];
	for (int32 Index = 0; Index < Added.Objects.Num(); ++Index)
	{
		ObjectIndex.Add(Added.Objects[Index].Id, FObjectLocation{ DatasetIndex, Index });
	}
	++Revision;
	return true;
}

void FRueCatalog::Reset()
{
	ObjectIndex.Reset();
	Datasets.Empty();
	++Revision;
}

TArray<const FRueCelestialBodyRecord*> FRueCatalog::GetAllObjects() const
{
	TArray<const FRueCelestialBodyRecord*> All;
	All.Reserve(ObjectIndex.Num());
	for (const FRueCatalogDataset& Dataset : Datasets)
	{
		for (const FRueCelestialBodyRecord& Record : Dataset.Objects)
		{
			All.Add(&Record);
		}
	}
	return All;
}

const FRueCelestialBodyRecord* FRueCatalog::FindById(const FRueObjectId& Id) const
{
	const FObjectLocation* Location = ObjectIndex.Find(Id);
	return Location ? &Datasets[Location->DatasetIndex].Objects[Location->ObjectIndex] : nullptr;
}

TArray<const FRueCelestialBodyRecord*> FRueCatalog::FindByName(const FString& Name) const
{
	TArray<const FRueCelestialBodyRecord*> Matches;
	for (const FRueCatalogDataset& Dataset : Datasets)
	{
		for (const FRueCelestialBodyRecord& Record : Dataset.Objects)
		{
			if (Record.Name.Equals(Name, ESearchCase::IgnoreCase))
			{
				Matches.Add(&Record);
			}
		}
	}
	return Matches;
}

TArray<const FRueCelestialBodyRecord*> FRueCatalog::GetChildren(const FRueObjectId& ParentId) const
{
	TArray<const FRueCelestialBodyRecord*> Children;
	for (const FRueCatalogDataset& Dataset : Datasets)
	{
		for (const FRueCelestialBodyRecord& Record : Dataset.Objects)
		{
			if (Record.ParentId.IsSet() && *Record.ParentId == ParentId)
			{
				Children.Add(&Record);
			}
		}
	}
	return Children;
}

const FRueCatalogDataset* FRueCatalog::FindDataset(const FRueObjectId& DatasetId) const
{
	for (const FRueCatalogDataset& Dataset : Datasets)
	{
		if (Dataset.DatasetId == DatasetId)
		{
			return &Dataset;
		}
	}
	return nullptr;
}

const FRueCatalogDataset* FRueCatalog::FindDatasetContaining(const FRueObjectId& ObjectId) const
{
	const FObjectLocation* Location = ObjectIndex.Find(ObjectId);
	return Location ? &Datasets[Location->DatasetIndex] : nullptr;
}
