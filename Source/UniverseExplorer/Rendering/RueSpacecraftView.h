#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RueSpacecraftView.generated.h"

class ARueExplorerPawn;
class UDirectionalLightComponent;
class UStaticMeshComponent;

/**
 * Representation of the player's spacecraft (M5). Places the Blender ship mesh at its
 * camera-relative position (always inside the true-scale range) and lights it:
 * - a key light from the true direction of the primary star, switched off while the ship is in the
 *   umbra of a body (analytic cylinder test, no penumbra);
 * - a weak fill light from the reference body (planetshine stand-in; presentation only).
 * Planets use unlit materials (ADR-016), so these lights affect only the ship (and the catalog
 * spacecraft, whose own key light is off meanwhile: F29, IsShipLightingScene).
 * M14: while the ship is landed, an EVA-suited astronaut and a pressurised rover stand on the ground beside
 * it (true scale, on the local horizontal through the pad soles), lit by the same lights. A landed ship stays
 * drawn (parked) when the camera leaves it, until it is launched again; F29: its lights are on only while it is
 * within ParkedShipLightRangeM of the camera.
 */
UCLASS()
class UNIVERSEEXPLORER_API ARueSpacecraftView : public AActor
{
	GENERATED_BODY()

public:
	ARueSpacecraftView();

	virtual void Tick(float DeltaSeconds) override;

	bool IsShipVisible() const { return bShipVisible; }
	/** M14: true while the astronaut and the rover are shown beside the landed ship. */
	bool IsSurfaceCrewVisible() const { return bSurfaceCrewVisible; }
	/** Ground positions (domain metres, absolute) of the astronaut's and the rover's pivots, as last placed. */
	FVector3d GetAstronautGroundM() const { return AstronautGroundM; }
	FVector3d GetRoverGroundM() const { return RoverGroundM; }
	/** True while the ship is in a body's umbra (the key light is then off). */
	bool IsInShadow() const { return bInShadow; }
	/** F29: true while the ship's key and fill lights light the scene (IsShipLightingScene; the key light also needs sunlight). */
	bool IsLightingScene() const { return bLightsScene; }

	/**
	 * F29: one rule for who lights the scene (ADR-027), shared with the catalog spacecraft key light (ARueSystemView). The
	 * player's ship does while it is flown, or while it is parked within ParkedShipLightRangeM of the camera (the V
	 * re-entry range; farther away the 28.5 m ship is sub-pixel). Otherwise its lights would light a station too: twice,
	 * and even inside Earth's umbra, from a ship parked in sunlight on the Moon.
	 */
	static constexpr double ParkedShipLightRangeM = 1.0e5;
	static bool ShipLightsScene(bool bShipFlown, bool bShipParked, double ParkedShipDistanceM)
	{
		return bShipFlown || (bShipParked && ParkedShipDistanceM < ParkedShipLightRangeM);
	}
	/** The rule above for the pawn's current state (false without a pawn). */
	static bool IsShipLightingScene(const ARueExplorerPawn* Pawn);

	/** Illuminance of the key light (lux) with the project's manual exposure (ADR-017). */
	float KeyLightLux = 6.0f;
	/** Fill light (lux); presentation aid, not physical planetshine. */
	float FillLightLux = 0.25f;

private:
	UPROPERTY(VisibleAnywhere, Category = "Universe")
	TObjectPtr<UStaticMeshComponent> Mesh;

	UPROPERTY(VisibleAnywhere, Category = "Universe")
	TObjectPtr<UStaticMeshComponent> Astronaut;

	UPROPERTY(VisibleAnywhere, Category = "Universe")
	TObjectPtr<UStaticMeshComponent> Rover;

	UPROPERTY(VisibleAnywhere, Category = "Universe")
	TObjectPtr<UDirectionalLightComponent> KeyLight;

	UPROPERTY(VisibleAnywhere, Category = "Universe")
	TObjectPtr<UDirectionalLightComponent> FillLight;

	bool bShipVisible = false;
	bool bInShadow = false;
	bool bLightsScene = false;
	bool bSurfaceCrewVisible = false;
	FVector3d AstronautGroundM = FVector3d::ZeroVector;
	FVector3d RoverGroundM = FVector3d::ZeroVector;

	/** Places a ground-standing mesh (pivot on the ground) at an absolute domain position, facing Facing, up Up. */
	void PlaceOnGround(UStaticMeshComponent* Component, const FVector3d& GroundM, const FVector3d& Facing, const FVector3d& Up, const FVector3d& CameraM);
};
