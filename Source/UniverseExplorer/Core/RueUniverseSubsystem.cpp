#include "Core/RueUniverseSubsystem.h"

#include "Core/RueSettings.h"
#include "Core/RueClockSubsystem.h"
#include "Engine/World.h"
#include "Astronomy/RueUnits.h"
#include "Misc/Paths.h"
#include "Procedural/RueStarSystemGenerator.h"
#include "UniverseExplorer.h"

namespace
{
	constexpr int32 MaxCachedGalaxyStars = 512;
	constexpr double SolarRadiusM = 6.957e8;

	/** Letters and digits only, in lower case: "HIP 677", "hip.677" and "Hip677" share the key "hip677". */
	FString CompactSearchKey(const FString& Text)
	{
		FString Compact;
		Compact.Reserve(Text.Len());
		for (const TCHAR Character : Text)
		{
			if (FChar::IsAlnum(Character))
			{
				Compact.AppendChar(FChar::ToLower(Character));
			}
		}
		return Compact;
	}

	/** True when a word of Text starts with Needle: a match at the start or after a character that is not a letter or digit. */
	bool HasWordStartingWith(const FString& Text, const FString& Needle)
	{
		int32 At = Text.Find(Needle, ESearchCase::CaseSensitive, ESearchDir::FromStart, 0);
		while (At != INDEX_NONE)
		{
			if (At == 0 || !FChar::IsAlnum(Text[At - 1]))
			{
				return true;
			}
			// FString::Find clamps the start to the last character: never search again from past the end.
			At = At + 1 < Text.Len() ? Text.Find(Needle, ESearchCase::CaseSensitive, ESearchDir::FromStart, At + 1) : INDEX_NONE;
		}
		return false;
	}

	/**
	 * Score of one object (Rue::Search::Run) for a trimmed lower-case query and its compact key; 0 when it does not
	 * match. LowerName is the object's name in lower case.
	 */
	int32 SearchScore(const FString& Needle, const FString& CompactNeedle, const FString& Id, const FString& LowerName, TConstArrayView<FString> Tags)
	{
		if (Id.Equals(Needle, ESearchCase::CaseSensitive))
		{
			return 100;
		}
		const FString CompactId = CompactSearchKey(Id);
		if (!CompactNeedle.IsEmpty() && CompactId.Equals(CompactNeedle, ESearchCase::CaseSensitive))
		{
			return 95;
		}
		if (LowerName.Equals(Needle, ESearchCase::CaseSensitive))
		{
			return 90;
		}
		if (LowerName.StartsWith(Needle, ESearchCase::CaseSensitive))
		{
			return 70;
		}
		if (Id.StartsWith(Needle, ESearchCase::CaseSensitive) || (!CompactNeedle.IsEmpty() && CompactId.StartsWith(CompactNeedle, ESearchCase::CaseSensitive)))
		{
			return 60;
		}
		if (HasWordStartingWith(LowerName, Needle))
		{
			return 50;
		}
		for (const FString& Tag : Tags)
		{
			if (Tag.Equals(Needle, ESearchCase::IgnoreCase))
			{
				return 30;
			}
		}
		return 0;
	}

	void RankAndCap(TArray<FRueSearchResult>& Results, int32 MaxResults)
	{
		Results.Sort([](const FRueSearchResult& A, const FRueSearchResult& B)
		{
			return A.Score != B.Score ? A.Score > B.Score : A.Name < B.Name;
		});
		if (Results.Num() > FMath::Max(MaxResults, 0))
		{
			Results.SetNum(FMath::Max(MaxResults, 0));
		}
	}
}

void URueUniverseSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	LoadStartupCatalogs();
	{
		FString Error;
		const FString& LeapFile = GetDefault<URueSettings>()->LeapSecondFile;
		if (!LeapFile.IsEmpty() && !LeapSeconds.LoadFile(ResolveContentPath(LeapFile), &Error))
		{
			UE_LOG(LogRue, Warning, TEXT("Leap-second table unavailable (%s); times are shown in TDB only."), *Error);
		}
		const FString& MapFile = GetDefault<URueSettings>()->SurfaceMapFile;
		if (!MapFile.IsEmpty())
		{
			TArray<FString> MapErrors;
			if (Rue::SurfaceMaps::LoadFile(ResolveContentPath(MapFile), SurfaceMaps, MapErrors))
			{
				UE_LOG(LogRue, Log, TEXT("Loaded %d surface maps from %s"), SurfaceMaps.Num(), *MapFile);
			}
			else
			{
				UE_LOG(LogRue, Warning, TEXT("Surface maps %s rejected: %s (bodies keep the procedural look)"), *MapFile, *FString::Join(MapErrors, TEXT("; ")));
			}
		}
		const FString& ReliefFile = GetDefault<URueSettings>()->ReliefMapFile;
		if (!ReliefFile.IsEmpty())
		{
			TArray<FString> ReliefErrors;
			if (Rue::Relief::LoadFile(ResolveContentPath(ReliefFile), FPaths::ProjectDir(), ReliefMaps, ReliefErrors))
			{
				UE_LOG(LogRue, Log, TEXT("Loaded %d relief maps from %s"), ReliefMaps.Num(), *ReliefFile);
			}
			else
			{
				UE_LOG(LogRue, Warning, TEXT("Relief maps %s rejected: %s (bodies stay smooth spheres)"), *ReliefFile, *FString::Join(ReliefErrors, TEXT("; ")));
			}
		}
		const FString& StarFile = GetDefault<URueSettings>()->StarCatalogFile;
		if (!StarFile.IsEmpty())
		{
			if (StarCatalog.LoadFile(ResolveContentPath(StarFile), &Error))
			{
				UE_LOG(LogRue, Log, TEXT("Loaded star catalog %s (%d stars to V %.1f)"), *StarFile, StarCatalog.GetStars().Num(), StarCatalog.GetLimitingMagnitudeV());
			}
			else
			{
				UE_LOG(LogRue, Warning, TEXT("Star catalog %s rejected: %s (the sky shows the procedural model only)"), *StarFile, *Error);
			}
		}
		for (const FString& TableFile : GetDefault<URueSettings>()->EphemerisTableFiles)
		{
			FRueEphemerisTable Table;
			if (Table.LoadFile(ResolveContentPath(TableFile), &Error))
			{
				UE_LOG(LogRue, Log, TEXT("Loaded ephemeris table %s (%s around %s, %d samples)"), *TableFile, *Table.GetBody().ToString(), *Table.GetCenter().ToString(), Table.Num());
				EphemerisTables.Add(MoveTemp(Table));
			}
			else
			{
				UE_LOG(LogRue, Warning, TEXT("Ephemeris table %s rejected: %s (the Kepler model is used)"), *TableFile, *Error);
			}
		}
	}
	for (const FRueCelestialBodyRecord* Record : Catalog.GetAllObjects())
	{
		StartupObjectIds.Add(Record->Id);
		if (const FRueCatalogDataset* Dataset = Catalog.FindDatasetContaining(Record->Id))
		{
			StartupDatasetIds.AddUnique(Dataset->DatasetId);
		}
		if (!HomeStarId.IsValid() && Record->ObjectType == ERueObjectType::Star && !Record->ParentId.IsSet())
		{
			HomeStarId = Record->Id;
			HomeStarName = Record->Name;
			HomeStarClassification = Record->Classification;
			HomeStarRadiusM = Record->MeanRadiusM.Get(HomeStarRadiusM);
		}
	}
	InitializeGalaxy();
}

const FRueSurfaceMap* URueUniverseSubsystem::FindSurfaceMap(const FRueObjectId& BodyId) const
{
	return SurfaceMaps.FindByPredicate([&BodyId](const FRueSurfaceMap& Map) { return Map.BodyId == BodyId; });
}

const FRueReliefMap* URueUniverseSubsystem::FindReliefMap(const FRueObjectId& BodyId) const
{
	return ReliefMaps.FindByPredicate([&BodyId](const FRueReliefMap& Map) { return Map.BodyId == BodyId; });
}

void URueUniverseSubsystem::InitializeGalaxy()
{
	// Galaxy catalog (deep-sky objects). Failures are logged; the star system still works without it.
	for (const FString& RelativePath : GetDefault<URueSettings>()->GalaxyCatalogFiles)
	{
		FRueCatalogParseResult Result = Rue::Catalog::LoadDatasetFile(ResolveContentPath(RelativePath));
		bool bAdded = false;
		if (Result.Dataset.IsSet())
		{
			bAdded = GalaxyCatalog.AddDataset(MoveTemp(Result.Dataset.GetValue()), Result.Diagnostics);
		}
		for (const FRueCatalogDiagnostic& Diagnostic : Result.Diagnostics)
		{
			UE_LOG(LogRue, Warning, TEXT("Galaxy catalog: %s"), *Diagnostic.ToString());
		}
		Diagnostics.Append(Result.Diagnostics);
		UE_LOG(LogRue, Log, TEXT("%s galaxy catalog %s"), bAdded ? TEXT("Loaded") : TEXT("Rejected"), *RelativePath);
	}

	// Galactic frame from the home galaxy's centre (Sgr A*) and the galaxy profile's R0 and z_sun.
	FRueGalaxyProfile GalaxyProfile;
	TArray<FString> Errors;
	if (!Rue::Galaxy::LoadProfileFile(ResolveContentPath(Rue::Galaxy::DefaultProfilePath), GalaxyProfile, Errors))
	{
		for (const FString& Error : Errors)
		{
			UE_LOG(LogRue, Error, TEXT("Galaxy profile: %s"), *Error);
		}
		return;
	}
	FRueObjectId HomeId;
	FRueObjectId::TryParse(Rue::Galaxy::HomeGalaxyId, HomeId);
	const FRueCelestialBodyRecord* Home = GalaxyCatalog.FindById(HomeId);
	FString Error;
	if (!Home || !Home->Astrometry.IsSet()
		|| !GalacticFrame.Initialize(Home->Astrometry->Value.RightAscensionRad, Home->Astrometry->Value.DeclinationRad,
			GalaxyProfile.CentreDistancePc, GalaxyProfile.SunHeightPc, &Error))
	{
		UE_LOG(LogRue, Error, TEXT("Galactic frame unavailable: %s"), Home ? *Error : TEXT("home galaxy record missing"));
		return;
	}
	// ADR-027: the real star catalog stands in for the procedural stars that would be naked-eye from the Sun. Without it
	// (missing, rejected or not configured) they stay procedural, under the same IDs (F81).
	const double ConfiguredRealSkyMagnitude = GalaxyProfile.RealSkyLimitingMagnitude;
	if (Rue::Galaxy::ApplyRealSkyAvailability(GalaxyProfile, StarCatalog.IsValid()))
	{
		UE_LOG(LogRue, Warning, TEXT("No real star catalog: the procedural galaxy keeps its naked-eye stars (realSkyLimitingMagnitude %.1f not applied)."),
			ConfiguredRealSkyMagnitude);
	}
	const FRueGenerationProfile* StarProfile = GetGenerationProfile();
	if (!StarProfile || !GalaxyModel.Initialize(GalaxyProfile, *StarProfile, GalacticFrame.GetSunPositionPc(), &Error))
	{
		UE_LOG(LogRue, Error, TEXT("Galaxy model unavailable: %s"), *Error);
		return;
	}
	SetActiveSystemAtSun(TEXT("Solar System"));
	UE_LOG(LogRue, Log, TEXT("Galaxy ready: %d deep-sky objects; model %s (%s %s): %.3g systems, %d luminosity bands; Sun at (%.1f, %.1f, %.1f) pc"),
		GalaxyCatalog.NumObjects(), *GalaxyProfile.Key(), Rue::Galaxy::GeneratorName, Rue::Galaxy::GeneratorVersion, GalaxyModel.GetTotalSystems(),
		GalaxyModel.GetBands().Num(), GalacticFrame.GetSunPositionPc().X, GalacticFrame.GetSunPositionPc().Y, GalacticFrame.GetSunPositionPc().Z);
}

void URueUniverseSubsystem::SetActiveSystemAtSun(const FString& Name)
{
	ActiveSystemOriginPc = GalacticFrame.IsValid() ? GalacticFrame.GetSunPositionPc() : FVector3d::ZeroVector;
	ActiveGalaxyStar.Reset();
	ActiveSystemName = Name;
}

FVector3d URueUniverseSubsystem::SystemToGalactocentricPc(const FVector3d& PositionSystemM) const
{
	return GalacticFrame.IsValid() ? GalacticFrame.SystemToGalactocentricPc(ActiveSystemOriginPc, PositionSystemM)
		: ActiveSystemOriginPc + PositionSystemM / Rue::Units::MetersPerParsec;
}

FVector3d URueUniverseSubsystem::GalactocentricPcToSystemM(const FVector3d& PositionPc) const
{
	return GalacticFrame.IsValid() ? GalacticFrame.GalactocentricPcToSystemM(ActiveSystemOriginPc, PositionPc)
		: (PositionPc - ActiveSystemOriginPc) * Rue::Units::MetersPerParsec;
}

bool URueUniverseSubsystem::IsGalaxyStarOrSystemId(const FRueObjectId& Id) const
{
	return GalaxyModel.IsValid() && Id.ToString().StartsWith(GalaxyModel.GetIdPrefix() + TEXT("."), ESearchCase::CaseSensitive);
}

bool URueUniverseSubsystem::FindGalaxyStar(const FRueObjectId& Id, FRueGalaxyStar& OutStar) const
{
	if (!GalaxyModel.IsValid())
	{
		return false;
	}
	if (const FRueGalaxyStar* Cached = GalaxyStarCache.Find(Id))
	{
		OutStar = *Cached;
		return true;
	}
	if (!GalaxyModel.FindStar(Id, OutStar))
	{
		return false;
	}
	if (GalaxyStarCache.Num() >= MaxCachedGalaxyStars)
	{
		GalaxyStarCache.Reset();
	}
	GalaxyStarCache.Add(Id, OutStar);
	return true;
}

const FRueCelestialBodyRecord* URueUniverseSubsystem::FindRecordAnywhere(const FRueObjectId& Id) const
{
	const FRueCelestialBodyRecord* Record = Catalog.FindById(Id);
	return Record ? Record : GalaxyCatalog.FindById(Id);
}

bool URueUniverseSubsystem::IsKnownObject(const FRueObjectId& Id) const
{
	if (!Id.IsValid())
	{
		return false;
	}
	if (Id == HomeStarId || FindRecordAnywhere(Id))
	{
		return true;
	}
	FRueGalaxyStar Star;
	return FindGalaxyStar(Id, Star);
}

double URueUniverseSubsystem::GetSimulationSecondsSinceJ2000() const
{
	const UWorld* World = GetWorld();
	const URueClockSubsystem* Clock = World ? World->GetSubsystem<URueClockSubsystem>() : nullptr;
	return Clock ? Clock->GetClock().GetSecondsSinceJ2000() : 0.0;
}

bool URueUniverseSubsystem::LocateGalaxyObject(const FRueObjectId& Id, FVector3d& OutPositionSystemM, double& OutRadiusM) const
{
	if (!GalacticFrame.IsValid())
	{
		return false;
	}
	if (Id == HomeStarId && ActiveSeed.IsSet())
	{
		// The Sun while another system is loaded (when Sol is active the simulation places it).
		OutPositionSystemM = GalactocentricPcToSystemM(GalacticFrame.GetSunPositionPc());
		OutRadiusM = HomeStarRadiusM;
		return true;
	}
	if (const FRueCelestialBodyRecord* Record = GalaxyCatalog.FindById(Id))
	{
		if (!Record->Astrometry.IsSet())
		{
			return false;
		}
		// M10: stars with a proper motion are placed at the simulation date (the sprite layer moves with them).
		const FVector3d PositionPc = GalacticFrame.GetSunPositionPc()
			+ GalacticFrame.GetIcrsToGalactocentric().Apply(Rue::Galactic::AstrometryIcrsPc(Record->Astrometry->Value, GetSimulationSecondsSinceJ2000()));
		OutPositionSystemM = GalactocentricPcToSystemM(PositionPc);
		// Catalog stars carry no size: a nominal solar radius lets the camera come close (M8).
		OutRadiusM = Record->Morphology.IsSet() ? Record->Morphology->Value.VisualRadiusM
			: (Record->ObjectType == ERueObjectType::Star ? SolarRadiusM : Rue::Units::MetersPerParsec);
		return true;
	}
	FRueGalaxyStar Star;
	if (FindGalaxyStar(Id, Star))
	{
		OutPositionSystemM = GalactocentricPcToSystemM(Star.PositionPc);
		OutRadiusM = Star.Star.RadiusSolar * SolarRadiusM;
		return true;
	}
	return false;
}

bool URueUniverseSubsystem::ActivateGalaxyStarSystem(const FRueObjectId& StarId, FString* OutError)
{
	auto Fail = [OutError](const FString& Message)
	{
		if (OutError)
		{
			*OutError = Message;
		}
		return false;
	};
	FRueGalaxyStar Star;
	if (!FindGalaxyStar(StarId, Star))
	{
		return Fail(FString::Printf(TEXT("'%s' is not a star of the procedural galaxy."), *StarId.ToString()));
	}
	const Rue::Procedural::FRueGeneratedSystem System = GalaxyModel.GenerateSystemFor(Star);
	FRueCatalogParseResult Result = Rue::Catalog::ParseDatasetJson(System.Json, FString::Printf(TEXT("generated %s"), *System.DatasetId.ToString()));
	if (!Result.Dataset.IsSet())
	{
		for (const FRueCatalogDiagnostic& Diagnostic : Result.Diagnostics)
		{
			UE_LOG(LogRue, Error, TEXT("%s"), *Diagnostic.ToString());
		}
		return Fail(FString::Printf(TEXT("Generated system %s failed validation (see the log)."), *System.Name));
	}
	Catalog.Reset();
	Diagnostics = Result.Diagnostics;
	TArray<FRueCatalogDiagnostic> AddDiagnostics;
	if (!Catalog.AddDataset(MoveTemp(Result.Dataset.GetValue()), AddDiagnostics))
	{
		Diagnostics.Append(AddDiagnostics);
		ActivateStartupSystem(); // never leave an empty universe
		return Fail(TEXT("The generated system could not be added to the catalog."));
	}
	ActiveSeed = Star.SystemSeed;
	ActiveGalaxyStar = Star;
	ActiveSystemOriginPc = Star.PositionPc;
	ActiveSystemName = Star.Name;
	UE_LOG(LogRue, Display, TEXT("Activated galaxy star system %s (%s) at (%.3f, %.3f, %.3f) pc: %d objects"), *Star.Name, *StarId.ToString(),
		Star.PositionPc.X, Star.PositionPc.Y, Star.PositionPc.Z, Catalog.NumObjects());
	return true;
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
	// A standalone (M6) system is not placed in the galaxy: it is shown at the Sun's galactic position.
	SetActiveSystemAtSun(System.Name);
	UE_LOG(LogRue, Display, TEXT("Activated procedural system %s (seed %llu): %d objects"), *System.Name, Seed, Catalog.NumObjects());
	return true;
}

bool URueUniverseSubsystem::ActivateStartupSystem()
{
	Catalog.Reset();
	Diagnostics.Reset();
	ActiveSeed.Reset();
	LoadStartupCatalogs();
	SetActiveSystemAtSun(TEXT("Solar System"));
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
	if (IsGalaxyStarOrSystemId(DatasetId))
	{
		return ActivateGalaxyStarSystem(DatasetId, OutError); // a galaxy-star system's dataset ID is the star's ID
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
	if (Catalog.FindById(ObjectId) || GalaxyCatalog.FindById(ObjectId))
	{
		return true; // deep-sky objects are available from every system
	}
	TArray<FString> Parts;
	ObjectId.ToString().ParseIntoArray(Parts, TEXT("."), false);
	FRueObjectId DatasetId;
	// Galaxy stars: proc.<galaxy key>.b<band>.c<cell>.k<index>[.<object>...]; the star itself needs no system switch.
	if (IsGalaxyStarOrSystemId(ObjectId))
	{
		FRueGalaxyStar Star;
		if (Parts.Num() == 5 && FindGalaxyStar(ObjectId, Star))
		{
			return true;
		}
		if (Parts.Num() > 5 && FRueObjectId::TryParse(FString::Join(TArrayView<FString>(Parts.GetData(), 5), TEXT(".")), DatasetId)
			&& EnsureDatasetLoaded(DatasetId, OutError) && Catalog.FindById(ObjectId))
		{
			return true;
		}
		if (OutError && OutError->IsEmpty())
		{
			*OutError = FString::Printf(TEXT("'%s' is not an object of the procedural galaxy."), *ObjectId.ToString());
		}
		return false;
	}
	// Procedural IDs start with their dataset ID: proc.<profile>.s<seed>[.<object>...]
	if (Parts.Num() >= 3 && Parts[0] == TEXT("proc") && FRueObjectId::TryParse(FString::Printf(TEXT("%s.%s.%s"), *Parts[0], *Parts[1], *Parts[2]), DatasetId))
	{
		if (!EnsureDatasetLoaded(DatasetId, OutError))
		{
			return false;
		}
	}
	else if (ActiveSeed.IsSet() && StartupObjectIds.Contains(ObjectId))
	{
		// Not procedural: only the startup catalogs can hold it. An ID they do not hold fails below without leaving the
		// current system (F83: a load or bookmark anchored to it would have switched to the solar system and back).
		ActivateStartupSystem();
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
	if (FRueObjectId::TryParse(Text, Candidate) && IsKnownObject(Candidate))
	{
		OutId = Candidate;
		return true;
	}

	TArray<const FRueCelestialBodyRecord*> Matches = Catalog.FindByName(Text);
	Matches.Append(GalaxyCatalog.FindByName(Text));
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
	const FRueCatalog* Catalogs[] = { &Catalog };
	return Run(MakeArrayView(Catalogs), Query, MaxResults);
}

TArray<FRueSearchResult> Rue::Search::Run(TConstArrayView<const FRueCatalog*> Catalogs, const FString& Query, int32 MaxResults)
{
	TArray<FRueSearchResult> Results;
	const FString Needle = Query.TrimStartAndEnd().ToLower();
	if (Needle.IsEmpty())
	{
		return Results;
	}
	const FString CompactNeedle = CompactSearchKey(Needle);
	for (const FRueCatalog* CatalogPtr : Catalogs)
	{
		if (!CatalogPtr)
		{
			continue;
		}
		const FRueCatalog& Catalog = *CatalogPtr;
		for (const FRueCelestialBodyRecord* Record : Catalog.GetAllObjects())
		{
			const int32 Score = SearchScore(Needle, CompactNeedle, Record->Id.ToString(), Record->Name.ToLower(), Record->Tags);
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
	}
	RankAndCap(Results, MaxResults);
	return Results;
}

bool Rue::Search::ParseQueryId(const FString& Query, FRueObjectId& OutId)
{
	return FRueObjectId::TryParse(Query.TrimStartAndEnd().ToLower(), OutId);
}

void Rue::Search::AddExtraObjects(TArray<FRueSearchResult>& Results, TConstArrayView<FRueSearchResult> Extras, const FString& Query, int32 MaxResults)
{
	const FString Needle = Query.TrimStartAndEnd().ToLower();
	if (Needle.IsEmpty())
	{
		return;
	}
	const FString CompactNeedle = CompactSearchKey(Needle);
	for (const FRueSearchResult& Extra : Extras)
	{
		if (!Extra.Id.IsValid() || Results.ContainsByPredicate([&Extra](const FRueSearchResult& Listed) { return Listed.Id == Extra.Id; }))
		{
			continue;
		}
		const int32 Score = SearchScore(Needle, CompactNeedle, Extra.Id.ToString(), Extra.Name.ToLower(), TConstArrayView<FString>());
		if (Score > 0)
		{
			FRueSearchResult& Added = Results.Add_GetRef(Extra);
			Added.Score = Score;
		}
	}
	RankAndCap(Results, MaxResults);
}

TArray<FRueSearchResult> URueUniverseSubsystem::SearchObjects(const FString& Query, TConstArrayView<FRueSearchResult> ShownStars, int32 MaxResults) const
{
	if (Query.TrimStartAndEnd().IsEmpty())
	{
		return TArray<FRueSearchResult>(); // the box is blank after every Enter: nothing to rank, no star to look up
	}
	const FRueCatalog* Catalogs[] = { &Catalog, &GalaxyCatalog };
	TArray<FRueSearchResult> Results = Rue::Search::Run(MakeArrayView(Catalogs), Query, MaxResults);
	TArray<FRueSearchResult> Extras;
	auto AddStar = [&Extras](const FRueObjectId& StarId, const FString& StarName, ERueClassification StarClassification)
	{
		FRueSearchResult& Extra = Extras.AddDefaulted_GetRef();
		Extra.Id = StarId;
		Extra.Name = StarName;
		Extra.ObjectType = ERueObjectType::Star;
		Extra.Classification = StarClassification;
	};
	// Galaxy stars are generated on demand, so they are in no catalog. By stable ID from anywhere (the inspector shows
	// it): only a query that spells a whole star ID generates a cell, at most one per keystroke, and a star found before
	// comes from the cache.
	FRueGalaxyStar Star;
	FRueObjectId Typed;
	if (Rue::Search::ParseQueryId(Query, Typed) && IsGalaxyStarOrSystemId(Typed) && FindGalaxyStar(Typed, Star))
	{
		AddStar(Star.Id, Star.Name, ERueClassification::Procedural);
	}
	// By "PS-" name only while on screen (names are hashes, not unique, and cannot be indexed galaxy-wide), under the
	// names they are shown with: typing generates nothing for them.
	for (const FRueSearchResult& Shown : ShownStars)
	{
		if (IsGalaxyStarOrSystemId(Shown.Id))
		{
			AddStar(Shown.Id, Shown.Name, ERueClassification::Procedural);
		}
	}
	// The Sun is listed (and selectable) while another system is loaded, so it is found as well.
	if (ActiveSeed.IsSet() && HomeStarId.IsValid())
	{
		AddStar(HomeStarId, HomeStarName, HomeStarClassification);
	}
	Rue::Search::AddExtraObjects(Results, Extras, Query, MaxResults);
	return Results;
}

FString URueUniverseSubsystem::ResolveContentPath(const FString& ContentRelativePath)
{
	return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectContentDir(), ContentRelativePath));
}
