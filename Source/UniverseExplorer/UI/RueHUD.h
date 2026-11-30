#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "RueHUD.generated.h"

namespace Rue::Hud
{
	/**
	 * True when a marker is hidden behind a nearer body: the angle between the two directions (from
	 * the camera) is smaller than the occluder's angular radius. Works in 3D, so a body whose centre
	 * is behind the camera (e.g. the ground under a landed ship) still hides what is below its horizon.
	 */
	UNIVERSEEXPLORER_API bool IsOccluded(const FVector& MarkerDirection, double MarkerDistanceM,
		const FVector& OccluderDirection, double OccluderAngularRadiusRad, double OccluderDistanceM);
}
/**
 * Canvas overlay: body markers and labels (decluttered), selection highlight, and the optional
 * developer overlay (F3). Panels and controls are Slate (SRueMainOverlay).
 */
UCLASS()
class UNIVERSEEXPLORER_API ARueHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;

private:
	void DrawMarkers();
	void DrawDeveloperOverlay();
};
