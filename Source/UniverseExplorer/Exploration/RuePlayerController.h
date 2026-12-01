#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "Core/RueObjectId.h"
#include "Save/RueExplorationState.h"
#include "RuePlayerController.generated.h"

class ARueExplorerPawn;
class ARueSystemView;
class SRueMainOverlay;
class URueExplorationSubsystem;
class UInputAction;
class UInputMappingContext;
struct FInputActionValue;

UENUM()
enum class ERueTimeControl : uint8
{
	TogglePause,
	Slower,
	Faster,
	Reverse,
	Reset,
	StepBackDay,
	StepForwardDay,
	RealTime
};

/**
 * Interaction layer: input (Enhanced Input, created at runtime so no input assets are needed and
 * mappings stay remappable), picking, selection, focus and time controls, and the Slate UI.
 * All actions go through the same subsystem APIs as the console commands.
 */
UCLASS()
class UNIVERSEEXPLORER_API ARuePlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	ARuePlayerController();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void SetupInputComponent() override;
	virtual void PlayerTick(float DeltaTime) override;

	bool SelectObject(const FRueObjectId& Id);
	void ClearSelection();
	FRueObjectId GetSelectedId() const;
	void FocusOn(const FRueObjectId& Id);
	void FocusSelected();
	void ApplyTimeControl(ERueTimeControl Control);

	void ToggleOrbits();
	bool AreOrbitsVisible() const;
	void ToggleLabels() { bLabelsVisible = !bLabelsVisible; }
	bool AreLabelsVisible() const { return bLabelsVisible; }
	void ToggleUi();
	bool IsUiVisible() const { return bUiVisible; }
	void ToggleDeveloperOverlay() { bDeveloperOverlay = !bDeveloperOverlay; }
	bool IsDeveloperOverlayVisible() const { return bDeveloperOverlay; }
	void ToggleCameraMode();

	// --- M5 exploration ---
	/** Enters or leaves the spacecraft. */
	void ToggleShip();
	/** Landing autopilot / take-off. */
	void ToggleLanding();
	/** Top-down system map; a second call restores the previous view. The selection is never changed. */
	void ToggleMapView();
	bool IsMapView() const { return bMapView; }
	/** True once the opening view has been placed (before that the camera position is a placeholder). */
	bool HasInitialView() const { return bInitialViewSet; }
	int32 AddBookmark(const FString& Name = FString());
	void GoToBookmark(int32 Index);
	void RemoveBookmark(int32 Index);
	bool SaveToSlot(const FString& Slot);
	bool LoadFromSlot(const FString& Slot);
	URueExplorationSubsystem* GetExploration() const;

	// --- M6 procedural systems ---
	/**
	 * With a seed: visits that standalone procedural system (M6). Without: visits a random star of
	 * the procedural galaxy within ~50 pc of the camera (M7).
	 */
	bool GenerateSystem(TOptional<uint64> Seed = {});
	/** Returns to the solar system (startup catalogs). */
	bool ReturnToSol();

	// --- M9 settings and accessibility ---
	/** Shows or hides the settings panel (F10 / the Settings button). */
	void ToggleSettingsPanel() { bSettingsPanelVisible = !bSettingsPanelVisible; }
	bool IsSettingsPanelVisible() const { return bSettingsPanelVisible; }
	/** Applies the stored user settings when they changed (or always with bForce). */
	void ApplyUserSettings(bool bForce = false);
	/** Base look rate (rad per pixel) that the user's sensitivity multiplies. */
	static constexpr float BaseLookSensitivity = 0.0035f;
	/**
	 * M10 in-app rebinding: gives a remappable action a new keyboard key (validated by
	 * FRueUserSettings::ValidateBinding), saves it and applies it at once. Returns the error, empty on success.
	 */
	FString RebindKey(FName ActionName, const FKey& Key);
	/** True when the active mapping context maps Key to the action (tests and the settings panel). */
	bool IsKeyMapped(FName ActionName, const FKey& Key) const;
	/** The HUD overlay (tests drive its key capture). */
	TSharedPtr<class SRueMainOverlay> GetOverlayWidget() const { return Overlay; }

	// --- M8 advanced simulation ---
	/** Switches between Kepler orbits and the selective N-body mode (when the loaded system supports it). */
	void ToggleGravityMode();
	/** Jumps to an eclipse's greatest instant (paused) and frames it: Earth from the Sun's side (solar) or the Moon from Earth's side (lunar). */
	void GoToEclipse(const struct FRueEclipse& Eclipse);

	// --- M7 galaxy scale ---
	/**
	 * Makes a galaxy star's system the active one, keeping the camera where it is in the galaxy
	 * (the frame is shifted, not the camera). bFlyTo then flies to the star.
	 */
	bool VisitGalaxyStar(const FRueObjectId& StarId, bool bFlyTo = true);
	/** Face-on view of the Milky Way from above the Galactic north pole; a second call restores the previous view. */
	void ToggleGalaxyMap();
	bool IsGalaxyMap() const { return bGalaxyMap; }
	/** Seamless entry: approaching a galaxy star (or the Sun) closer than this activates its system. */
	double SystemEntryDistanceM = 3.0e14; // ~2,000 au
	/** Human-readable scale band of the current camera position (UI, tests). */
	FString GetScaleBandName() const;

	ARueExplorerPawn* GetExplorerPawn() const;
	ARueSystemView* GetSystemView() const;
	class ARueGalaxyView* GetGalaxyView() const;

	/** Body whose marker or disc is under the screen position, or an invalid ID. */
	FRueObjectId PickAt(const FVector2D& ScreenPosition) const;

private:
	void CreateInputActions();
	UInputAction* MakeAction(const TCHAR* Name, int32 ValueType);

	void OnLook(const FInputActionValue& Value);
	void OnLookGamepad(const FInputActionValue& Value);
	void OnZoom(const FInputActionValue& Value);
	void OnMove(const FInputActionValue& Value);
	void OnBoostStarted(const FInputActionValue& Value);
	void OnBoostCompleted(const FInputActionValue& Value);
	void OnSelect(const FInputActionValue& Value);
	void OnFocus(const FInputActionValue& Value);
	void OnClear(const FInputActionValue& Value);
	void OnPause(const FInputActionValue& Value);
	void OnFaster(const FInputActionValue& Value);
	void OnSlower(const FInputActionValue& Value);
	void OnReverse(const FInputActionValue& Value);
	void OnToggleUi(const FInputActionValue& Value);
	void OnToggleOrbits(const FInputActionValue& Value);
	void OnToggleLabels(const FInputActionValue& Value);
	void OnToggleMode(const FInputActionValue& Value);
	void OnToggleDebug(const FInputActionValue& Value);
	void OnRoll(const FInputActionValue& Value);
	void OnToggleShip(const FInputActionValue& Value);
	void OnLand(const FInputActionValue& Value);
	void OnBookmark(const FInputActionValue& Value);
	void OnMap(const FInputActionValue& Value);
	void OnQuickSave(const FInputActionValue& Value);
	void OnQuickLoad(const FInputActionValue& Value);
	void OnNewSystem(const FInputActionValue& Value);
	void OnHomeSystem(const FInputActionValue& Value);
	void OnGalaxyMap(const FInputActionValue& Value);
	/** Enters the system of a galaxy star (or the Sun) the camera has come close to (M7). */
	void UpdateSystemEntry();
	/** Translation (active-system metres) taking positions from the previous system frame to the current one. */
	FVector3d FrameShiftSince(const FVector3d& PreviousOriginPc) const;
	/** Places the camera for the loaded system: Earth if present, else an overview of the primary star. */
	void SetOpeningView();

	UPROPERTY()
	TObjectPtr<UInputMappingContext> MappingContext;

	UPROPERTY()
	TMap<FName, TObjectPtr<UInputAction>> Actions;

	TSharedPtr<SRueMainOverlay> Overlay;
	mutable TWeakObjectPtr<ARueSystemView> CachedSystemView;
	mutable TWeakObjectPtr<class ARueGalaxyView> CachedGalaxyView;
	bool bLabelsVisible = true;
	bool bUiVisible = true;
	bool bDeveloperOverlay = false;
	bool bInitialViewSet = false;
	double LastClickTimeS = -1.0;
	FRueObjectId LastClickedId;
	bool bMapView = false;
	FRueSavedView PreMapView;
	bool bGalaxyMap = false;
	FRueSavedView PreGalaxyMapView;
	double NextSystemEntryCheckS = 0.0;
	// M9 settings state.
	void RebuildOverlay();
	/** Swaps in a mapping context built from the current key bindings (M10). */
	void RebuildKeyMappings();
	TMap<FName, FKey> AppliedKeyBindings;
	void OnSettings(const FInputActionValue& Value);
	bool bSettingsPanelVisible = false;
	bool bInvertLookY = false;
	uint32 AppliedSettingsRevision = 0;
	float AppliedUiScale = -1.0f;
	bool bAppliedHighContrast = false;
	float AppliedMoveSpeed = -1.0f;
	int32 AppliedQuality = -1;
	int32 AppliedDisplayMode = -1;
};
