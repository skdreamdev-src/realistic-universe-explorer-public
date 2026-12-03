#include "Catalog/RueReliefMaps.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

#include <cmath>

FString FRueReliefMap::NormalTextureObjectPath() const
{
	return NormalTexturePath + TEXT(".") + FPackageName::GetShortName(NormalTexturePath);
}

namespace
{
	// Grids larger than 0.25 degree per cell would be pointless; larger than this would be a mistake.
	constexpr int32 MaxGridWidth = 8192;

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
		if (!Value.IsValid() || Value->Type != EJson::Boolean)
		{
			Errors.Add(FString::Printf(TEXT("%s.%s: required boolean"), *Path, Name));
			return false;
		}
		Out = Value->AsBool();
		return true;
	}

	/** A finite number in [Min, Max]; with bInteger it must also be a whole number. */
	bool RequiredNumber(const FJsonObject& Object, const TCHAR* Name, const FString& Path, double Min, double Max, bool bInteger, double& Out, TArray<FString>& Errors)
	{
		const TSharedPtr<FJsonValue> Value = Object.TryGetField(FStringView(Name));
		if (!Value.IsValid() || Value->Type != EJson::Number || !FMath::IsFinite(Value->AsNumber()) || Value->AsNumber() < Min || Value->AsNumber() > Max
			|| (bInteger && Value->AsNumber() != FMath::FloorToDouble(Value->AsNumber())))
		{
			Errors.Add(FString::Printf(TEXT("%s.%s: required %s in [%g, %g]"), *Path, Name, bInteger ? TEXT("integer") : TEXT("number"), Min, Max));
			return false;
		}
		Out = Value->AsNumber();
		return true;
	}

	double Wrap01(double Value)
	{
		return Value - FMath::FloorToDouble(Value);
	}
}

bool Rue::Relief::ParseJson(const FString& Text, TArray<FRueReliefMap>& OutMaps, TArray<FString>& OutErrors)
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
	TArray<FRueReliefMap> Maps;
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
		FRueReliefMap Map;
		FString Text2;
		if (RequiredString(Object, TEXT("bodyId"), Path, Text2, OutErrors) && !FRueObjectId::TryParse(Text2, Map.BodyId))
		{
			OutErrors.Add(Path + TEXT(".bodyId: not a valid object ID"));
		}
		if (RequiredString(Object, TEXT("normalTexture"), Path, Map.NormalTexturePath, OutErrors)
			&& (!Map.NormalTexturePath.StartsWith(TextureFolder, ESearchCase::CaseSensitive) || Map.NormalTexturePath.Contains(TEXT("."))
				|| !FPackageName::IsValidLongPackageName(Map.NormalTexturePath)))
		{
			OutErrors.Add(FString::Printf(TEXT("%s.normalTexture: must be a package path under %s"), *Path, TextureFolder));
		}
		RequiredString(Object, TEXT("normalImage"), Path, Map.NormalImagePath, OutErrors);
		FString Encoding;
		if (RequiredString(Object, TEXT("slopeEncoding"), Path, Encoding, OutErrors) && Encoding != TEXT("signed-square"))
		{
			OutErrors.Add(Path + TEXT(".slopeEncoding: only 'signed-square' is supported"));
		}
		RequiredNumber(Object, TEXT("maxSlope"), Path, 0.01, 100.0, false, Map.MaxSlope, OutErrors);
		if (RequiredString(Object, TEXT("heightGrid"), Path, Map.HeightGridPath, OutErrors)
			&& (!Map.HeightGridPath.StartsWith(TEXT("Content/Data/"), ESearchCase::CaseSensitive) || Map.HeightGridPath.Contains(TEXT(".."))
				|| Map.HeightGridPath.Contains(TEXT("\\")) || !Map.HeightGridPath.EndsWith(TEXT(".r16"))))
		{
			OutErrors.Add(Path + TEXT(".heightGrid: must be a .r16 file under Content/Data/ (forward slashes, no '..')"));
		}
		double Number = 0.0;
		if (RequiredNumber(Object, TEXT("heightGridWidth"), Path, 4.0, MaxGridWidth, true, Number, OutErrors))
		{
			Map.GridWidth = static_cast<int32>(Number);
		}
		if (RequiredNumber(Object, TEXT("heightGridHeight"), Path, 2.0, MaxGridWidth / 2, true, Number, OutErrors))
		{
			Map.GridHeight = static_cast<int32>(Number);
		}
		if (Map.GridWidth > 0 && Map.GridHeight > 0 && Map.GridWidth != 2 * Map.GridHeight)
		{
			OutErrors.Add(Path + TEXT(".heightGridWidth: an equirectangular global grid is twice as wide as it is high"));
		}
		RequiredNumber(Object, TEXT("longitudeAtLeftEdgeDeg"), Path, -360.0, 360.0, false, Map.LongitudeAtLeftEdgeDeg, OutErrors);
		RequiredBool(Object, TEXT("eastToRight"), Path, Map.bEastToRight, OutErrors);
		RequiredString(Object, TEXT("model"), Path, Map.Model, OutErrors);
		RequiredString(Object, TEXT("datum"), Path, Map.Datum, OutErrors);
		RequiredNumber(Object, TEXT("datumRadiusM"), Path, 1.0, 1.0e8, false, Map.DatumRadiusM, OutErrors);
		if (RequiredNumber(Object, TEXT("minHeightM"), Path, -32768.0, 32767.0, true, Number, OutErrors))
		{
			Map.MinHeightM = static_cast<int32>(Number);
		}
		if (RequiredNumber(Object, TEXT("maxHeightM"), Path, -32768.0, 32767.0, true, Number, OutErrors))
		{
			Map.MaxHeightM = static_cast<int32>(Number);
		}
		RequiredNumber(Object, TEXT("meanHeightM"), Path, -32768.0, 32767.0, false, Map.MeanHeightM, OutErrors);
		if (Map.MinHeightM > Map.MaxHeightM || Map.MeanHeightM < Map.MinHeightM || Map.MeanHeightM > Map.MaxHeightM)
		{
			OutErrors.Add(Path + TEXT(": minHeightM <= meanHeightM <= maxHeightM must hold"));
		}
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
		if (Maps.ContainsByPredicate([&Map](const FRueReliefMap& Other) { return Other.BodyId == Map.BodyId; }))
		{
			OutErrors.Add(Path + TEXT(".bodyId: a body has at most one relief map"));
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

bool Rue::Relief::LoadHeightGrid(FRueReliefMap& Map, const FString& ProjectDir, FString& OutError)
{
	Map.HeightsM.Reset();
	const FString File = FPaths::Combine(ProjectDir, Map.HeightGridPath);
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *File))
	{
		OutError = TEXT("cannot read ") + FPaths::GetCleanFilename(Map.HeightGridPath);
		return false;
	}
	const int64 Count = static_cast<int64>(Map.GridWidth) * Map.GridHeight;
	if (Count <= 0 || Bytes.Num() != Count * 2)
	{
		OutError = FString::Printf(TEXT("%s has %d bytes, expected %lld (%d x %d int16)"), *FPaths::GetCleanFilename(Map.HeightGridPath),
			Bytes.Num(), Count * 2, Map.GridWidth, Map.GridHeight);
		return false;
	}
	TArray<int16> Heights;
	Heights.SetNumUninitialized(static_cast<int32>(Count));
	int32 Min = MAX_int32;
	int32 Max = MIN_int32;
	double Sum = 0.0;
	for (int32 Index = 0; Index < Heights.Num(); ++Index)
	{
		// Little endian on every platform, whatever the host order.
		const int16 Value = static_cast<int16>(static_cast<uint16>(Bytes[2 * Index]) | (static_cast<uint16>(Bytes[2 * Index + 1]) << 8));
		Heights[Index] = Value;
		Min = FMath::Min<int32>(Min, Value);
		Max = FMath::Max<int32>(Max, Value);
		Sum += Value;
	}
	const double Mean = Sum / static_cast<double>(Count);
	// The build rounds the mean to 0.01 m.
	if (Min != Map.MinHeightM || Max != Map.MaxHeightM || FMath::Abs(Mean - Map.MeanHeightM) > 0.01)
	{
		OutError = FString::Printf(TEXT("%s statistics (%d..%d m, mean %.2f) differ from the relief file's (%d..%d m, mean %.2f)"),
			*FPaths::GetCleanFilename(Map.HeightGridPath), Min, Max, Mean, Map.MinHeightM, Map.MaxHeightM, Map.MeanHeightM);
		return false;
	}
	Map.HeightsM = MoveTemp(Heights);
	return true;
}

bool Rue::Relief::LoadFile(const FString& Path, const FString& ProjectDir, TArray<FRueReliefMap>& OutMaps, TArray<FString>& OutErrors)
{
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *Path))
	{
		OutErrors.Add(TEXT("Cannot read relief maps ") + FPaths::GetCleanFilename(Path));
		return false;
	}
	TArray<FRueReliefMap> Maps;
	if (!ParseJson(Text, Maps, OutErrors))
	{
		return false;
	}
	const int32 ErrorsBefore = OutErrors.Num();
	for (FRueReliefMap& Map : Maps)
	{
		FString Error;
		if (!LoadHeightGrid(Map, ProjectDir, Error))
		{
			OutErrors.Add(Map.BodyId.ToString() + TEXT(": ") + Error);
		}
	}
	if (OutErrors.Num() != ErrorsBefore)
	{
		return false;
	}
	OutMaps = MoveTemp(Maps);
	return true;
}

double Rue::Relief::SampleHeightM(const FRueReliefMap& Map, const FVector3d& BodyFixedDirection)
{
	if (!Map.HasHeights())
	{
		return 0.0;
	}
	const FVector3d B = BodyFixedDirection.GetSafeNormal();
	if (B.IsZero())
	{
		return 0.0;
	}
	const double Lon = std::atan2(B.Y, B.X);
	const double Lat = std::asin(FMath::Clamp(B.Z, -1.0, 1.0));
	const double U = Wrap01((Lon - FMath::DegreesToRadians(Map.LongitudeAtLeftEdgeDeg)) * (Map.bEastToRight ? 1.0 : -1.0) / UE_DOUBLE_TWO_PI);
	// Cell centres sit at (i + 0.5) / W and (j + 0.5) / H; the row coordinate runs from -0.5 at the north pole to H - 0.5 at the south pole.
	const double X = U * Map.GridWidth - 0.5;
	const double Row = (0.5 - Lat / UE_DOUBLE_PI) * Map.GridHeight - 0.5;
	const double Y = FMath::Clamp(Row, 0.0, static_cast<double>(Map.GridHeight - 1));
	const double X0 = FMath::FloorToDouble(X);
	const double Y0 = FMath::FloorToDouble(Y);
	const double Fx = X - X0;
	const double Fy = Y - Y0;
	const int32 Ix0 = (static_cast<int32>(X0) % Map.GridWidth + Map.GridWidth) % Map.GridWidth;
	const int32 Ix1 = (Ix0 + 1) % Map.GridWidth;
	const int32 Iy0 = static_cast<int32>(Y0);
	const int32 Iy1 = FMath::Min(Iy0 + 1, Map.GridHeight - 1);
	auto At = [&Map](int32 Ix, int32 Iy) { return static_cast<double>(Map.HeightsM[Iy * Map.GridWidth + Ix]); };
	const double Top = At(Ix0, Iy0) * (1.0 - Fx) + At(Ix1, Iy0) * Fx;
	const double Bottom = At(Ix0, Iy1) * (1.0 - Fx) + At(Ix1, Iy1) * Fx;
	const double Height = Top * (1.0 - Fy) + Bottom * Fy;
	// Past the centres of a polar row (its last half cell, 3.8 km on the Moon) every meridian would keep its own
	// height up to the pole: blend linearly to the row's mean there, so the pole has one height and the slopes stay
	// those of the row's cells. The mean is computed here, as only samples this close to a pole need it.
	const double PastPolarRow = Row < 0.0 ? -Row : Row - (Map.GridHeight - 1);
	if (!(PastPolarRow > 0.0))
	{
		return Height;
	}
	const int32 PolarRow = Row < 0.0 ? 0 : Map.GridHeight - 1;
	int64 RowSum = 0;
	for (int32 Ix = 0; Ix < Map.GridWidth; ++Ix)
	{
		RowSum += Map.HeightsM[PolarRow * Map.GridWidth + Ix];
	}
	const double PoleHeight = static_cast<double>(RowSum) / Map.GridWidth;
	const double Blend = FMath::Min(2.0 * PastPolarRow, 1.0);
	return Height * (1.0 - Blend) + PoleHeight * Blend;
}

FVector3d Rue::Relief::DirectionFromLatLon(double LatitudeDeg, double EastLongitudeDeg)
{
	const double Lat = FMath::DegreesToRadians(LatitudeDeg);
	const double Lon = FMath::DegreesToRadians(EastLongitudeDeg);
	return FVector3d(std::cos(Lat) * std::cos(Lon), std::cos(Lat) * std::sin(Lon), std::sin(Lat));
}

double Rue::Relief::SampleHeightAtM(const FRueReliefMap& Map, double LatitudeDeg, double EastLongitudeDeg)
{
	return SampleHeightM(Map, DirectionFromLatLon(LatitudeDeg, EastLongitudeDeg));
}
