#include "Core/RueGameMode.h"

#include "Engine/PostProcessVolume.h"
#include "Engine/World.h"
#include "Exploration/RueExplorerPawn.h"
#include "Exploration/RuePlayerController.h"
#include "Rendering/RueGalaxyView.h"
#include "Rendering/RueSpacecraftView.h"
#include "Rendering/RueSystemView.h"
#include "UI/RueHUD.h"

ARueGameMode::ARueGameMode()
{
	DefaultPawnClass = ARueExplorerPawn::StaticClass();
	PlayerControllerClass = ARuePlayerController::StaticClass();
	HUDClass = ARueHUD::StaticClass();
}

void ARueGameMode::StartPlay()
{
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	SystemView = GetWorld()->SpawnActor<ARueSystemView>(ARueSystemView::StaticClass(), FTransform::Identity, Params);
	SpacecraftView = GetWorld()->SpawnActor<ARueSpacecraftView>(ARueSpacecraftView::StaticClass(), FTransform::Identity, Params);
	GalaxyView = GetWorld()->SpawnActor<ARueGalaxyView>(ARueGalaxyView::StaticClass(), FTransform::Identity, Params);

	// Space has no ambient reference for auto exposure: fix exposure, keep bloom restrained (ART_DIRECTION.md).
	PostProcess = GetWorld()->SpawnActor<APostProcessVolume>(APostProcessVolume::StaticClass(), FTransform::Identity, Params);
	PostProcess->bUnbound = true;
	FPostProcessSettings& Settings = PostProcess->Settings;
	Settings.bOverride_AutoExposureMethod = true;
	Settings.AutoExposureMethod = EAutoExposureMethod::AEM_Manual;
	Settings.bOverride_AutoExposureBias = true;
	Settings.AutoExposureBias = 0.0f;
	Settings.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
	Settings.AutoExposureApplyPhysicalCameraExposure = false;
	Settings.bOverride_BloomIntensity = true;
	Settings.BloomIntensity = 0.7f;
	Settings.bOverride_MotionBlurAmount = true;
	Settings.MotionBlurAmount = 0.0f;
	Settings.bOverride_LensFlareIntensity = true;
	Settings.LensFlareIntensity = 0.0f;
	Settings.bOverride_VignetteIntensity = true;
	Settings.VignetteIntensity = 0.25f;

	Super::StartPlay();
}
