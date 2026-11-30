#include "Procedural/RueGenerationProfile.h"

#include "Core/RueObjectId.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	const TCHAR* const PresentationStyles[] = { TEXT("rocky"), TEXT("earthlike"), TEXT("cloudy"), TEXT("gas-giant"), TEXT("ice-giant") };

	/** Strict typed access; every problem is recorded with its JSON path. */
	class FProfileReader
	{
	public:
		explicit FProfileReader(TArray<FString>& InErrors) : Errors(InErrors) {}

		TSharedPtr<FJsonValue> Get(const FJsonObject& Object, const TCHAR* Name, const FString& Path, EJson Type, bool bRequired = true)
		{
			const TSharedPtr<FJsonValue> Value = Object.TryGetField(FStringView(Name));
			if (!Value.IsValid() || Value->Type == EJson::Null)
			{
				if (bRequired)
				{
					Errors.Add(FString::Printf(TEXT("%s.%s: required"), *Path, Name));
				}
				return nullptr;
			}
			if (Value->Type != Type)
			{
				Errors.Add(FString::Printf(TEXT("%s.%s: wrong type"), *Path, Name));
				return nullptr;
			}
			return Value;
		}

		/** Finite number within [Min, Max]. */
		double Number(const FJsonObject& Object, const TCHAR* Name, const FString& Path, double Min, double Max, double Fallback = 0.0)
		{
			const TSharedPtr<FJsonValue> Value = Get(Object, Name, Path, EJson::Number);
			if (!Value.IsValid())
			{
				return Fallback;
			}
			const double Parsed = Value->AsNumber();
			if (!FMath::IsFinite(Parsed) || Parsed < Min || Parsed > Max)
			{
				Errors.Add(FString::Printf(TEXT("%s.%s: %g is outside [%g, %g]"), *Path, Name, Parsed, Min, Max));
				return Fallback;
			}
			return Parsed;
		}

		int32 Integer(const FJsonObject& Object, const TCHAR* Name, const FString& Path, int32 Min, int32 Max)
		{
			const double Parsed = Number(Object, Name, Path, Min, Max, Min);
			if (Parsed != FMath::FloorToDouble(Parsed))
			{
				Errors.Add(FString::Printf(TEXT("%s.%s: must be an integer"), *Path, Name));
			}
			return static_cast<int32>(Parsed);
		}

		FString String(const FJsonObject& Object, const TCHAR* Name, const FString& Path, bool bRequired = true)
		{
			const TSharedPtr<FJsonValue> Value = Get(Object, Name, Path, EJson::String, bRequired);
			return Value.IsValid() ? Value->AsString() : FString();
		}

		bool Bool(const FJsonObject& Object, const TCHAR* Name, const FString& Path)
		{
			const TSharedPtr<FJsonValue> Value = Get(Object, Name, Path, EJson::Boolean);
			return Value.IsValid() && Value->AsBool();
		}

		TOptional<FColor> Color(const FJsonObject& Object, const TCHAR* Name, const FString& Path, bool bRequired = true)
		{
			const FString Text = String(Object, Name, Path, bRequired);
			if (Text.IsEmpty())
			{
				return {};
			}
			bool bValid = Text.Len() == 7 && Text[0] == TEXT('#');
			for (int32 Index = 1; bValid && Index < 7; ++Index)
			{
				bValid = FChar::IsHexDigit(Text[Index]);
			}
			if (!bValid)
			{
				Errors.Add(FString::Printf(TEXT("%s.%s: expected '#RRGGBB'"), *Path, Name));
				return {};
			}
			return FColor::FromHex(Text);
		}

		const TArray<TSharedPtr<FJsonValue>>* Array(const FJsonObject& Object, const TCHAR* Name, const FString& Path)
		{
			const TSharedPtr<FJsonValue> Value = Get(Object, Name, Path, EJson::Array);
			return Value.IsValid() ? &Value->AsArray() : nullptr;
		}

		const FJsonObject* Object(const FJsonObject& Parent, const TCHAR* Name, const FString& Path)
		{
			const TSharedPtr<FJsonValue> Value = Get(Parent, Name, Path, EJson::Object);
			return Value.IsValid() ? Value->AsObject().Get() : nullptr;
		}

		TArray<FString>& Errors;
	};

	/** Renormalises fractions in place; requires a sum within 1% of 1 (a larger difference is a data error, not rounding). */
	template <typename SpecType>
	void NormaliseFractions(TArray<SpecType>& Specs, const FString& Path, TArray<FString>& Errors)
	{
		double Sum = 0.0;
		for (const SpecType& Spec : Specs)
		{
			Sum += Spec.Fraction;
		}
		if (Specs.IsEmpty() || FMath::Abs(Sum - 1.0) > 0.01)
		{
			Errors.Add(FString::Printf(TEXT("%s: fractions must sum to 1 (+/- 0.01), got %.6f"), *Path, Sum));
			return;
		}
		for (SpecType& Spec : Specs)
		{
			Spec.Fraction /= Sum;
		}
	}

	void ReadPlanetClasses(FProfileReader& Reader, const FJsonObject& Planets, const TCHAR* Name, TArray<FRuePlanetClassSpec>& Out)
	{
		const FString Path = FString::Printf(TEXT("$.planets.%s"), Name);
		const TArray<TSharedPtr<FJsonValue>>* Items = Reader.Array(Planets, Name, TEXT("$.planets"));
		if (!Items)
		{
			return;
		}
		for (int32 Index = 0; Index < Items->Num(); ++Index)
		{
			const FString ItemPath = FString::Printf(TEXT("%s[%d]"), *Path, Index);
			if (!(*Items)[Index].IsValid() || (*Items)[Index]->Type != EJson::Object)
			{
				Reader.Errors.Add(ItemPath + TEXT(": expected an object"));
				continue;
			}
			const FJsonObject& Item = *(*Items)[Index]->AsObject();
			FRuePlanetClassSpec Spec;
			Spec.Class = Reader.String(Item, TEXT("class"), ItemPath);
			if (!Spec.Class.IsEmpty() && !FRueObjectId::IsCanonical(Spec.Class))
			{
				Reader.Errors.Add(ItemPath + TEXT(".class: must use [a-z0-9._-] (it becomes a tag)"));
			}
			Spec.Fraction = Reader.Number(Item, TEXT("fraction"), ItemPath, 0.0, 1.0);
			Spec.MassMinEarth = Reader.Number(Item, TEXT("massMinEarth"), ItemPath, 1.0e-4, 2.0e4, 1.0);
			Spec.MassMaxEarth = Reader.Number(Item, TEXT("massMaxEarth"), ItemPath, 1.0e-4, 2.0e4, 1.0);
			if (Spec.MassMinEarth >= Spec.MassMaxEarth)
			{
				Reader.Errors.Add(ItemPath + TEXT(": massMinEarth must be below massMaxEarth"));
			}
			Spec.bGiant = Reader.Bool(Item, TEXT("giant"), ItemPath);
			Spec.Style = Reader.String(Item, TEXT("style"), ItemPath);
			bool bKnownStyle = false;
			for (const TCHAR* Style : PresentationStyles)
			{
				bKnownStyle |= Spec.Style.Equals(Style, ESearchCase::CaseSensitive);
			}
			if (!bKnownStyle)
			{
				Reader.Errors.Add(ItemPath + TEXT(".style: unknown presentation style"));
			}
			Spec.Color = Reader.Color(Item, TEXT("colorSrgb"), ItemPath).Get(FColor::White);
			Spec.SecondaryColor = Reader.Color(Item, TEXT("secondaryColorSrgb"), ItemPath).Get(Spec.Color);
			Spec.AtmosphereColor = Reader.Color(Item, TEXT("atmosphereSrgb"), ItemPath, false);
			Spec.AtmosphereStrength = Reader.Number(Item, TEXT("atmosphereStrength"), ItemPath, 0.0, 1.0);
			Spec.RotationPeriodMinH = Reader.Number(Item, TEXT("rotationPeriodMinH"), ItemPath, 1.0, 1.0e5, 10.0);
			Spec.RotationPeriodMaxH = Reader.Number(Item, TEXT("rotationPeriodMaxH"), ItemPath, 1.0, 1.0e5, 100.0);
			if (Spec.RotationPeriodMinH > Spec.RotationPeriodMaxH)
			{
				Reader.Errors.Add(ItemPath + TEXT(": rotationPeriodMinH must not exceed rotationPeriodMaxH"));
			}
			Out.Add(MoveTemp(Spec));
		}
		NormaliseFractions(Out, Path, Reader.Errors);
	}
}

FString FRueGenerationProfile::Key() const
{
	FString Leaf = ProfileId;
	int32 Dot = INDEX_NONE;
	if (ProfileId.FindLastChar(TEXT('.'), Dot))
	{
		Leaf = ProfileId.Mid(Dot + 1);
	}
	return FString::Printf(TEXT("%s-v%d"), *Leaf, ProfileVersion);
}

bool Rue::Procedural::ParseProfileJson(const FString& Text, FRueGenerationProfile& OutProfile, TArray<FString>& OutErrors)
{
	const int32 ErrorsBefore = OutErrors.Num();
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
	{
		OutErrors.Add(TEXT("Not a valid JSON object."));
		return false;
	}
	FProfileReader Reader(OutErrors);
	const FString RootPath = TEXT("$");
	if (Reader.String(*Root, TEXT("schema"), RootPath) != ProfileSchemaName)
	{
		OutErrors.Add(FString::Printf(TEXT("$.schema: expected '%s'"), ProfileSchemaName));
		return false;
	}
	const int32 SchemaVersion = Reader.Integer(*Root, TEXT("schemaVersion"), RootPath, 1, 1000000);
	if (SchemaVersion > FRueGenerationProfile::SupportedSchemaVersion)
	{
		OutErrors.Add(FString::Printf(TEXT("$.schemaVersion: %d is newer than supported (%d)"), SchemaVersion, FRueGenerationProfile::SupportedSchemaVersion));
		return false;
	}

	FRueGenerationProfile Profile;
	Profile.ProfileId = Reader.String(*Root, TEXT("profileId"), RootPath);
	if (!FRueObjectId::IsCanonical(Profile.ProfileId))
	{
		OutErrors.Add(TEXT("$.profileId: must be a canonical ID"));
	}
	Profile.ProfileVersion = Reader.Integer(*Root, TEXT("profileVersion"), RootPath, 1, 1000000);
	Profile.Description = Reader.String(*Root, TEXT("description"), RootPath);
	if (const TArray<TSharedPtr<FJsonValue>>* Assumptions = Reader.Array(*Root, TEXT("assumptions"), RootPath))
	{
		for (const TSharedPtr<FJsonValue>& Item : *Assumptions)
		{
			if (Item.IsValid() && Item->Type == EJson::String)
			{
				Profile.Assumptions.Add(Item->AsString());
			}
			else
			{
				OutErrors.Add(TEXT("$.assumptions: entries must be strings"));
			}
		}
	}

	if (const FJsonObject* Stars = Reader.Object(*Root, TEXT("stars"), RootPath))
	{
		if (const TArray<TSharedPtr<FJsonValue>>* Classes = Reader.Array(*Stars, TEXT("spectralClasses"), TEXT("$.stars")))
		{
			for (int32 Index = 0; Index < Classes->Num(); ++Index)
			{
				const FString Path = FString::Printf(TEXT("$.stars.spectralClasses[%d]"), Index);
				if (!(*Classes)[Index].IsValid() || (*Classes)[Index]->Type != EJson::Object)
				{
					OutErrors.Add(Path + TEXT(": expected an object"));
					continue;
				}
				const FJsonObject& Item = *(*Classes)[Index]->AsObject();
				FRueSpectralClassSpec Spec;
				Spec.Class = Reader.String(Item, TEXT("class"), Path);
				Spec.Fraction = Reader.Number(Item, TEXT("fraction"), Path, 0.0, 1.0);
				Spec.MassMinSolar = Reader.Number(Item, TEXT("massMinSolar"), Path, 0.01, 300.0, 1.0);
				Spec.MassMaxSolar = Reader.Number(Item, TEXT("massMaxSolar"), Path, 0.01, 300.0, 1.0);
				if (Spec.MassMinSolar >= Spec.MassMaxSolar)
				{
					OutErrors.Add(Path + TEXT(": massMinSolar must be below massMaxSolar"));
				}
				Spec.ImfSlope = Reader.Number(Item, TEXT("imfSlope"), Path, -5.0, 5.0, 2.3);
				Spec.Color = Reader.Color(Item, TEXT("colorSrgb"), Path).Get(FColor::White);
				Profile.SpectralClasses.Add(MoveTemp(Spec));
			}
			NormaliseFractions(Profile.SpectralClasses, TEXT("$.stars.spectralClasses"), OutErrors);
		}
	}

	if (const FJsonObject* Planets = Reader.Object(*Root, TEXT("planets"), RootPath))
	{
		const FString P = TEXT("$.planets");
		Profile.PlanetCountMean = Reader.Number(*Planets, TEXT("countMean"), P, 0.0, 20.0);
		Profile.PlanetCountMax = Reader.Integer(*Planets, TEXT("countMax"), P, 0, 20);
		Profile.InnerEdgeMinAu = Reader.Number(*Planets, TEXT("innerEdgeMinAu"), P, 1.0e-3, 100.0, 0.04);
		Profile.InnerEdgeMaxAu = Reader.Number(*Planets, TEXT("innerEdgeMaxAu"), P, 1.0e-3, 100.0, 0.4);
		Profile.SpacingRatioMin = Reader.Number(*Planets, TEXT("spacingRatioMin"), P, 1.05, 10.0, 1.4);
		Profile.SpacingRatioMax = Reader.Number(*Planets, TEXT("spacingRatioMax"), P, 1.05, 10.0, 2.4);
		Profile.OuterLimitAu = Reader.Number(*Planets, TEXT("outerLimitAu"), P, 0.01, 1.0e5, 60.0);
		Profile.SnowLineAu = Reader.Number(*Planets, TEXT("snowLineAu"), P, 0.01, 100.0, 2.7);
		Profile.MinSeparationMutualHill = Reader.Number(*Planets, TEXT("minSeparationMutualHill"), P, 0.0, 50.0, 8.0);
		Profile.EccentricitySigma = Reader.Number(*Planets, TEXT("eccentricitySigma"), P, 0.0, 0.5);
		Profile.EccentricityMax = Reader.Number(*Planets, TEXT("eccentricityMax"), P, 0.0, 0.9);
		Profile.InclinationSigmaRad = Reader.Number(*Planets, TEXT("inclinationSigmaRad"), P, 0.0, 1.0);
		Profile.ObliquitySigmaRad = Reader.Number(*Planets, TEXT("obliquitySigmaRad"), P, 0.0, UE_DOUBLE_PI);
		Profile.RingProbabilityGiant = Reader.Number(*Planets, TEXT("ringProbabilityGiant"), P, 0.0, 1.0);
		if (Profile.InnerEdgeMinAu > Profile.InnerEdgeMaxAu || Profile.SpacingRatioMin > Profile.SpacingRatioMax)
		{
			OutErrors.Add(TEXT("$.planets: min values must not exceed max values"));
		}
		ReadPlanetClasses(Reader, *Planets, TEXT("inner"), Profile.InnerClasses);
		ReadPlanetClasses(Reader, *Planets, TEXT("outer"), Profile.OuterClasses);
	}

	if (const FJsonObject* Moons = Reader.Object(*Root, TEXT("moons"), RootPath))
	{
		Profile.MoonMeanGiant = Reader.Number(*Moons, TEXT("giantMean"), TEXT("$.moons"), 0.0, 20.0);
		Profile.MoonProbabilityRocky = Reader.Number(*Moons, TEXT("rockyProbability"), TEXT("$.moons"), 0.0, 1.0);
		Profile.MoonMax = Reader.Integer(*Moons, TEXT("max"), TEXT("$.moons"), 0, 20);
	}

	if (OutErrors.Num() > ErrorsBefore)
	{
		return false;
	}
	OutProfile = MoveTemp(Profile);
	return true;
}

bool Rue::Procedural::LoadProfileFile(const FString& Path, FRueGenerationProfile& OutProfile, TArray<FString>& OutErrors)
{
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *Path))
	{
		OutErrors.Add(TEXT("Cannot read profile ") + Path);
		return false;
	}
	return ParseProfileJson(Text, OutProfile, OutErrors);
}
