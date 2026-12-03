#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "RueUserSettings.generated.h"

class UGameInstance;

/** Rendering budget preset (M9, design board "quality level"; ADR-028). */
enum class ERueQualityLevel : uint8
{
	Low,
	Medium,
	High
};

/** Window mode (design board "display mode"). */
enum class ERueDisplayMode : uint8
{
	Windowed,
	Borderless,
	Fullscreen
};

UNIVERSEEXPLORER_API const TCHAR* LexToString(ERueQualityLevel Level);
UNIVERSEEXPLORER_API const TCHAR* LexToString(ERueDisplayMode Mode);

/**
 * Per-user preferences (M9; UX_SPECIFICATION.md "Accessibility"): scalable text, high contrast,
 * look sensitivity and movement speed, quality, display mode, gravity mode and keyboard remapping.
 * Stored as JSON (schema "rue.user-settings" v1) in Saved/rue_user_settings.json. Out-of-range or
 * malformed values fall back to their defaults with a warning; they are never silently clamped.
 */
struct UNIVERSEEXPLORER_API FRueUserSettings
{
	static constexpr float MinUiScale = 0.75f;
	static constexpr float MaxUiScale = 2.0f;
	static constexpr float MinMultiplier = 0.25f;
	static constexpr float MaxMultiplier = 4.0f;

	/** Text and panel scale. */
	float UiScale = 1.0f;
	/** Opaque panels, pure white text, stronger accents. */
	bool bHighContrast = false;
	/** Multiplies the look / orbit rotation rate. */
	float LookSensitivity = 1.0f;
	bool bInvertLookY = false;
	/** Free-flight and ship speed setting (the mouse wheel changes it too). */
	float MovementSpeed = 1.0f;
	ERueQualityLevel Quality = ERueQualityLevel::High;
	ERueDisplayMode DisplayMode = ERueDisplayMode::Windowed;
	/**
	 * The boards' display mode: true = enhanced visibility (galaxy light and nebulae brightened, as
	 * disclosed in the UI); false = realistic brightness (the same exposure as the stars).
	 */
	bool bEnhancedVisibility = true;
	bool bNBodyGravity = false;
	/**
	 * Keyboard key per remappable action (see RemappableActions). Only keys that differ from the
	 * default are stored. Applied live by the player controller (M10; the settings panel rebinds them).
	 */
	TMap<FName, FKey> KeyBindings;

	FString ToJson() const;
	/** False only when the text is not a JSON object of this schema; value problems become warnings. */
	static bool ParseJson(const FString& Text, FRueUserSettings& OutSettings, TArray<FString>& OutWarnings);

	/** Single-key actions whose keyboard key can be remapped (movement axes keep WASD/QE). */
	static TConstArrayView<FName> RemappableActions();
	/** Readable name of a remappable action for the UI ("ToggleShip" -> "Ship"); the name itself for others. */
	static FString ActionLabel(FName Action);
	/** Default keyboard key of a remappable action (an invalid key for any other name). */
	static FKey DefaultKey(FName Action);
	/** Keyboard keys of the fixed bindings (WASD/QE movement, Z/C roll); no action can take them. */
	static TConstArrayView<FKey> ReservedKeys();
	/** The key that triggers a remappable action: the user's binding, else the default. */
	FKey KeyFor(FName Action) const;
	/** Display name of the key that triggers a remappable action now ("M", or "K" after a rebinding): messages and labels name it. */
	FString KeyName(FName Action) const;
	/** The remappable action whose current key is Key (NAME_None if none). */
	FName ActionForKey(const FKey& Key) const;
	/**
	 * Empty when the engine passes Key on to the game; otherwise what the engine uses it for. The game viewport takes
	 * F11 to toggle fullscreen (DefaultInput.ini bF11TogglesFullscreen) before the player controller sees it, and in
	 * builds with the developer console the console keys open it. No action can be bound to such a key.
	 */
	static FString EngineKeyUse(const FKey& Key);
	/**
	 * Empty when Action may use Key; otherwise the reason it may not: not a remappable action, not a
	 * keyboard key, reserved for movement, kept by the engine (EngineKeyUse), or the current key of another action.
	 */
	FString ValidateBinding(FName Action, const FKey& Key) const;
	/** Binds Action to Key after ValidateBinding (the default key removes the entry). Returns the error, empty on success. */
	FString Rebind(FName Action, const FKey& Key);
	/** Restores every default key binding (the other settings are kept). */
	void ResetKeyBindings() { KeyBindings.Reset(); }

	bool operator==(const FRueUserSettings& Other) const;
};

/** Loads the settings at startup and saves them on every change. */
UCLASS()
class UNIVERSEEXPLORER_API URueUserSettingsSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	const FRueUserSettings& Get() const { return Settings; }
	/** The settings of the game instance's user, or the defaults without one (messages that name the current keys). */
	static const FRueUserSettings& GetOrDefault(const UGameInstance* GameInstance);
	/** Replaces the settings (values outside their ranges are rejected with a warning), saves them, bumps the revision. */
	void Set(const FRueUserSettings& NewSettings);
	/** Changes on every Set, so consumers can re-apply. */
	uint32 GetRevision() const { return Revision; }

	/**
	 * The file the settings are read from and saved to: the test override, else the session's file (-RueUserSettings=),
	 * else the user's Saved/rue_user_settings.json.
	 */
	FString GetFilePath() const;
	/** Problems found when the file was read (empty when it was clean or absent). */
	const TArray<FString>& GetLoadWarnings() const { return LoadWarnings; }

	/** Tests: use another file (empty = the session's file, see GetFilePath) and reload from it. */
	void SetFilePathForTesting(const FString& Path);

	/**
	 * Command-line switch of automated sessions (F20): -RueUserSettings=<file> replaces Saved/rue_user_settings.json for the
	 * whole session, the startup load included, so a test run never reads or writes the user's file. A relative path is
	 * taken from the project's Saved directory.
	 */
	static constexpr const TCHAR* SessionFileSwitch = TEXT("RueUserSettings=");

private:
	void Load();
	bool Save() const;

	FRueUserSettings Settings;
	TArray<FString> LoadWarnings;
	FString FilePathOverride;
	/** The session's settings file (-RueUserSettings=); empty without the switch. */
	FString SessionFilePath;
	uint32 Revision = 1;
};
