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
	/**
	 * F113: scale of the canvas text (labels, and the developer overlay while the UI is hidden): the user's text size times
	 * the UI's DPI scale (the one the Slate panels get for this viewport), never below the text size itself. So the labels
	 * keep their size next to the panels on a 4K screen and are not shrunk below the engine's font at 720p. Non-finite or
	 * non-positive inputs count as 1.
	 */
	UNIVERSEEXPLORER_API float CanvasTextScale(float UiScale, float DpiScale);
}
/**
 * Canvas overlay: body markers and labels (decluttered) and the selection highlight, in the user's text size and contrast
 * and the UI's DPI scale (F113), and the optional developer overlay (F3) while the UI is hidden (the Slate overlay shows it
 * otherwise). Panels and controls are Slate (SRueMainOverlay).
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
