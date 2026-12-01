#include "Core/RueUserSettings.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UniverseExplorer.h"

const TCHAR* LexToString(ERueQualityLevel Level)
{
	switch (Level)
	{
	case ERueQualityLevel::Low: return TEXT("low");
	case ERueQualityLevel::Medium: return TEXT("medium");
	case ERueQualityLevel::High:
	default: return TEXT("high");
	}
}

const TCHAR* LexToString(ERueDisplayMode Mode)
{
	switch (Mode)
	{
	case ERueDisplayMode::Borderless: return TEXT("borderless");
	case ERueDisplayMode::Fullscreen: return TEXT("fullscreen");
	case ERueDisplayMode::Windowed:
	default: return TEXT("windowed");
	}
}

namespace
{
	const TCHAR* const Schema = TEXT("rue.user-settings");
	const TCHAR* const KnownKeys[] = { TEXT("schema"), TEXT("schemaVersion"), TEXT("uiScale"), TEXT("highContrast"), TEXT("lookSensitivity"),
		TEXT("invertLookY"), TEXT("movementSpeed"), TEXT("quality"), TEXT("displayMode"), TEXT("enhancedVisibility"), TEXT("nBodyGravity"), TEXT("keyBindings") };

	bool InRange(double Value, double Min, double Max)
	{
		return FMath::IsFinite(Value) && Value >= Min && Value <= Max;
	}

	template <typename EnumType>
	bool ParseEnum(const FString& Text, EnumType& Out, std::initializer_list<EnumType> Values)
	{
		for (const EnumType Value : Values)
		{
			if (Text.Equals(LexToString(Value), ESearchCase::IgnoreCase))
			{
				Out = Value;
				return true;
			}
		}
		return false;
	}
}

TConstArrayView<FName> FRueUserSettings::RemappableActions()
{
	static const FName Actions[] = { TEXT("Focus"), TEXT("Clear"), TEXT("Pause"), TEXT("Faster"), TEXT("Slower"), TEXT("Reverse"), TEXT("ToggleUi"),
		TEXT("ToggleOrbits"), TEXT("ToggleLabels"), TEXT("ToggleMode"), TEXT("ToggleDebug"), TEXT("ToggleShip"), TEXT("Land"), TEXT("Bookmark"),
		TEXT("Map"), TEXT("QuickSave"), TEXT("QuickLoad"), TEXT("NewSystem"), TEXT("HomeSystem"), TEXT("GalaxyMap"), TEXT("Boost"), TEXT("Settings") };
	return MakeArrayView(Actions);
}

bool FRueUserSettings::operator==(const FRueUserSettings& Other) const
{
	if (KeyBindings.Num() != Other.KeyBindings.Num())
	{
		return false;
	}
	for (const TPair<FName, FKey>& Pair : KeyBindings)
	{
		const FKey* OtherKey = Other.KeyBindings.Find(Pair.Key);
		if (!OtherKey || *OtherKey != Pair.Value)
		{
			return false;
		}
	}
	return UiScale == Other.UiScale && bHighContrast == Other.bHighContrast && LookSensitivity == Other.LookSensitivity && bInvertLookY == Other.bInvertLookY
		&& MovementSpeed == Other.MovementSpeed && Quality == Other.Quality && DisplayMode == Other.DisplayMode && bEnhancedVisibility == Other.bEnhancedVisibility
		&& bNBodyGravity == Other.bNBodyGravity;
}

FString FRueUserSettings::ToJson() const
{
	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("schema"), Schema);
	Root->SetNumberField(TEXT("schemaVersion"), 1);
	Root->SetNumberField(TEXT("uiScale"), UiScale);
	Root->SetBoolField(TEXT("highContrast"), bHighContrast);
	Root->SetNumberField(TEXT("lookSensitivity"), LookSensitivity);
	Root->SetBoolField(TEXT("invertLookY"), bInvertLookY);
	Root->SetNumberField(TEXT("movementSpeed"), MovementSpeed);
	Root->SetStringField(TEXT("quality"), LexToString(Quality));
	Root->SetStringField(TEXT("displayMode"), LexToString(DisplayMode));
	Root->SetBoolField(TEXT("enhancedVisibility"), bEnhancedVisibility);
	Root->SetBoolField(TEXT("nBodyGravity"), bNBodyGravity);
	const TSharedRef<FJsonObject> Bindings = MakeShared<FJsonObject>();
	TArray<FName> Names;
	KeyBindings.GetKeys(Names);
	Names.Sort([](const FName& A, const FName& B) { return A.LexicalLess(B); });
	for (const FName& Name : Names)
	{
		Bindings->SetStringField(Name.ToString(), KeyBindings[Name].GetFName().ToString());
	}
	Root->SetObjectField(TEXT("keyBindings"), Bindings);
	FString Text;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Text);
	FJsonSerializer::Serialize(Root, Writer);
	return Text + TEXT("\n");
}

bool FRueUserSettings::ParseJson(const FString& Text, FRueUserSettings& Out, TArray<FString>& OutWarnings)
{
	TSharedPtr<FJsonObject> Root;
	FString SchemaText;
	int32 Version = 0;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid()
		|| !Root->TryGetStringField(TEXT("schema"), SchemaText) || SchemaText != Schema || !Root->TryGetNumberField(TEXT("schemaVersion"), Version) || Version != 1)
	{
		OutWarnings.Add(TEXT("not a 'rue.user-settings' version 1 file; defaults used"));
		return false;
	}
	FRueUserSettings Settings;
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Root->Values)
	{
		bool bKnown = false;
		for (const TCHAR* Key : KnownKeys)
		{
			bKnown |= Pair.Key == Key;
		}
		if (!bKnown)
		{
			OutWarnings.Add(FString::Printf(TEXT("unknown key '%s' ignored"), *Pair.Key));
		}
	}
	auto Number = [&](const TCHAR* Key, double Min, double Max, float& Field)
	{
		double Value = 0.0;
		if (!Root->HasField(Key))
		{
			return;
		}
		if (!Root->TryGetNumberField(Key, Value) || !InRange(Value, Min, Max))
		{
			OutWarnings.Add(FString::Printf(TEXT("%s: expected a number in [%g, %g]; default %g kept"), Key, Min, Max, Field));
			return;
		}
		Field = static_cast<float>(Value);
	};
	auto Bool = [&](const TCHAR* Key, bool& Field)
	{
		// Strict: the JSON reader would also accept numbers and strings as booleans.
		const TSharedPtr<FJsonValue> Value = Root->TryGetField(Key);
		if (!Value.IsValid())
		{
			return;
		}
		if (Value->Type != EJson::Boolean)
		{
			OutWarnings.Add(FString::Printf(TEXT("%s: expected true or false; default kept"), Key));
			return;
		}
		Field = Value->AsBool();
	};
	Number(TEXT("uiScale"), MinUiScale, MaxUiScale, Settings.UiScale);
	Bool(TEXT("highContrast"), Settings.bHighContrast);
	Number(TEXT("lookSensitivity"), MinMultiplier, MaxMultiplier, Settings.LookSensitivity);
	Bool(TEXT("invertLookY"), Settings.bInvertLookY);
	Number(TEXT("movementSpeed"), MinMultiplier, MaxMultiplier, Settings.MovementSpeed);
	Bool(TEXT("nBodyGravity"), Settings.bNBodyGravity);
	Bool(TEXT("enhancedVisibility"), Settings.bEnhancedVisibility);
	FString EnumText;
	if (Root->TryGetStringField(TEXT("quality"), EnumText)
		&& !ParseEnum(EnumText, Settings.Quality, { ERueQualityLevel::Low, ERueQualityLevel::Medium, ERueQualityLevel::High }))
	{
		OutWarnings.Add(FString::Printf(TEXT("quality: unknown value '%s' (low, medium, high); default kept"), *EnumText));
	}
	if (Root->TryGetStringField(TEXT("displayMode"), EnumText)
		&& !ParseEnum(EnumText, Settings.DisplayMode, { ERueDisplayMode::Windowed, ERueDisplayMode::Borderless, ERueDisplayMode::Fullscreen }))
	{
		OutWarnings.Add(FString::Printf(TEXT("displayMode: unknown value '%s' (windowed, borderless, fullscreen); default kept"), *EnumText));
	}
	const TSharedPtr<FJsonObject>* Bindings = nullptr;
	if (Root->TryGetObjectField(TEXT("keyBindings"), Bindings))
	{
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*Bindings)->Values)
		{
			const FName Action(*Pair.Key);
			const FKey Key(*Pair.Value->AsString());
			if (!RemappableActions().Contains(Action))
			{
				OutWarnings.Add(FString::Printf(TEXT("keyBindings: '%s' is not a remappable action"), *Pair.Key));
			}
			else if (!Key.IsValid() || Key.IsGamepadKey() || Key.IsMouseButton() || Key.IsAxis1D() || Key.IsAxis2D())
			{
				OutWarnings.Add(FString::Printf(TEXT("keyBindings: '%s' is not a keyboard key"), *Pair.Value->AsString()));
			}
			else
			{
				Settings.KeyBindings.Add(Action, Key);
			}
		}
	}
	Out = MoveTemp(Settings);
	return true;
}

void URueUserSettingsSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Load();
}

FString URueUserSettingsSubsystem::GetFilePath() const
{
	return FilePathOverride.IsEmpty() ? FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("rue_user_settings.json")) : FilePathOverride;
}

void URueUserSettingsSubsystem::SetFilePathForTesting(const FString& Path)
{
	FilePathOverride = Path;
	Load();
}

void URueUserSettingsSubsystem::Load()
{
	Settings = FRueUserSettings();
	LoadWarnings.Reset();
	FString Text;
	if (FFileHelper::LoadFileToString(Text, *GetFilePath()))
	{
		FRueUserSettings::ParseJson(Text, Settings, LoadWarnings);
		for (const FString& Warning : LoadWarnings)
		{
			UE_LOG(LogRue, Warning, TEXT("User settings (%s): %s"), *GetFilePath(), *Warning);
		}
	}
	++Revision;
}

void URueUserSettingsSubsystem::Set(const FRueUserSettings& NewSettings)
{
	// Validate through the same rules as the file, so an invalid value never becomes current.
	TArray<FString> Warnings;
	FRueUserSettings Checked;
	FRueUserSettings::ParseJson(NewSettings.ToJson(), Checked, Warnings);
	for (const FString& Warning : Warnings)
	{
		UE_LOG(LogRue, Warning, TEXT("User settings rejected a value: %s"), *Warning);
	}
	if (Checked == Settings)
	{
		return;
	}
	Settings = MoveTemp(Checked);
	++Revision;
	if (!Save())
	{
		UE_LOG(LogRue, Warning, TEXT("User settings could not be written to %s"), *GetFilePath());
	}
}

bool URueUserSettingsSubsystem::Save() const
{
	const FString Path = GetFilePath();
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
	return FFileHelper::SaveStringToFile(Settings.ToJson(), *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}
