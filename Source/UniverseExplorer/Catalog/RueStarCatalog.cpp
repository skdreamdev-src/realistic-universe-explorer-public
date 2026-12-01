#include "Catalog/RueStarCatalog.h"

#include "Astronomy/RueGalacticFrame.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

bool FRueStarCatalog::ParseJson(const FString& Text, FRueStarCatalog& OutCatalog, FString* OutError)
{
	auto Fail = [OutError](const FString& Message)
	{
		if (OutError)
		{
			*OutError = Message;
		}
		return false;
	};
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
	{
		return Fail(TEXT("not a JSON object"));
	}
	FString Schema;
	int32 Version = 0;
	if (!Root->TryGetStringField(TEXT("schema"), Schema) || Schema != TEXT("rue.star-catalog") || !Root->TryGetNumberField(TEXT("schemaVersion"), Version)
		|| (Version != 1 && Version != 2))
	{
		return Fail(TEXT("expected schema 'rue.star-catalog' version 1 or 2"));
	}
	static const TCHAR* const Columns[] = { TEXT("hip"), TEXT("raDeg"), TEXT("decDeg"), TEXT("vmag"), TEXT("parallaxMas"), TEXT("parallaxErrorMas"), TEXT("bv"),
		TEXT("pmRaCosDecMasPerYr"), TEXT("pmDecMasPerYr") };
	const int32 NumColumns = Version == 2 ? 9 : 7;
	const TArray<TSharedPtr<FJsonValue>>* ColumnValues = nullptr;
	if (!Root->TryGetArrayField(TEXT("columns"), ColumnValues) || ColumnValues->Num() != NumColumns)
	{
		return Fail(Version == 2 ? TEXT("columns must be [hip, raDeg, decDeg, vmag, parallaxMas, parallaxErrorMas, bv, pmRaCosDecMasPerYr, pmDecMasPerYr]")
			: TEXT("columns must be [hip, raDeg, decDeg, vmag, parallaxMas, parallaxErrorMas, bv]"));
	}
	double EpochS = 0.0;
	if (Version == 2 && (!Root->TryGetNumberField(TEXT("positionEpochSecondsSinceJ2000"), EpochS) || !FMath::IsFinite(EpochS)))
	{
		return Fail(TEXT("schema version 2 needs a finite positionEpochSecondsSinceJ2000"));
	}
	for (int32 Index = 0; Index < ColumnValues->Num(); ++Index)
	{
		if ((*ColumnValues)[Index]->AsString() != Columns[Index])
		{
			return Fail(FString::Printf(TEXT("columns[%d] must be '%s'"), Index, Columns[Index]));
		}
	}
	FRueStarCatalog Catalog;
	Catalog.PositionEpochSecondsSinceJ2000 = EpochS;
	Root->TryGetStringField(TEXT("catalogId"), Catalog.CatalogId);
	Root->TryGetNumberField(TEXT("limitingMagnitudeV"), Catalog.LimitingMagnitudeV);
	const TSharedPtr<FJsonObject>* Source = nullptr;
	if (Root->TryGetObjectField(TEXT("source"), Source))
	{
		(*Source)->TryGetStringField(TEXT("sourceName"), Catalog.SourceName);
	}
	const TArray<TSharedPtr<FJsonValue>>* Rows = nullptr;
	if (!Root->TryGetArrayField(TEXT("rows"), Rows) || Rows->IsEmpty())
	{
		return Fail(TEXT("no rows"));
	}
	Catalog.Stars.Reserve(Rows->Num());
	auto Optional = [](const TSharedPtr<FJsonValue>& Value, TOptional<double>& Out)
	{
		double Number = 0.0;
		if (Value->IsNull())
		{
			Out.Reset();
			return true;
		}
		if (!Value->TryGetNumber(Number) || !FMath::IsFinite(Number))
		{
			return false;
		}
		Out = Number;
		return true;
	};
	for (int32 Index = 0; Index < Rows->Num(); ++Index)
	{
		const TArray<TSharedPtr<FJsonValue>>* Cells = nullptr;
		double Hip = 0.0, Ra = 0.0, Dec = 0.0, V = 0.0;
		TOptional<double> Parallax, ParallaxError, BV, PmRa, PmDec;
		if (!(*Rows)[Index]->TryGetArray(Cells) || Cells->Num() != NumColumns || !(*Cells)[0]->TryGetNumber(Hip) || !(*Cells)[1]->TryGetNumber(Ra)
			|| !(*Cells)[2]->TryGetNumber(Dec) || !(*Cells)[3]->TryGetNumber(V) || !Optional((*Cells)[4], Parallax) || !Optional((*Cells)[5], ParallaxError)
			|| !Optional((*Cells)[6], BV) || (NumColumns == 9 && (!Optional((*Cells)[7], PmRa) || !Optional((*Cells)[8], PmDec))))
		{
			return Fail(FString::Printf(TEXT("rows[%d]: expected [hip, raDeg, decDeg, vmag, parallaxMas|null, parallaxErrorMas|null, bv|null%s]"), Index,
				NumColumns == 9 ? TEXT(", pmRaCosDecMasPerYr|null, pmDecMasPerYr|null") : TEXT("")));
		}
		// 65,000 mas/yr (65 arcsec/yr) bounds any star; Barnard's star, the fastest, moves 10,300 mas/yr.
		if ((PmRa.IsSet() && FMath::Abs(*PmRa) > 65000.0) || (PmDec.IsSet() && FMath::Abs(*PmDec) > 65000.0))
		{
			return Fail(FString::Printf(TEXT("rows[%d]: proper motion beyond 65000 mas/yr"), Index));
		}
		if (!(Hip >= 1.0) || !(Ra >= 0.0 && Ra < 360.0) || !(Dec >= -90.0 && Dec <= 90.0) || !(V >= -2.0 && V <= 15.0))
		{
			return Fail(FString::Printf(TEXT("rows[%d]: value out of range (HIP >= 1, RA [0, 360), Dec [-90, 90], V [-2, 15])"), Index));
		}
		FRueCatalogStar& Star = Catalog.Stars.AddDefaulted_GetRef();
		Star.Hip = static_cast<int32>(Hip);
		Star.RightAscensionRad = FMath::DegreesToRadians(Ra);
		Star.DeclinationRad = FMath::DegreesToRadians(Dec);
		Star.ApparentMagnitudeV = V;
		Star.bDistanceFromParallax = Parallax.IsSet() && *Parallax > 0.0;
		Star.DistancePc = Star.bDistanceFromParallax ? 1000.0 / *Parallax : FallbackDistancePc;
		Star.ParallaxErrorMas = ParallaxError;
		Star.ColorIndexBV = BV;
		if (PmRa.IsSet() && PmDec.IsSet())
		{
			constexpr double MasPerYearToRadPerS = UE_DOUBLE_PI / (180.0 * 3.6e6) / (365.25 * 86400.0);
			Star.ProperMotionRaCosDecRadPerS = *PmRa * MasPerYearToRadPerS;
			Star.ProperMotionDecRadPerS = *PmDec * MasPerYearToRadPerS;
		}
	}
	OutCatalog = MoveTemp(Catalog);
	return true;
}

bool FRueStarCatalog::LoadFile(const FString& Path, FString* OutError)
{
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *Path))
	{
		if (OutError)
		{
			*OutError = TEXT("cannot read ") + Path;
		}
		return false;
	}
	return ParseJson(Text, *this, OutError);
}

FVector3d FRueStarCatalog::IcrsPositionPcAt(const FRueCatalogStar& Star, double SecondsSinceJ2000) const
{
	return Rue::Galactic::PropagateIcrsPc(Star.RightAscensionRad, Star.DeclinationRad, Star.DistancePc, Star.ProperMotionRaCosDecRadPerS,
		Star.ProperMotionDecRadPerS, SecondsSinceJ2000 - PositionEpochSecondsSinceJ2000);
}

double FRueStarCatalog::LuminositySolarV(double ApparentMagnitudeV, double DistancePc)
{
	const double AbsoluteMagnitude = ApparentMagnitudeV - 5.0 * FMath::LogX(10.0, FMath::Max(DistancePc, 1.0e-6) / 10.0);
	return FMath::Pow(10.0, -0.4 * (AbsoluteMagnitude - 4.83));
}

FLinearColor FRueStarCatalog::ColorFromBV(const TOptional<double>& ColorIndexBV)
{
	if (!ColorIndexBV.IsSet())
	{
		return FLinearColor::White;
	}
	const double BV = FMath::Clamp(*ColorIndexBV, -0.4, 2.0);
	const double TemperatureK = 4600.0 * (1.0 / (0.92 * BV + 1.7) + 1.0 / (0.92 * BV + 0.62));
	return FLinearColor::MakeFromColorTemperature(static_cast<float>(FMath::Clamp(TemperatureK, 1000.0, 15000.0)));
}
