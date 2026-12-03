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
	for (TObjectPtr<UStaticMeshComponent>* Slot : { &Astronaut, &Rover })
	{
		*Slot = CreateDefaultSubobject<UStaticMeshComponent>(Slot == &Astronaut ? TEXT("Astronaut") : TEXT("Rover"));
		(*Slot)->SetupAttachment(RootComponent);
		(*Slot)->SetMobility(EComponentMobility::Movable);
		(*Slot)->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		(*Slot)->SetVisibility(false);
	}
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
	// M14: the ship is drawn while it is flown, and also while it is parked on a surface with the camera elsewhere.
	FVector3d ShipM = FVector3d::ZeroVector;
	FQuat4d ShipOrientation = FQuat4d::Identity;
	const bool bActive = Pawn && Simulation && Pawn->IsShipActive();
	const bool bParked = !bActive && Pawn && Simulation && Pawn->GetParkedShip(ShipM, ShipOrientation);
	if (bActive)
	{
		ShipM = Pawn->GetShipPositionM();
		ShipOrientation = Pawn->GetShipState().Orientation;
	}
	bShipVisible = bActive || bParked;
	// F29: the ship's lights are on only while it lights the scene; a ship parked far from the camera stays drawn, unlit.
	bLightsScene = ShipLightsScene(bActive, bParked, bParked ? (ShipM - Pawn->GetCameraPositionM()).Size() : 0.0);
	Mesh->SetVisibility(bShipVisible);
	bSurfaceCrewVisible = bShipVisible && Pawn->GetShipState().Phase == ERueShipPhase::Landed;
	Astronaut->SetVisibility(bSurfaceCrewVisible);
	Rover->SetVisibility(bSurfaceCrewVisible);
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

	const Rue::ScaledSpace::FPlacement Placement = Rue::ScaledSpace::Place(ShipM - Pawn->GetCameraPositionM());
	const FQuat Rotation = FQuat(Rue::ScaledSpace::DomainRotationToUnreal(ShipOrientation));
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
		KeyLight->SetIntensity(bLightsScene && !bInShadow ? KeyLightLux : 0.0f);
	}
	else
	{
		KeyLight->SetIntensity(0.0f);
	}

	const int32 ReferenceIndex = Ephemeris.FindIndex(Pawn->GetShipReferenceId());
	if (bSurfaceCrewVisible && States.IsValidIndex(ReferenceIndex))
	{
		// M14: the astronaut and the rover stand on the local horizontal through the pad soles: the ground point under
		// the ship's pivot is ClearanceM below it along the local vertical. Their offsets follow the ship's heading
		// projected onto the horizontal (right of the ship, the side away from the landing camera's default view).
		if (!Astronaut->GetStaticMesh())
		{
			Astronaut->SetStaticMesh(Rue::Assets::LoadGeneratedMesh(Rue::Assets::Astronaut, CubeMeshPath));
			Rover->SetStaticMesh(Rue::Assets::LoadGeneratedMesh(Rue::Assets::Rover, CubeMeshPath));
		}
		const FVector3d Up = (ShipM - States[ReferenceIndex].PositionM).GetSafeNormal();
		const FVector3d Heading = ShipOrientation.GetAxisX();
		const FVector3d Forward = (Heading - Up * Heading.Dot(Up)).GetSafeNormal(UE_DOUBLE_SMALL_NUMBER, Up.GetAbs().X < 0.9 ? FVector3d(1.0, 0.0, 0.0).Cross(Up) : FVector3d(0.0, 1.0, 0.0).Cross(Up));
		const FVector3d Right = Forward.Cross(Up);
		const FVector3d GroundM = ShipM - Up * FRueFlightTuning().ClearanceM;
		// Ahead of the right wing, clear of the nacelle and wing from the chase camera (34 m behind, 8 m up).
		AstronautGroundM = GroundM + Forward * 8.0 + Right * 7.5;
		RoverGroundM = GroundM + Forward * 4.0 + Right * 12.5;
		const FVector3d CameraM = Pawn->GetCameraPositionM();
		PlaceOnGround(Astronaut, AstronautGroundM, (GroundM - AstronautGroundM).GetSafeNormal(), Up, CameraM);
		PlaceOnGround(Rover, RoverGroundM, (Forward * 0.94 - Right * 0.34).GetSafeNormal(), Up, CameraM);
	}
	if (States.IsValidIndex(ReferenceIndex) && ReferenceIndex != StarIndex)
	{
		const FVector3d FromBody = (ShipM - States[ReferenceIndex].PositionM).GetSafeNormal();
		FillLight->SetWorldRotation(FRotator(FVector(Rue::ScaledSpace::DomainDirectionToUnreal(FromBody)).Rotation()));
		FillLight->SetIntensity(bLightsScene ? FillLightLux : 0.0f);
	}
	else
	{
		FillLight->SetIntensity(0.0f);
	}
}

bool ARueSpacecraftView::IsShipLightingScene(const ARueExplorerPawn* Pawn)
{
	if (!Pawn)
	{
		return false;
	}
	FVector3d ParkedM = FVector3d::ZeroVector;
	FQuat4d ParkedOrientation = FQuat4d::Identity;
	const bool bFlown = Pawn->IsShipActive();
	const bool bParked = !bFlown && Pawn->GetParkedShip(ParkedM, ParkedOrientation);
	return ShipLightsScene(bFlown, bParked, bParked ? (ParkedM - Pawn->GetCameraPositionM()).Size() : 0.0);
}

void ARueSpacecraftView::PlaceOnGround(UStaticMeshComponent* Component, const FVector3d& GroundM, const FVector3d& Facing, const FVector3d& Up, const FVector3d& CameraM)
{
	// Mesh axes: X forward, Y left, Z up (Blender, mirrored to Unreal by the import), like the ship's.
	const FVector3d Level = (Facing - Up * Facing.Dot(Up)).GetSafeNormal(UE_DOUBLE_SMALL_NUMBER, FVector3d(1.0, 0.0, 0.0));
	const FQuat4d Orientation = FQuat4d(FRotationMatrix::MakeFromXZ(FVector(Level), FVector(Up)).ToQuat());
	const Rue::ScaledSpace::FPlacement Placement = Rue::ScaledSpace::Place(GroundM - CameraM);
	Component->SetWorldTransform(FTransform(FQuat(Rue::ScaledSpace::DomainRotationToUnreal(Orientation)), FVector(Placement.PositionUU), FVector(Placement.SizeScale)));
}
