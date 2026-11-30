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
	/** Generates and visits a procedural star system (random seed when unset). */
	bool GenerateSystem(TOptional<uint64> Seed = {});
	/** Returns to the solar system (startup catalogs). */
	bool ReturnToSol();

	ARueExplorerPawn* GetExplorerPawn() const;
	ARueSystemView* GetSystemView() const;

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
	/** Places the camera for the loaded system: Earth if present, else an overview of the primary star. */
	void SetOpeningView();

	UPROPERTY()
	TObjectPtr<UInputMappingContext> MappingContext;

	UPROPERTY()
	TMap<FName, TObjectPtr<UInputAction>> Actions;

	TSharedPtr<SRueMainOverlay> Overlay;
	mutable TWeakObjectPtr<ARueSystemView> CachedSystemView;
	bool bLabelsVisible = true;
	bool bUiVisible = true;
	bool bDeveloperOverlay = false;
	bool bInitialViewSet = false;
	double LastClickTimeS = -1.0;
	FRueObjectId LastClickedId;
	bool bMapView = false;
	FRueSavedView PreMapView;
};
