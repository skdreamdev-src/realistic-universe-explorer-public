#include "Astronomy/RueCelestialTypes.h"

#include "Astronomy/RueCelestialBody.h"

namespace
{
	struct FMorphologyName { ERueMorphologyModel Model; const TCHAR* Name; };

	constexpr FMorphologyName MorphologyNames[] = {
		{ ERueMorphologyModel::BarredSpiral, TEXT("barred-spiral") },
		{ ERueMorphologyModel::Spiral, TEXT("spiral") },
		{ ERueMorphologyModel::Lenticular, TEXT("lenticular") },
		{ ERueMorphologyModel::Elliptical, TEXT("elliptical") },
		{ ERueMorphologyModel::Irregular, TEXT("irregular") },
		{ ERueMorphologyModel::EmissionNebula, TEXT("emission-nebula") },
		{ ERueMorphologyModel::PlanetaryNebula, TEXT("planetary-nebula") },
		{ ERueMorphologyModel::SupernovaRemnant, TEXT("supernova-remnant") },
		{ ERueMorphologyModel::OpenCluster, TEXT("open-cluster") },
		{ ERueMorphologyModel::GlobularCluster, TEXT("globular-cluster") },
	};

	struct FObjectTypeName { ERueObjectType Type; const TCHAR* Name; };
	struct FClassificationName { ERueClassification Classification; const TCHAR* Name; };

	constexpr FObjectTypeName ObjectTypeNames[] = {
		{ ERueObjectType::Galaxy, TEXT("galaxy") },
		{ ERueObjectType::Nebula, TEXT("nebula") },
		{ ERueObjectType::Star, TEXT("star") },
		{ ERueObjectType::Planet, TEXT("planet") },
		{ ERueObjectType::Moon, TEXT("moon") },
		{ ERueObjectType::Asteroid, TEXT("asteroid") },
		{ ERueObjectType::Spacecraft, TEXT("spacecraft") },
		{ ERueObjectType::Cluster, TEXT("cluster") },
	};

	constexpr FClassificationName ClassificationNames[] = {
		{ ERueClassification::Observed, TEXT("observed") },
		{ ERueClassification::Derived, TEXT("derived") },
		{ ERueClassification::Approximate, TEXT("approximate") },
		{ ERueClassification::Procedural, TEXT("procedural") },
		{ ERueClassification::Fictional, TEXT("fictional") },
	};
}

bool Rue::TryParseObjectType(const FString& Text, ERueObjectType& OutType)
{
	for (const FObjectTypeName& Entry : ObjectTypeNames)
	{
		if (Text.Equals(Entry.Name, ESearchCase::CaseSensitive))
		{
			OutType = Entry.Type;
			return true;
		}
	}
	return false;
}

bool Rue::TryParseClassification(const FString& Text, ERueClassification& OutClassification)
{
	for (const FClassificationName& Entry : ClassificationNames)
	{
		if (Text.Equals(Entry.Name, ESearchCase::CaseSensitive))
		{
			OutClassification = Entry.Classification;
			return true;
		}
	}
	return false;
}

const TCHAR* Rue::ToSerializedName(ERueObjectType Type)
{
	for (const FObjectTypeName& Entry : ObjectTypeNames)
	{
		if (Entry.Type == Type)
		{
			return Entry.Name;
		}
	}
	return TEXT("unknown");
}

const TCHAR* Rue::ToSerializedName(ERueMorphologyModel Model)
{
	for (const FMorphologyName& Entry : MorphologyNames)
	{
		if (Entry.Model == Model)
		{
			return Entry.Name;
		}
	}
	return TEXT("unknown");
}

bool Rue::TryParseMorphologyModel(const FString& Text, ERueMorphologyModel& OutModel)
{
	for (const FMorphologyName& Entry : MorphologyNames)
	{
		if (Text.Equals(Entry.Name, ESearchCase::CaseSensitive))
		{
			OutModel = Entry.Model;
			return true;
		}
	}
	return false;
}

const TCHAR* Rue::ToSerializedName(ERueClassification Classification)
{
	for (const FClassificationName& Entry : ClassificationNames)
	{
		if (Entry.Classification == Classification)
		{
			return Entry.Name;
		}
	}
	return TEXT("unknown");
}
