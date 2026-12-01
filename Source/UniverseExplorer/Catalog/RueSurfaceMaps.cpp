#include "Catalog/RueSurfaceMaps.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

#include <cmath>

FString FRueSurfaceMap::TextureObjectPath() const
{
	return TexturePath + TEXT(".") + FPackageName::GetShortName(TexturePath);
}

namespace
{
	bool RequiredString(const FJsonObject& Object, const TCHAR* Name, const FString& Path, FString& Out, TArray<FString>& Errors)
	{
		if (!Object.TryGetStringField(FStringView(Name), Out) || Out.TrimStartAndEnd().IsEmpty())
		{
			Errors.Add(FString::Printf(TEXT("%s.%s: required non-empty string"), *Path, Name));
			return false;
		}
		return true;
	}

	bool RequiredBool(const FJsonObject& Object, const TCHAR* Name, const FString& Path, bool& Out, TArray<FString>& Errors)
	{
		const TSharedPtr<FJsonValue> Value = Object.TryGetField(FStringView(Name));
		if (!Value.IsValid() || Value->Type != EJson::Boolean) // TryGetBoolField would also accept strings
		{
			Errors.Add(FString::Printf(TEXT("%s.%s: required boolean"), *Path, Name));
			return false;
		}
		Out = Value->AsBool();
		return true;
	}
}

bool Rue::SurfaceMaps::ParseJson(const FString& Text, TArray<FRueSurfaceMap>& OutMaps, TArray<FString>& OutErrors)
{
	const int32 ErrorsBefore = OutErrors.Num();
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
	{
		OutErrors.Add(TEXT("Not a valid JSON object."));
		return false;
	}
	FString Schema;
	double SchemaVersion = 0.0;
	if (!Root->TryGetStringField(TEXT("schema"), Schema) || Schema != SchemaName)
	{
		OutErrors.Add(FString::Printf(TEXT("$.schema: expected '%s'"), SchemaName));
		return false;
	}
	if (!Root->TryGetNumberField(TEXT("schemaVersion"), SchemaVersion) || SchemaVersion != FMath::FloorToDouble(SchemaVersion) || SchemaVersion < 1.0)
	{
		OutErrors.Add(TEXT("$.schemaVersion: required positive integer"));
		return false;
	}
	if (SchemaVersion > SupportedSchemaVersion)
	{
		OutErrors.Add(FString::Printf(TEXT("$.schemaVersion: %d is newer than supported (%d)"), static_cast<int32>(SchemaVersion), SupportedSchemaVersion));
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* Entries = nullptr;
	if (!Root->TryGetArrayField(TEXT("maps"), Entries))
	{
		OutErrors.Add(TEXT("$.maps: required array"));
		return false;
	}
	TArray<FRueSurfaceMap> Maps;
	for (int32 Index = 0; Index < Entries->Num(); ++Index)
	{
		const FString Path = FString::Printf(TEXT("$.maps[%d]"), Index);
		const TSharedPtr<FJsonValue>& Value = (*Entries)[Index];
		if (!Value.IsValid() || Value->Type != EJson::Object)
		{
			OutErrors.Add(Path + TEXT(": must be an object"));
			continue;
		}
		const FJsonObject& Object = *Value->AsObject();
		FRueSurfaceMap Map;
		FString Text2;
		if (RequiredString(Object, TEXT("bodyId"), Path, Text2, OutErrors) && !FRueObjectId::TryParse(Text2, Map.BodyId))
		{
			OutErrors.Add(Path + TEXT(".bodyId: not a valid object ID"));
		}
		if (RequiredString(Object, TEXT("texture"), Path, Map.TexturePath, OutErrors)
			&& (!Map.TexturePath.StartsWith(TextureFolder, ESearchCase::CaseSensitive) || Map.TexturePath.Contains(TEXT(".")) || !FPackageName::IsValidLongPackageName(Map.TexturePath)))
		{
			OutErrors.Add(FString::Printf(TEXT("%s.texture: must be a package path under %s"), *Path, TextureFolder));
		}
		RequiredString(Object, TEXT("image"), Path, Map.ImagePath, OutErrors);
		FString Projection;
		if (RequiredString(Object, TEXT("projection"), Path, Projection, OutErrors) && Projection != TEXT("equirectangular"))
		{
			OutErrors.Add(Path + TEXT(".projection: only 'equirectangular' is supported"));
		}
		if (!Object.TryGetNumberField(TEXT("longitudeAtLeftEdgeDeg"), Map.LongitudeAtLeftEdgeDeg) || !FMath::IsFinite(Map.LongitudeAtLeftEdgeDeg)
			|| Map.LongitudeAtLeftEdgeDeg < -360.0 || Map.LongitudeAtLeftEdgeDeg > 360.0)
		{
			OutErrors.Add(Path + TEXT(".longitudeAtLeftEdgeDeg: required number in [-360, 360]"));
		}
		RequiredBool(Object, TEXT("eastToRight"), Path, Map.bEastToRight, OutErrors);
		RequiredBool(Object, TEXT("includesClouds"), Path, Map.bIncludesClouds, OutErrors);
		RequiredString(Object, TEXT("colour"), Path, Map.Colour, OutErrors);
		FString Classification;
		if (RequiredString(Object, TEXT("classification"), Path, Classification, OutErrors)
			&& (!Rue::TryParseClassification(Classification, Map.Classification) || Map.Classification == ERueClassification::Procedural))
		{
			OutErrors.Add(Path + TEXT(".classification: must be observed, derived, approximate or fictional"));
		}
		const TSharedPtr<FJsonObject>* Source = nullptr;
		if (!Object.TryGetObjectField(TEXT("source"), Source))
		{
			OutErrors.Add(Path + TEXT(".source: required object"));
		}
		else
		{
			const FString SourcePath = Path + TEXT(".source");
			RequiredString(**Source, TEXT("sourceName"), SourcePath, Map.SourceName, OutErrors);
			RequiredString(**Source, TEXT("sourceUrl"), SourcePath, Map.SourceUrl, OutErrors);
			RequiredString(**Source, TEXT("license"), SourcePath, Map.License, OutErrors);
			RequiredString(**Source, TEXT("retrievalDate"), SourcePath, Map.RetrievalDate, OutErrors);
			RequiredString(**Source, TEXT("transformationNotes"), SourcePath, Map.TransformationNotes, OutErrors);
		}
		if (Maps.ContainsByPredicate([&Map](const FRueSurfaceMap& Other) { return Other.BodyId == Map.BodyId; }))
		{
			OutErrors.Add(Path + TEXT(".bodyId: a body has at most one map"));
		}
		Maps.Add(MoveTemp(Map));
	}
	if (OutErrors.Num() != ErrorsBefore)
	{
		return false;
	}
	OutMaps = MoveTemp(Maps);
	return true;
}

bool Rue::SurfaceMaps::LoadFile(const FString& Path, TArray<FRueSurfaceMap>& OutMaps, TArray<FString>& OutErrors)
{
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *Path))
	{
		OutErrors.Add(TEXT("Cannot read surface maps ") + FPaths::GetCleanFilename(Path));
		return false;
	}
	return ParseJson(Text, OutMaps, OutErrors);
}

FVector2d Rue::SurfaceMaps::MapUv(const FRueSurfaceMap& Map, const FVector3d& BodyFixedDirection)
{
	const FVector3d B = BodyFixedDirection.GetSafeNormal();
	const double Lon = std::atan2(B.Y, B.X);
	const double Lat = std::asin(FMath::Clamp(B.Z, -1.0, 1.0));
	const double U = (Lon - FMath::DegreesToRadians(Map.LongitudeAtLeftEdgeDeg)) * (Map.bEastToRight ? 1.0 : -1.0) / UE_DOUBLE_TWO_PI;
	return FVector2d(U - FMath::FloorToDouble(U), 0.5 - Lat / UE_DOUBLE_PI);
}
