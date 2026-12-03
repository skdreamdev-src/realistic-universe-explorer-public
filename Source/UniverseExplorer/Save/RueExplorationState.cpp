#include "Save/RueExplorationState.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Policies/PrettyJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace
{
	/** Beyond any distance the camera reaches (Rue::Save::MaxViewDistanceM), small enough to keep doubles meaningful. */
	constexpr double MaxOffsetM = Rue::Save::MaxViewDistanceM;
	/** Saved orbit azimuths are wrapped to [-pi, pi]; a larger bound leaves room for rounding and older writers. */
	constexpr double MaxAzimuthRad = UE_DOUBLE_TWO_PI;
	/** Ship velocities are bounded by the speed of light (assisted flight caps at 0.5 c). */
	constexpr double MaxShipSpeedMPerS = 299792458.0;

	const TCHAR* const ModeNames[] = { TEXT("orbit"), TEXT("free"), TEXT("ship") };
	const TCHAR* const PhaseNames[] = { TEXT("flying"), TEXT("landing"), TEXT("landed") };

	FStringView Key(const TCHAR* Name)
	{
		return FStringView(Name);
	}

	template <typename KeyType>
	FString KeyToString(const KeyType& InKey)
	{
		return FString(InKey.Len(), *InKey);
	}

	bool IsFinite(const FVector3d& V)
	{
		return FMath::IsFinite(V.X) && FMath::IsFinite(V.Y) && FMath::IsFinite(V.Z);
	}

	bool IsFinite(const FQuat4d& Q)
	{
		return FMath::IsFinite(Q.X) && FMath::IsFinite(Q.Y) && FMath::IsFinite(Q.Z) && FMath::IsFinite(Q.W);
	}

	TSharedPtr<FJsonValue> Number(double Value)
	{
		return MakeShared<FJsonValueNumber>(Value);
	}

	TSharedPtr<FJsonValue> VectorValue(const FVector3d& V)
	{
		return MakeShared<FJsonValueArray>(TArray<TSharedPtr<FJsonValue>>{ Number(V.X), Number(V.Y), Number(V.Z) });
	}

	TSharedPtr<FJsonValue> QuatValue(const FQuat4d& Q)
	{
		return MakeShared<FJsonValueArray>(TArray<TSharedPtr<FJsonValue>>{ Number(Q.X), Number(Q.Y), Number(Q.Z), Number(Q.W) });
	}

	TSharedPtr<FJsonValue> IdValue(const FRueObjectId& Id)
	{
		return Id.IsValid() ? StaticCastSharedRef<FJsonValue>(MakeShared<FJsonValueString>(Id.ToString())) : StaticCastSharedRef<FJsonValue>(MakeShared<FJsonValueNull>());
	}

	TSharedRef<FJsonObject> ViewToJson(const FRueSavedView& View)
	{
		TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetStringField(Key(TEXT("mode")), ModeNames[static_cast<int32>(View.Mode)]);
		Object->SetField(Key(TEXT("anchorId")), IdValue(View.AnchorId));
		Object->SetField(Key(TEXT("offsetFromAnchorM")), VectorValue(View.OffsetFromAnchorM));
		Object->SetField(Key(TEXT("lookDirection")), VectorValue(View.LookDirection));
		if (View.bBodyFixed)
		{
			Object->SetBoolField(Key(TEXT("bodyFixed")), true); // only when set: other views are written exactly as before
		}
		TSharedRef<FJsonObject> Orbit = MakeShared<FJsonObject>();
		Orbit->SetNumberField(Key(TEXT("distanceM")), View.OrbitDistanceM);
		Orbit->SetNumberField(Key(TEXT("azimuthRad")), View.OrbitAzimuthRad);
		Orbit->SetNumberField(Key(TEXT("elevationRad")), View.OrbitElevationRad);
		Object->SetObjectField(Key(TEXT("orbit")), Orbit);
		Object->SetNumberField(Key(TEXT("speedMultiplier")), View.SpeedMultiplier);
		if (View.Mode == ERueSavedViewMode::Ship)
		{
			TSharedRef<FJsonObject> Ship = MakeShared<FJsonObject>();
			Ship->SetStringField(Key(TEXT("phase")), PhaseNames[static_cast<int32>(View.ShipPhase)]);
			Ship->SetField(Key(TEXT("orientation")), QuatValue(View.ShipOrientation));
			Ship->SetField(Key(TEXT("velocityMPerS")), VectorValue(View.ShipVelocityMPerS));
			Ship->SetField(Key(TEXT("landedBodyFixedM")), VectorValue(View.ShipLandedBodyFixedM));
			Ship->SetField(Key(TEXT("landedBodyFixedOrientation")), QuatValue(View.ShipLandedBodyFixedOrientation));
			Object->SetObjectField(Key(TEXT("ship")), Ship);
		}
		return Object;
	}

	void ValidateView(const FRueSavedView& View, const FString& Path, TArray<FString>& Errors)
	{
		if (!View.AnchorId.IsValid())
		{
			Errors.Add(Path + TEXT(".anchorId: an anchor body is required"));
		}
		if (!IsFinite(View.OffsetFromAnchorM) || View.OffsetFromAnchorM.Size() > MaxOffsetM)
		{
			Errors.Add(FString::Printf(TEXT("%s.offsetFromAnchorM: must be finite and within %g m"), *Path, MaxOffsetM));
		}
		if (!IsFinite(View.LookDirection) || View.LookDirection.Size() < 1.0e-6)
		{
			Errors.Add(Path + TEXT(".lookDirection: must be a finite, non-zero direction"));
		}
		if (View.bBodyFixed && View.Mode != ERueSavedViewMode::Free)
		{
			Errors.Add(Path + TEXT(".bodyFixed: only free views are stored in body-fixed axes"));
		}
		if (!FMath::IsFinite(View.OrbitDistanceM) || View.OrbitDistanceM <= 0.0 || View.OrbitDistanceM > MaxOffsetM)
		{
			Errors.Add(FString::Printf(TEXT("%s.orbit.distanceM: must be finite, > 0 and within %g m"), *Path, MaxOffsetM));
		}
		if (!FMath::IsFinite(View.OrbitAzimuthRad) || FMath::Abs(View.OrbitAzimuthRad) > MaxAzimuthRad)
		{
			Errors.Add(Path + TEXT(".orbit.azimuthRad: must be finite and within [-2 pi, 2 pi]"));
		}
		if (!FMath::IsFinite(View.OrbitElevationRad) || FMath::Abs(View.OrbitElevationRad) > UE_DOUBLE_HALF_PI)
		{
			Errors.Add(Path + TEXT(".orbit.elevationRad: must be finite and within [-pi/2, pi/2]"));
		}
		if (!FMath::IsFinite(View.SpeedMultiplier) || View.SpeedMultiplier < 0.01 || View.SpeedMultiplier > 100.0)
		{
			Errors.Add(Path + TEXT(".speedMultiplier: must be within [0.01, 100]"));
		}
		if (View.Mode == ERueSavedViewMode::Ship)
		{
			const double Norm = View.ShipOrientation.Size();
			if (!IsFinite(View.ShipOrientation) || Norm < 0.5 || Norm > 2.0)
			{
				Errors.Add(Path + TEXT(".ship.orientation: must be a finite quaternion"));
			}
			if (!IsFinite(View.ShipVelocityMPerS) || View.ShipVelocityMPerS.Size() > MaxShipSpeedMPerS)
			{
				Errors.Add(Path + TEXT(".ship.velocityMPerS: must be finite and below the speed of light"));
			}
			const double LandedNorm = View.ShipLandedBodyFixedOrientation.Size();
			if (!IsFinite(View.ShipLandedBodyFixedM) || View.ShipLandedBodyFixedM.Size() > MaxOffsetM
				|| !IsFinite(View.ShipLandedBodyFixedOrientation) || LandedNorm < 0.5 || LandedNorm > 2.0)
			{
				Errors.Add(Path + TEXT(".ship.landedBodyFixed*: must be finite"));
			}
		}
	}

	/** Strict typed access with JSON-path error messages. */
	class FReader
	{
	public:
		FReader(TArray<FString>& InErrors, TArray<FString>* InWarnings) : Errors(InErrors), Warnings(InWarnings) {}

		void CheckKeys(const FJsonObject& Object, const FString& Path, std::initializer_list<const TCHAR*> Allowed)
		{
			for (const auto& Pair : Object.Values)
			{
				const FString Name = KeyToString(Pair.Key);
				bool bKnown = false;
				for (const TCHAR* Candidate : Allowed)
				{
					bKnown |= Name.Equals(Candidate, ESearchCase::CaseSensitive);
				}
				if (!bKnown && Warnings)
				{
					Warnings->Add(FString::Printf(TEXT("%s.%s: unknown key ignored"), *Path, *Name));
				}
			}
		}

		TSharedPtr<FJsonValue> Get(const FJsonObject& Object, const TCHAR* Name, const FString& Path, EJson Type, bool bRequired)
		{
			TSharedPtr<FJsonValue> Value = Object.TryGetField(Key(Name));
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

		bool Number(const FJsonObject& Object, const TCHAR* Name, const FString& Path, double& Out, bool bRequired = true)
		{
			const TSharedPtr<FJsonValue> Value = Get(Object, Name, Path, EJson::Number, bRequired);
			if (!Value.IsValid())
			{
				return false;
			}
			const double Parsed = Value->AsNumber();
			if (!FMath::IsFinite(Parsed))
			{
				Errors.Add(FString::Printf(TEXT("%s.%s: non-finite number"), *Path, Name));
				return false;
			}
			Out = Parsed;
			return true;
		}

		bool String(const FJsonObject& Object, const TCHAR* Name, const FString& Path, FString& Out, bool bRequired = true)
		{
			const TSharedPtr<FJsonValue> Value = Get(Object, Name, Path, EJson::String, bRequired);
			if (!Value.IsValid())
			{
				return false;
			}
			Out = Value->AsString();
			return true;
		}

		bool Bool(const FJsonObject& Object, const TCHAR* Name, const FString& Path, bool& Out, bool bRequired = true)
		{
			const TSharedPtr<FJsonValue> Value = Get(Object, Name, Path, EJson::Boolean, bRequired);
			if (!Value.IsValid())
			{
				return false;
			}
			Out = Value->AsBool();
			return true;
		}

		/** Canonical ID string; null allowed when bNullable (leaves Out invalid). */
		bool Id(const FJsonObject& Object, const TCHAR* Name, const FString& Path, FRueObjectId& Out, bool bNullable)
		{
			const TSharedPtr<FJsonValue> Raw = Object.TryGetField(Key(Name));
			if (bNullable && (!Raw.IsValid() || Raw->Type == EJson::Null))
			{
				Out = FRueObjectId();
				return true;
			}
			FString Text;
			if (!String(Object, Name, Path, Text, true))
			{
				return false;
			}
			FString Error;
			if (!FRueObjectId::TryParse(Text, Out, &Error))
			{
				Errors.Add(FString::Printf(TEXT("%s.%s: %s"), *Path, Name, *Error));
				return false;
			}
			return true;
		}

		bool Numbers(const FJsonObject& Object, const TCHAR* Name, const FString& Path, int32 Count, double* Out)
		{
			const TSharedPtr<FJsonValue> Value = Get(Object, Name, Path, EJson::Array, true);
			if (!Value.IsValid())
			{
				return false;
			}
			const TArray<TSharedPtr<FJsonValue>>& Items = Value->AsArray();
			if (Items.Num() != Count)
			{
				Errors.Add(FString::Printf(TEXT("%s.%s: expected %d numbers"), *Path, Name, Count));
				return false;
			}
			for (int32 Index = 0; Index < Count; ++Index)
			{
				if (!Items[Index].IsValid() || Items[Index]->Type != EJson::Number || !FMath::IsFinite(Items[Index]->AsNumber()))
				{
					Errors.Add(FString::Printf(TEXT("%s.%s[%d]: must be a finite number"), *Path, Name, Index));
					return false;
				}
				Out[Index] = Items[Index]->AsNumber();
			}
			return true;
		}

		bool Vector(const FJsonObject& Object, const TCHAR* Name, const FString& Path, FVector3d& Out)
		{
			double Values[3];
			if (!Numbers(Object, Name, Path, 3, Values))
			{
				return false;
			}
			Out = FVector3d(Values[0], Values[1], Values[2]);
			return true;
		}

		bool Quat(const FJsonObject& Object, const TCHAR* Name, const FString& Path, FQuat4d& Out)
		{
			double Values[4];
			if (!Numbers(Object, Name, Path, 4, Values))
			{
				return false;
			}
			Out = FQuat4d(Values[0], Values[1], Values[2], Values[3]);
			return true;
		}

		template <typename EnumType, int32 N>
		bool Enum(const FJsonObject& Object, const TCHAR* Name, const FString& Path, const TCHAR* const (&Names)[N], EnumType& Out)
		{
			FString Text;
			if (!String(Object, Name, Path, Text))
			{
				return false;
			}
			for (int32 Index = 0; Index < N; ++Index)
			{
				if (Text.Equals(Names[Index], ESearchCase::CaseSensitive))
				{
					Out = static_cast<EnumType>(Index);
					return true;
				}
			}
			Errors.Add(FString::Printf(TEXT("%s.%s: unknown value '%s'"), *Path, Name, *Text));
			return false;
		}

		const FJsonObject* Object(const FJsonObject& Parent, const TCHAR* Name, const FString& Path, bool bRequired = true)
		{
			const TSharedPtr<FJsonValue> Value = Get(Parent, Name, Path, EJson::Object, bRequired);
			return Value.IsValid() ? Value->AsObject().Get() : nullptr;
		}

		const TArray<TSharedPtr<FJsonValue>>* Array(const FJsonObject& Parent, const TCHAR* Name, const FString& Path)
		{
			const TSharedPtr<FJsonValue> Value = Get(Parent, Name, Path, EJson::Array, true);
			return Value.IsValid() ? &Value->AsArray() : nullptr;
		}

		void ReadView(const FJsonObject& Object, const FString& Path, FRueSavedView& View)
		{
			CheckKeys(Object, Path, { TEXT("mode"), TEXT("anchorId"), TEXT("offsetFromAnchorM"), TEXT("lookDirection"), TEXT("bodyFixed"), TEXT("orbit"),
				TEXT("speedMultiplier"), TEXT("ship") });
			Enum(Object, TEXT("mode"), Path, ModeNames, View.Mode);
			Id(Object, TEXT("anchorId"), Path, View.AnchorId, false);
			Vector(Object, TEXT("offsetFromAnchorM"), Path, View.OffsetFromAnchorM);
			if (Vector(Object, TEXT("lookDirection"), Path, View.LookDirection) && View.LookDirection.Size() > 1.0e-6)
			{
				View.LookDirection = View.LookDirection.GetSafeNormal();
			}
			Bool(Object, TEXT("bodyFixed"), Path, View.bBodyFixed, false); // optional: absent in files written before it existed
			if (const FJsonObject* Orbit = this->Object(Object, TEXT("orbit"), Path))
			{
				const FString OrbitPath = Path + TEXT(".orbit");
				CheckKeys(*Orbit, OrbitPath, { TEXT("distanceM"), TEXT("azimuthRad"), TEXT("elevationRad") });
				Number(*Orbit, TEXT("distanceM"), OrbitPath, View.OrbitDistanceM);
				Number(*Orbit, TEXT("azimuthRad"), OrbitPath, View.OrbitAzimuthRad);
				Number(*Orbit, TEXT("elevationRad"), OrbitPath, View.OrbitElevationRad);
			}
			Number(Object, TEXT("speedMultiplier"), Path, View.SpeedMultiplier);
			if (View.Mode == ERueSavedViewMode::Ship)
			{
				if (const FJsonObject* Ship = this->Object(Object, TEXT("ship"), Path))
				{
					const FString ShipPath = Path + TEXT(".ship");
					CheckKeys(*Ship, ShipPath, { TEXT("phase"), TEXT("orientation"), TEXT("velocityMPerS"), TEXT("landedBodyFixedM"), TEXT("landedBodyFixedOrientation") });
					Enum(*Ship, TEXT("phase"), ShipPath, PhaseNames, View.ShipPhase);
					Quat(*Ship, TEXT("orientation"), ShipPath, View.ShipOrientation);
					Vector(*Ship, TEXT("velocityMPerS"), ShipPath, View.ShipVelocityMPerS);
					Vector(*Ship, TEXT("landedBodyFixedM"), ShipPath, View.ShipLandedBodyFixedM);
					Quat(*Ship, TEXT("landedBodyFixedOrientation"), ShipPath, View.ShipLandedBodyFixedOrientation);
				}
			}
		}

	private:
		TArray<FString>& Errors;
		TArray<FString>* Warnings;
	};
}

const TCHAR* Rue::Save::ViewModeName(ERueSavedViewMode Mode)
{
	return ModeNames[static_cast<int32>(Mode)];
}

bool FRueExplorationLog::IsValidBookmarkName(const FString& Name, FString* OutError)
{
	const FString Trimmed = Name.TrimStartAndEnd();
	FString Error;
	if (Trimmed.IsEmpty() || Trimmed != Name)
	{
		Error = TEXT("Bookmark names must be non-empty and have no leading or trailing spaces.");
	}
	else if (Name.Len() > MaxBookmarkNameLength)
	{
		Error = FString::Printf(TEXT("Bookmark names are limited to %d characters."), MaxBookmarkNameLength);
	}
	else
	{
		for (const TCHAR Character : Name)
		{
			if (Character < 32 || Character == 127)
			{
				Error = TEXT("Bookmark names cannot contain control characters.");
				break;
			}
		}
	}
	if (OutError)
	{
		*OutError = Error;
	}
	return Error.IsEmpty();
}

int32 FRueExplorationLog::AddBookmark(FRueBookmark Bookmark, FString* OutError)
{
	if (Bookmarks.Num() >= MaxBookmarks)
	{
		if (OutError)
		{
			*OutError = FString::Printf(TEXT("The bookmark list is full (%d)."), MaxBookmarks);
		}
		return INDEX_NONE;
	}
	FString Name = Bookmark.Name.TrimStartAndEnd();
	if (Name.IsEmpty())
	{
		Name = FString::Printf(TEXT("Bookmark %d"), Bookmarks.Num() + 1);
	}
	if (!IsValidBookmarkName(Name, OutError))
	{
		return INDEX_NONE;
	}
	auto IsTaken = [this](const FString& Candidate)
	{
		return Bookmarks.ContainsByPredicate([&Candidate](const FRueBookmark& Existing) { return Existing.Name.Equals(Candidate, ESearchCase::IgnoreCase); });
	};
	FString Unique = Name;
	for (int32 Suffix = 2; IsTaken(Unique); ++Suffix)
	{
		Unique = FString::Printf(TEXT("%s (%d)"), *Name.Left(MaxBookmarkNameLength - 8), Suffix);
	}
	Bookmark.Name = Unique;
	return Bookmarks.Add(MoveTemp(Bookmark));
}

bool FRueExplorationLog::RemoveBookmark(int32 Index)
{
	if (!Bookmarks.IsValidIndex(Index))
	{
		return false;
	}
	Bookmarks.RemoveAt(Index);
	return true;
}

bool FRueExplorationLog::RecordDiscovery(const FRueObjectId& Id, double SimulationSecondsSinceJ2000, const FString& WallClockUtc)
{
	if (!Id.IsValid() || !FMath::IsFinite(SimulationSecondsSinceJ2000) || HasDiscovered(Id) || Discoveries.Num() >= MaxDiscoveries)
	{
		return false;
	}
	Discoveries.Add({ Id, SimulationSecondsSinceJ2000, WallClockUtc });
	return true;
}

bool FRueExplorationLog::HasDiscovered(const FRueObjectId& Id) const
{
	return Discoveries.ContainsByPredicate([&Id](const FRueDiscovery& Entry) { return Entry.Id == Id; });
}

bool Rue::Save::Validate(const FRueExplorationState& State, TArray<FString>& OutErrors)
{
	const int32 Before = OutErrors.Num();
	if (State.SchemaVersion != FRueExplorationState::CurrentSchemaVersion)
	{
		OutErrors.Add(FString::Printf(TEXT("schemaVersion: %d is not supported (this build reads %d)"), State.SchemaVersion, FRueExplorationState::CurrentSchemaVersion));
	}
	if (!FMath::IsFinite(State.SimulationSecondsSinceJ2000))
	{
		OutErrors.Add(TEXT("clock.secondsSinceJ2000: must be finite"));
	}
	if (!FMath::IsFinite(State.ClockRate))
	{
		OutErrors.Add(TEXT("clock.rate: must be finite"));
	}
	for (const FRueObjectId& Dataset : State.DatasetIds)
	{
		if (!Dataset.IsValid())
		{
			OutErrors.Add(TEXT("datasets: invalid dataset ID"));
		}
	}
	ValidateView(State.View, TEXT("view"), OutErrors);

	const FRueExplorationLog& Log = State.Log;
	if (Log.Bookmarks.Num() > FRueExplorationLog::MaxBookmarks)
	{
		OutErrors.Add(FString::Printf(TEXT("bookmarks: more than %d entries"), FRueExplorationLog::MaxBookmarks));
	}
	TSet<FString> Names;
	for (int32 Index = 0; Index < Log.Bookmarks.Num(); ++Index)
	{
		const FRueBookmark& Bookmark = Log.Bookmarks[Index];
		const FString Path = FString::Printf(TEXT("bookmarks[%d]"), Index);
		FString Error;
		if (!FRueExplorationLog::IsValidBookmarkName(Bookmark.Name, &Error))
		{
			OutErrors.Add(Path + TEXT(".name: ") + Error);
		}
		bool bDuplicate = false;
		Names.Add(Bookmark.Name.ToLower(), &bDuplicate);
		if (bDuplicate)
		{
			OutErrors.Add(Path + TEXT(".name: duplicate bookmark name"));
		}
		if (!FMath::IsFinite(Bookmark.CreatedAtSecondsSinceJ2000))
		{
			OutErrors.Add(Path + TEXT(".createdAtSecondsSinceJ2000: must be finite"));
		}
		ValidateView(Bookmark.View, Path + TEXT(".view"), OutErrors);
	}

	if (Log.Discoveries.Num() > FRueExplorationLog::MaxDiscoveries)
	{
		OutErrors.Add(FString::Printf(TEXT("discoveries: more than %d entries"), FRueExplorationLog::MaxDiscoveries));
	}
	TSet<FRueObjectId> Seen;
	for (int32 Index = 0; Index < Log.Discoveries.Num(); ++Index)
	{
		const FRueDiscovery& Discovery = Log.Discoveries[Index];
		const FString Path = FString::Printf(TEXT("discoveries[%d]"), Index);
		if (!Discovery.Id.IsValid())
		{
			OutErrors.Add(Path + TEXT(".id: invalid"));
		}
		bool bDuplicate = false;
		Seen.Add(Discovery.Id, &bDuplicate);
		if (bDuplicate)
		{
			OutErrors.Add(Path + TEXT(".id: listed twice"));
		}
		if (!FMath::IsFinite(Discovery.FirstVisitSecondsSinceJ2000))
		{
			OutErrors.Add(Path + TEXT(".firstVisitSecondsSinceJ2000: must be finite"));
		}
	}
	return OutErrors.Num() == Before;
}

FString Rue::Save::ToJson(const FRueExplorationState& State)
{
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(Key(TEXT("schema")), SchemaName);
	Root->SetNumberField(Key(TEXT("schemaVersion")), State.SchemaVersion);
	Root->SetStringField(Key(TEXT("savedAtUtc")), State.SavedAtUtc);
	TArray<TSharedPtr<FJsonValue>> Datasets;
	for (const FRueObjectId& Dataset : State.DatasetIds)
	{
		Datasets.Add(MakeShared<FJsonValueString>(Dataset.ToString()));
	}
	Root->SetArrayField(Key(TEXT("datasets")), Datasets);

	TSharedRef<FJsonObject> Clock = MakeShared<FJsonObject>();
	Clock->SetNumberField(Key(TEXT("secondsSinceJ2000")), State.SimulationSecondsSinceJ2000);
	Clock->SetNumberField(Key(TEXT("rate")), State.ClockRate);
	Clock->SetBoolField(Key(TEXT("paused")), State.bClockPaused);
	Root->SetObjectField(Key(TEXT("clock")), Clock);

	Root->SetField(Key(TEXT("selectedId")), IdValue(State.SelectedId));
	Root->SetObjectField(Key(TEXT("view")), ViewToJson(State.View));

	TArray<TSharedPtr<FJsonValue>> Bookmarks;
	for (const FRueBookmark& Bookmark : State.Log.Bookmarks)
	{
		TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetStringField(Key(TEXT("name")), Bookmark.Name);
		Object->SetNumberField(Key(TEXT("createdAtSecondsSinceJ2000")), Bookmark.CreatedAtSecondsSinceJ2000);
		Object->SetObjectField(Key(TEXT("view")), ViewToJson(Bookmark.View));
		Bookmarks.Add(MakeShared<FJsonValueObject>(Object));
	}
	Root->SetArrayField(Key(TEXT("bookmarks")), Bookmarks);

	TArray<TSharedPtr<FJsonValue>> Discoveries;
	for (const FRueDiscovery& Discovery : State.Log.Discoveries)
	{
		TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetStringField(Key(TEXT("id")), Discovery.Id.ToString());
		Object->SetNumberField(Key(TEXT("firstVisitSecondsSinceJ2000")), Discovery.FirstVisitSecondsSinceJ2000);
		Object->SetStringField(Key(TEXT("firstVisitUtc")), Discovery.FirstVisitUtc);
		Discoveries.Add(MakeShared<FJsonValueObject>(Object));
	}
	Root->SetArrayField(Key(TEXT("discoveries")), Discoveries);

	FString Text;
	const TSharedRef<TJsonWriter<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>::Create(&Text);
	FJsonSerializer::Serialize(Root, Writer);
	return Text;
}

bool Rue::Save::FromJson(const FString& Text, FRueExplorationState& OutState, TArray<FString>& OutErrors, TArray<FString>* OutWarnings)
{
	const int32 ErrorsBefore = OutErrors.Num();
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
	{
		OutErrors.Add(TEXT("Not a valid JSON object."));
		return false;
	}
	FReader Reader(OutErrors, OutWarnings);
	const FString RootPath = TEXT("$");
	FString Schema;
	if (!Reader.String(*Root, TEXT("schema"), RootPath, Schema) || Schema != SchemaName)
	{
		OutErrors.Add(FString::Printf(TEXT("$.schema: expected '%s'"), SchemaName));
		return false;
	}
	double Version = 0.0;
	if (!Reader.Number(*Root, TEXT("schemaVersion"), RootPath, Version))
	{
		return false;
	}
	if (Version != FMath::FloorToDouble(Version) || Version < 1.0)
	{
		OutErrors.Add(TEXT("$.schemaVersion: must be a positive integer"));
		return false;
	}
	if (Version > FRueExplorationState::CurrentSchemaVersion)
	{
		OutErrors.Add(FString::Printf(TEXT("$.schemaVersion: %d was written by a newer version; this build reads up to %d"),
			static_cast<int32>(FMath::Min(Version, 1.0e9)), FRueExplorationState::CurrentSchemaVersion));
		return false;
	}

	Reader.CheckKeys(*Root, RootPath, { TEXT("schema"), TEXT("schemaVersion"), TEXT("savedAtUtc"), TEXT("datasets"), TEXT("clock"),
		TEXT("selectedId"), TEXT("view"), TEXT("bookmarks"), TEXT("discoveries") });

	FRueExplorationState Parsed;
	Parsed.SchemaVersion = static_cast<int32>(Version);
	Reader.String(*Root, TEXT("savedAtUtc"), RootPath, Parsed.SavedAtUtc, false);
	if (const TArray<TSharedPtr<FJsonValue>>* Datasets = Reader.Array(*Root, TEXT("datasets"), RootPath))
	{
		for (int32 Index = 0; Index < Datasets->Num(); ++Index)
		{
			FRueObjectId Dataset;
			const TSharedPtr<FJsonValue>& Item = (*Datasets)[Index];
			if (!Item.IsValid() || Item->Type != EJson::String || !FRueObjectId::TryParse(Item->AsString(), Dataset))
			{
				OutErrors.Add(FString::Printf(TEXT("$.datasets[%d]: must be a dataset ID"), Index));
				continue;
			}
			Parsed.DatasetIds.Add(Dataset);
		}
	}
	if (const FJsonObject* Clock = Reader.Object(*Root, TEXT("clock"), RootPath))
	{
		const FString ClockPath = TEXT("$.clock");
		Reader.CheckKeys(*Clock, ClockPath, { TEXT("secondsSinceJ2000"), TEXT("rate"), TEXT("paused") });
		Reader.Number(*Clock, TEXT("secondsSinceJ2000"), ClockPath, Parsed.SimulationSecondsSinceJ2000);
		Reader.Number(*Clock, TEXT("rate"), ClockPath, Parsed.ClockRate);
		Reader.Bool(*Clock, TEXT("paused"), ClockPath, Parsed.bClockPaused);
	}
	Reader.Id(*Root, TEXT("selectedId"), RootPath, Parsed.SelectedId, true);
	if (const FJsonObject* View = Reader.Object(*Root, TEXT("view"), RootPath))
	{
		Reader.ReadView(*View, TEXT("$.view"), Parsed.View);
	}
	if (const TArray<TSharedPtr<FJsonValue>>* Bookmarks = Reader.Array(*Root, TEXT("bookmarks"), RootPath))
	{
		for (int32 Index = 0; Index < Bookmarks->Num(); ++Index)
		{
			const FString Path = FString::Printf(TEXT("$.bookmarks[%d]"), Index);
			const TSharedPtr<FJsonValue>& Item = (*Bookmarks)[Index];
			if (!Item.IsValid() || Item->Type != EJson::Object)
			{
				OutErrors.Add(Path + TEXT(": must be an object"));
				continue;
			}
			const FJsonObject& Object = *Item->AsObject();
			Reader.CheckKeys(Object, Path, { TEXT("name"), TEXT("createdAtSecondsSinceJ2000"), TEXT("view") });
			FRueBookmark Bookmark;
			Reader.String(Object, TEXT("name"), Path, Bookmark.Name);
			Reader.Number(Object, TEXT("createdAtSecondsSinceJ2000"), Path, Bookmark.CreatedAtSecondsSinceJ2000);
			if (const FJsonObject* View = Reader.Object(Object, TEXT("view"), Path))
			{
				Reader.ReadView(*View, Path + TEXT(".view"), Bookmark.View);
			}
			Parsed.Log.Bookmarks.Add(MoveTemp(Bookmark));
		}
	}
	if (const TArray<TSharedPtr<FJsonValue>>* Discoveries = Reader.Array(*Root, TEXT("discoveries"), RootPath))
	{
		for (int32 Index = 0; Index < Discoveries->Num(); ++Index)
		{
			const FString Path = FString::Printf(TEXT("$.discoveries[%d]"), Index);
			const TSharedPtr<FJsonValue>& Item = (*Discoveries)[Index];
			if (!Item.IsValid() || Item->Type != EJson::Object)
			{
				OutErrors.Add(Path + TEXT(": must be an object"));
				continue;
			}
			const FJsonObject& Object = *Item->AsObject();
			Reader.CheckKeys(Object, Path, { TEXT("id"), TEXT("firstVisitSecondsSinceJ2000"), TEXT("firstVisitUtc") });
			FRueDiscovery Discovery;
			Reader.Id(Object, TEXT("id"), Path, Discovery.Id, false);
			Reader.Number(Object, TEXT("firstVisitSecondsSinceJ2000"), Path, Discovery.FirstVisitSecondsSinceJ2000);
			Reader.String(Object, TEXT("firstVisitUtc"), Path, Discovery.FirstVisitUtc, false);
			Parsed.Log.Discoveries.Add(MoveTemp(Discovery));
		}
	}

	if (OutErrors.Num() > ErrorsBefore || !Validate(Parsed, OutErrors))
	{
		return false;
	}
	OutState = MoveTemp(Parsed);
	return true;
}

bool Rue::Save::IsValidSlotName(const FString& Slot)
{
	if (Slot.IsEmpty() || Slot.Len() > 32)
	{
		return false;
	}
	for (const TCHAR Character : Slot)
	{
		if (!FChar::IsAlnum(Character) && Character != TEXT('_') && Character != TEXT('-'))
		{
			return false;
		}
	}
	return true;
}

FString Rue::Save::SlotPath(const FString& Slot)
{
	return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("SaveGames"), Slot + TEXT(".rue.json"));
}

bool Rue::Save::WriteFileAtomic(const FString& Path, const FString& Text, FString* OutError)
{
	auto Fail = [OutError](const FString& Message)
	{
		if (OutError)
		{
			*OutError = Message;
		}
		return false;
	};
	IFileManager& Files = IFileManager::Get();
	const FString Directory = FPaths::GetPath(Path);
	if (!Directory.IsEmpty() && !Files.DirectoryExists(*Directory) && !Files.MakeDirectory(*Directory, true))
	{
		return Fail(TEXT("Cannot create folder ") + Directory);
	}
	const FString Temporary = Path + TEXT(".tmp");
	if (!FFileHelper::SaveStringToFile(Text, *Temporary, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		return Fail(TEXT("Cannot write ") + Temporary);
	}
	if (Files.FileExists(*Path) && !Files.Move(*(Path + TEXT(".bak")), *Path, true))
	{
		Files.Delete(*Temporary);
		return Fail(TEXT("Cannot keep a backup of ") + Path);
	}
	if (!Files.Move(*Path, *Temporary, true))
	{
		return Fail(TEXT("Cannot move the new save into place: ") + Path);
	}
	return true;
}
