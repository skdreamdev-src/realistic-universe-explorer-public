#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "RueGameMode.generated.h"

class ARueSystemView;
class ARueSpacecraftView;
class APostProcessVolume;

/**
 * Default game mode (Config/DefaultEngine.ini GlobalDefaultGameMode). Wires the explorer pawn,
 * controller and HUD, and spawns the scene's code-driven content: the system view and a
 * post-process volume with fixed (manual) exposure suited to space scenes.
 */
UCLASS()
class UNIVERSEEXPLORER_API ARueGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ARueGameMode();

	virtual void StartPlay() override;

	ARueSystemView* GetSystemView() const { return SystemView; }
	ARueSpacecraftView* GetSpacecraftView() const { return SpacecraftView; }

private:
	UPROPERTY()
	TObjectPtr<ARueSystemView> SystemView;

	UPROPERTY()
	TObjectPtr<ARueSpacecraftView> SpacecraftView;

	UPROPERTY()
	TObjectPtr<APostProcessVolume> PostProcess;
};
