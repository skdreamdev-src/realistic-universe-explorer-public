#include "Catalog/RueCatalogParser.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

FString FRueCatalogDiagnostic::ToString() const
{
	return FString::Printf(TEXT("%s: %s [%s] %s"),
		Severity == ERueDiagnosticSeverity::Error ? TEXT("ERROR") : TEXT("WARNING"),
		*SourceLabel, *JsonPath, *Message);
}

int32 FRueCatalogParseResult::NumErrors() const
{
	int32 Count = 0;
	for (const FRueCatalogDiagnostic& Diagnostic : Diagnostics)
	{
		Count += Diagnostic.Severity == ERueDiagnosticSeverity::Error ? 1 : 0;
	}
	return Count;
}

int32 FRueCatalogParseResult::NumWarnings() const
{
	return Diagnostics.Num() - NumErrors();
}

namespace
{
	enum class EPresence : uint8 { Required, Optional };

	const TCHAR* const RootKeys[] = {
		TEXT("schemaVersion"), TEXT("datasetId"), TEXT("classification"), TEXT("description"),
		TEXT("epoch"), TEXT("source"), TEXT("objects"), TEXT("notes") };

	const TCHAR* const ObjectKeys[] = {
		TEXT("id"), TEXT("name"), TEXT("objectType"), TEXT("parentId"), TEXT("classification"),
		TEXT("source"), TEXT("dataVersion"), TEXT("tags"), TEXT("massKg"), TEXT("meanRadiusM"),
		TEXT("semiMajorAxisM"), TEXT("orbitalPeriodS"), TEXT("eccentricity") };

	const TCHAR* const ProvenanceKeys[] = {
		TEXT("sourceName"), TEXT("sourceIdentifier"), TEXT("sourceUrl"), TEXT("retrievalDate"),
		TEXT("license"), TEXT("originalUnit"), TEXT("referenceFrame"), TEXT("referenceEpoch"),
		TEXT("transformationNotes"), TEXT("uncertainty") };

	// Schema v2 additions.
	const TCHAR* const RootKeysV2[] = { TEXT("generator"), TEXT("externalParents") };
	const TCHAR* const ObjectKeysV2[] = {
		TEXT("gravitationalParameterM3S2"), TEXT("radii"), TEXT("orbit"), TEXT("rotation"), TEXT("rings"), TEXT("presentation"),
		TEXT("astrometry"), TEXT("photometry"), TEXT("morphology"), TEXT("temperature"), TEXT("stateVector") };
	// M8 blocks.
	const TCHAR* const TemperatureKeys[] = { TEXT("meanK"), TEXT("kind"), TEXT("classification"), TEXT("source") };
	const TCHAR* const StateVectorKeys[] = {
		TEXT("epochSecondsSinceJ2000"), TEXT("referenceFrame"), TEXT("center"), TEXT("positionM"), TEXT("velocityMPerS"), TEXT("systemGravitationalParameterM3S2"),
		TEXT("classification"), TEXT("source") };
	// M7 blocks for objects outside the star system (ADR-025).
	const TCHAR* const AstrometryKeys[] = {
		TEXT("referenceFrame"), TEXT("rightAscensionRad"), TEXT("declinationRad"), TEXT("distanceM"), TEXT("distanceUncertaintyM"),
		TEXT("properMotionRaCosDecRadPerS"), TEXT("properMotionDecRadPerS"), TEXT("positionEpochSecondsSinceJ2000"),
		TEXT("classification"), TEXT("source") };
	const TCHAR* const PhotometryKeys[] = { TEXT("apparentMagnitudeV"), TEXT("classification"), TEXT("source") };
	const TCHAR* const MorphologyKeys[] = {
		TEXT("model"), TEXT("angularMajorAxisRad"), TEXT("angularMinorAxisRad"), TEXT("positionAngleRad"), TEXT("visualRadiusM"),
		TEXT("classification"), TEXT("source") };
	const TCHAR* const GeneratorKeys[] = { TEXT("script"), TEXT("version") };
	const TCHAR* const RadiiKeys[] = { TEXT("equatorialAM"), TEXT("equatorialBM"), TEXT("polarM") };
	const TCHAR* const OrbitKeys[] = {
		TEXT("model"), TEXT("referenceFrame"), TEXT("epochSecondsSinceJ2000"), TEXT("semiMajorAxisM"), TEXT("eccentricity"),
		TEXT("inclinationRad"), TEXT("longitudeOfAscendingNodeRad"), TEXT("argumentOfPeriapsisRad"), TEXT("meanAnomalyAtEpochRad"),
		TEXT("meanMotionRadPerS"), TEXT("semiMajorAxisRateMPerS"), TEXT("eccentricityRatePerS"), TEXT("inclinationRateRadPerS"),
		TEXT("longitudeOfAscendingNodeRateRadPerS"), TEXT("argumentOfPeriapsisRateRadPerS"), TEXT("validFromSecondsSinceJ2000"),
		TEXT("validToSecondsSinceJ2000"), TEXT("classification"), TEXT("source") };
	const TCHAR* const RotationKeys[] = {
		TEXT("model"), TEXT("referenceFrame"), TEXT("epochSecondsSinceJ2000"), TEXT("poleRightAscensionRad"),
		TEXT("poleRightAscensionRateRadPerS"), TEXT("poleDeclinationRad"), TEXT("poleDeclinationRateRadPerS"),
		TEXT("primeMeridianRad"), TEXT("rotationRateRadPerS"), TEXT("periodicTerms"), TEXT("validFromSecondsSinceJ2000"),
		TEXT("validToSecondsSinceJ2000"), TEXT("classification"), TEXT("source") };
	const TCHAR* const PeriodicTermKeys[] = {
		TEXT("phaseRad"), TEXT("phaseRateRadPerS"), TEXT("phaseQuadraticRadPerS2"), TEXT("raAmplitudeRad"), TEXT("decAmplitudeRad"), TEXT("pmAmplitudeRad") };
	const TCHAR* const RingKeys[] = { TEXT("innerRadiusM"), TEXT("outerRadiusM"), TEXT("bands"), TEXT("classification"), TEXT("source") };
	const TCHAR* const RingBandKeys[] = { TEXT("name"), TEXT("innerRadiusM"), TEXT("outerRadiusM") };
	const TCHAR* const PresentationKeys[] = {
		TEXT("style"), TEXT("colorSrgb"), TEXT("secondaryColorSrgb"), TEXT("atmosphereSrgb"), TEXT("atmosphereStrength"), TEXT("classification") };

	struct FStyleName { ERuePresentationStyle Style; const TCHAR* Name; };
	constexpr FStyleName StyleNames[] = {
		{ ERuePresentationStyle::Rocky, TEXT("rocky") }, { ERuePresentationStyle::EarthLike, TEXT("earthlike") },
		{ ERuePresentationStyle::Cloudy, TEXT("cloudy") }, { ERuePresentationStyle::GasGiant, TEXT("gas-giant") },
		{ ERuePresentationStyle::IceGiant, TEXT("ice-giant") }, { ERuePresentationStyle::Star, TEXT("star") } };

	const TCHAR* JsonTypeName(EJson Type)
	{
		switch (Type)
		{
		case EJson::Null: return TEXT("null");
		case EJson::String: return TEXT("string");
		case EJson::Number: return TEXT("number");
		case EJson::Boolean: return TEXT("boolean");
		case EJson::Array: return TEXT("array");
		case EJson::Object: return TEXT("object");
		default: return TEXT("none");
		}
	}

	FString Field(const FString& Path, const TCHAR* Key)
	{
		return FString::Printf(TEXT("%s.%s"), *Path, Key);
	}

	/** Returns the value for Key, or null if the key is absent or its value is JSON null. */
	TSharedPtr<FJsonValue> FindNonNull(const FJsonObject& Object, const TCHAR* Key)
	{
		TSharedPtr<FJsonValue> Value = Object.TryGetField(FStringView(Key));
		if (!Value.IsValid() || Value->Type == EJson::Null)
		{
			return nullptr;
		}
		return Value;
	}

	/**
	 * Key text of a Values entry. UE 5.8 keys are UE::FSharedString by default and FString in
	 * legacy mode; both provide Len() and operator*.
	 */
	template <typename KeyType>
	FString KeyToString(const KeyType& Key)
	{
		return FString(Key.Len(), *Key);
	}

	class FDatasetParser
	{
	public:
		explicit FDatasetParser(const FString& InSourceLabel)
			: SourceLabel(InSourceLabel)
		{
		}

		FRueCatalogParseResult Parse(const FString& JsonText)
		{
			FRueCatalogParseResult Result;

			TSharedPtr<FJsonObject> Root;
			const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonText);
			if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
			{
				Error(TEXT("$"), FString::Printf(TEXT("invalid JSON document: %s"), *Reader->GetErrorMessage()));
				Result.Diagnostics = MoveTemp(Diagnostics);
				return Result;
			}

			FRueCatalogDataset Dataset;
			Dataset.SourceLabel = SourceLabel;

			// The schema version gates interpretation of everything else.
			TOptional<int64> SchemaVersion;
			ReadInteger(*Root, TEXT("schemaVersion"), TEXT("$"), EPresence::Required, 0, MAX_int32, SchemaVersion);
			if (!SchemaVersion.IsSet())
			{
				Result.Diagnostics = MoveTemp(Diagnostics);
				return Result;
			}
			if (*SchemaVersion > Rue::Catalog::SupportedSchemaVersion)
			{
				Error(TEXT("$.schemaVersion"), FString::Printf(
					TEXT("unsupported future schemaVersion %lld; this build reads version %d. Migrate the file explicitly or upgrade the application."),
					*SchemaVersion, Rue::Catalog::SupportedSchemaVersion));
				Result.Diagnostics = MoveTemp(Diagnostics);
				return Result;
			}
			if (*SchemaVersion < 1)
			{
				Error(TEXT("$.schemaVersion"), FString::Printf(TEXT("schemaVersion must be >= 1 (got %lld)"), *SchemaVersion));
				Result.Diagnostics = MoveTemp(Diagnostics);
				return Result;
			}
			Dataset.SchemaVersion = static_cast<int32>(*SchemaVersion);
			ParsedSchemaVersion = Dataset.SchemaVersion;

			WarnUnknownKeys(*Root, TEXT("$"), RootKeys, IsV2() ? MakeArrayView(RootKeysV2) : TConstArrayView<const TCHAR*>());
			if (IsV2())
			{
				ReadGenerator(*Root, Dataset);
				TArray<FString> ExternalParents;
				ReadStringArray(*Root, TEXT("externalParents"), TEXT("$"), ExternalParents);
				for (int32 Index = 0; Index < ExternalParents.Num(); ++Index)
				{
					FRueObjectId ParentId;
					FString Reason;
					if (FRueObjectId::TryParse(ExternalParents[Index], ParentId, &Reason))
					{
						Dataset.ExternalParents.AddUnique(ParentId);
					}
					else
					{
						Error(FString::Printf(TEXT("$.externalParents[%d]"), Index), Reason);
					}
				}
			}
			ReadId(*Root, TEXT("datasetId"), TEXT("$"), Dataset.DatasetId);
			ReadClassification(*Root, TEXT("$"), Dataset.Classification);
			ReadString(*Root, TEXT("description"), TEXT("$"), EPresence::Optional, Dataset.Description);
			ReadString(*Root, TEXT("epoch"), TEXT("$"), EPresence::Optional, Dataset.Epoch);
			ReadProvenance(*Root, TEXT("$"), Dataset.Source);
			ReadStringArray(*Root, TEXT("notes"), TEXT("$"), Dataset.Notes);

			const TSharedPtr<FJsonValue> ObjectsValue = FindNonNull(*Root, TEXT("objects"));
			if (!ObjectsValue.IsValid())
			{
				Error(TEXT("$.objects"), TEXT("missing required field"));
			}
			else if (ObjectsValue->Type != EJson::Array)
			{
				Error(TEXT("$.objects"), FString::Printf(TEXT("expected an array, got %s"), JsonTypeName(ObjectsValue->Type)));
			}
			else
			{
				const TArray<TSharedPtr<FJsonValue>>& Elements = ObjectsValue->AsArray();
				if (Elements.IsEmpty())
				{
					Warning(TEXT("$.objects"), TEXT("dataset contains no objects"));
				}
				for (int32 Index = 0; Index < Elements.Num(); ++Index)
				{
					ParseObject(Elements[Index], Index, Dataset);
				}
				ValidateHierarchy(Dataset);
			}

			Result.Diagnostics = MoveTemp(Diagnostics);
			if (Result.NumErrors() == 0)
			{
				Result.Dataset = MoveTemp(Dataset);
			}
			return Result;
		}

	private:
		void Error(const FString& Path, const FString& Message) { Add(ERueDiagnosticSeverity::Error, Path, Message); }
		void Warning(const FString& Path, const FString& Message) { Add(ERueDiagnosticSeverity::Warning, Path, Message); }

		void Add(ERueDiagnosticSeverity Severity, const FString& Path, const FString& Message)
		{
			FRueCatalogDiagnostic& Diagnostic = Diagnostics.AddDefaulted_GetRef();
			Diagnostic.Severity = Severity;
			Diagnostic.SourceLabel = SourceLabel;
			Diagnostic.JsonPath = Path;
			Diagnostic.Message = Message;
		}

		bool IsV2() const { return ParsedSchemaVersion >= 2; }

		int32 CountErrors() const
		{
			int32 Count = 0;
			for (const FRueCatalogDiagnostic& Diagnostic : Diagnostics)
			{
				Count += Diagnostic.Severity == ERueDiagnosticSeverity::Error ? 1 : 0;
			}
			return Count;
		}

		void WarnUnknownKeys(const FJsonObject& Object, const FString& Path, TConstArrayView<const TCHAR*> KnownKeys,
			TConstArrayView<const TCHAR*> ExtraKeys = TConstArrayView<const TCHAR*>())
		{
			for (const auto& Pair : Object.Values)
			{
				const FString KeyText = KeyToString(Pair.Key);
				bool bKnown = false;
				for (TConstArrayView<const TCHAR*> List : { KnownKeys, ExtraKeys })
				{
					for (const TCHAR* Known : List)
					{
						bKnown |= KeyText.Equals(Known, ESearchCase::CaseSensitive);
					}
				}
				if (!bKnown)
				{
					Warning(Field(Path, *KeyText), TEXT("unrecognized field (ignored); check for a typo of a known field"));
				}
			}
		}

		/** Returns false if the field is invalid (error reported). Absent optional fields leave Out empty. */
		bool ReadString(const FJsonObject& Object, const TCHAR* Key, const FString& Path, EPresence Presence, FString& Out)
		{
			const FString FieldPath = Field(Path, Key);
			const TSharedPtr<FJsonValue> Value = FindNonNull(Object, Key);
			if (!Value.IsValid())
			{
				if (Presence == EPresence::Required)
				{
					Error(FieldPath, TEXT("missing required field"));
					return false;
				}
				Out.Reset();
				return true;
			}
			if (Value->Type != EJson::String)
			{
				Error(FieldPath, FString::Printf(TEXT("expected a string, got %s"), JsonTypeName(Value->Type)));
				return false;
			}
			Out = Value->AsString();
			if (Presence == EPresence::Required && Out.TrimStartAndEnd().IsEmpty())
			{
				Error(FieldPath, TEXT("must not be empty"));
				return false;
			}
			return true;
		}

		bool ReadId(const FJsonObject& Object, const TCHAR* Key, const FString& Path, FRueObjectId& Out)
		{
			FString Text;
			if (!ReadString(Object, Key, Path, EPresence::Required, Text))
			{
				return false;
			}
			FString Reason;
			if (!FRueObjectId::TryParse(Text, Out, &Reason))
			{
				Error(Field(Path, Key), Reason);
				return false;
			}
			return true;
		}

		/** The key must be present; JSON null means "no parent". */
		bool ReadParentId(const FJsonObject& Object, const FString& Path, TOptional<FRueObjectId>& Out)
		{
			const FString FieldPath = Field(Path, TEXT("parentId"));
			const TSharedPtr<FJsonValue> Found = Object.TryGetField(FStringView(TEXT("parentId")));
			if (!Found.IsValid())
			{
				Error(FieldPath, TEXT("missing required field (use null for a root object)"));
				return false;
			}
			if (Found->Type == EJson::Null)
			{
				Out.Reset();
				return true;
			}
			FRueObjectId Parent;
			if (!ReadId(Object, TEXT("parentId"), Path, Parent))
			{
				return false;
			}
			Out = Parent;
			return true;
		}

		bool ReadClassification(const FJsonObject& Object, const FString& Path, ERueClassification& Out)
		{
			FString Text;
			if (!ReadString(Object, TEXT("classification"), Path, EPresence::Required, Text))
			{
				return false;
			}
			if (!Rue::TryParseClassification(Text, Out))
			{
				Error(Field(Path, TEXT("classification")), FString::Printf(
					TEXT("unknown classification '%s' (allowed: observed, derived, approximate, procedural, fictional)"), *Text));
				return false;
			}
			return true;
		}

		bool ReadObjectType(const FJsonObject& Object, const FString& Path, ERueObjectType& Out)
		{
			FString Text;
			if (!ReadString(Object, TEXT("objectType"), Path, EPresence::Required, Text))
			{
				return false;
			}
			if (!Rue::TryParseObjectType(Text, Out))
			{
				Error(Field(Path, TEXT("objectType")), FString::Printf(
					TEXT("unknown objectType '%s' (allowed: galaxy, nebula, cluster, star, planet, moon, asteroid, spacecraft)"), *Text));
				return false;
			}
			return true;
		}

		/** Absent or null leaves Out unset (unknown). Non-numbers and non-finite values are errors. */
		bool ReadNumber(const FJsonObject& Object, const TCHAR* Key, const FString& Path, TOptional<double>& Out)
		{
			Out.Reset();
			const FString FieldPath = Field(Path, Key);
			const TSharedPtr<FJsonValue> Value = FindNonNull(Object, Key);
			if (!Value.IsValid())
			{
				return true;
			}
			double Number = 0.0;
			if (Value->Type != EJson::Number || !Value->TryGetNumber(Number))
			{
				Error(FieldPath, FString::Printf(TEXT("expected a number, got %s"), JsonTypeName(Value->Type)));
				return false;
			}
			if (!FMath::IsFinite(Number))
			{
				Error(FieldPath, TEXT("value is not finite (NaN or infinity)"));
				return false;
			}
			Out = Number;
			return true;
		}

		bool ReadInteger(const FJsonObject& Object, const TCHAR* Key, const FString& Path, EPresence Presence, int64 Min, int64 Max, TOptional<int64>& Out)
		{
			Out.Reset();
			const FString FieldPath = Field(Path, Key);
			TOptional<double> Number;
			if (!ReadNumber(Object, Key, Path, Number))
			{
				return false;
			}
			if (!Number.IsSet())
			{
				if (Presence == EPresence::Required)
				{
					Error(FieldPath, TEXT("missing required field"));
					return false;
				}
				return true;
			}
			if (FMath::FloorToDouble(*Number) != *Number)
			{
				Error(FieldPath, FString::Printf(TEXT("expected an integer, got %.17g"), *Number));
				return false;
			}
			if (*Number < static_cast<double>(Min) || *Number > static_cast<double>(Max))
			{
				Error(FieldPath, FString::Printf(TEXT("integer %.17g is outside the allowed range [%lld, %lld]"), *Number, Min, Max));
				return false;
			}
			Out = static_cast<int64>(*Number);
			return true;
		}

		/** Strictly positive physical quantity, e.g. mass or radius. */
		void ReadPositive(const FJsonObject& Object, const TCHAR* Key, const FString& Path, TOptional<double>& Out)
		{
			if (ReadNumber(Object, Key, Path, Out) && Out.IsSet() && !(*Out > 0.0))
			{
				Error(Field(Path, Key), FString::Printf(TEXT("must be > 0 (got %.17g)"), *Out));
				Out.Reset();
			}
		}

		void ReadEccentricity(const FJsonObject& Object, const FString& Path, TOptional<double>& Out)
		{
			if (!ReadNumber(Object, TEXT("eccentricity"), Path, Out) || !Out.IsSet())
			{
				return;
			}
			const FString FieldPath = Field(Path, TEXT("eccentricity"));
			if (*Out < 0.0)
			{
				Error(FieldPath, FString::Printf(TEXT("must be >= 0 (got %.17g)"), *Out));
				Out.Reset();
			}
			else if (*Out >= 1.0)
			{
				Error(FieldPath, FString::Printf(TEXT("%.17g >= 1 describes a parabolic/hyperbolic orbit, which schema v1 does not support"), *Out));
				Out.Reset();
			}
		}

		void ReadStringArray(const FJsonObject& Object, const TCHAR* Key, const FString& Path, TArray<FString>& Out)
		{
			Out.Reset();
			const FString FieldPath = Field(Path, Key);
			const TSharedPtr<FJsonValue> Value = FindNonNull(Object, Key);
			if (!Value.IsValid())
			{
				return;
			}
			if (Value->Type != EJson::Array)
			{
				Error(FieldPath, FString::Printf(TEXT("expected an array of strings, got %s"), JsonTypeName(Value->Type)));
				return;
			}
			const TArray<TSharedPtr<FJsonValue>>& Elements = Value->AsArray();
			for (int32 Index = 0; Index < Elements.Num(); ++Index)
			{
				const TSharedPtr<FJsonValue>& Element = Elements[Index];
				if (!Element.IsValid() || Element->Type != EJson::String)
				{
					Error(FString::Printf(TEXT("%s[%d]"), *FieldPath, Index), FString::Printf(
						TEXT("expected a string, got %s"), Element.IsValid() ? JsonTypeName(Element->Type) : TEXT("none")));
					continue;
				}
				Out.Add(Element->AsString());
			}
		}

		void ReadProvenance(const FJsonObject& Object, const FString& Path, TOptional<FRueProvenance>& Out)
		{
			Out.Reset();
			const FString FieldPath = Field(Path, TEXT("source"));
			const TSharedPtr<FJsonValue> Value = FindNonNull(Object, TEXT("source"));
			if (!Value.IsValid())
			{
				return;
			}
			if (Value->Type != EJson::Object || !Value->AsObject().IsValid())
			{
				Error(FieldPath, FString::Printf(TEXT("expected a provenance object, got %s"), JsonTypeName(Value->Type)));
				return;
			}
			const FJsonObject& SourceObject = *Value->AsObject();
			WarnUnknownKeys(SourceObject, FieldPath, ProvenanceKeys);

			FRueProvenance Provenance;
			bool bValid = true;
			bValid &= ReadString(SourceObject, TEXT("sourceName"), FieldPath, EPresence::Optional, Provenance.SourceName);
			bValid &= ReadString(SourceObject, TEXT("sourceIdentifier"), FieldPath, EPresence::Optional, Provenance.SourceIdentifier);
			bValid &= ReadString(SourceObject, TEXT("sourceUrl"), FieldPath, EPresence::Optional, Provenance.SourceUrl);
			bValid &= ReadString(SourceObject, TEXT("retrievalDate"), FieldPath, EPresence::Optional, Provenance.RetrievalDate);
			bValid &= ReadString(SourceObject, TEXT("license"), FieldPath, EPresence::Optional, Provenance.License);
			bValid &= ReadString(SourceObject, TEXT("originalUnit"), FieldPath, EPresence::Optional, Provenance.OriginalUnit);
			bValid &= ReadString(SourceObject, TEXT("referenceFrame"), FieldPath, EPresence::Optional, Provenance.ReferenceFrame);
			bValid &= ReadString(SourceObject, TEXT("referenceEpoch"), FieldPath, EPresence::Optional, Provenance.ReferenceEpoch);
			bValid &= ReadString(SourceObject, TEXT("transformationNotes"), FieldPath, EPresence::Optional, Provenance.TransformationNotes);
			bValid &= ReadString(SourceObject, TEXT("uncertainty"), FieldPath, EPresence::Optional, Provenance.Uncertainty);
			if (bValid)
			{
				Out = MoveTemp(Provenance);
			}
		}

		// ---------------------------------------------------------------- schema v2 blocks

		/** Object-valued field: null when absent or JSON null; reports an error when not an object. */
		TSharedPtr<FJsonObject> ReadObjectBlock(const FJsonObject& Object, const TCHAR* Key, const FString& Path)
		{
			const TSharedPtr<FJsonValue> Value = FindNonNull(Object, Key);
			if (!Value.IsValid())
			{
				return nullptr;
			}
			if (Value->Type != EJson::Object || !Value->AsObject().IsValid())
			{
				Error(Field(Path, Key), FString::Printf(TEXT("expected an object, got %s"), JsonTypeName(Value->Type)));
				return nullptr;
			}
			return Value->AsObject();
		}

		bool ReadRequiredNumber(const FJsonObject& Object, const TCHAR* Key, const FString& Path, double& Out)
		{
			TOptional<double> Value;
			if (!ReadNumber(Object, Key, Path, Value))
			{
				return false;
			}
			if (!Value.IsSet())
			{
				Error(Field(Path, Key), TEXT("missing required field"));
				return false;
			}
			Out = *Value;
			return true;
		}

		bool ReadNumberOr(const FJsonObject& Object, const TCHAR* Key, const FString& Path, double Default, double& Out)
		{
			TOptional<double> Value;
			if (!ReadNumber(Object, Key, Path, Value))
			{
				return false;
			}
			Out = Value.Get(Default);
			return true;
		}

		bool ReadOneOf(const FJsonObject& Object, const TCHAR* Key, const FString& Path, std::initializer_list<const TCHAR*> Allowed, FString& Out)
		{
			if (!ReadString(Object, Key, Path, EPresence::Required, Out))
			{
				return false;
			}
			FString AllowedText;
			for (const TCHAR* Candidate : Allowed)
			{
				if (Out.Equals(Candidate, ESearchCase::CaseSensitive))
				{
					return true;
				}
				AllowedText += AllowedText.IsEmpty() ? FString(Candidate) : FString::Printf(TEXT(", %s"), Candidate);
			}
			Error(Field(Path, Key), FString::Printf(TEXT("unsupported value '%s' (allowed: %s)"), *Out, *AllowedText));
			return false;
		}

		void Require(bool bCondition, const FString& Path, const FString& Message)
		{
			if (!bCondition)
			{
				Error(Path, Message);
			}
		}

		void ReadGenerator(const FJsonObject& Root, FRueCatalogDataset& Dataset)
		{
			const TSharedPtr<FJsonObject> Block = ReadObjectBlock(Root, TEXT("generator"), TEXT("$"));
			if (Block.IsValid())
			{
				WarnUnknownKeys(*Block, TEXT("$.generator"), GeneratorKeys);
				ReadString(*Block, TEXT("script"), TEXT("$.generator"), EPresence::Required, Dataset.GeneratorScript);
				ReadString(*Block, TEXT("version"), TEXT("$.generator"), EPresence::Required, Dataset.GeneratorVersion);
			}
		}

		void ReadRadii(const FJsonObject& Object, const FString& Path, FRueCelestialBodyRecord& Record)
		{
			const TSharedPtr<FJsonObject> Block = ReadObjectBlock(Object, TEXT("radii"), Path);
			if (!Block.IsValid())
			{
				return;
			}
			const FString BlockPath = Field(Path, TEXT("radii"));
			WarnUnknownKeys(*Block, BlockPath, RadiiKeys);
			const int32 ErrorsBefore = CountErrors();
			FRueRadii Radii;
			ReadRequiredNumber(*Block, TEXT("equatorialAM"), BlockPath, Radii.EquatorialAM);
			ReadRequiredNumber(*Block, TEXT("equatorialBM"), BlockPath, Radii.EquatorialBM);
			ReadRequiredNumber(*Block, TEXT("polarM"), BlockPath, Radii.PolarM);
			Require(Radii.EquatorialAM > 0.0 && Radii.EquatorialBM > 0.0 && Radii.PolarM > 0.0, BlockPath, TEXT("radii must be > 0"));
			if (CountErrors() == ErrorsBefore)
			{
				Record.Radii = Radii;
			}
		}

		void ReadOrbit(const FJsonObject& Object, const FString& Path, FRueCelestialBodyRecord& Record)
		{
			const TSharedPtr<FJsonObject> Block = ReadObjectBlock(Object, TEXT("orbit"), Path);
			if (!Block.IsValid())
			{
				return;
			}
			const FString P = Field(Path, TEXT("orbit"));
			WarnUnknownKeys(*Block, P, OrbitKeys);
			const int32 ErrorsBefore = CountErrors();

			TRueSourced<FRueOrbitalElements> Sourced;
			FRueOrbitalElements& E = Sourced.Value;
			ReadOneOf(*Block, TEXT("model"), P, { TEXT("keplerian-mean-elements"), TEXT("keplerian") }, E.Model);
			ReadOneOf(*Block, TEXT("referenceFrame"), P, { TEXT("ecliptic-j2000") }, E.ReferenceFrame);
			ReadRequiredNumber(*Block, TEXT("epochSecondsSinceJ2000"), P, E.EpochSecondsSinceJ2000);
			if (ReadRequiredNumber(*Block, TEXT("semiMajorAxisM"), P, E.SemiMajorAxisM))
			{
				Require(E.SemiMajorAxisM > 0.0, Field(P, TEXT("semiMajorAxisM")), TEXT("must be > 0"));
			}
			if (ReadRequiredNumber(*Block, TEXT("eccentricity"), P, E.Eccentricity))
			{
				Require(E.Eccentricity >= 0.0 && E.Eccentricity < 1.0, Field(P, TEXT("eccentricity")),
					TEXT("must satisfy 0 <= e < 1 (parabolic/hyperbolic orbits are not supported)"));
			}
			if (ReadRequiredNumber(*Block, TEXT("inclinationRad"), P, E.InclinationRad))
			{
				Require(E.InclinationRad >= 0.0 && E.InclinationRad <= UE_DOUBLE_PI, Field(P, TEXT("inclinationRad")), TEXT("must lie in [0, pi]"));
			}
			ReadRequiredNumber(*Block, TEXT("longitudeOfAscendingNodeRad"), P, E.LongitudeOfAscendingNodeRad);
			ReadRequiredNumber(*Block, TEXT("argumentOfPeriapsisRad"), P, E.ArgumentOfPeriapsisRad);
			ReadRequiredNumber(*Block, TEXT("meanAnomalyAtEpochRad"), P, E.MeanAnomalyAtEpochRad);

			TOptional<double> MeanMotion;
			if (ReadNumber(*Block, TEXT("meanMotionRadPerS"), P, MeanMotion) && MeanMotion.IsSet())
			{
				Require(*MeanMotion > 0.0, Field(P, TEXT("meanMotionRadPerS")), TEXT("must be > 0"));
				E.MeanMotionRadPerS = MeanMotion;
			}
			ReadNumberOr(*Block, TEXT("semiMajorAxisRateMPerS"), P, 0.0, E.SemiMajorAxisRateMPerS);
			ReadNumberOr(*Block, TEXT("eccentricityRatePerS"), P, 0.0, E.EccentricityRatePerS);
			ReadNumberOr(*Block, TEXT("inclinationRateRadPerS"), P, 0.0, E.InclinationRateRadPerS);
			ReadNumberOr(*Block, TEXT("longitudeOfAscendingNodeRateRadPerS"), P, 0.0, E.LongitudeOfAscendingNodeRateRadPerS);
			ReadNumberOr(*Block, TEXT("argumentOfPeriapsisRateRadPerS"), P, 0.0, E.ArgumentOfPeriapsisRateRadPerS);
			ReadNumber(*Block, TEXT("validFromSecondsSinceJ2000"), P, E.ValidFromSecondsSinceJ2000);
			ReadNumber(*Block, TEXT("validToSecondsSinceJ2000"), P, E.ValidToSecondsSinceJ2000);
			if (E.ValidFromSecondsSinceJ2000.IsSet() && E.ValidToSecondsSinceJ2000.IsSet())
			{
				Require(*E.ValidFromSecondsSinceJ2000 < *E.ValidToSecondsSinceJ2000, P, TEXT("validFromSecondsSinceJ2000 must precede validToSecondsSinceJ2000"));
			}
			ReadClassification(*Block, P, Sourced.Classification);
			ReadProvenance(*Block, P, Sourced.Source);

			if (CountErrors() == ErrorsBefore)
			{
				// Derived orbit summary for display and v1-compatible consumers.
				Record.SemiMajorAxisM = Record.SemiMajorAxisM.IsSet() ? Record.SemiMajorAxisM : TOptional<double>(E.SemiMajorAxisM);
				Record.Eccentricity = Record.Eccentricity.IsSet() ? Record.Eccentricity : TOptional<double>(E.Eccentricity);
				if (!Record.OrbitalPeriodS.IsSet() && E.MeanMotionRadPerS.IsSet())
				{
					Record.OrbitalPeriodS = UE_DOUBLE_TWO_PI / *E.MeanMotionRadPerS;
				}
				Record.Orbit = MoveTemp(Sourced);
			}
		}

		void ReadRotation(const FJsonObject& Object, const FString& Path, FRueCelestialBodyRecord& Record)
		{
			const TSharedPtr<FJsonObject> Block = ReadObjectBlock(Object, TEXT("rotation"), Path);
			if (!Block.IsValid())
			{
				return;
			}
			const FString P = Field(Path, TEXT("rotation"));
			WarnUnknownKeys(*Block, P, RotationKeys);
			const int32 ErrorsBefore = CountErrors();

			TRueSourced<FRueRotationElements> Sourced;
			FRueRotationElements& R = Sourced.Value;
			ReadOneOf(*Block, TEXT("model"), P, { TEXT("iau-linear") }, R.Model);
			ReadOneOf(*Block, TEXT("referenceFrame"), P, { TEXT("icrf") }, R.ReferenceFrame);
			ReadRequiredNumber(*Block, TEXT("epochSecondsSinceJ2000"), P, R.EpochSecondsSinceJ2000);
			ReadRequiredNumber(*Block, TEXT("poleRightAscensionRad"), P, R.PoleRightAscensionRad);
			ReadNumberOr(*Block, TEXT("poleRightAscensionRateRadPerS"), P, 0.0, R.PoleRightAscensionRateRadPerS);
			if (ReadRequiredNumber(*Block, TEXT("poleDeclinationRad"), P, R.PoleDeclinationRad))
			{
				Require(FMath::Abs(R.PoleDeclinationRad) <= UE_DOUBLE_HALF_PI, Field(P, TEXT("poleDeclinationRad")), TEXT("must lie in [-pi/2, pi/2]"));
			}
			ReadNumberOr(*Block, TEXT("poleDeclinationRateRadPerS"), P, 0.0, R.PoleDeclinationRateRadPerS);
			ReadRequiredNumber(*Block, TEXT("primeMeridianRad"), P, R.PrimeMeridianRad);
			ReadRequiredNumber(*Block, TEXT("rotationRateRadPerS"), P, R.RotationRateRadPerS);
			const TSharedPtr<FJsonValue> TermsValue = FindNonNull(*Block, TEXT("periodicTerms"));
			if (TermsValue.IsValid())
			{
				if (TermsValue->Type != EJson::Array)
				{
					Error(Field(P, TEXT("periodicTerms")), TEXT("expected an array"));
				}
				else
				{
					const TArray<TSharedPtr<FJsonValue>>& Elements = TermsValue->AsArray();
					for (int32 Index = 0; Index < Elements.Num(); ++Index)
					{
						const FString TermPath = FString::Printf(TEXT("%s.periodicTerms[%d]"), *P, Index);
						if (!Elements[Index].IsValid() || Elements[Index]->Type != EJson::Object)
						{
							Error(TermPath, TEXT("expected an object"));
							continue;
						}
						const FJsonObject& TermObject = *Elements[Index]->AsObject();
						WarnUnknownKeys(TermObject, TermPath, PeriodicTermKeys);
						FRueRotationPeriodicTerm& Term = R.PeriodicTerms.AddDefaulted_GetRef();
						ReadRequiredNumber(TermObject, TEXT("phaseRad"), TermPath, Term.PhaseRad);
						ReadNumberOr(TermObject, TEXT("phaseRateRadPerS"), TermPath, 0.0, Term.PhaseRateRadPerS);
						ReadNumberOr(TermObject, TEXT("phaseQuadraticRadPerS2"), TermPath, 0.0, Term.PhaseQuadraticRadPerS2);
						ReadNumberOr(TermObject, TEXT("raAmplitudeRad"), TermPath, 0.0, Term.RaAmplitudeRad);
						ReadNumberOr(TermObject, TEXT("decAmplitudeRad"), TermPath, 0.0, Term.DecAmplitudeRad);
						ReadNumberOr(TermObject, TEXT("pmAmplitudeRad"), TermPath, 0.0, Term.PmAmplitudeRad);
					}
				}
			}
			// Optional validity span of the linear pole terms (absent = unbounded); outside it they are held (Rue::Rotation).
			ReadNumber(*Block, TEXT("validFromSecondsSinceJ2000"), P, R.ValidFromSecondsSinceJ2000);
			ReadNumber(*Block, TEXT("validToSecondsSinceJ2000"), P, R.ValidToSecondsSinceJ2000);
			if (R.ValidFromSecondsSinceJ2000.IsSet() && R.ValidToSecondsSinceJ2000.IsSet())
			{
				Require(*R.ValidFromSecondsSinceJ2000 < *R.ValidToSecondsSinceJ2000, P, TEXT("validFromSecondsSinceJ2000 must precede validToSecondsSinceJ2000"));
			}
			ReadClassification(*Block, P, Sourced.Classification);
			ReadProvenance(*Block, P, Sourced.Source);
			if (CountErrors() == ErrorsBefore)
			{
				Record.Rotation = MoveTemp(Sourced);
			}
		}

		void ReadRings(const FJsonObject& Object, const FString& Path, FRueCelestialBodyRecord& Record)
		{
			const TSharedPtr<FJsonObject> Block = ReadObjectBlock(Object, TEXT("rings"), Path);
			if (!Block.IsValid())
			{
				return;
			}
			const FString P = Field(Path, TEXT("rings"));
			WarnUnknownKeys(*Block, P, RingKeys);
			const int32 ErrorsBefore = CountErrors();

			TRueSourced<FRueRingSystem> Sourced;
			FRueRingSystem& Rings = Sourced.Value;
			ReadRequiredNumber(*Block, TEXT("innerRadiusM"), P, Rings.InnerRadiusM);
			ReadRequiredNumber(*Block, TEXT("outerRadiusM"), P, Rings.OuterRadiusM);
			Require(Rings.InnerRadiusM > 0.0 && Rings.InnerRadiusM < Rings.OuterRadiusM, P, TEXT("require 0 < innerRadiusM < outerRadiusM"));

			const TSharedPtr<FJsonValue> BandsValue = FindNonNull(*Block, TEXT("bands"));
			if (BandsValue.IsValid())
			{
				if (BandsValue->Type != EJson::Array)
				{
					Error(Field(P, TEXT("bands")), TEXT("expected an array"));
				}
				else
				{
					const TArray<TSharedPtr<FJsonValue>>& Elements = BandsValue->AsArray();
					for (int32 Index = 0; Index < Elements.Num(); ++Index)
					{
						const FString BandPath = FString::Printf(TEXT("%s.bands[%d]"), *P, Index);
						if (!Elements[Index].IsValid() || Elements[Index]->Type != EJson::Object)
						{
							Error(BandPath, TEXT("expected an object"));
							continue;
						}
						const FJsonObject& BandObject = *Elements[Index]->AsObject();
						WarnUnknownKeys(BandObject, BandPath, RingBandKeys);
						FRueRingBand& Band = Rings.Bands.AddDefaulted_GetRef();
						ReadString(BandObject, TEXT("name"), BandPath, EPresence::Required, Band.Name);
						ReadRequiredNumber(BandObject, TEXT("innerRadiusM"), BandPath, Band.InnerRadiusM);
						ReadRequiredNumber(BandObject, TEXT("outerRadiusM"), BandPath, Band.OuterRadiusM);
						Require(Band.InnerRadiusM < Band.OuterRadiusM && Band.InnerRadiusM >= Rings.InnerRadiusM && Band.OuterRadiusM <= Rings.OuterRadiusM,
							BandPath, TEXT("band must satisfy ring inner <= inner < outer <= ring outer"));
					}
				}
			}
			ReadClassification(*Block, P, Sourced.Classification);
			ReadProvenance(*Block, P, Sourced.Source);
			if (CountErrors() == ErrorsBefore)
			{
				Record.Rings = MoveTemp(Sourced);
			}
		}

		bool ReadColor(const FJsonObject& Object, const TCHAR* Key, const FString& Path, EPresence Presence, TOptional<FColor>& Out)
		{
			Out.Reset();
			FString Text;
			if (!ReadString(Object, Key, Path, Presence, Text))
			{
				return false;
			}
			if (Text.IsEmpty())
			{
				return true;
			}
			bool bValid = Text.Len() == 7 && Text[0] == TEXT('#');
			for (int32 Index = 1; bValid && Index < 7; ++Index)
			{
				bValid = FChar::IsHexDigit(Text[Index]);
			}
			if (!bValid)
			{
				Error(Field(Path, Key), FString::Printf(TEXT("expected a colour '#RRGGBB', got '%s'"), *Text));
				return false;
			}
			Out = FColor::FromHex(Text);
			return true;
		}

		void ReadPresentation(const FJsonObject& Object, const FString& Path, FRueCelestialBodyRecord& Record)
		{
			const TSharedPtr<FJsonObject> Block = ReadObjectBlock(Object, TEXT("presentation"), Path);
			if (!Block.IsValid())
			{
				return;
			}
			const FString P = Field(Path, TEXT("presentation"));
			WarnUnknownKeys(*Block, P, PresentationKeys);
			const int32 ErrorsBefore = CountErrors();

			FRuePresentation Presentation;
			FString StyleText;
			if (ReadString(*Block, TEXT("style"), P, EPresence::Required, StyleText))
			{
				bool bFound = false;
				for (const FStyleName& Entry : StyleNames)
				{
					if (StyleText.Equals(Entry.Name, ESearchCase::CaseSensitive))
					{
						Presentation.Style = Entry.Style;
						bFound = true;
					}
				}
				Require(bFound, Field(P, TEXT("style")), FString::Printf(
					TEXT("unknown style '%s' (allowed: rocky, earthlike, cloudy, gas-giant, ice-giant, star)"), *StyleText));
			}
			TOptional<FColor> Color, Secondary;
			ReadColor(*Block, TEXT("colorSrgb"), P, EPresence::Required, Color);
			ReadColor(*Block, TEXT("secondaryColorSrgb"), P, EPresence::Optional, Secondary);
			ReadColor(*Block, TEXT("atmosphereSrgb"), P, EPresence::Optional, Presentation.AtmosphereColor);
			Presentation.Color = Color.Get(Presentation.Color);
			Presentation.SecondaryColor = Secondary.Get(Presentation.Color);
			if (ReadNumberOr(*Block, TEXT("atmosphereStrength"), P, 0.0, Presentation.AtmosphereStrength))
			{
				Require(Presentation.AtmosphereStrength >= 0.0 && Presentation.AtmosphereStrength <= 1.0,
					Field(P, TEXT("atmosphereStrength")), TEXT("must lie in [0, 1]"));
			}
			ERueClassification Classification = ERueClassification::Fictional;
			if (ReadClassification(*Block, P, Classification))
			{
				Require(Classification == ERueClassification::Fictional, Field(P, TEXT("classification")),
					TEXT("presentation blocks are illustrative and must be classified 'fictional'"));
			}
			if (CountErrors() == ErrorsBefore)
			{
				Record.Presentation = Presentation;
			}
		}

		void ReadAstrometry(const FJsonObject& Object, const FString& Path, FRueCelestialBodyRecord& Record)
		{
			const TSharedPtr<FJsonObject> Block = ReadObjectBlock(Object, TEXT("astrometry"), Path);
			if (!Block.IsValid())
			{
				return;
			}
			const FString P = Field(Path, TEXT("astrometry"));
			WarnUnknownKeys(*Block, P, AstrometryKeys);
			const int32 ErrorsBefore = CountErrors();

			TRueSourced<FRueAstrometry> Sourced;
			FRueAstrometry& Astrometry = Sourced.Value;
			if (ReadOneOf(*Block, TEXT("referenceFrame"), P, { TEXT("icrs") }, Astrometry.ReferenceFrame))
			{
				// Accepted frames are listed explicitly so a catalog in another frame is never silently misplaced.
			}
			if (ReadRequiredNumber(*Block, TEXT("rightAscensionRad"), P, Astrometry.RightAscensionRad))
			{
				Require(Astrometry.RightAscensionRad >= 0.0 && Astrometry.RightAscensionRad < UE_DOUBLE_TWO_PI,
					Field(P, TEXT("rightAscensionRad")), TEXT("must lie in [0, 2 pi)"));
			}
			if (ReadRequiredNumber(*Block, TEXT("declinationRad"), P, Astrometry.DeclinationRad))
			{
				Require(FMath::Abs(Astrometry.DeclinationRad) <= UE_DOUBLE_HALF_PI, Field(P, TEXT("declinationRad")), TEXT("must lie in [-pi/2, pi/2]"));
			}
			if (ReadRequiredNumber(*Block, TEXT("distanceM"), P, Astrometry.DistanceM))
			{
				Require(Astrometry.DistanceM > 0.0, Field(P, TEXT("distanceM")), TEXT("must be > 0"));
			}
			if (ReadNumber(*Block, TEXT("distanceUncertaintyM"), P, Astrometry.DistanceUncertaintyM) && Astrometry.DistanceUncertaintyM.IsSet())
			{
				Require(*Astrometry.DistanceUncertaintyM >= 0.0, Field(P, TEXT("distanceUncertaintyM")), TEXT("must be >= 0"));
			}
			// M10 proper motion: both components and the position epoch, or none of them.
			ReadNumber(*Block, TEXT("properMotionRaCosDecRadPerS"), P, Astrometry.ProperMotionRaCosDecRadPerS);
			ReadNumber(*Block, TEXT("properMotionDecRadPerS"), P, Astrometry.ProperMotionDecRadPerS);
			ReadNumber(*Block, TEXT("positionEpochSecondsSinceJ2000"), P, Astrometry.PositionEpochSecondsSinceJ2000);
			const int32 MotionFields = int32(Astrometry.ProperMotionRaCosDecRadPerS.IsSet()) + int32(Astrometry.ProperMotionDecRadPerS.IsSet())
				+ int32(Astrometry.PositionEpochSecondsSinceJ2000.IsSet());
			Require(MotionFields == 0 || MotionFields == 3, Field(P, TEXT("properMotionRaCosDecRadPerS")),
				TEXT("a proper motion needs both components and positionEpochSecondsSinceJ2000"));
			if (MotionFields == 3)
			{
				// 1e-11 rad/s is about 65 arcsec/yr (1 mas/yr = 1.54e-16 rad/s); the fastest known star (Barnard's) moves 10.3 arcsec/yr.
				const double Rate = FMath::Sqrt(FMath::Square(*Astrometry.ProperMotionRaCosDecRadPerS) + FMath::Square(*Astrometry.ProperMotionDecRadPerS));
				Require(Rate < 1.0e-11, Field(P, TEXT("properMotionRaCosDecRadPerS")), TEXT("proper motion above 1e-11 rad/s (65 arcsec/yr) is not plausible for a star"));
			}
			ReadClassification(*Block, P, Sourced.Classification);
			ReadProvenance(*Block, P, Sourced.Source);
			if (CountErrors() == ErrorsBefore)
			{
				Record.Astrometry = MoveTemp(Sourced);
			}
		}

		void ReadPhotometry(const FJsonObject& Object, const FString& Path, FRueCelestialBodyRecord& Record)
		{
			const TSharedPtr<FJsonObject> Block = ReadObjectBlock(Object, TEXT("photometry"), Path);
			if (!Block.IsValid())
			{
				return;
			}
			const FString P = Field(Path, TEXT("photometry"));
			WarnUnknownKeys(*Block, P, PhotometryKeys);
			const int32 ErrorsBefore = CountErrors();

			TRueSourced<FRuePhotometry> Sourced;
			if (ReadRequiredNumber(*Block, TEXT("apparentMagnitudeV"), P, Sourced.Value.ApparentMagnitudeV))
			{
				Require(Sourced.Value.ApparentMagnitudeV >= -30.0 && Sourced.Value.ApparentMagnitudeV <= 40.0,
					Field(P, TEXT("apparentMagnitudeV")), TEXT("must lie in [-30, 40] mag"));
			}
			ReadClassification(*Block, P, Sourced.Classification);
			ReadProvenance(*Block, P, Sourced.Source);
			if (CountErrors() == ErrorsBefore)
			{
				Record.Photometry = MoveTemp(Sourced);
			}
		}

		void ReadMorphology(const FJsonObject& Object, const FString& Path, FRueCelestialBodyRecord& Record)
		{
			const TSharedPtr<FJsonObject> Block = ReadObjectBlock(Object, TEXT("morphology"), Path);
			if (!Block.IsValid())
			{
				return;
			}
			const FString P = Field(Path, TEXT("morphology"));
			WarnUnknownKeys(*Block, P, MorphologyKeys);
			const int32 ErrorsBefore = CountErrors();

			TRueSourced<FRueMorphology> Sourced;
			FRueMorphology& Morphology = Sourced.Value;
			FString ModelText;
			if (ReadString(*Block, TEXT("model"), P, EPresence::Required, ModelText))
			{
				Require(Rue::TryParseMorphologyModel(ModelText, Morphology.Model), Field(P, TEXT("model")), FString::Printf(
					TEXT("unknown model '%s' (allowed: barred-spiral, spiral, lenticular, elliptical, irregular, emission-nebula, planetary-nebula, supernova-remnant, open-cluster, globular-cluster)"), *ModelText));
			}
			auto ReadAngle = [&](const TCHAR* Key, TOptional<double>& Out, double Min, double Max, const TCHAR* Range)
			{
				if (ReadNumber(*Block, Key, P, Out) && Out.IsSet())
				{
					Require(*Out >= Min && *Out <= Max, Field(P, Key), FString::Printf(TEXT("must lie in %s"), Range));
				}
			};
			ReadAngle(TEXT("angularMajorAxisRad"), Morphology.AngularMajorAxisRad, UE_DOUBLE_SMALL_NUMBER, UE_DOUBLE_TWO_PI, TEXT("(0, 2 pi]"));
			ReadAngle(TEXT("angularMinorAxisRad"), Morphology.AngularMinorAxisRad, UE_DOUBLE_SMALL_NUMBER, UE_DOUBLE_TWO_PI, TEXT("(0, 2 pi]"));
			ReadAngle(TEXT("positionAngleRad"), Morphology.PositionAngleRad, -UE_DOUBLE_TWO_PI, UE_DOUBLE_TWO_PI, TEXT("[-2 pi, 2 pi]"));
			if (Morphology.AngularMajorAxisRad.IsSet() && Morphology.AngularMinorAxisRad.IsSet())
			{
				Require(*Morphology.AngularMinorAxisRad <= *Morphology.AngularMajorAxisRad, Field(P, TEXT("angularMinorAxisRad")), TEXT("must not exceed angularMajorAxisRad"));
			}
			if (ReadRequiredNumber(*Block, TEXT("visualRadiusM"), P, Morphology.VisualRadiusM))
			{
				Require(Morphology.VisualRadiusM > 0.0, Field(P, TEXT("visualRadiusM")), TEXT("must be > 0"));
			}
			ReadClassification(*Block, P, Sourced.Classification);
			ReadProvenance(*Block, P, Sourced.Source);
			if (CountErrors() == ErrorsBefore)
			{
				Record.Morphology = MoveTemp(Sourced);
			}
		}

		void ReadTemperature(const FJsonObject& Object, const FString& Path, FRueCelestialBodyRecord& Record)
		{
			const TSharedPtr<FJsonObject> Block = ReadObjectBlock(Object, TEXT("temperature"), Path);
			if (!Block.IsValid())
			{
				return;
			}
			const FString P = Field(Path, TEXT("temperature"));
			WarnUnknownKeys(*Block, P, TemperatureKeys);
			const int32 ErrorsBefore = CountErrors();
			TRueSourced<FRueTemperature> Sourced;
			if (ReadRequiredNumber(*Block, TEXT("meanK"), P, Sourced.Value.MeanK))
			{
				Require(Sourced.Value.MeanK > 0.0 && Sourced.Value.MeanK < 1.0e9, Field(P, TEXT("meanK")), TEXT("must lie in (0, 1e9) K"));
			}
			ReadOneOf(*Block, TEXT("kind"), P, { TEXT("surface"), TEXT("1-bar level"), TEXT("effective") }, Sourced.Value.Kind);
			ReadClassification(*Block, P, Sourced.Classification);
			ReadProvenance(*Block, P, Sourced.Source);
			if (CountErrors() == ErrorsBefore)
			{
				Record.Temperature = MoveTemp(Sourced);
			}
		}

		bool ReadVector3(const FJsonObject& Object, const TCHAR* Key, const FString& Path, FVector3d& Out)
		{
			const FString FieldPath = Field(Path, Key);
			const TSharedPtr<FJsonValue> Value = FindNonNull(Object, Key);
			if (!Value.IsValid() || Value->Type != EJson::Array || Value->AsArray().Num() != 3)
			{
				Error(FieldPath, TEXT("expected an array of 3 numbers"));
				return false;
			}
			double Components[3];
			for (int32 Index = 0; Index < 3; ++Index)
			{
				const TSharedPtr<FJsonValue>& Element = Value->AsArray()[Index];
				double Number = 0.0;
				if (!Element.IsValid() || Element->Type != EJson::Number || !Element->TryGetNumber(Number) || !FMath::IsFinite(Number))
				{
					Error(FString::Printf(TEXT("%s[%d]"), *FieldPath, Index), TEXT("expected a finite number"));
					return false;
				}
				Components[Index] = Number;
			}
			Out = FVector3d(Components[0], Components[1], Components[2]);
			return true;
		}

		void ReadStateVector(const FJsonObject& Object, const FString& Path, FRueCelestialBodyRecord& Record)
		{
			const TSharedPtr<FJsonObject> Block = ReadObjectBlock(Object, TEXT("stateVector"), Path);
			if (!Block.IsValid())
			{
				return;
			}
			const FString P = Field(Path, TEXT("stateVector"));
			WarnUnknownKeys(*Block, P, StateVectorKeys);
			const int32 ErrorsBefore = CountErrors();
			TRueSourced<FRueSourcedStateVector> Sourced;
			FRueSourcedStateVector& State = Sourced.Value;
			ReadRequiredNumber(*Block, TEXT("epochSecondsSinceJ2000"), P, State.EpochSecondsSinceJ2000);
			ReadOneOf(*Block, TEXT("referenceFrame"), P, { TEXT("ecliptic-j2000") }, State.ReferenceFrame);
			ReadId(*Block, TEXT("center"), P, State.Center);
			ReadVector3(*Block, TEXT("positionM"), P, State.PositionM);
			ReadVector3(*Block, TEXT("velocityMPerS"), P, State.VelocityMPerS);
			if (ReadRequiredNumber(*Block, TEXT("systemGravitationalParameterM3S2"), P, State.SystemGravitationalParameterM3S2))
			{
				Require(State.SystemGravitationalParameterM3S2 > 0.0, Field(P, TEXT("systemGravitationalParameterM3S2")), TEXT("must be positive"));
			}
			// The state is relative to the parent: anything else would mix two placements.
			Require(Record.ParentId.IsSet() && State.Center == *Record.ParentId, Field(P, TEXT("center")), TEXT("must be the object's parentId"));
			ReadClassification(*Block, P, Sourced.Classification);
			ReadProvenance(*Block, P, Sourced.Source);
			if (CountErrors() == ErrorsBefore)
			{
				Record.StateVector = MoveTemp(Sourced);
			}
		}

		void ParseObject(const TSharedPtr<FJsonValue>& Value, int32 Index, FRueCatalogDataset& Dataset)
		{
			const FString Path = FString::Printf(TEXT("$.objects[%d]"), Index);
			if (!Value.IsValid() || Value->Type != EJson::Object || !Value->AsObject().IsValid())
			{
				Error(Path, FString::Printf(TEXT("expected an object, got %s"), Value.IsValid() ? JsonTypeName(Value->Type) : TEXT("none")));
				return;
			}
			const FJsonObject& Object = *Value->AsObject();
			WarnUnknownKeys(Object, Path, ObjectKeys, IsV2() ? MakeArrayView(ObjectKeysV2) : TConstArrayView<const TCHAR*>());

			FRueCelestialBodyRecord Record;
			const bool bIdValid = ReadId(Object, TEXT("id"), Path, Record.Id);
			ReadString(Object, TEXT("name"), Path, EPresence::Required, Record.Name);
			ReadObjectType(Object, Path, Record.ObjectType);
			ReadParentId(Object, Path, Record.ParentId);
			ReadClassification(Object, Path, Record.Classification);
			ReadProvenance(Object, Path, Record.Source);
			ReadStringArray(Object, TEXT("tags"), Path, Record.Tags);

			TOptional<int64> DataVersion;
			ReadInteger(Object, TEXT("dataVersion"), Path, EPresence::Optional, 0, MAX_int32, DataVersion);
			if (DataVersion.IsSet())
			{
				Record.DataVersion = static_cast<int32>(*DataVersion);
			}

			ReadPositive(Object, TEXT("massKg"), Path, Record.MassKg);
			ReadPositive(Object, TEXT("meanRadiusM"), Path, Record.MeanRadiusM);
			ReadPositive(Object, TEXT("semiMajorAxisM"), Path, Record.SemiMajorAxisM);
			ReadPositive(Object, TEXT("orbitalPeriodS"), Path, Record.OrbitalPeriodS);
			ReadEccentricity(Object, Path, Record.Eccentricity);

			if (IsV2())
			{
				ReadPositive(Object, TEXT("gravitationalParameterM3S2"), Path, Record.GravitationalParameterM3S2);
				ReadRadii(Object, Path, Record);
				ReadOrbit(Object, Path, Record);
				ReadRotation(Object, Path, Record);
				ReadRings(Object, Path, Record);
				ReadPresentation(Object, Path, Record);
				ReadAstrometry(Object, Path, Record);
				ReadPhotometry(Object, Path, Record);
				ReadMorphology(Object, Path, Record);
				ReadTemperature(Object, Path, Record);
				ReadStateVector(Object, Path, Record);
				// A fixed sky position and an orbit would be two conflicting placements.
				Require(!(Record.Astrometry.IsSet() && (Record.Orbit.IsSet() || Record.ParentId.IsSet())), Path,
					TEXT("an object with astrometry is placed by its sky position and distance: it cannot have an orbit or a parentId"));
			}

			if (bIdValid)
			{
				if (const int32* FirstIndex = IndexById.Find(Record.Id))
				{
					Error(Field(Path, TEXT("id")), FString::Printf(
						TEXT("duplicate id '%s' (first defined at $.objects[%d])"), *Record.Id.ToString(), *FirstIndex));
				}
				else
				{
					IndexById.Add(Record.Id, Index);
					ObjectPathById.Add(Record.Id, Path);
				}
			}
			Dataset.Objects.Add(MoveTemp(Record));
		}

		void ValidateHierarchy(const FRueCatalogDataset& Dataset)
		{
			TMap<FRueObjectId, const FRueCelestialBodyRecord*> ById;
			for (const FRueCelestialBodyRecord& Record : Dataset.Objects)
			{
				if (Record.Id.IsValid() && !ById.Contains(Record.Id))
				{
					ById.Add(Record.Id, &Record);
				}
			}

			for (const FRueCelestialBodyRecord& Record : Dataset.Objects)
			{
				const FString* RecordPath = ObjectPathById.Find(Record.Id);
				if (!RecordPath)
				{
					continue; // Invalid or duplicate ID was already reported.
				}

				const bool bHasOrbit = Record.SemiMajorAxisM.IsSet() || Record.OrbitalPeriodS.IsSet() || Record.Eccentricity.IsSet() || Record.Orbit.IsSet();
				if (!Record.ParentId.IsSet())
				{
					if (bHasOrbit)
					{
						Error(*RecordPath, TEXT("orbit fields require a parentId (orbits are relative to a parent)"));
					}
					continue;
				}

				const FRueObjectId& ParentId = *Record.ParentId;
				if (ParentId == Record.Id)
				{
					Error(Field(*RecordPath, TEXT("parentId")), TEXT("object cannot be its own parent"));
					continue;
				}
				if (!ById.Contains(ParentId))
				{
					if (!Dataset.ExternalParents.Contains(ParentId))
					{
						Error(Field(*RecordPath, TEXT("parentId")), FString::Printf(
							TEXT("parent '%s' is not defined in this dataset (nor listed in externalParents)"), *ParentId.ToString()));
					}
					continue; // an external parent is checked when the dataset is added to a catalog
				}

				// Walk up the chain; returning to this object means it is part of a cycle.
				TSet<FRueObjectId> Visited;
				FRueObjectId Current = ParentId;
				while (true)
				{
					if (Current == Record.Id)
					{
						Error(Field(*RecordPath, TEXT("parentId")), FString::Printf(
							TEXT("parent chain of '%s' forms a cycle"), *Record.Id.ToString()));
						break;
					}
					bool bAlreadyVisited = false;
					Visited.Add(Current, &bAlreadyVisited);
					if (bAlreadyVisited)
					{
						break; // Cycle not involving this object; reported on its members.
					}
					const FRueCelestialBodyRecord* const* Next = ById.Find(Current);
					if (!Next || !(*Next)->ParentId.IsSet())
					{
						break;
					}
					Current = *(*Next)->ParentId;
				}
			}
		}

		FString SourceLabel;
		int32 ParsedSchemaVersion = 0;
		TArray<FRueCatalogDiagnostic> Diagnostics;
		TMap<FRueObjectId, int32> IndexById;
		TMap<FRueObjectId, FString> ObjectPathById;
	};
}

FRueCatalogParseResult Rue::Catalog::ParseDatasetJson(const FString& JsonText, const FString& SourceLabel)
{
	FDatasetParser Parser(SourceLabel);
	return Parser.Parse(JsonText);
}

FRueCatalogParseResult Rue::Catalog::LoadDatasetFile(const FString& FilePath)
{
	FString JsonText;
	if (!FFileHelper::LoadFileToString(JsonText, *FilePath))
	{
		FRueCatalogParseResult Result;
		FRueCatalogDiagnostic& Diagnostic = Result.Diagnostics.AddDefaulted_GetRef();
		Diagnostic.Severity = ERueDiagnosticSeverity::Error;
		Diagnostic.SourceLabel = FilePath;
		Diagnostic.JsonPath = TEXT("$");
		Diagnostic.Message = TEXT("could not read file");
		return Result;
	}
	return ParseDatasetJson(JsonText, FilePath);
}
