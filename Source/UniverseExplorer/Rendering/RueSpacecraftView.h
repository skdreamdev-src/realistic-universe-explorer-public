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
 */
UCLASS()
class UNIVERSEEXPLORER_API ARueSpacecraftView : public AActor
{
	GENERATED_BODY()

public:
	ARueSpacecraftView();

	virtual void Tick(float DeltaSeconds) override;

	bool IsShipVisible() const { return bShipVisible; }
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
	TObjectPtr<UDirectionalLightComponent> KeyLight;

	UPROPERTY(VisibleAnywhere, Category = "Universe")
	TObjectPtr<UDirectionalLightComponent> FillLight;

	bool bShipVisible = false;
	bool bInShadow = false;
};
