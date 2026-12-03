#include "Procedural/RueGalaxyModel.h"

#include "Astronomy/RueCelestialTypes.h"
#include "Astronomy/RueCoordinateFrames.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/FileHelper.h"
#include "Procedural/RueRandom.h"
#include "Procedural/RueStellarEvolution.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

#include <cmath>

namespace
{
	enum EGalaxyPurpose : uint64
	{
		PurposeCell = 101,
		PurposeStar = 102,
		PurposeLight = 103,
		PurposePick = 104
	};

	/** Mean of ((1 + cos x) / 2)^4 over a period: the arm shape is divided by it so the modulation averages 1. */
	constexpr double ArmShapeMean = 35.0 / 128.0;
	/** Beyond the bar's end the bulge density also falls as exp(-(d / this)^2), d the distance past the end along the bar (pc). */
	constexpr double BarEndFalloffPc = 500.0;
	/** Cells are integrated and bounded on a sub-grid with about this spacing (pc). */
	constexpr double DensitySampleSpacingPc = 50.0;
	constexpr int32 MaxDensitySamplesPerAxis = 6;
	constexpr int32 MaxRejectionAttempts = 48;
	/** StarsNear keeps a cell whose nearest point is within the radius plus this (pc), so rounding never drops a star. */
	constexpr double CellCullSlackPc = 1.0e-6;
	/**
	 * RandomStarNear: the stars wanted in one probe sphere, the bounds of its radius (pc) and the probes before giving up.
	 * Probes are used only when one holds at least PickProbeMinStars at the centre's density and its radius is at most
	 * PickProbeMaxRadiusFraction of the search radius: a probe's pick then lies in the search sphere about half the time
	 * or more, and all 24 probes miss with a chance of about 5e-8 at worst (where the density is even). Otherwise the
	 * whole sphere is listed, unless its cells could hold fewer than PickEmptySpaceStars stars in all.
	 */
	constexpr double PickProbeStars = 12.0;
	constexpr double PickProbeMinRadiusPc = 0.5;
	constexpr double PickProbeMaxRadiusPc = 8.0;
	constexpr double PickProbeMinStars = 4.0;
	constexpr double PickProbeMaxRadiusFraction = 0.25;
	constexpr int32 PickMaxProbes = 24;
	constexpr double PickEmptySpaceStars = 1.0e-6;

	// Illustrative particle colours (linear RGB): young thin disc in the arms, older thin disc, thick disc, bulge.
	const FLinearColor ArmColor(0.62f, 0.72f, 1.0f);
	const FLinearColor DiskColor(1.0f, 0.93f, 0.82f);
	const FLinearColor ThickColor(1.0f, 0.85f, 0.68f);
	const FLinearColor BulgeColor(1.0f, 0.78f, 0.55f);

	/** Strict typed JSON access; problems are recorded with their path. */
	struct FReader
	{
		TArray<FString>& Errors;

		const FJsonObject* Object(const FJsonObject& Parent, const TCHAR* Name, const FString& Path)
		{
			const TSharedPtr<FJsonValue> Value = Parent.TryGetField(FStringView(Name));
			if (!Value.IsValid() || Value->Type != EJson::Object)
			{
				Errors.Add(FString::Printf(TEXT("%s.%s: required object"), *Path, Name));
				return nullptr;
			}
			return Value->AsObject().Get();
		}

		double Number(const FJsonObject& Parent, const TCHAR* Name, const FString& Path, double Min, double Max)
		{
			const TSharedPtr<FJsonValue> Value = Parent.TryGetField(FStringView(Name));
			if (!Value.IsValid() || Value->Type != EJson::Number)
			{
				Errors.Add(FString::Printf(TEXT("%s.%s: required number"), *Path, Name));
				return Min;
			}
			const double Parsed = Value->AsNumber();
			if (!FMath::IsFinite(Parsed) || Parsed < Min || Parsed > Max)
			{
				Errors.Add(FString::Printf(TEXT("%s.%s: %g is outside [%g, %g]"), *Path, Name, Parsed, Min, Max));
				return Min;
			}
			return Parsed;
		}

		int32 Integer(const FJsonObject& Parent, const TCHAR* Name, const FString& Path, int32 Min, int32 Max)
		{
			const double Parsed = Number(Parent, Name, Path, Min, Max);
			if (Parsed != FMath::FloorToDouble(Parsed))
			{
				Errors.Add(FString::Printf(TEXT("%s.%s: must be an integer"), *Path, Name));
			}
			return static_cast<int32>(Parsed);
		}

		FString String(const FJsonObject& Parent, const TCHAR* Name, const FString& Path)
		{
			const TSharedPtr<FJsonValue> Value = Parent.TryGetField(FStringView(Name));
			if (!Value.IsValid() || Value->Type != EJson::String || Value->AsString().TrimStartAndEnd().IsEmpty())
			{
				Errors.Add(FString::Printf(TEXT("%s.%s: required non-empty string"), *Path, Name));
				return FString();
			}
			return Value->AsString();
		}
	};

	/** Integral of m^-Alpha over [A, B]. */
	double PowerLawIntegral(double A, double B, double Alpha)
	{
		if (!(B > A))
		{
			return 0.0;
		}
		if (FMath::IsNearlyEqual(Alpha, 1.0))
		{
			return std::log(B / A);
		}
		return (std::pow(B, 1.0 - Alpha) - std::pow(A, 1.0 - Alpha)) / (1.0 - Alpha);
	}

	/** Mass (Msun) whose zero-age luminosity is L, by bisection in log mass (the relation increases with mass). */
	double MassForLuminosity(double LuminositySolar, double MinMass, double MaxMass)
	{
		double Lo = std::log(MinMass), Hi = std::log(MaxMass);
		for (int32 Iteration = 0; Iteration < 200; ++Iteration)
		{
			const double Mid = 0.5 * (Lo + Hi);
			if (Rue::Procedural::MainSequenceLuminositySolar(std::exp(Mid)) < LuminositySolar)
			{
				Lo = Mid;
			}
			else
			{
				Hi = Mid;
			}
		}
		return std::exp(0.5 * (Lo + Hi));
	}

	FString SignedText(int32 Value)
	{
		return Value < 0 ? FString::Printf(TEXT("n%lld"), -static_cast<int64>(Value)) : FString::Printf(TEXT("%d"), Value);
	}

	bool ParseSigned(const FString& Text, int32& Out)
	{
		const bool bNegative = Text.StartsWith(TEXT("n"));
		const FString Digits = bNegative ? Text.Mid(1) : Text;
		if (Digits.IsEmpty() || Digits.Len() > 9)
		{
			return false;
		}
		for (const TCHAR Character : Digits)
		{
			if (!FChar::IsDigit(Character))
			{
				return false;
			}
		}
		Out = FCString::Atoi(*Digits) * (bNegative ? -1 : 1);
		return true;
	}

	/** Standard normal deviate (Box-Muller; uses two uniforms). */
	double Gaussian(FRueRandom& Random)
	{
		const double U1 = FMath::Max(Random.Uniform(), 1.0e-300);
		const double U2 = Random.Uniform();
		return std::sqrt(-2.0 * std::log(U1)) * std::cos(UE_DOUBLE_TWO_PI * U2);
	}

	/** Distance (pc) along one axis from CoordinatePc to the slab of cell Index, [Index, Index + 1) * EdgePc; 0 inside it. */
	double AxisGapPc(int32 Index, double EdgePc, double CoordinatePc)
	{
		const double Lo = Index * EdgePc, Hi = (Index + 1) * EdgePc;
		return CoordinatePc < Lo ? Lo - CoordinatePc : (CoordinatePc > Hi ? CoordinatePc - Hi : 0.0);
	}

	/** Display name of a galaxy star, from its system seed. */
	FString StarName(uint64 SystemSeed)
	{
		return FString::Printf(TEXT("PS-%07llX"), SystemSeed >> 36);
	}
}

FString FRueGalaxyProfile::Key() const
{
	FString Leaf = ProfileId;
	int32 Dot = INDEX_NONE;
	if (ProfileId.FindLastChar(TEXT('.'), Dot))
	{
		Leaf = ProfileId.Mid(Dot + 1);
	}
	return FString::Printf(TEXT("%s-v%d"), *Leaf, ProfileVersion);
}

double Rue::Galaxy::VisibilityDistancePc(double LuminositySolar, double LimitingMagnitude)
{
	if (!(LuminositySolar > 0.0))
	{
		return 0.0;
	}
	const double AbsoluteMagnitude = SunBolometricMagnitude - 2.5 * std::log10(LuminositySolar);
	return 10.0 * std::pow(10.0, (LimitingMagnitude - AbsoluteMagnitude) / 5.0);
}

const TCHAR* Rue::Galaxy::PopulationName(ERueGalaxyPopulation Population)
{
	switch (Population)
	{
	case ERueGalaxyPopulation::Giant:
		return TEXT("red giants");
	case ERueGalaxyPopulation::WhiteDwarf:
		return TEXT("white dwarfs");
	default:
		return TEXT("main sequence");
	}
}

TCHAR Rue::Galaxy::PopulationIdLetter(ERueGalaxyPopulation Population)
{
	switch (Population)
	{
	case ERueGalaxyPopulation::Giant:
		return TEXT('g');
	case ERueGalaxyPopulation::WhiteDwarf:
		return TEXT('w');
	default:
		return TEXT('b');
	}
}

bool Rue::Galaxy::ApplyRealSkyAvailability(FRueGalaxyProfile& Profile, bool bRealCatalogLoaded)
{
	if (bRealCatalogLoaded || !(Profile.RealSkyLimitingMagnitude > 0.0))
	{
		return false;
	}
	// Filtering never changes cell indices, so the stars kept this way have the IDs they have with the real sky.
	Profile.RealSkyLimitingMagnitude = 0.0;
	return true;
}

namespace
{
	/** "evolvedStars" (M11): the population model, the white-dwarf cooling rows and the giant luminosity function. */
	void ParseEvolvedStars(const FJsonObject& Section, FRueEvolvedStarsProfile& Out, FReader& Reader, TArray<FString>& Errors)
	{
		const FString Path = TEXT("$.evolvedStars");
		if (const FJsonObject* Model = Reader.Object(Section, TEXT("model"), Path))
		{
			const FString ModelPath = Path + TEXT(".model");
			struct FField { const TCHAR* Name; double* Target; double Min; double Max; };
			const FField Fields[] = {
				{ TEXT("imfSlope"), &Out.ImfSlope, 1.0, 4.0 },
				{ TEXT("diskAgeGyr"), &Out.DiskAgeGyr, 1.0, 20.0 },
				{ TEXT("sunMainSequenceLifetimeGyr"), &Out.SunMainSequenceLifetimeGyr, 5.0, 15.0 },
				{ TEXT("postMainSequenceLifetimeFraction"), &Out.PostMainSequenceLifetimeFraction, 0.01, 0.5 },
				{ TEXT("maxWhiteDwarfProgenitorMassSolar"), &Out.MaxWhiteDwarfProgenitorMassSolar, 2.0, 12.0 },
				{ TEXT("initialFinalMassSlope"), &Out.InitialFinalMassSlope, 0.0, 0.3 },
				{ TEXT("initialFinalMassInterceptSolar"), &Out.InitialFinalMassInterceptSolar, 0.2, 0.8 },
				{ TEXT("chandrasekharMassSolar"), &Out.ChandrasekharMassSolar, 1.3, 1.5 },
				{ TEXT("whiteDwarfLocalDensityPerPc3"), &Out.WhiteDwarfLocalDensityPerPc3, 0.0, 0.1 },
				{ TEXT("giantEngulfmentStellarRadii"), &Out.GiantEngulfmentStellarRadii, 1.0, 10.0 },
				{ TEXT("whiteDwarfClearedRadiusAu"), &Out.WhiteDwarfClearedRadiusAu, 0.0, 20.0 },
			};
			for (const FField& Field : Fields)
			{
				const FString FieldPath = FString::Printf(TEXT("%s.%s"), *ModelPath, Field.Name);
				if (const FJsonObject* Entry = Reader.Object(*Model, Field.Name, ModelPath))
				{
					FRueGalaxyParameter& Parameter = Out.Parameters.AddDefaulted_GetRef();
					Parameter.Name = Field.Name;
					Parameter.Value = Reader.Number(*Entry, TEXT("value"), FieldPath, Field.Min, Field.Max);
					Parameter.Unit = Reader.String(*Entry, TEXT("unit"), FieldPath);
					Parameter.Classification = Reader.String(*Entry, TEXT("classification"), FieldPath);
					Parameter.Source = Reader.String(*Entry, TEXT("source"), FieldPath);
					*Field.Target = Parameter.Value;
					ERueClassification Parsed;
					if (!Rue::TryParseClassification(Parameter.Classification, Parsed) || Parsed == ERueClassification::Procedural)
					{
						Errors.Add(FieldPath + TEXT(".classification: must be observed, derived, approximate or fictional"));
					}
				}
			}
			const double MaxFinalMass = Out.InitialFinalMassSlope * Out.MaxWhiteDwarfProgenitorMassSolar + Out.InitialFinalMassInterceptSolar;
			if (MaxFinalMass >= Out.ChandrasekharMassSolar)
			{
				Errors.Add(FString::Printf(TEXT("%s: the initial-final mass relation reaches %g Msun, above the Chandrasekhar mass"), *ModelPath, MaxFinalMass));
			}
		}
		auto ArrayField = [&Errors](const FJsonObject& Parent, const TCHAR* Name, const FString& At) -> const TArray<TSharedPtr<FJsonValue>>*
		{
			const TSharedPtr<FJsonValue> Value = Parent.TryGetField(FStringView(Name));
			if (!Value.IsValid() || Value->Type != EJson::Array)
			{
				Errors.Add(FString::Printf(TEXT("%s.%s: required array"), *At, Name));
				return nullptr;
			}
			return &Value->AsArray();
		};
		if (const FJsonObject* Cooling = Reader.Object(Section, TEXT("whiteDwarfCooling"), Path))
		{
			const FString CoolingPath = Path + TEXT(".whiteDwarfCooling");
			Out.CoolingMassSolar = Reader.Number(*Cooling, TEXT("massSolar"), CoolingPath, 0.4, 1.2);
			if (const TArray<TSharedPtr<FJsonValue>>* Rows = ArrayField(*Cooling, TEXT("rows"), CoolingPath))
			{
				for (int32 Index = 0; Index < Rows->Num(); ++Index)
				{
					const FString RowPath = FString::Printf(TEXT("%s.rows[%d]"), *CoolingPath, Index);
					const TSharedPtr<FJsonValue>& Value = (*Rows)[Index];
					if (!Value.IsValid() || Value->Type != EJson::Object)
					{
						Errors.Add(RowPath + TEXT(": must be an object"));
						continue;
					}
					FRueWhiteDwarfCoolingRow Row;
					Row.AgeGyr = Reader.Number(*Value->AsObject(), TEXT("ageGyr"), RowPath, 1.0e-6, 20.0);
					Row.LogLuminositySolar = Reader.Number(*Value->AsObject(), TEXT("logLuminositySolar"), RowPath, -8.0, 4.0);
					Row.LogSurfaceGravityCgs = Reader.Number(*Value->AsObject(), TEXT("logSurfaceGravityCgs"), RowPath, 5.0, 10.0);
					if (!Out.Cooling.IsEmpty() && (Row.AgeGyr <= Out.Cooling.Last().AgeGyr || Row.LogLuminositySolar >= Out.Cooling.Last().LogLuminositySolar))
					{
						Errors.Add(RowPath + TEXT(": ages must increase and luminosities fall from row to row"));
					}
					Out.Cooling.Add(Row);
				}
				if (Out.Cooling.Num() < 2)
				{
					Errors.Add(CoolingPath + TEXT(".rows: at least two rows"));
				}
			}
		}
		if (const FJsonObject* Function = Reader.Object(Section, TEXT("giantLuminosityFunction"), Path))
		{
			const FString FunctionPath = Path + TEXT(".giantLuminosityFunction");
			const double Width = Reader.Number(*Function, TEXT("binWidthDex"), FunctionPath, 0.01, 1.0);
			if (const TArray<TSharedPtr<FJsonValue>>* Bins = ArrayField(*Function, TEXT("bins"), FunctionPath))
			{
				for (int32 Index = 0; Index < Bins->Num(); ++Index)
				{
					const FString BinPath = FString::Printf(TEXT("%s.bins[%d]"), *FunctionPath, Index);
					const TSharedPtr<FJsonValue>& Value = (*Bins)[Index];
					if (!Value.IsValid() || Value->Type != EJson::Object)
					{
						Errors.Add(BinPath + TEXT(": must be an object"));
						continue;
					}
					const FJsonObject& Object = *Value->AsObject();
					FRueGiantLuminosityBin Bin;
					Bin.Index = Reader.Integer(Object, TEXT("index"), BinPath, -40, 40);
					Bin.LogLuminosityMinSolar = Reader.Number(Object, TEXT("logLuminosityMinSolar"), BinPath, -5.0, 8.0);
					Bin.LogLuminosityMaxSolar = Reader.Number(Object, TEXT("logLuminosityMaxSolar"), BinPath, -5.0, 8.0);
					Bin.DensityPerPc3 = Reader.Number(Object, TEXT("densityPerPc3"), BinPath, 1.0e-12, 0.1);
					Bin.Stars = Reader.Integer(Object, TEXT("stars"), BinPath, 1, 1000000);
					Bin.LogTemperatureMeanK = Reader.Number(Object, TEXT("logTemperatureMeanK"), BinPath, 3.3, 4.3);
					Bin.LogTemperatureSigma = Reader.Number(Object, TEXT("logTemperatureSigma"), BinPath, 0.0, 0.3);
					if (FMath::Abs(Bin.LogLuminosityMinSolar - Bin.Index * Width) > 1.0e-6 || FMath::Abs(Bin.LogLuminosityMaxSolar - (Bin.Index + 1) * Width) > 1.0e-6)
					{
						Errors.Add(BinPath + TEXT(": bounds must be index x binWidthDex and (index + 1) x binWidthDex"));
					}
					if (!Out.GiantBins.IsEmpty() && Bin.Index <= Out.GiantBins.Last().Index)
					{
						Errors.Add(BinPath + TEXT(": bin indices must increase"));
					}
					Out.GiantBins.Add(Bin);
				}
			}
		}
	}
}

bool Rue::Galaxy::ParseProfileJson(const FString& Text, FRueGalaxyProfile& OutProfile, TArray<FString>& OutErrors)
{
	const int32 ErrorsBefore = OutErrors.Num();
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
	{
		OutErrors.Add(TEXT("Not a valid JSON object."));
		return false;
	}
	FReader Reader{ OutErrors };
	const FString RootPath = TEXT("$");
	if (Reader.String(*Root, TEXT("schema"), RootPath) != ProfileSchemaName)
	{
		OutErrors.Add(FString::Printf(TEXT("$.schema: expected '%s'"), ProfileSchemaName));
		return false;
	}
	const int32 SchemaVersion = Reader.Integer(*Root, TEXT("schemaVersion"), RootPath, 1, 1000000);
	if (SchemaVersion > FRueGalaxyProfile::SupportedSchemaVersion)
	{
		OutErrors.Add(FString::Printf(TEXT("$.schemaVersion: %d is newer than supported (%d)"), SchemaVersion, FRueGalaxyProfile::SupportedSchemaVersion));
		return false;
	}

	FRueGalaxyProfile Profile;
	Profile.ProfileId = Reader.String(*Root, TEXT("profileId"), RootPath);
	Profile.ProfileVersion = Reader.Integer(*Root, TEXT("profileVersion"), RootPath, 1, 1000000);
	Profile.Description = Reader.String(*Root, TEXT("description"), RootPath);
	FRueObjectId KeyCheck;
	if (!Profile.ProfileId.IsEmpty() && !FRueObjectId::TryParse(FString::Printf(TEXT("proc.%s"), *Profile.Key()), KeyCheck))
	{
		OutErrors.Add(TEXT("$.profileId: does not give an ID-safe key"));
	}

	if (const FJsonObject* Structure = Reader.Object(*Root, TEXT("structure"), RootPath))
	{
		const FString Path = TEXT("$.structure");
		struct FField { const TCHAR* Name; double* Target; double Min; double Max; };
		const FField Fields[] = {
			{ TEXT("galacticCentreDistancePc"), &Profile.CentreDistancePc, 6000.0, 10000.0 },
			{ TEXT("sunHeightPc"), &Profile.SunHeightPc, -100.0, 100.0 },
			{ TEXT("localSystemDensityPerPc3"), &Profile.LocalSystemDensityPerPc3, 1.0e-3, 10.0 },
			{ TEXT("thinDiskScaleLengthPc"), &Profile.ThinDiskScaleLengthPc, 500.0, 10000.0 },
			{ TEXT("thinDiskScaleHeightPc"), &Profile.ThinDiskScaleHeightPc, 20.0, 3000.0 },
			{ TEXT("thickDiskScaleLengthPc"), &Profile.ThickDiskScaleLengthPc, 500.0, 10000.0 },
			{ TEXT("thickDiskScaleHeightPc"), &Profile.ThickDiskScaleHeightPc, 20.0, 5000.0 },
			{ TEXT("thickDiskLocalDensityRatio"), &Profile.ThickDiskLocalDensityRatio, 0.0, 1.0 },
			{ TEXT("bulgeFraction"), &Profile.BulgeFraction, 0.0, 0.9 },
			{ TEXT("barHalfLengthPc"), &Profile.BarHalfLengthPc, 100.0, 20000.0 },
			{ TEXT("barAngleDeg"), &Profile.BarAngleDeg, 0.0, 90.0 },
			{ TEXT("barScaleHeightPc"), &Profile.BarScaleHeightPc, 10.0, 3000.0 },
			{ TEXT("diskOuterRadiusPc"), &Profile.DiskOuterRadiusPc, 1000.0, 100000.0 },
		};
		for (const FField& Field : Fields)
		{
			const FString FieldPath = FString::Printf(TEXT("%s.%s"), *Path, Field.Name);
			if (const FJsonObject* Entry = Reader.Object(*Structure, Field.Name, Path))
			{
				FRueGalaxyParameter& Parameter = Profile.Parameters.AddDefaulted_GetRef();
				Parameter.Name = Field.Name;
				Parameter.Value = Reader.Number(*Entry, TEXT("value"), FieldPath, Field.Min, Field.Max);
				Parameter.Unit = Reader.String(*Entry, TEXT("unit"), FieldPath);
				Parameter.Classification = Reader.String(*Entry, TEXT("classification"), FieldPath);
				Parameter.Source = Reader.String(*Entry, TEXT("source"), FieldPath);
				*Field.Target = Parameter.Value;
				ERueClassification Parsed;
				if (!Rue::TryParseClassification(Parameter.Classification, Parsed) || Parsed == ERueClassification::Procedural)
				{
					OutErrors.Add(FieldPath + TEXT(".classification: must be observed, derived, approximate or fictional"));
				}
			}
		}
	}
	if (const FJsonObject* Arms = Reader.Object(*Root, TEXT("spiralArms"), RootPath))
	{
		const FString Path = TEXT("$.spiralArms");
		Profile.ArmCount = Reader.Integer(*Arms, TEXT("count"), Path, 0, 8);
		Profile.ArmPitchDeg = Reader.Number(*Arms, TEXT("pitchDeg"), Path, 1.0, 45.0);
		Profile.ArmAmplitude = Reader.Number(*Arms, TEXT("amplitude"), Path, 0.0, 1.0);
	}
	if (const FJsonObject* Population = Reader.Object(*Root, TEXT("population"), RootPath))
	{
		const FString Path = TEXT("$.population");
		const double Seed = Reader.Number(*Population, TEXT("seed"), Path, 0.0, 9007199254740991.0);
		if (Seed != FMath::FloorToDouble(Seed))
		{
			OutErrors.Add(Path + TEXT(".seed: must be an integer"));
		}
		Profile.Seed = static_cast<uint64>(Seed);
		Profile.LimitingMagnitude = Reader.Number(*Population, TEXT("limitingMagnitude"), Path, 0.0, 15.0);
		Profile.MaxGenerationRadiusPc = Reader.Number(*Population, TEXT("maxGenerationRadiusPc"), Path, 10.0, 20000.0);
		Profile.MinCellEdgePc = Reader.Number(*Population, TEXT("minCellEdgePc"), Path, 0.1, 1000.0);
		Profile.ProximityRadiusPc = Reader.Number(*Population, TEXT("proximityRadiusPc"), Path, 0.1, 100.0);
		Profile.SunExclusionRadiusPc = Reader.Number(*Population, TEXT("sunExclusionRadiusPc"), Path, 0.0, 10.0);
		if (Population->HasField(TEXT("realSkyLimitingMagnitude")))
		{
			Profile.RealSkyLimitingMagnitude = Reader.Number(*Population, TEXT("realSkyLimitingMagnitude"), Path, 0.0, 15.0);
		}
		Profile.IntegratedLightParticles = Reader.Integer(*Population, TEXT("integratedLightParticles"), Path, 1000, 2000000);
	}
	if (Root->HasField(TEXT("evolvedStars")))
	{
		if (const FJsonObject* Evolved = Reader.Object(*Root, TEXT("evolvedStars"), RootPath))
		{
			ParseEvolvedStars(*Evolved, Profile.Evolved, Reader, OutErrors);
		}
	}
	if (OutErrors.Num() == ErrorsBefore)
	{
		if (Profile.DiskOuterRadiusPc <= 2.0 * Profile.ThinDiskScaleLengthPc)
		{
			OutErrors.Add(TEXT("$.structure.diskOuterRadiusPc: must exceed twice the thin-disc scale length"));
		}
		if (Profile.ProximityRadiusPc > Profile.MaxGenerationRadiusPc)
		{
			OutErrors.Add(TEXT("$.population.proximityRadiusPc: must not exceed maxGenerationRadiusPc"));
		}
		if (Profile.BarHalfLengthPc >= Profile.CentreDistancePc)
		{
			OutErrors.Add(TEXT("$.structure.barHalfLengthPc: must be smaller than the centre distance"));
		}
	}
	if (OutErrors.Num() != ErrorsBefore)
	{
		return false;
	}
	OutProfile = MoveTemp(Profile);
	return true;
}

bool Rue::Galaxy::LoadProfileFile(const FString& Path, FRueGalaxyProfile& OutProfile, TArray<FString>& OutErrors)
{
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *Path))
	{
		OutErrors.Add(TEXT("Cannot read galaxy profile ") + Path);
		return false;
	}
	return ParseProfileJson(Text, OutProfile, OutErrors);
}

// --- Model ------------------------------------------------------------------------------------------

bool FRueGalaxyModel::Initialize(const FRueGalaxyProfile& InGalaxy, const FRueGenerationProfile& InStars, const FVector3d& InSunPositionPc, FString* OutError)
{
	bValid = false;
	Galaxy = InGalaxy;
	Stars = InStars;
	SunPositionPc = InSunPositionPc;
	Bands.Reset();
	auto Fail = [OutError](const FString& Message)
	{
		if (OutError)
		{
			*OutError = Message;
		}
		return false;
	};
	if (Stars.SpectralClasses.IsEmpty() || !(Galaxy.ThinDiskScaleLengthPc > 0.0) || !(Galaxy.LocalSystemDensityPerPc3 > 0.0)
		|| !Rue::Coordinates::IsFinite(SunPositionPc))
	{
		return Fail(TEXT("Galaxy model: incomplete profiles or invalid Sun position."));
	}

	// Spiral pattern: psi = m (phi - ln(R / Rref) / tan(pitch)) - phase, with the Sun where the modulation equals its mean.
	ArmReferenceRadiusPc = FMath::Max(FVector2d(SunPositionPc.X, SunPositionPc.Y).Size(), 1.0);
	const double SunAzimuth = std::atan2(SunPositionPc.Y, SunPositionPc.X);
	const double PsiAtSun = std::acos(2.0 * std::pow(ArmShapeMean, 0.25) - 1.0);
	ArmPhaseRad = Galaxy.ArmCount * SunAzimuth - PsiAtSun;

	// Normalisation: thin + thick equal the sourced local system density at the Sun (arm factor 1 there).
	const double SunR = ArmReferenceRadiusPc;
	const double SunZ = std::abs(SunPositionPc.Z);
	const double F = Galaxy.ThickDiskLocalDensityRatio;
	const double ThinLocal = Galaxy.LocalSystemDensityPerPc3 / (1.0 + F);
	const double ThickLocal = Galaxy.LocalSystemDensityPerPc3 * F / (1.0 + F);
	ThinNorm = ThinLocal / (std::exp(-SunR / Galaxy.ThinDiskScaleLengthPc) * std::exp(-SunZ / Galaxy.ThinDiskScaleHeightPc));
	ThickNorm = ThickLocal / (std::exp(-SunR / Galaxy.ThickDiskScaleLengthPc) * std::exp(-SunZ / Galaxy.ThickDiskScaleHeightPc));
	auto DiskArea = [this](double ScaleLength)
	{
		const double X = Galaxy.DiskOuterRadiusPc / ScaleLength;
		return UE_DOUBLE_TWO_PI * ScaleLength * ScaleLength * (1.0 - std::exp(-X) * (1.0 + X));
	};
	ThinSystems = ThinNorm * DiskArea(Galaxy.ThinDiskScaleLengthPc) * 2.0 * Galaxy.ThinDiskScaleHeightPc;
	ThickSystems = ThickNorm * DiskArea(Galaxy.ThickDiskScaleLengthPc) * 2.0 * Galaxy.ThickDiskScaleHeightPc;
	BulgeSystems = Galaxy.BulgeFraction / (1.0 - Galaxy.BulgeFraction) * (ThinSystems + ThickSystems);

	// Bar/bulge: exponential ellipsoid (illustrative shape) along the bar, near end in the first Galactic quadrant.
	BarA = Galaxy.BarHalfLengthPc / 4.0;
	BarB = 0.4 * BarA;
	BarC = 2.0 * Galaxy.BarScaleHeightPc;
	BulgeNorm = BulgeSystems / (8.0 * UE_DOUBLE_PI * BarA * BarB * BarC);
	const double BarAngle = FMath::DegreesToRadians(Galaxy.BarAngleDeg);
	BarAxis = FVector3d(-std::cos(BarAngle), std::sin(BarAngle), 0.0);
	BarSide = FVector3d(0.0, 0.0, 1.0).Cross(BarAxis);

	// Mean luminosity per system and the luminosity bands, from the star profile's class mixture.
	double MassMin = TNumericLimits<double>::Max(), MassMax = 0.0;
	MeanLuminositySolar = 0.0;
	for (const FRueSpectralClassSpec& Spec : Stars.SpectralClasses)
	{
		MassMin = FMath::Min(MassMin, Spec.MassMinSolar);
		MassMax = FMath::Max(MassMax, Spec.MassMaxSolar);
		constexpr int32 Steps = 2048;
		const double LogA = std::log(Spec.MassMinSolar), LogB = std::log(Spec.MassMaxSolar);
		double Weighted = 0.0, Norm = 0.0;
		for (int32 Step = 0; Step < Steps; ++Step)
		{
			const double M = std::exp(LogA + (LogB - LogA) * (Step + 0.5) / Steps);
			const double W = std::pow(M, -Spec.ImfSlope) * M; // dN/dlnM
			Weighted += W * Rue::Procedural::MainSequenceLuminositySolar(M);
			Norm += W;
		}
		MeanLuminositySolar += Spec.Fraction * (Norm > 0.0 ? Weighted / Norm : 0.0);
	}
	const int32 FirstExponent = FMath::FloorToInt(std::log10(Rue::Procedural::MainSequenceLuminositySolar(MassMin)));
	const int32 LastExponent = FMath::FloorToInt(std::log10(Rue::Procedural::MainSequenceLuminositySolar(MassMax)) - 1.0e-12);
	for (int32 Exponent = FirstExponent; Exponent <= LastExponent; ++Exponent)
	{
		FRueGalaxyBand Band;
		Band.Exponent = Exponent;
		Band.LuminosityMinSolar = std::pow(10.0, Exponent);
		Band.LuminosityMaxSolar = std::pow(10.0, Exponent + 1);
		const double BandMassMin = Exponent == FirstExponent ? MassMin : MassForLuminosity(Band.LuminosityMinSolar, 0.5 * MassMin, 2.0 * MassMax);
		const double BandMassMax = Exponent == LastExponent ? MassMax : MassForLuminosity(Band.LuminosityMaxSolar, 0.5 * MassMin, 2.0 * MassMax);
		for (const FRueSpectralClassSpec& Spec : Stars.SpectralClasses)
		{
			const double A = FMath::Max(Spec.MassMinSolar, BandMassMin);
			const double B = FMath::Min(Spec.MassMaxSolar, BandMassMax);
			const double ClassIntegral = PowerLawIntegral(Spec.MassMinSolar, Spec.MassMaxSolar, Spec.ImfSlope);
			const double Weight = (B > A && ClassIntegral > 0.0) ? Spec.Fraction * PowerLawIntegral(A, B, Spec.ImfSlope) / ClassIntegral : 0.0;
			Band.ClassWeights.Add(Weight);
			Band.ClassMassMinSolar.Add(A);
			Band.ClassMassMaxSolar.Add(FMath::Max(A, B));
			Band.Fraction += Weight;
		}
		if (!(Band.Fraction > 0.0))
		{
			continue;
		}
		Band.GenerationRadiusPc = FMath::Clamp(Rue::Galaxy::VisibilityDistancePc(Band.LuminosityMaxSolar, Galaxy.LimitingMagnitude),
			Galaxy.ProximityRadiusPc, Galaxy.MaxGenerationRadiusPc);
		Band.CellEdgePc = FMath::Max(Galaxy.MinCellEdgePc, Band.GenerationRadiusPc / 2.5);
		Bands.Add(MoveTemp(Band));
	}
	if (Bands.IsEmpty())
	{
		return Fail(TEXT("Galaxy model: no luminosity band has any stars."));
	}
	GiantMassWeights.Reset();
	GiantMassMinSolar.Reset();
	GiantMassMaxSolar.Reset();
	if (Galaxy.Evolved.IsEnabled())
	{
		AddEvolvedBands();
	}
	bValid = true;
	return true;
}

void FRueGalaxyModel::FinishBand(FRueGalaxyBand& Band) const
{
	Band.GenerationRadiusPc = FMath::Clamp(Rue::Galaxy::VisibilityDistancePc(Band.LuminosityMaxSolar, Galaxy.LimitingMagnitude),
		Galaxy.ProximityRadiusPc, Galaxy.MaxGenerationRadiusPc);
	Band.CellEdgePc = FMath::Max(Galaxy.MinCellEdgePc, Band.GenerationRadiusPc / 2.5);
}

void FRueGalaxyModel::AddEvolvedBands()
{
	const FRueEvolvedStarsProfile& Evolved = Galaxy.Evolved;
	const double Local = Galaxy.LocalSystemDensityPerPc3;

	// Red giants: one band per 0.25-dex bin of the local luminosity function, with the bin's own visibility radius.
	const Rue::Evolution::FRueMassCells GiantCells = Rue::Evolution::GiantProgenitorCells(Evolved);
	if (GiantCells.Total() > 0.0)
	{
		GiantMassWeights = GiantCells.Weights;
		GiantMassMinSolar = GiantCells.MinSolar;
		GiantMassMaxSolar = GiantCells.MaxSolar;
		for (int32 BinIndex = 0; BinIndex < Evolved.GiantBins.Num(); ++BinIndex)
		{
			const FRueGiantLuminosityBin& Bin = Evolved.GiantBins[BinIndex];
			FRueGalaxyBand Band;
			Band.Population = ERueGalaxyPopulation::Giant;
			Band.Exponent = Bin.Index;
			Band.GiantBin = BinIndex;
			Band.LuminosityMinSolar = std::pow(10.0, Bin.LogLuminosityMinSolar);
			Band.LuminosityMaxSolar = std::pow(10.0, Bin.LogLuminosityMaxSolar);
			Band.Fraction = Bin.DensityPerPc3 / Local;
			FinishBand(Band);
			Bands.Add(MoveTemp(Band));
		}
	}

	// White dwarfs: luminosity decades, each with the progenitor masses that give its luminosities today.
	if (Evolved.WhiteDwarfLocalDensityPerPc3 > 0.0 && Evolved.Cooling.Num() >= 2)
	{
		const double All = Rue::Evolution::WhiteDwarfProgenitorCells(Evolved, -100.0, 100.0).Total();
		for (int32 Exponent = -8; Exponent <= 4 && All > 0.0; ++Exponent)
		{
			Rue::Evolution::FRueMassCells Cells = Rue::Evolution::WhiteDwarfProgenitorCells(Evolved, Exponent, Exponent + 1);
			const double Share = Cells.Total() / All;
			if (!(Share > 0.0))
			{
				continue;
			}
			FRueGalaxyBand Band;
			Band.Population = ERueGalaxyPopulation::WhiteDwarf;
			Band.Exponent = Exponent;
			Band.LuminosityMinSolar = std::pow(10.0, Exponent);
			Band.LuminosityMaxSolar = std::pow(10.0, Exponent + 1);
			Band.Fraction = Evolved.WhiteDwarfLocalDensityPerPc3 * Share / Local;
			Band.ProgenitorWeights = MoveTemp(Cells.Weights);
			Band.ProgenitorMassMinSolar = MoveTemp(Cells.MinSolar);
			Band.ProgenitorMassMaxSolar = MoveTemp(Cells.MaxSolar);
			FinishBand(Band);
			Bands.Add(MoveTemp(Band));
		}
	}
}

double FRueGalaxyModel::GetPopulationFraction(ERueGalaxyPopulation Population) const
{
	double Sum = 0.0;
	for (const FRueGalaxyBand& Band : Bands)
	{
		Sum += Band.Population == Population ? Band.Fraction : 0.0;
	}
	return Sum;
}

FString FRueGalaxyModel::BandKey(int32 BandIndex) const
{
	if (!Bands.IsValidIndex(BandIndex))
	{
		return FString();
	}
	return FString::Chr(Rue::Galaxy::PopulationIdLetter(Bands[BandIndex].Population)) + SignedText(Bands[BandIndex].Exponent);
}

double FRueGalaxyModel::ArmFactor(double CylindricalRadiusPc, double AzimuthRad) const
{
	if (Galaxy.ArmCount <= 0 || Galaxy.ArmAmplitude <= 0.0 || CylindricalRadiusPc <= 1.0)
	{
		return 1.0;
	}
	// The arms start outside the bar: the modulation grows from 0 at 60% of the bar half-length to full at its end.
	const double Ramp = FMath::SmoothStep(0.6 * Galaxy.BarHalfLengthPc, Galaxy.BarHalfLengthPc, CylindricalRadiusPc);
	const double Amplitude = Galaxy.ArmAmplitude * Ramp;
	if (Amplitude <= 0.0)
	{
		return 1.0;
	}
	const double Pitch = FMath::DegreesToRadians(Galaxy.ArmPitchDeg);
	const double Psi = Galaxy.ArmCount * (AzimuthRad - std::log(CylindricalRadiusPc / ArmReferenceRadiusPc) / std::tan(Pitch)) - ArmPhaseRad;
	const double Shape = std::pow(0.5 * (1.0 + std::cos(Psi)), 4.0);
	return (1.0 - Amplitude) + Amplitude * Shape / ArmShapeMean;
}

double FRueGalaxyModel::ThinDiskDensity(const FVector3d& P) const
{
	const double R = FVector2d(P.X, P.Y).Size();
	if (R > Galaxy.DiskOuterRadiusPc)
	{
		return 0.0;
	}
	return ThinNorm * std::exp(-R / Galaxy.ThinDiskScaleLengthPc) * std::exp(-std::abs(P.Z) / Galaxy.ThinDiskScaleHeightPc) * ArmFactor(R, std::atan2(P.Y, P.X));
}

double FRueGalaxyModel::ThickDiskDensity(const FVector3d& P) const
{
	const double R = FVector2d(P.X, P.Y).Size();
	if (R > Galaxy.DiskOuterRadiusPc)
	{
		return 0.0;
	}
	return ThickNorm * std::exp(-R / Galaxy.ThickDiskScaleLengthPc) * std::exp(-std::abs(P.Z) / Galaxy.ThickDiskScaleHeightPc);
}

double FRueGalaxyModel::BulgeDensity(const FVector3d& P) const
{
	const double Along = P.Dot(BarAxis);
	const double Across = P.Dot(BarSide);
	const double R = std::sqrt(FMath::Square(Along / BarA) + FMath::Square(Across / BarB) + FMath::Square(P.Z / BarC));
	double Density = BulgeNorm * std::exp(-R);
	const double Beyond = std::abs(Along) - Galaxy.BarHalfLengthPc;
	if (Beyond > 0.0)
	{
		Density *= std::exp(-FMath::Square(Beyond / BarEndFalloffPc));
	}
	return Density;
}

double FRueGalaxyModel::DensityPerPc3(const FVector3d& P) const
{
	return ThinDiskDensity(P) + ThickDiskDensity(P) + BulgeDensity(P);
}

double FRueGalaxyModel::DensityBoundPerPc3(const FVector3d& P, double RadiusPc) const
{
	// Within the sphere the cylindrical radius, the height and the distance along the bar are at least the centre's less
	// the radius, and the bar's ellipsoidal radius (a norm) at least the centre's less the radius over the bar's shortest
	// scale. Every component falls with them, and the spiral modulation is at most its crest.
	const double ReachPc = FMath::Max(RadiusPc, 0.0);
	const double CylindricalPc = FMath::Max(0.0, FVector2d(P.X, P.Y).Size() - ReachPc);
	const double HeightPc = FMath::Max(0.0, std::abs(P.Z) - ReachPc);
	double Bound = 0.0;
	if (CylindricalPc <= Galaxy.DiskOuterRadiusPc)
	{
		const double ArmCrest = FMath::Max(1.0, (1.0 - Galaxy.ArmAmplitude) + Galaxy.ArmAmplitude / ArmShapeMean);
		Bound += ThinNorm * std::exp(-CylindricalPc / Galaxy.ThinDiskScaleLengthPc) * std::exp(-HeightPc / Galaxy.ThinDiskScaleHeightPc) * ArmCrest;
		Bound += ThickNorm * std::exp(-CylindricalPc / Galaxy.ThickDiskScaleLengthPc) * std::exp(-HeightPc / Galaxy.ThickDiskScaleHeightPc);
	}
	const double Along = P.Dot(BarAxis);
	const double BarRadius = std::sqrt(FMath::Square(Along / BarA) + FMath::Square(P.Dot(BarSide) / BarB) + FMath::Square(P.Z / BarC));
	const double BeyondBarEndPc = FMath::Max(0.0, std::abs(Along) - ReachPc - Galaxy.BarHalfLengthPc);
	return Bound + BulgeNorm * std::exp(-FMath::Max(0.0, BarRadius - ReachPc / FMath::Min3(BarA, BarB, BarC))) * std::exp(-FMath::Square(BeyondBarEndPc / BarEndFalloffPc));
}

void FRueGalaxyModel::CellsAround(int32 BandIndex, const FVector3d& CameraPc, TArray<FIntVector>& OutCells) const
{
	OutCells.Reset();
	if (!Bands.IsValidIndex(BandIndex))
	{
		return;
	}
	const FRueGalaxyBand& Band = Bands[BandIndex];
	const double Edge = Band.CellEdgePc;
	const double Radius = Band.GenerationRadiusPc;
	const FIntVector Lo(FMath::FloorToInt((CameraPc.X - Radius) / Edge), FMath::FloorToInt((CameraPc.Y - Radius) / Edge), FMath::FloorToInt((CameraPc.Z - Radius) / Edge));
	const FIntVector Hi(FMath::FloorToInt((CameraPc.X + Radius) / Edge), FMath::FloorToInt((CameraPc.Y + Radius) / Edge), FMath::FloorToInt((CameraPc.Z + Radius) / Edge));
	for (int32 X = Lo.X; X <= Hi.X; ++X)
	{
		const double GapX = AxisGapPc(X, Edge, CameraPc.X);
		for (int32 Y = Lo.Y; Y <= Hi.Y; ++Y)
		{
			const double GapY = AxisGapPc(Y, Edge, CameraPc.Y);
			for (int32 Z = Lo.Z; Z <= Hi.Z; ++Z)
			{
				const double GapZ = AxisGapPc(Z, Edge, CameraPc.Z);
				if (GapX * GapX + GapY * GapY + GapZ * GapZ <= Radius * Radius)
				{
					OutCells.Emplace(X, Y, Z);
				}
			}
		}
	}
}

double FRueGalaxyModel::ExpectedStars(const FRueGalaxyCellKey& Key) const
{
	if (!bValid || !Bands.IsValidIndex(Key.Band))
	{
		return 0.0;
	}
	const FRueGalaxyBand& Band = Bands[Key.Band];
	const double Edge = Band.CellEdgePc;
	const int32 Samples = FMath::Clamp(FMath::CeilToInt(Edge / DensitySampleSpacingPc), 1, MaxDensitySamplesPerAxis);
	const FVector3d Min = FVector3d(Key.Cell.X, Key.Cell.Y, Key.Cell.Z) * Edge;
	const double Step = Edge / Samples;
	double Sum = 0.0;
	for (int32 I = 0; I < Samples; ++I)
	{
		for (int32 J = 0; J < Samples; ++J)
		{
			for (int32 K = 0; K < Samples; ++K)
			{
				Sum += DensityPerPc3(Min + FVector3d(I + 0.5, J + 0.5, K + 0.5) * Step);
			}
		}
	}
	return Band.Fraction * Sum * Step * Step * Step;
}

double FRueGalaxyModel::CellDensityBound(const FRueGalaxyCellKey& Key) const
{
	const double Edge = Bands[Key.Band].CellEdgePc;
	const int32 Samples = FMath::Clamp(FMath::CeilToInt(Edge / DensitySampleSpacingPc), 1, MaxDensitySamplesPerAxis);
	const FVector3d Min = FVector3d(Key.Cell.X, Key.Cell.Y, Key.Cell.Z) * Edge;
	TArray<double> ZValues;
	for (int32 K = 0; K <= Samples; ++K)
	{
		ZValues.Add(Min.Z + Edge * K / Samples);
	}
	if (Min.Z < 0.0 && Min.Z + Edge > 0.0)
	{
		ZValues.Add(0.0); // the vertical profiles peak at the mid-plane
	}
	double Bound = 0.0;
	for (int32 I = 0; I <= Samples; ++I)
	{
		for (int32 J = 0; J <= Samples; ++J)
		{
			for (const double Z : ZValues)
			{
				Bound = FMath::Max(Bound, DensityPerPc3(FVector3d(Min.X + Edge * I / Samples, Min.Y + Edge * J / Samples, Z)));
			}
		}
	}
	const FBox3d Box(Min, Min + FVector3d(Edge));
	if (Box.IsInside(FVector3d::ZeroVector))
	{
		Bound = FMath::Max(Bound, DensityPerPc3(FVector3d::ZeroVector)); // the bulge peaks at the centre
	}
	return Bound * 1.25;
}

uint64 FRueGalaxyModel::CellHash(const FRueGalaxyCellKey& Key) const
{
	const int32 Exponent = Bands.IsValidIndex(Key.Band) ? Bands[Key.Band].Exponent : Key.Band;
	uint64 Hash = FRueRandom::Mix(static_cast<uint64>(static_cast<uint32>(Exponent)) + 0x9E3779B97F4A7C15ull);
	if (Bands.IsValidIndex(Key.Band) && Bands[Key.Band].Population != ERueGalaxyPopulation::MainSequence)
	{
		// Evolved populations (M11) get their own streams; main-sequence hashes are unchanged.
		Hash = FRueRandom::Mix(Hash ^ (static_cast<uint64>(Bands[Key.Band].Population) << 56) ^ 0xD1B54A32D192ED03ull);
	}
	Hash = FRueRandom::Mix(Hash ^ static_cast<uint64>(static_cast<uint32>(Key.Cell.X)));
	Hash = FRueRandom::Mix(Hash ^ (static_cast<uint64>(static_cast<uint32>(Key.Cell.Y)) << 21));
	Hash = FRueRandom::Mix(Hash ^ (static_cast<uint64>(static_cast<uint32>(Key.Cell.Z)) << 42));
	return Hash;
}

FVector3d FRueGalaxyModel::SampleInCell(const FRueGalaxyCellKey& Key, FRueRandom& Random, double DensityBound) const
{
	const double Edge = Bands[Key.Band].CellEdgePc;
	const FVector3d Min = FVector3d(Key.Cell.X, Key.Cell.Y, Key.Cell.Z) * Edge;
	FVector3d Candidate = Min;
	for (int32 Attempt = 0; Attempt < MaxRejectionAttempts; ++Attempt)
	{
		const double X = Random.Uniform(), Y = Random.Uniform(), Z = Random.Uniform();
		Candidate = Min + FVector3d(X, Y, Z) * Edge;
		if (!(DensityBound > 0.0) || Random.Uniform() * DensityBound <= DensityPerPc3(Candidate))
		{
			break;
		}
	}
	return Candidate;
}

void FRueGalaxyModel::GenerateCell(const FRueGalaxyCellKey& Key, TArray<FRueGalaxyStar>& OutStars, bool bWithIdentity) const
{
	OutStars.Reset();
	if (!bValid || !Bands.IsValidIndex(Key.Band))
	{
		return;
	}
	const FRueGalaxyBand& Band = Bands[Key.Band];
	const uint64 Hash = CellHash(Key);
	FRueRandom CountRandom(FRueRandom::DeriveSeed(Galaxy.Seed, PurposeCell, Hash));
	const double Lambda = ExpectedStars(Key);
	if (!(Lambda > 0.0))
	{
		return;
	}
	int32 Count = 0;
	if (Lambda < 64.0)
	{
		Count = CountRandom.PoissonTruncated(Lambda, MaxStarsPerCell);
	}
	else
	{
		// Normal approximation of the Poisson count for large means.
		Count = FMath::Clamp(FMath::RoundToInt(Lambda + std::sqrt(Lambda) * Gaussian(CountRandom)), 0, MaxStarsPerCell);
	}
	if (Count == 0)
	{
		return;
	}
	const double Bound = CellDensityBound(Key);
	const double ExclusionSq = FMath::Square(Galaxy.SunExclusionRadiusPc);
	OutStars.Reserve(Count);
	for (int32 Index = 0; Index < Count; ++Index)
	{
		// One independent stream per star: the cap or a skipped star never shifts the others.
		FRueRandom Random(FRueRandom::DeriveSeed(Galaxy.Seed ^ Hash, PurposeStar, static_cast<uint64>(Index)));
		const FVector3d Position = SampleInCell(Key, Random, Bound);
		int32 ClassIndex = INDEX_NONE;
		Rue::Procedural::FRueGeneratedStar Generated;
		if (Band.Population == ERueGalaxyPopulation::MainSequence)
		{
			ClassIndex = Random.Weighted(Band.ClassWeights);
			const FRueSpectralClassSpec& Spec = Stars.SpectralClasses[ClassIndex];
			const double Mass = Random.PowerLaw(Band.ClassMassMinSolar[ClassIndex], Band.ClassMassMaxSolar[ClassIndex], Spec.ImfSlope);
			Generated = Rue::Procedural::MakeStar(Stars, ClassIndex, Mass);
		}
		else
		{
			// Evolved stars (M11): class letter and colour from the main-sequence class of equal temperature.
			Generated = Band.Population == ERueGalaxyPopulation::Giant
				? Rue::Evolution::SampleGiant(Galaxy.Evolved, Galaxy.Evolved.GiantBins[Band.GiantBin], GiantMassMinSolar, GiantMassMaxSolar, GiantMassWeights, Random)
				: Rue::Evolution::SampleWhiteDwarf(Galaxy.Evolved, Band.ProgenitorMassMinSolar, Band.ProgenitorMassMaxSolar, Band.ProgenitorWeights,
					std::log10(Band.LuminosityMinSolar), std::log10(Band.LuminosityMaxSolar), Random);
			ClassIndex = Rue::Procedural::SpectralClassForTemperature(Stars, Generated.TemperatureK);
			if (Band.Population == ERueGalaxyPopulation::Giant)
			{
				Generated.SpectralClass = (Stars.SpectralClasses.IsValidIndex(ClassIndex) ? Stars.SpectralClasses[ClassIndex].Class : FString(TEXT("?"))) + TEXT(" III");
			}
		}
		const uint64 SystemSeed = FRueRandom::Mix(Random.NextUInt64());
		if ((Position - SunPositionPc).SizeSquared() < ExclusionSq)
		{
			continue; // the Sun's neighbourhood keeps only the real Sun
		}
		FRueGalaxyStar& Star = OutStars.AddDefaulted_GetRef();
		Star.Cell = Key;
		Star.Index = Index;
		if (bWithIdentity)
		{
			Star.Id = MakeStarId(Key, Index);
			Star.Name = StarName(SystemSeed);
		}
		Star.PositionPc = Position;
		Star.SystemSeed = SystemSeed;
		Star.ClassIndex = ClassIndex;
		Star.Star = MoveTemp(Generated);
		Star.Color = Stars.SpectralClasses.IsValidIndex(ClassIndex) ? Stars.SpectralClasses[ClassIndex].Color : FColor::White;
	}
}

void FRueGalaxyModel::StarsNear(const FVector3d& CenterPc, double RadiusPc, TArray<FRueGalaxyStar>& OutStars) const
{
	OutStars.Reset();
	if (!bValid || !(RadiusPc > 0.0))
	{
		return;
	}
	const double RadiusSq = RadiusPc * RadiusPc;
	const double CullSq = FMath::Square(RadiusPc + CellCullSlackPc);
	TArray<FRueGalaxyStar> CellStars;
	for (int32 BandIndex = 0; BandIndex < Bands.Num(); ++BandIndex)
	{
		const double Edge = Bands[BandIndex].CellEdgePc;
		const FIntVector Lo(FMath::FloorToInt((CenterPc.X - RadiusPc) / Edge), FMath::FloorToInt((CenterPc.Y - RadiusPc) / Edge), FMath::FloorToInt((CenterPc.Z - RadiusPc) / Edge));
		const FIntVector Hi(FMath::FloorToInt((CenterPc.X + RadiusPc) / Edge), FMath::FloorToInt((CenterPc.Y + RadiusPc) / Edge), FMath::FloorToInt((CenterPc.Z + RadiusPc) / Edge));
		for (int32 X = Lo.X; X <= Hi.X; ++X)
		{
			const double GapX = AxisGapPc(X, Edge, CenterPc.X);
			for (int32 Y = Lo.Y; Y <= Hi.Y; ++Y)
			{
				const double GapY = AxisGapPc(Y, Edge, CenterPc.Y);
				for (int32 Z = Lo.Z; Z <= Hi.Z; ++Z)
				{
					// Cells in the corners of the bounding cube lie wholly outside the sphere and hold none of its stars.
					const double GapZ = AxisGapPc(Z, Edge, CenterPc.Z);
					if (GapX * GapX + GapY * GapY + GapZ * GapZ > CullSq)
					{
						continue;
					}
					// The ID and name strings are made only for the stars kept (most stars of a large cell lie outside).
					const FRueGalaxyCellKey Key{ BandIndex, FIntVector(X, Y, Z) };
					GenerateCell(Key, CellStars, false);
					for (FRueGalaxyStar& Star : CellStars)
					{
						if ((Star.PositionPc - CenterPc).SizeSquared() <= RadiusSq && !IsReplacedByRealSky(Star))
						{
							Star.Id = MakeStarId(Key, Star.Index);
							Star.Name = StarName(Star.SystemSeed);
							OutStars.Add(MoveTemp(Star));
						}
					}
				}
			}
		}
	}
	OutStars.Sort([&CenterPc](const FRueGalaxyStar& A, const FRueGalaxyStar& B)
	{
		return (A.PositionPc - CenterPc).SizeSquared() < (B.PositionPc - CenterPc).SizeSquared();
	});
}

bool FRueGalaxyModel::RandomStarNear(const FVector3d& CenterPc, double RadiusPc, uint64 Seed, FRueGalaxyStar& OutStar, const FRueObjectId& ExcludeId) const
{
	if (!bValid || !(RadiusPc > 0.0) || !Rue::Coordinates::IsFinite(CenterPc))
	{
		return false;
	}
	// Empty space (far above the disc, beyond its edge): when the cells StarsNear would generate could hold fewer than
	// PickEmptySpaceStars stars in all, listing them would find none (but for that chance). A band's cells there lie
	// within the sphere grown by the cull slack and a cell diagonal, fill at most a cube of 2 (RadiusPc + edge) a side,
	// and expect the band's fraction of the density integrated over them.
	double StarsPerSystem = 0.0;
	double CellStarsBound = 0.0;
	for (const FRueGalaxyBand& Band : Bands)
	{
		StarsPerSystem += Band.Fraction;
		const double CellReachPc = RadiusPc + CellCullSlackPc + UE_DOUBLE_SQRT_3 * Band.CellEdgePc;
		CellStarsBound += Band.Fraction * FMath::Cube(2.0 * (RadiusPc + Band.CellEdgePc)) * DensityBoundPerPc3(CenterPc, CellReachPc);
	}
	if (CellStarsBound < PickEmptySpaceStars)
	{
		return false;
	}
	FRueRandom Random(FRueRandom::DeriveSeed(Seed, PurposePick));
	// Probe spheres hold about PickProbeStars stars at the density of the centre (systems times stars per system).
	const double StarsPerPc3 = DensityPerPc3(CenterPc) * StarsPerSystem;
	const double WantedRadiusPc = StarsPerPc3 > 0.0 ? std::cbrt(3.0 * PickProbeStars / (4.0 * UE_DOUBLE_PI * StarsPerPc3)) : PickProbeMaxRadiusPc;
	const double ProbeRadiusPc = FMath::Clamp(WantedRadiusPc, PickProbeMinRadiusPc, PickProbeMaxRadiusPc);
	const double StarsPerProbe = StarsPerPc3 * (4.0 / 3.0) * UE_DOUBLE_PI * FMath::Cube(ProbeRadiusPc);
	if (StarsPerProbe >= PickProbeMinStars && ProbeRadiusPc <= PickProbeMaxRadiusFraction * RadiusPc)
	{
		// Probe centres are uniform in the sphere grown by the probe radius, so every star within RadiusPc is probed equally
		// often. The pick is among all the probe's stars, and one outside RadiusPc (or excluded) means another probe: dropping
		// those first would favour the stars near the surface, whose probes reach past it and hold fewer candidates.
		const double ReachPc = RadiusPc + ProbeRadiusPc;
		const double RadiusSq = RadiusPc * RadiusPc;
		TArray<FRueGalaxyStar> InProbe;
		for (int32 Attempt = 0; Attempt < PickMaxProbes; ++Attempt)
		{
			const double CosTheta = Random.Range(-1.0, 1.0);
			const double SinTheta = std::sqrt(FMath::Max(0.0, 1.0 - CosTheta * CosTheta));
			const double Phi = Random.Range(-UE_DOUBLE_PI, UE_DOUBLE_PI);
			const double ProbeDistancePc = ReachPc * std::cbrt(Random.Uniform());
			const FVector3d ProbeCenterPc = CenterPc + FVector3d(SinTheta * std::cos(Phi), SinTheta * std::sin(Phi), CosTheta) * ProbeDistancePc;
			StarsNear(ProbeCenterPc, ProbeRadiusPc, InProbe);
			if (InProbe.IsEmpty())
			{
				continue;
			}
			FRueGalaxyStar& Pick = InProbe[FMath::Min(static_cast<int32>(Random.Uniform() * InProbe.Num()), InProbe.Num() - 1)];
			if ((Pick.PositionPc - CenterPc).SizeSquared() <= RadiusSq && Pick.Id != ExcludeId)
			{
				OutStar = MoveTemp(Pick);
				return true;
			}
		}
		return false; // every probe missed (see PickProbeMinStars: about 5e-8 at worst)
	}
	// Sparse stars (a few kiloparsecs above the disc, near its edge), or a search sphere hardly larger than a probe: small
	// probes could all miss the few stars there, so list the sphere and pick one uniformly. Its cells set the cost (about
	// 410,000 at 50 pc), not its stars.
	TArray<FRueGalaxyStar> InSphere;
	StarsNear(CenterPc, RadiusPc, InSphere);
	InSphere.RemoveAll([&ExcludeId](const FRueGalaxyStar& Star) { return Star.Id == ExcludeId; });
	if (InSphere.IsEmpty())
	{
		return false;
	}
	OutStar = MoveTemp(InSphere[FMath::Min(static_cast<int32>(Random.Uniform() * InSphere.Num()), InSphere.Num() - 1)]);
	return true;
}

FString FRueGalaxyModel::GetIdPrefix() const
{
	return FString::Printf(TEXT("proc.%s"), *Galaxy.Key());
}

FRueObjectId FRueGalaxyModel::MakeStarId(const FRueGalaxyCellKey& Key, int32 Index) const
{
	FRueObjectId Id;
	if (Bands.IsValidIndex(Key.Band))
	{
		FRueObjectId::TryParse(FString::Printf(TEXT("%s.%s.c%s_%s_%s.k%d"), *GetIdPrefix(), *BandKey(Key.Band),
			*SignedText(Key.Cell.X), *SignedText(Key.Cell.Y), *SignedText(Key.Cell.Z), Index), Id);
	}
	return Id;
}

bool FRueGalaxyModel::TryParseStarId(const FRueObjectId& Id, FRueGalaxyCellKey& OutKey, int32& OutIndex) const
{
	const FString& Text = Id.ToString();
	const FString Prefix = GetIdPrefix() + TEXT(".");
	if (!bValid || !Text.StartsWith(Prefix, ESearchCase::CaseSensitive))
	{
		return false;
	}
	TArray<FString> Parts;
	Text.Mid(Prefix.Len()).ParseIntoArray(Parts, TEXT("."), false);
	if (Parts.Num() != 3 || Parts[0].Len() < 2 || !Parts[1].StartsWith(TEXT("c")) || !Parts[2].StartsWith(TEXT("k")))
	{
		return false;
	}
	ERueGalaxyPopulation Population = ERueGalaxyPopulation::MainSequence;
	if (Parts[0][0] == Rue::Galaxy::PopulationIdLetter(ERueGalaxyPopulation::Giant))
	{
		Population = ERueGalaxyPopulation::Giant;
	}
	else if (Parts[0][0] == Rue::Galaxy::PopulationIdLetter(ERueGalaxyPopulation::WhiteDwarf))
	{
		Population = ERueGalaxyPopulation::WhiteDwarf;
	}
	else if (Parts[0][0] != Rue::Galaxy::PopulationIdLetter(ERueGalaxyPopulation::MainSequence))
	{
		return false;
	}
	int32 Exponent = 0;
	if (!ParseSigned(Parts[0].Mid(1), Exponent))
	{
		return false;
	}
	const int32 BandIndex = Bands.IndexOfByPredicate([Exponent, Population](const FRueGalaxyBand& Band) { return Band.Population == Population && Band.Exponent == Exponent; });
	TArray<FString> Coordinates;
	Parts[1].Mid(1).ParseIntoArray(Coordinates, TEXT("_"), false);
	FIntVector Cell = FIntVector::ZeroValue;
	int32 Index = 0;
	if (BandIndex == INDEX_NONE || Coordinates.Num() != 3 || !ParseSigned(Coordinates[0], Cell.X) || !ParseSigned(Coordinates[1], Cell.Y)
		|| !ParseSigned(Coordinates[2], Cell.Z) || !ParseSigned(Parts[2].Mid(1), Index) || Index < 0)
	{
		return false;
	}
	const FRueGalaxyCellKey Key{ BandIndex, Cell };
	if (MakeStarId(Key, Index) != Id)
	{
		return false; // not in canonical form (e.g. leading zeros)
	}
	OutKey = Key;
	OutIndex = Index;
	return true;
}

bool FRueGalaxyModel::FindStar(const FRueObjectId& Id, FRueGalaxyStar& OutStar) const
{
	FRueGalaxyCellKey Key;
	int32 Index = 0;
	if (!TryParseStarId(Id, Key, Index))
	{
		return false;
	}
	TArray<FRueGalaxyStar> CellStars;
	GenerateCell(Key, CellStars);
	for (FRueGalaxyStar& Star : CellStars)
	{
		if (Star.Index == Index)
		{
			if (IsReplacedByRealSky(Star))
			{
				return false;
			}
			OutStar = MoveTemp(Star);
			return true;
		}
	}
	return false;
}

bool FRueGalaxyModel::IsReplacedByRealSky(const FRueGalaxyStar& Star) const
{
	if (!(Galaxy.RealSkyLimitingMagnitude > 0.0))
	{
		return false;
	}
	const double DistancePc = FVector3d::Distance(Star.PositionPc, SunPositionPc);
	return DistancePc < Rue::Galaxy::VisibilityDistancePc(Star.Star.LuminositySolar, Galaxy.RealSkyLimitingMagnitude);
}

Rue::Procedural::FRueGeneratedSystem FRueGalaxyModel::GenerateSystemFor(const FRueGalaxyStar& Star) const
{
	const FString Placement = FString::Printf(TEXT("star %s of the procedural galaxy (%s %s, profile %s v%d) at galactocentric (%.4f, %.4f, %.4f) pc"),
		*Star.Id.ToString(), Rue::Galaxy::GeneratorName, Rue::Galaxy::GeneratorVersion, *Galaxy.ProfileId, Galaxy.ProfileVersion,
		Star.PositionPc.X, Star.PositionPc.Y, Star.PositionPc.Z);
	return Rue::Procedural::GenerateSystemAroundStar(Stars, Star.SystemSeed, Star.Star, Star.Id, Star.Name, Placement);
}

void FRueGalaxyModel::GenerateIntegratedLight(TArray<FRueGalaxyParticle>& OutParticles) const
{
	OutParticles.Reset();
	if (!bValid)
	{
		return;
	}
	const int32 Count = Galaxy.IntegratedLightParticles;
	OutParticles.Reserve(Count);
	FRueRandom Random(FRueRandom::DeriveSeed(Galaxy.Seed, PurposeLight));
	const double Total = GetTotalSystems();
	const double SystemsPerParticle = Total / Count;
	const double LuminosityPerParticle = SystemsPerParticle * MeanLuminositySolar;
	const double ThinShare = ThinSystems / Total;
	const double ThickShare = ThickSystems / Total;
	const double MaxArm = (1.0 - Galaxy.ArmAmplitude) + Galaxy.ArmAmplitude / ArmShapeMean;
	const double Outer = Galaxy.DiskOuterRadiusPc;

	auto DiskRadius = [&Random, Outer](double ScaleLength)
	{
		// Surface density ~ exp(-R/h): R follows a Gamma(2, h) law, truncated at the disc edge.
		double R = Outer;
		for (int32 Attempt = 0; Attempt < 64 && R >= Outer; ++Attempt)
		{
			R = -ScaleLength * std::log(FMath::Max(Random.Uniform() * Random.Uniform(), 1.0e-300));
		}
		return FMath::Min(R, Outer * 0.999);
	};
	auto Laplace = [&Random](double ScaleHeight)
	{
		const double Sign = Random.Uniform() < 0.5 ? -1.0 : 1.0;
		return Sign * -ScaleHeight * std::log(FMath::Max(Random.Uniform(), 1.0e-300));
	};

	for (int32 Index = 0; Index < Count; ++Index)
	{
		const double Pick = Random.Uniform();
		FVector3d Position;
		FLinearColor Color;
		if (Pick < ThinShare)
		{
			const double R = DiskRadius(Galaxy.ThinDiskScaleLengthPc);
			double Phi = 0.0;
			for (int32 Attempt = 0; Attempt < 64; ++Attempt)
			{
				Phi = Random.Range(-UE_DOUBLE_PI, UE_DOUBLE_PI);
				if (Random.Uniform() * MaxArm <= ArmFactor(R, Phi))
				{
					break;
				}
			}
			Position = FVector3d(R * std::cos(Phi), R * std::sin(Phi), Laplace(Galaxy.ThinDiskScaleHeightPc));
			Color = ArmFactor(R, Phi) > 1.6 ? ArmColor : DiskColor;
		}
		else if (Pick < ThinShare + ThickShare)
		{
			const double R = DiskRadius(Galaxy.ThickDiskScaleLengthPc);
			const double Phi = Random.Range(-UE_DOUBLE_PI, UE_DOUBLE_PI);
			Position = FVector3d(R * std::cos(Phi), R * std::sin(Phi), Laplace(Galaxy.ThickDiskScaleHeightPc));
			Color = ThickColor;
		}
		else
		{
			// Exponential ellipsoid: radius ~ Gamma(3, 1) in scaled units, isotropic direction, truncated beyond the bar end.
			for (int32 Attempt = 0; Attempt < 16; ++Attempt)
			{
				const double Radius = -std::log(FMath::Max(Random.Uniform() * Random.Uniform() * Random.Uniform(), 1.0e-300));
				const double CosTheta = Random.Range(-1.0, 1.0);
				const double SinTheta = std::sqrt(FMath::Max(0.0, 1.0 - CosTheta * CosTheta));
				const double Phi = Random.Range(-UE_DOUBLE_PI, UE_DOUBLE_PI);
				const double Along = BarA * Radius * SinTheta * std::cos(Phi);
				Position = BarAxis * Along + BarSide * (BarB * Radius * SinTheta * std::sin(Phi)) + FVector3d(0.0, 0.0, BarC * Radius * CosTheta);
				if (std::abs(Along) <= Galaxy.BarHalfLengthPc)
				{
					break;
				}
			}
			Color = BulgeColor;
		}
		// Blob size: twice the radius of the volume holding this particle's share of systems at the local
		// density, so neighbouring blobs overlap into a smooth glow.
		const double Density = FMath::Max(DensityPerPc3(Position), 1.0e-12);
		const double Radius = 2.0 * std::cbrt(3.0 * SystemsPerParticle / (4.0 * UE_DOUBLE_PI * Density));
		FRueGalaxyParticle& Particle = OutParticles.AddDefaulted_GetRef();
		Particle.PositionPc = Position;
		Particle.LuminositySolar = LuminosityPerParticle;
		Particle.RadiusPc = FMath::Clamp(Radius, 30.0, 1500.0);
		Particle.Color = Color;
	}
}
