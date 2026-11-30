#include "Rendering/RueSpacecraftView.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Exploration/RueExplorerPawn.h"
#include "Exploration/RueFlightModel.h"
#include "GameFramework/PlayerController.h"
#include "Rendering/RueAssets.h"
#include "Rendering/RueScaledSpace.h"
#include "Simulation/RueSimulationSubsystem.h"

namespace
{
	const TCHAR* CubeMeshPath = TEXT("/Engine/BasicShapes/Cube.Cube");

	double BodyRadiusM(const FRueCelestialBodyRecord& Record)
	{
		return Record.MeanRadiusM.Get(Record.Radii.IsSet() ? Record.Radii->EquatorialAM : 1.0e6);
	}

	UDirectionalLightComponent* MakeLight(AActor* Owner, const TCHAR* Name, bool bShadows)
	{
		UDirectionalLightComponent* Light = Owner->CreateDefaultSubobject<UDirectionalLightComponent>(Name);
		Light->SetMobility(EComponentMobility::Movable);
		Light->SetCastShadows(bShadows);
		Light->SetAtmosphereSunLight(false);
		Light->SetIntensity(0.0f);
		return Light;
	}
}

ARueSpacecraftView::ARueSpacecraftView()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork; // after the pawn has moved the ship and camera
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Ship"));
	Mesh->SetupAttachment(RootComponent);
	Mesh->SetMobility(EComponentMobility::Movable);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetVisibility(false);
	KeyLight = MakeLight(this, TEXT("KeyLight"), true);
	KeyLight->SetupAttachment(RootComponent);
	// Only one directional light can drive forward shading / translucency: the key light wins.
	KeyLight->ForwardShadingPriority = 1;
	FillLight = MakeLight(this, TEXT("FillLight"), false);
	FillLight->ForwardShadingPriority = 0;
	FillLight->SetupAttachment(RootComponent);
	SetActorEnableCollision(false);
}

void ARueSpacecraftView::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	SetActorLocation(FVector::ZeroVector);

	const APlayerController* Controller = GetWorld()->GetFirstPlayerController();
	const ARueExplorerPawn* Pawn = Controller ? Cast<ARueExplorerPawn>(Controller->GetPawn()) : nullptr;
	URueSimulationSubsystem* Simulation = GetWorld()->GetSubsystem<URueSimulationSubsystem>();
	bShipVisible = Pawn && Simulation && Pawn->IsShipActive();
	Mesh->SetVisibility(bShipVisible);
	if (!bShipVisible)
	{
		KeyLight->SetIntensity(0.0f);
		FillLight->SetIntensity(0.0f);
		return;
	}
	if (!Mesh->GetStaticMesh())
	{
		Mesh->SetStaticMesh(Rue::Assets::LoadGeneratedMesh(Rue::Assets::SpacecraftExplorer, CubeMeshPath));
	}

	const FVector3d ShipM = Pawn->GetShipPositionM();
	const Rue::ScaledSpace::FPlacement Placement = Rue::ScaledSpace::Place(ShipM - Pawn->GetCameraPositionM());
	const FQuat Rotation = FQuat(Rue::ScaledSpace::DomainRotationToUnreal(Pawn->GetShipState().Orientation));
	Mesh->SetWorldTransform(FTransform(Rotation, FVector(Placement.PositionUU), FVector(Placement.SizeScale)));

	const FRueEphemeris& Ephemeris = Simulation->GetEphemeris();
	const TArray<FRueBodyState>& States = Simulation->GetStates();
	const int32 StarIndex = Ephemeris.GetPrimaryStarIndex();
	bInShadow = false;
	if (States.IsValidIndex(StarIndex))
	{
		const FVector3d ToStar = (States[StarIndex].PositionM - ShipM).GetSafeNormal();
		for (int32 Index = 0; Index < States.Num() && !bInShadow; ++Index)
		{
			bInShadow = Index != StarIndex && Rue::Flight::IsInShadow(ShipM, States[Index].PositionM, BodyRadiusM(Ephemeris.GetRecord(Index)), ToStar);
		}
		// A directional light's forward vector is the direction the light travels (star -> ship).
		KeyLight->SetWorldRotation(FRotator(FVector(Rue::ScaledSpace::DomainDirectionToUnreal(-ToStar)).Rotation()));
		KeyLight->SetIntensity(bInShadow ? 0.0f : KeyLightLux);
	}
	else
	{
		KeyLight->SetIntensity(0.0f);
	}

	const int32 ReferenceIndex = Ephemeris.FindIndex(Pawn->GetShipReferenceId());
	if (States.IsValidIndex(ReferenceIndex) && ReferenceIndex != StarIndex)
	{
		const FVector3d FromBody = (ShipM - States[ReferenceIndex].PositionM).GetSafeNormal();
		FillLight->SetWorldRotation(FRotator(FVector(Rue::ScaledSpace::DomainDirectionToUnreal(FromBody)).Rotation()));
		FillLight->SetIntensity(FillLightLux);
	}
	else
	{
		FillLight->SetIntensity(0.0f);
	}
}
