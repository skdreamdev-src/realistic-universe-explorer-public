#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "Core/RueObjectId.h"
#include "Exploration/RueFlightModel.h"
#include "Save/RueExplorationState.h"
#include "RueExplorerPawn.generated.h"

class UCameraComponent;

UENUM(BlueprintType)
enum class ERueCameraMode : uint8
{
	/** Orbit the focused body; mouse drag rotates, wheel changes distance. */
	Orbit,
	/** Free flight; WASD/QE move, mouse drag looks around. Speed scales with distance to the nearest body. */
	Free,
	/** Spacecraft with a chase camera (M5): assisted flight, landing autopilot. */
	Ship
};

/**
 * Exploration camera (EXPLORATION in SYSTEM_ARCHITECTURE.md). Holds the camera's authoritative
 * position in domain coordinates (double precision, metres, ecliptic J2000, relative to the
 * hierarchy root). The Unreal pawn itself never moves from the world origin; the scene is placed
 * around it each frame (camera-relative rendering, ADR-016). No astronomical calculations here;
 * the spacecraft dynamics live in Rue::Flight (RueFlightModel.h).
 */
UCLASS()
class UNIVERSEEXPLORER_API ARueExplorerPawn : public APawn
{
	GENERATED_BODY()

public:
	ARueExplorerPawn();

	virtual void Tick(float DeltaSeconds) override;

	/** Smoothly flies to and focuses on a body. DistanceM <= 0 picks a comfortable distance from the body's radius. */
	void FocusOn(const FRueObjectId& Id, double DistanceM = 0.0);

	/** Instantly places the camera (no transition), e.g. on start or when loading a saved state. */
	void SnapToFocus(const FRueObjectId& Id, double DistanceM, double AzimuthRad, double ElevationRad);

	void AddLookInput(const FVector2D& DeltaPixels);
	void AddZoomInput(float WheelSteps);
	void AddMoveInput(const FVector& LocalDirection);
	/** Ship roll request (-1 left .. +1 right) for this frame. */
	void AddRollInput(float Value);
	void SetBoost(bool bInBoost) { bBoost = bInBoost; }
	void SetCameraMode(ERueCameraMode Mode);
	ERueCameraMode GetCameraMode() const { return CameraMode; }

	/** Camera position (m, ecliptic J2000, hierarchy root). */
	FVector3d GetCameraPositionM() const { return CameraPositionM; }
	/** Camera viewing direction in domain axes. */
	FVector3d GetViewDirectionDomain() const;

	const FRueObjectId& GetFocusId() const { return FocusId; }
	double GetOrbitDistanceM() const { return OrbitDistanceM; }
	double GetOrbitAzimuthRad() const { return OrbitAzimuthRad; }
	double GetOrbitElevationRad() const { return OrbitElevationRad; }
	bool IsTransitioning() const { return bTransitioning; }

	/** Distance from the camera to the focused body's surface (m), or <0 when unknown. */
	double GetAltitudeAboveFocusM() const;

	/** Nearest body to the camera by distance to its surface (anchor for free-flight views). */
	FRueObjectId FindNearestBodyId() const;

	// --- Spacecraft (M5) ---

	/** Puts the ship just ahead of the current camera and switches to the chase camera. */
	bool EnterShip(FString* OutMessage = nullptr);
	/** Leaves the ship; the camera continues in free flight from the chase position. */
	void ExitShip();
	/** Landing autopilot toggle: begins landing, or cancels it, or takes off when landed. Returns a user-facing message. */
	FString ToggleLanding();
	bool IsShipActive() const { return CameraMode == ERueCameraMode::Ship; }
	const FRueShipState& GetShipState() const { return Ship; }
	const FRueObjectId& GetShipReferenceId() const { return ShipReferenceId; }
	/** Ship position relative to the hierarchy root (m); valid while the ship is active. */
	FVector3d GetShipPositionM() const { return ShipPositionM; }
	/** Height of the ship's reference point above the reference body's mean surface (m); < 0 when unknown. */
	double GetShipAltitudeM() const;
	/** Last flight event (touchdown, surface contact, take-off) and a counter that increments with each event. */
	ERueFlightEvent GetLastFlightEvent() const { return LastFlightEvent; }
	int32 GetFlightEventCount() const { return FlightEventCount; }

	// --- Saved views (M5, RUE-015) ---

	/** Current camera / ship pose, anchored to a body. */
	FRueSavedView CaptureView() const;
	/** Restores a pose. Fails without changing anything when the anchor body is not loaded. */
	bool ApplyView(const FRueSavedView& View, FString* OutError = nullptr);

	/** Mouse sensitivity (radians per pixel) and movement speed multiplier (accessibility settings). */
	float LookSensitivity = 0.0035f;
	float MoveSpeedMultiplier = 1.0f;

	/** Chase camera offset behind / above the ship (m). The ship mesh is 21.6 m long. */
	double ChaseDistanceM = 34.0;
	double ChaseHeightM = 8.0;

protected:
	virtual void BeginPlay() override;

private:
	bool GetBodyState(const FRueObjectId& Id, FVector3d& OutPositionM, double& OutRadiusM) const;
	double ComfortableDistanceM(const FRueObjectId& Id) const;
	double NearestSurfaceDistanceM(const FVector3d& FromM) const;
	void UpdateOrbitCamera();
	void TickShip(float DeltaSeconds);
	void UpdateShipCamera();
	/** Reference body environment for the flight model; false when the reference body is not loaded. */
	bool MakeFlightBody(FRueFlightBody& OutBody, FVector3d& OutBodyPositionM) const;
	void ApplyViewRotation(const FVector3d& LookDirectionDomain, const FVector3d& UpDomain = FVector3d(0.0, 0.0, 1.0));

	UPROPERTY(VisibleAnywhere, Category = "Universe")
	TObjectPtr<UCameraComponent> Camera;

	ERueCameraMode CameraMode = ERueCameraMode::Orbit;
	FRueObjectId FocusId;
	double OrbitDistanceM = 1.0e9;
	double OrbitAzimuthRad = 0.0;
	double OrbitElevationRad = 0.35;
	FVector3d CameraPositionM = FVector3d(1.0e9, 0.0, 0.0);
	FVector3d FreeLookDirection = FVector3d(-1.0, 0.0, 0.0);
	FVector PendingMove = FVector::ZeroVector;
	/** Ship rotation request accumulated this frame: X roll, Y pitch, Z yaw. */
	FVector3d PendingShipRotation = FVector3d::ZeroVector;
	bool bBoost = false;

	// Spacecraft.
	FRueShipState Ship;
	FRueObjectId ShipReferenceId;
	FVector3d ShipPositionM = FVector3d::ZeroVector;
	ERueFlightEvent LastFlightEvent = ERueFlightEvent::None;
	int32 FlightEventCount = 0;

	// Focus transition.
	bool bTransitioning = false;
	double TransitionElapsedS = 0.0;
	double TransitionDurationS = 2.5;
	FVector3d TransitionStartPositionM = FVector3d::ZeroVector;
	FVector3d TransitionStartLook = FVector3d(1.0, 0.0, 0.0);
	FRueObjectId TransitionTargetId;
	double TransitionTargetDistanceM = 0.0;
};
