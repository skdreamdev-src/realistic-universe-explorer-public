#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RueSpacecraftView.generated.h"

class UDirectionalLightComponent;
class UStaticMeshComponent;

/**
 * Representation of the player's spacecraft (M5). Places the Blender ship mesh at its
 * camera-relative position (always inside the true-scale range) and lights it:
 * - a key light from the true direction of the primary star, switched off while the ship is in the
 *   umbra of a body (analytic cylinder test, no penumbra);
 * - a weak fill light from the reference body (planetshine stand-in; presentation only).
 * Planets use unlit materials (ADR-016), so these lights affect only the ship.
 * M14: while the ship is landed, an EVA-suited astronaut and a pressurised rover stand on the ground beside
 * it (true scale, on the local horizontal through the pad soles), lit by the same lights. A landed ship stays
 * drawn (parked) when the camera leaves it, until it is launched again.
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
	/** True while the ship is in a body's umbra (the key light is off). */
	bool IsInShadow() const { return bInShadow; }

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
	bool bSurfaceCrewVisible = false;
	FVector3d AstronautGroundM = FVector3d::ZeroVector;
	FVector3d RoverGroundM = FVector3d::ZeroVector;

	/** Places a ground-standing mesh (pivot on the ground) at an absolute domain position, facing Facing, up Up. */
	void PlaceOnGround(UStaticMeshComponent* Component, const FVector3d& GroundM, const FVector3d& Facing, const FVector3d& Up, const FVector3d& CameraM);
};
