#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "RueUserSettings.generated.h"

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
	/** Keyboard key per remappable action (see RemappableActions); applied at the next start. */
	TMap<FName, FKey> KeyBindings;

	FString ToJson() const;
	/** False only when the text is not a JSON object of this schema; value problems become warnings. */
	static bool ParseJson(const FString& Text, FRueUserSettings& OutSettings, TArray<FString>& OutWarnings);

	/** Single-key actions whose keyboard key can be remapped (movement axes keep WASD/QE). */
	static TConstArrayView<FName> RemappableActions();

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
	/** Replaces the settings (values outside their ranges are rejected with a warning), saves them, bumps the revision. */
	void Set(const FRueUserSettings& NewSettings);
	/** Changes on every Set, so consumers can re-apply. */
	uint32 GetRevision() const { return Revision; }

	FString GetFilePath() const;
	/** Problems found when the file was read (empty when it was clean or absent). */
	const TArray<FString>& GetLoadWarnings() const { return LoadWarnings; }

	/** Tests: use another file (empty = the default) and reload from it. */
	void SetFilePathForTesting(const FString& Path);

private:
	void Load();
	bool Save() const;

	FRueUserSettings Settings;
	TArray<FString> LoadWarnings;
	FString FilePathOverride;
	uint32 Revision = 1;
};
