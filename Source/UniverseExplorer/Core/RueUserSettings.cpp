#include "Core/RueUserSettings.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/GameInstance.h"
#include "GameFramework/InputSettings.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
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

FString FRueUserSettings::ActionLabel(FName Action)
{
	static const TMap<FName, FString> Labels = {
		{ TEXT("Focus"), TEXT("Focus selection") }, { TEXT("Clear"), TEXT("Deselect") }, { TEXT("Pause"), TEXT("Pause / play") },
		{ TEXT("Faster"), TEXT("Faster time") }, { TEXT("Slower"), TEXT("Slower time") }, { TEXT("Reverse"), TEXT("Reverse time") },
		{ TEXT("ToggleUi"), TEXT("Hide UI") }, { TEXT("ToggleOrbits"), TEXT("Orbit lines") }, { TEXT("ToggleLabels"), TEXT("Labels") },
		{ TEXT("ToggleMode"), TEXT("Orbit / free camera") }, { TEXT("ToggleDebug"), TEXT("Developer overlay") }, { TEXT("ToggleShip"), TEXT("Ship") },
		{ TEXT("Land"), TEXT("Land / lift-off") }, { TEXT("Bookmark"), TEXT("Bookmark view") }, { TEXT("Map"), TEXT("System map") },
		{ TEXT("QuickSave"), TEXT("Quick save") }, { TEXT("QuickLoad"), TEXT("Quick load") }, { TEXT("NewSystem"), TEXT("New system") },
		{ TEXT("HomeSystem"), TEXT("Back to Sol") }, { TEXT("GalaxyMap"), TEXT("Galaxy map") }, { TEXT("Boost"), TEXT("Boost") },
		{ TEXT("Settings"), TEXT("Settings") } };
	const FString* Label = Labels.Find(Action);
	return Label ? *Label : Action.ToString();
}

FKey FRueUserSettings::DefaultKey(FName Action)
{
	// Keep in step with ARuePlayerController::CreateInputActions (the runtime polish scenario checks the mapping).
	static const TMap<FName, FKey> Defaults = {
		{ TEXT("Focus"), EKeys::F }, { TEXT("Clear"), EKeys::Escape }, { TEXT("Pause"), EKeys::SpaceBar }, { TEXT("Faster"), EKeys::Period },
		{ TEXT("Slower"), EKeys::Comma }, { TEXT("Reverse"), EKeys::R }, { TEXT("ToggleUi"), EKeys::H }, { TEXT("ToggleOrbits"), EKeys::O },
		{ TEXT("ToggleLabels"), EKeys::L }, { TEXT("ToggleMode"), EKeys::Tab }, { TEXT("ToggleDebug"), EKeys::F3 }, { TEXT("ToggleShip"), EKeys::V },
		{ TEXT("Land"), EKeys::J }, { TEXT("Bookmark"), EKeys::B }, { TEXT("Map"), EKeys::M }, { TEXT("QuickSave"), EKeys::F5 },
		{ TEXT("QuickLoad"), EKeys::F9 }, { TEXT("NewSystem"), EKeys::G }, { TEXT("HomeSystem"), EKeys::Home }, { TEXT("GalaxyMap"), EKeys::N },
		{ TEXT("Boost"), EKeys::LeftShift }, { TEXT("Settings"), EKeys::F10 } };
	const FKey* Key = Defaults.Find(Action);
	return Key ? *Key : FKey();
}

TConstArrayView<FKey> FRueUserSettings::ReservedKeys()
{
	static const FKey Keys[] = { EKeys::W, EKeys::A, EKeys::S, EKeys::D, EKeys::Q, EKeys::E, EKeys::Z, EKeys::C };
	return MakeArrayView(Keys);
}

FKey FRueUserSettings::KeyFor(FName Action) const
{
	const FKey* Bound = KeyBindings.Find(Action);
	return Bound ? *Bound : DefaultKey(Action);
}

FString FRueUserSettings::KeyName(FName Action) const
{
	return KeyFor(Action).GetDisplayName().ToString();
}

FString FRueUserSettings::EngineKeyUse(const FKey& Key)
{
	// UGameViewportClient::InputKey handles both before the player controller (UE 5.8 GameViewportClient.cpp).
	const UInputSettings* Input = GetDefault<UInputSettings>();
	if (Key == EKeys::F11 && Input->bF11TogglesFullscreen)
	{
		return TEXT("F11 toggles fullscreen");
	}
#if ALLOW_CONSOLE
	if (Input->ConsoleKeys.Contains(Key))
	{
		return FString::Printf(TEXT("%s opens the developer console"), *Key.GetDisplayName().ToString());
	}
#endif
	return FString();
}

FName FRueUserSettings::ActionForKey(const FKey& Key) const
{
	for (const FName& Action : RemappableActions())
	{
		if (KeyFor(Action) == Key)
		{
			return Action;
		}
	}
	return NAME_None;
}

FString FRueUserSettings::ValidateBinding(FName Action, const FKey& Key) const
{
	if (!RemappableActions().Contains(Action))
	{
		return FString::Printf(TEXT("'%s' is not a remappable action"), *Action.ToString());
	}
	if (!Key.IsValid() || Key.IsGamepadKey() || Key.IsMouseButton() || Key.IsAxis1D() || Key.IsAxis2D() || Key.IsAxis3D() || Key.IsTouch())
	{
		return FString::Printf(TEXT("'%s' is not a keyboard key"), *Key.GetFName().ToString());
	}
	if (ReservedKeys().Contains(Key))
	{
		return FString::Printf(TEXT("%s is reserved for movement (WASD/QE) and roll (Z/C)"), *Key.GetDisplayName().ToString());
	}
	const FString EngineUse = EngineKeyUse(Key);
	if (!EngineUse.IsEmpty())
	{
		return FString::Printf(TEXT("%s, so the game never receives it"), *EngineUse);
	}
	const FName Owner = ActionForKey(Key);
	if (Owner != NAME_None && Owner != Action)
	{
		return FString::Printf(TEXT("%s is already the key of %s"), *Key.GetDisplayName().ToString(), *ActionLabel(Owner));
	}
	return FString();
}

FString FRueUserSettings::Rebind(FName Action, const FKey& Key)
{
	const FString Error = ValidateBinding(Action, Key);
	if (!Error.IsEmpty())
	{
		return Error;
	}
	if (Key == DefaultKey(Action))
	{
		KeyBindings.Remove(Action);
	}
	else
	{
		KeyBindings.Add(Action, Key);
	}
	return FString();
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
			else if (!Key.IsValid() || Key.IsGamepadKey() || Key.IsMouseButton() || Key.IsAxis1D() || Key.IsAxis2D() || Key.IsAxis3D() || Key.IsTouch())
			{
				OutWarnings.Add(FString::Printf(TEXT("keyBindings: '%s' is not a keyboard key"), *Pair.Value->AsString()));
			}
			else if (ReservedKeys().Contains(Key))
			{
				OutWarnings.Add(FString::Printf(TEXT("keyBindings: %s is reserved for movement and roll; '%s' keeps its default"), *Pair.Value->AsString(), *Pair.Key));
			}
			else if (!EngineKeyUse(Key).IsEmpty())
			{
				OutWarnings.Add(FString::Printf(TEXT("keyBindings: %s never reaches the game (%s); '%s' keeps its default"), *Pair.Value->AsString(), *EngineKeyUse(Key), *Pair.Key));
			}
			else if (Key != DefaultKey(Action))
			{
				Settings.KeyBindings.Add(Action, Key);
			}
		}
		// Two actions on one key: drop the user bindings involved (their defaults return) until no key is shared.
		for (bool bConflict = true; bConflict;)
		{
			bConflict = false;
			TMap<FKey, FName> Owners;
			for (const FName& Action : RemappableActions())
			{
				const FKey Key = Settings.KeyFor(Action);
				if (const FName* Other = Owners.Find(Key))
				{
					OutWarnings.Add(FString::Printf(TEXT("keyBindings: %s and %s both use %s; their default keys are kept"),
						*Other->ToString(), *Action.ToString(), *Key.GetFName().ToString()));
					Settings.KeyBindings.Remove(*Other);
					Settings.KeyBindings.Remove(Action);
					bConflict = true;
					break;
				}
				Owners.Add(Key, Action);
			}
		}
	}
	Out = MoveTemp(Settings);
	return true;
}

void URueUserSettingsSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	// F20: an automated session names its own file before the first load, so not even the startup reads the user's.
	if (FParse::Value(FCommandLine::Get(), SessionFileSwitch, SessionFilePath) && !SessionFilePath.IsEmpty())
	{
		if (FPaths::IsRelative(SessionFilePath))
		{
			SessionFilePath = FPaths::Combine(FPaths::ProjectSavedDir(), SessionFilePath);
		}
		UE_LOG(LogRue, Log, TEXT("User settings: this session uses %s (-%s)"), *SessionFilePath, SessionFileSwitch);
	}
	Load();
}

const FRueUserSettings& URueUserSettingsSubsystem::GetOrDefault(const UGameInstance* GameInstance)
{
	static const FRueUserSettings Defaults{};
	const URueUserSettingsSubsystem* Subsystem = GameInstance ? GameInstance->GetSubsystem<URueUserSettingsSubsystem>() : nullptr;
	return Subsystem ? Subsystem->Get() : Defaults;
}

FString URueUserSettingsSubsystem::GetFilePath() const
{
	if (!FilePathOverride.IsEmpty())
	{
		return FilePathOverride;
	}
	return !SessionFilePath.IsEmpty() ? SessionFilePath : FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("rue_user_settings.json"));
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
