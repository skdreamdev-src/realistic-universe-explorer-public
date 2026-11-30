#include "Core/RueUniverseSubsystem.h"

#include "Core/RueSettings.h"
#include "Misc/Paths.h"
#include "Procedural/RueStarSystemGenerator.h"
#include "UniverseExplorer.h"

void URueUniverseSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	LoadStartupCatalogs();
	for (const FRueCelestialBodyRecord* Record : Catalog.GetAllObjects())
	{
		if (const FRueCatalogDataset* Dataset = Catalog.FindDatasetContaining(Record->Id))
		{
			StartupDatasetIds.AddUnique(Dataset->DatasetId);
		}
	}
}

void URueUniverseSubsystem::LoadStartupCatalogs()
{
	const URueSettings* Settings = GetDefault<URueSettings>();
	for (const FString& RelativePath : Settings->StartupCatalogFiles)
	{
		LoadCatalogFile(ResolveContentPath(RelativePath));
	}
	UE_LOG(LogRue, Log, TEXT("Universe catalog ready: %d datasets, %d objects, %d errors, %d warnings"),
		Catalog.NumDatasets(), Catalog.NumObjects(), GetNumErrors(), GetNumWarnings());
}

const FRueGenerationProfile* URueUniverseSubsystem::GetGenerationProfile()
{
	if (!bProfileLoadAttempted)
	{
		bProfileLoadAttempted = true;
		FRueGenerationProfile Loaded;
		TArray<FString> Errors;
		if (Rue::Procedural::LoadProfileFile(ResolveContentPath(Rue::Procedural::DefaultProfilePath), Loaded, Errors))
		{
			Profile = MoveTemp(Loaded);
		}
		else
		{
			for (const FString& Error : Errors)
			{
				UE_LOG(LogRue, Error, TEXT("Generation profile: %s"), *Error);
			}
		}
	}
	return Profile.GetPtrOrNull();
}

bool URueUniverseSubsystem::ActivateProceduralSystem(uint64 Seed, FString* OutError)
{
	const FRueGenerationProfile* GenerationProfile = GetGenerationProfile();
	if (!GenerationProfile)
	{
		if (OutError)
		{
			*OutError = TEXT("The generation profile could not be loaded (see the log).");
		}
		return false;
	}
	const Rue::Procedural::FRueGeneratedSystem System = Rue::Procedural::GenerateSystem(*GenerationProfile, Seed);
	FRueCatalogParseResult Result = Rue::Catalog::ParseDatasetJson(System.Json, FString::Printf(TEXT("generated %s"), *System.DatasetId.ToString()));
	if (!Result.Dataset.IsSet())
	{
		// A generator defect: report it and keep the current system.
		for (const FRueCatalogDiagnostic& Diagnostic : Result.Diagnostics)
		{
			UE_LOG(LogRue, Error, TEXT("%s"), *Diagnostic.ToString());
		}
		if (OutError)
		{
			*OutError = FString::Printf(TEXT("Generated system %s failed validation (see the log)."), *System.Name);
		}
		return false;
	}
	Catalog.Reset();
	Diagnostics = Result.Diagnostics;
	TArray<FRueCatalogDiagnostic> AddDiagnostics;
	if (!Catalog.AddDataset(MoveTemp(Result.Dataset.GetValue()), AddDiagnostics))
	{
		Diagnostics.Append(AddDiagnostics);
		LoadStartupCatalogs(); // never leave an empty universe
		ActiveSeed.Reset();
		if (OutError)
		{
			*OutError = TEXT("The generated system could not be added to the catalog.");
		}
		return false;
	}
	ActiveSeed = Seed;
	UE_LOG(LogRue, Display, TEXT("Activated procedural system %s (seed %llu): %d objects"), *System.Name, Seed, Catalog.NumObjects());
	return true;
}

bool URueUniverseSubsystem::ActivateStartupSystem()
{
	Catalog.Reset();
	Diagnostics.Reset();
	ActiveSeed.Reset();
	LoadStartupCatalogs();
	return Catalog.NumObjects() > 0;
}

bool URueUniverseSubsystem::EnsureDatasetLoaded(const FRueObjectId& DatasetId, FString* OutError)
{
	if (Catalog.FindDataset(DatasetId))
	{
		return true;
	}
	if (StartupDatasetIds.Contains(DatasetId))
	{
		return ActivateStartupSystem() && Catalog.FindDataset(DatasetId);
	}
	FString ProfileKey;
	uint64 Seed = 0;
	const FRueGenerationProfile* GenerationProfile = GetGenerationProfile();
	if (Rue::Procedural::TryParseDatasetId(DatasetId, ProfileKey, Seed))
	{
		if (!GenerationProfile || ProfileKey != GenerationProfile->Key())
		{
			if (OutError)
			{
				*OutError = FString::Printf(TEXT("'%s' was generated with profile '%s', which this build does not have."), *DatasetId.ToString(), *ProfileKey);
			}
			return false;
		}
		return ActivateProceduralSystem(Seed, OutError);
	}
	if (OutError)
	{
		*OutError = FString::Printf(TEXT("Dataset '%s' is not available."), *DatasetId.ToString());
	}
	return false;
}

bool URueUniverseSubsystem::EnsureObjectLoaded(const FRueObjectId& ObjectId, FString* OutError)
{
	if (Catalog.FindById(ObjectId))
	{
		return true;
	}
	// Procedural IDs start with their dataset ID: proc.<profile>.s<seed>[.<object>...]
	TArray<FString> Parts;
	ObjectId.ToString().ParseIntoArray(Parts, TEXT("."), false);
	FRueObjectId DatasetId;
	if (Parts.Num() >= 3 && Parts[0] == TEXT("proc") && FRueObjectId::TryParse(FString::Printf(TEXT("%s.%s.%s"), *Parts[0], *Parts[1], *Parts[2]), DatasetId))
	{
		if (!EnsureDatasetLoaded(DatasetId, OutError))
		{
			return false;
		}
	}
	else if (ActiveSeed.IsSet())
	{
		ActivateStartupSystem(); // not procedural: it can only come from the startup catalogs
	}
	if (!Catalog.FindById(ObjectId))
	{
		if (OutError && OutError->IsEmpty())
		{
			*OutError = FString::Printf(TEXT("Object '%s' is not in any available catalog."), *ObjectId.ToString());
		}
		return false;
	}
	return true;
}

void URueUniverseSubsystem::Deinitialize()
{
	Catalog.Reset();
	Diagnostics.Reset();
	Super::Deinitialize();
}

bool URueUniverseSubsystem::LoadCatalogFile(const FString& FilePath)
{
	FRueCatalogParseResult Result = Rue::Catalog::LoadDatasetFile(FilePath);
	bool bAdded = false;
	if (Result.Dataset.IsSet())
	{
		bAdded = Catalog.AddDataset(MoveTemp(Result.Dataset.GetValue()), Result.Diagnostics);
	}

	for (const FRueCatalogDiagnostic& Diagnostic : Result.Diagnostics)
	{
		if (Diagnostic.Severity == ERueDiagnosticSeverity::Error)
		{
			UE_LOG(LogRue, Error, TEXT("%s"), *Diagnostic.ToString());
		}
		else
		{
			UE_LOG(LogRue, Warning, TEXT("%s"), *Diagnostic.ToString());
		}
	}
	Diagnostics.Append(Result.Diagnostics);

	if (bAdded)
	{
		UE_LOG(LogRue, Log, TEXT("Loaded catalog %s"), *FilePath);
	}
	else
	{
		UE_LOG(LogRue, Error, TEXT("Rejected catalog %s"), *FilePath);
	}
	return bAdded;
}

int32 URueUniverseSubsystem::GetNumErrors() const
{
	int32 Count = 0;
	for (const FRueCatalogDiagnostic& Diagnostic : Diagnostics)
	{
		Count += Diagnostic.Severity == ERueDiagnosticSeverity::Error ? 1 : 0;
	}
	return Count;
}

int32 URueUniverseSubsystem::GetNumWarnings() const
{
	return Diagnostics.Num() - GetNumErrors();
}

bool URueUniverseSubsystem::ResolveObject(const FString& IdOrName, FRueObjectId& OutId, FString* OutError) const
{
	const FString Text = IdOrName.TrimStartAndEnd();
	FRueObjectId Candidate;
	if (FRueObjectId::TryParse(Text, Candidate) && Catalog.FindById(Candidate))
	{
		OutId = Candidate;
		return true;
	}

	const TArray<const FRueCelestialBodyRecord*> Matches = Catalog.FindByName(Text);
	if (Matches.Num() == 1)
	{
		OutId = Matches[0]->Id;
		return true;
	}
	if (OutError)
	{
		if (Matches.IsEmpty())
		{
			*OutError = FString::Printf(TEXT("no object with ID or name '%s'"), *Text);
		}
		else
		{
			TArray<FString> Ids;
			for (const FRueCelestialBodyRecord* Match : Matches)
			{
				Ids.Add(Match->Id.ToString());
			}
			*OutError = FString::Printf(TEXT("name '%s' is ambiguous; use one of the IDs: %s"), *Text, *FString::Join(Ids, TEXT(", ")));
		}
	}
	return false;
}

TArray<FRueSearchResult> Rue::Search::Run(const FRueCatalog& Catalog, const FString& Query, int32 MaxResults)
{
	TArray<FRueSearchResult> Results;
	const FString Needle = Query.TrimStartAndEnd().ToLower();
	if (Needle.IsEmpty())
	{
		return Results;
	}
	for (const FRueCelestialBodyRecord* Record : Catalog.GetAllObjects())
	{
		const FString Name = Record->Name.ToLower();
		const FString& Id = Record->Id.ToString();
		int32 Score = 0;
		if (Id == Needle)
		{
			Score = 100;
		}
		else if (Name == Needle)
		{
			Score = 90;
		}
		else if (Name.StartsWith(Needle))
		{
			Score = 70;
		}
		else if (Id.StartsWith(Needle))
		{
			Score = 60;
		}
		else if (Name.Contains(TEXT(" ") + Needle))
		{
			Score = 50;
		}
		else
		{
			for (const FString& Tag : Record->Tags)
			{
				Score = Tag.Equals(Needle, ESearchCase::IgnoreCase) ? 30 : Score;
			}
		}
		if (Score > 0)
		{
			FRueSearchResult& Result = Results.AddDefaulted_GetRef();
			Result.Id = Record->Id;
			Result.Name = Record->Name;
			const FRueCelestialBodyRecord* Parent = Record->ParentId.IsSet() ? Catalog.FindById(*Record->ParentId) : nullptr;
			Result.ParentName = Parent ? Parent->Name : FString();
			Result.ObjectType = Record->ObjectType;
			Result.Classification = Record->Classification;
			Result.Score = Score;
		}
	}
	Results.Sort([](const FRueSearchResult& A, const FRueSearchResult& B)
	{
		return A.Score != B.Score ? A.Score > B.Score : A.Name < B.Name;
	});
	if (Results.Num() > MaxResults)
	{
		Results.SetNum(MaxResults);
	}
	return Results;
}

FString URueUniverseSubsystem::ResolveContentPath(const FString& ContentRelativePath)
{
	return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectContentDir(), ContentRelativePath));
}
