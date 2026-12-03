#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "Core/RueObjectId.h"
#include "Core/RueUserSettings.h"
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
 * F120: which orbit lines are drawn. The global toggle (O, the Orbits button) shows or hides every line and forgets the
 * choices made for single bodies; the inspector's Show orbit / Hide orbit sets one body's line against it until then, in
 * the star system it was made in. A choice made under another revision of the active catalog (FRueCatalog::GetRevision:
 * a star-system switch, Sol, a load that changes the system) no longer applies, so a line hidden before a visit elsewhere
 * is drawn again on return.
 */
struct FRueOrbitLineChoices
{
	/**
	 * True when Id's orbit line is drawn: its own choice, if made under the active catalog's revision CatalogRevision, else
	 * the global toggle's state bAllShown.
	 */
	bool IsShown(const FRueObjectId& Id, bool bAllShown, uint32 CatalogRevision) const
	{
		const bool* Choice = CatalogRevision == ChoicesCatalogRevision ? Choices.Find(Id) : nullptr;
		return Choice ? *Choice : bAllShown;
	}
	/** Shows Id's line if it is hidden, hides it if it is shown; first forgets the choices made under another catalog revision. */
	void Toggle(const FRueObjectId& Id, bool bAllShown, uint32 CatalogRevision)
	{
		if (CatalogRevision != ChoicesCatalogRevision)
		{
			Choices.Reset(); // made in another star system
			ChoicesCatalogRevision = CatalogRevision;
		}
		const bool bShown = !IsShown(Id, bAllShown, CatalogRevision);
		if (bShown == bAllShown)
		{
			Choices.Remove(Id); // back to the global state: no choice to remember
		}
		else
		{
			Choices.Add(Id, bShown);
		}
	}
	void Reset() { Choices.Reset(); }
	/** Choices kept, including any made under an earlier catalog revision (they no longer apply; the next Toggle drops them). */
	int32 Num() const { return Choices.Num(); }

private:
	TMap<FRueObjectId, bool> Choices;
	/** The active catalog's revision the choices were made under. */
	uint32 ChoicesCatalogRevision = 0;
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
	/**
	 * Escape / gamepad B (the Clear action), by input priority (UX_SPECIFICATION.md): an open settings panel closes and
	 * the selection is kept; otherwise the selection is cleared. A key capture in the panel takes Escape before this.
	 */
	void DismissOrDeselect();
	/**
	 * Gamepad RB: selects the body or marker nearest the centre of the view, within GamepadPickRadiusPixels (the orbit
	 * camera centres its focus; in free flight the right stick aims). Returns the selected ID, invalid when none is near.
	 */
	FRueObjectId SelectAtViewCentre();
	/** Pick tolerance at the view centre for the gamepad, which has no cursor (px). */
	static constexpr double GamepadPickRadiusPixels = 48.0;
	void FocusOn(const FRueObjectId& Id);
	void FocusSelected();
	void ApplyTimeControl(ERueTimeControl Control);

	/** Shows or hides every orbit line (O, the Orbits button); forgets the inspector's choices for single bodies. */
	void ToggleOrbits();
	bool AreOrbitsVisible() const;
	/**
	 * F120, the inspector's "show orbit" (UX_SPECIFICATION.md "Object inspector"): shows one body's orbit line, also while
	 * orbit lines are off, or hides it while they are on, until ToggleOrbits is used again or the star system changes.
	 */
	void ToggleOrbitOf(const FRueObjectId& Id);
	/**
	 * True when the body's orbit line is drawn (if it has one): the inspector's choice for it in the loaded star system,
	 * else ToggleOrbits' state.
	 */
	bool IsOrbitShown(const FRueObjectId& Id) const;
	void ToggleLabels() { bLabelsVisible = !bLabelsVisible; }
	bool AreLabelsVisible() const { return bLabelsVisible; }
	void ToggleUi();
	bool IsUiVisible() const { return bUiVisible; }
	/**
	 * True while the Slate overlay is shown. F113: it then shows the developer overlay (F3) as one of its panels, beside the
	 * OBJECTS panel; the HUD draws it on the view only while the overlay is not shown (UI hidden, H).
	 */
	bool IsOverlayShown() const { return bUiVisible && Overlay.IsValid(); }
	void ToggleDeveloperOverlay() { bDeveloperOverlay = !bDeveloperOverlay; }
	bool IsDeveloperOverlayVisible() const { return bDeveloperOverlay; }
	void ToggleCameraMode();

	// --- M5 exploration ---
	/** Enters or leaves the spacecraft. */
	void ToggleShip();
	/** Landing autopilot / take-off. */
	void ToggleLanding();
	/**
	 * Top-down system map; a second call restores the previous view. Opened from the galaxy map, it replaces that map,
	 * and the second call returns to the view from before the galaxy map. The selection is never changed.
	 */
	void ToggleMapView();
	bool IsMapView() const { return bMapView; }
	/** True once the opening view has been placed (before that the camera position is a placeholder). */
	bool HasInitialView() const { return bInitialViewSet; }
	int32 AddBookmark(const FString& Name = FString());
	/**
	 * F120, the inspector's bookmark: bookmarks a view of the object (ARueExplorerPawn::MakeOrbitViewOf) under Name, without
	 * moving the camera; going to it orbits the object. Returns the index or INDEX_NONE (the object cannot be placed).
	 */
	int32 BookmarkObject(const FRueObjectId& Id, const FString& Name);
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
	/**
	 * Applies the stored user settings when they changed, or every one of them with bForce (at startup; each runtime scenario
	 * starts with one). A text size or contrast change rebuilds the overlay, which keeps its UI state (F112: the open tab,
	 * the search, a key capture, the status line, the scroll positions); a forced apply builds a fresh overlay.
	 */
	void ApplyUserSettings(bool bForce = false);
	/**
	 * The display mode in effect: the game window's mode, which the launch command line, a fresh install's borderless
	 * default, Alt+Enter and F11 also set. Without a game window (-nullrhi) the stored choice.
	 */
	ERueDisplayMode GetWindowDisplayMode() const;
	/**
	 * Settings panel: stores the display mode and applies it to the window, also when it already was the stored choice
	 * but is not in effect (ADR-028: the stored choice is not applied at startup).
	 */
	void SetDisplayMode(ERueDisplayMode Mode);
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
	/**
	 * Face-on view of the Milky Way from above the Galactic north pole; a second call restores the previous view (opened
	 * from the system map: the view from before that map). Any other change of view (focus, bookmark, load, new system,
	 * ship, camera mode, system map) leaves the galaxy map.
	 */
	void ToggleGalaxyMap();
	bool IsGalaxyMap() const { return bGalaxyMap; }
	/** Seamless entry: approaching a galaxy star (or the Sun) closer than this activates its system. */
	double SystemEntryDistanceM = 3.0e14; // ~2,000 au
	/** Human-readable scale band of the current camera position (UI, tests). */
	FString GetScaleBandName() const;

	ARueExplorerPawn* GetExplorerPawn() const;
	ARueSystemView* GetSystemView() const;
	class ARueGalaxyView* GetGalaxyView() const;

	/**
	 * Body whose marker or disc is under the screen position (within MinRadiusPixels, or the disc's radius when larger;
	 * the nearest one wins), or an invalid ID.
	 */
	FRueObjectId PickAt(const FVector2D& ScreenPosition, double MinRadiusPixels = 14.0) const;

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
	void OnSelectCentre(const FInputActionValue& Value);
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
	/** A view that replaces the camera's (focus, bookmark, load, new system, ship, camera mode) leaves both maps. */
	void LeaveMapViews() { bMapView = false; bGalaxyMap = false; }
	/**
	 * After a star-system switch the selection must still be selectable: a star body of the system just left
	 * ("<galaxy star>.star") becomes that galaxy star, and any other body of it is deselected.
	 */
	void RevalidateSelection();
	/** Display name of the key bound to a remappable action now: messages name the key that works (M10 rebinding). */
	FString KeyName(FName Action) const;
	/** The active catalog's revision (it changes with every star-system switch); 0 without the universe subsystem. */
	uint32 GetActiveCatalogRevision() const;
	/** Switches the game window to Mode unless it already has it (no game window under -nullrhi: nothing to do). */
	void ApplyWindowMode(ERueDisplayMode Mode);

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
	/** F120: orbit lines shown or hidden from the inspector against the global toggle, in the loaded star system. */
	FRueOrbitLineChoices OrbitLineChoices;
	double NextSystemEntryCheckS = 0.0;
	// M9 settings state.
	/** Builds the overlay for the current text size and contrast; bKeepUiState: the new one takes over the old one's UI state (F112). */
	void RebuildOverlay(bool bKeepUiState);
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
