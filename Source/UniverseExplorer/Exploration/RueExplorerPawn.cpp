#include "Exploration/RueExplorerPawn.h"

#include "Astronomy/RueCoordinateFrames.h"
#include "Astronomy/RueUnits.h"
#include "Camera/CameraComponent.h"
#include "Core/RueUniverseSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Rendering/RueGalaxyView.h"
#include "Rendering/RueScaledSpace.h"
#include "Simulation/RueSimulationSubsystem.h"

namespace
{
	constexpr double MinElevationRad = -1.5;
	constexpr double MaxElevationRad = 1.5;
	constexpr double MinCameraDistanceM = 100.0;
	// M15: free-flight speed is 0.6 x the distance to the nearest surface, but at least 0.6 x this: 3 m/s at eye height,
	// a walking pace around a parked ship (with the 100 m floor above it never went below 60 m/s).
	constexpr double MinFreeSpeedDistanceM = 5.0;
	constexpr double MaxCameraDistanceM = 1.0e24; // ~100 million ly: beyond the Virgo cluster (M7)
	/** Ship rotation request per pixel of mouse movement in one frame (mouse steering). */
	constexpr double ShipMouseGain = 0.08;
	/** The chase camera looks at a point this far ahead of the ship (m). */
	constexpr double ChaseLookAheadM = 25.0;
	/** A new ship is never placed closer than this to a surface (m). */
	constexpr double MinShipSpawnHeightM = 50.0;

	double SmoothStep01(double X)
	{
		const double T = FMath::Clamp(X, 0.0, 1.0);
		return T * T * (3.0 - 2.0 * T);
	}

	FVector3d OrbitOffset(double Distance, double Azimuth, double Elevation)
	{
		const double CosEl = FMath::Cos(Elevation);
		return FVector3d(CosEl * FMath::Cos(Azimuth), CosEl * FMath::Sin(Azimuth), FMath::Sin(Elevation)) * Distance;
	}

	double BodyRadiusM(const FRueCelestialBodyRecord& Record)
	{
		return Record.MeanRadiusM.Get(Record.Radii.IsSet() ? Record.Radii->EquatorialAM : 1.0e6);
	}

	/** GM from the record, else G x mass, else 0 (no gravity data: never a dominant body). */
	double GravitationalParameter(const FRueCelestialBodyRecord& Record)
	{
		if (Record.GravitationalParameterM3S2.IsSet())
		{
			return *Record.GravitationalParameterM3S2;
		}
		return Record.MassKg.IsSet() ? *Record.MassKg * Rue::Units::GravitationalConstant : 0.0;
	}

	ERueSavedShipPhase ToSaved(ERueShipPhase Phase)
	{
		return Phase == ERueShipPhase::Landed ? ERueSavedShipPhase::Landed : (Phase == ERueShipPhase::Landing ? ERueSavedShipPhase::Landing : ERueSavedShipPhase::Flying);
	}

	ERueShipPhase FromSaved(ERueSavedShipPhase Phase)
	{
		return Phase == ERueSavedShipPhase::Landed ? ERueShipPhase::Landed : (Phase == ERueSavedShipPhase::Landing ? ERueShipPhase::Landing : ERueShipPhase::Flying);
	}
}

ARueExplorerPawn::ARueExplorerPawn()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;
	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	RootComponent = Camera;
	Camera->bUsePawnControlRotation = false;
	Camera->SetFieldOfView(60.0f);
	SetActorEnableCollision(false);
}

void ARueExplorerPawn::BeginPlay()
{
	Super::BeginPlay();
	SetActorLocation(FVector::ZeroVector);
}

URueUniverseSubsystem* ARueExplorerPawn::GetUniverse() const
{
	const UGameInstance* GameInstance = GetWorld() ? GetWorld()->GetGameInstance() : nullptr;
	return GameInstance ? GameInstance->GetSubsystem<URueUniverseSubsystem>() : nullptr;
}

const ARueGalaxyView* ARueExplorerPawn::GetGalaxyView() const
{
	if (!CachedGalaxyView.IsValid() && GetWorld())
	{
		for (TActorIterator<ARueGalaxyView> It(GetWorld()); It; ++It)
		{
			CachedGalaxyView = *It;
			break;
		}
	}
	return CachedGalaxyView.Get();
}

bool ARueExplorerPawn::GetBodyState(const FRueObjectId& Id, FVector3d& OutPositionM, double& OutRadiusM) const
{
	URueSimulationSubsystem* Simulation = GetWorld() ? GetWorld()->GetSubsystem<URueSimulationSubsystem>() : nullptr;
	if (!Simulation || !Id.IsValid())
	{
		return false;
	}
	const FRueEphemeris& Ephemeris = Simulation->GetEphemeris();
	const int32 Index = Ephemeris.FindIndex(Id);
	const TArray<FRueBodyState>& States = Simulation->GetStates();
	if (!States.IsValidIndex(Index))
	{
		// Galaxy scale (M7): deep-sky objects and galaxy stars, placed in the active system's frame.
		const URueUniverseSubsystem* Universe = GetUniverse();
		return Universe && Universe->LocateGalaxyObject(Id, OutPositionM, OutRadiusM);
	}
	OutPositionM = States[Index].PositionM;
	OutRadiusM = BodyRadiusM(Ephemeris.GetRecord(Index));
	return true;
}

double ARueExplorerPawn::MinimumDistanceM(const FRueObjectId& Id, double RadiusM, double Factor) const
{
	const URueUniverseSubsystem* Universe = GetUniverse();
	// Galaxies and nebulae can be entered; catalog stars (M8) keep a body-like stand-off.
	const FRueCelestialBodyRecord* Record = Universe ? Universe->GetGalaxyCatalog().FindById(Id) : nullptr;
	const bool bExtended = Record && Record->ObjectType != ERueObjectType::Star;
	return bExtended ? RadiusM * 1.0e-3 : RadiusM * Factor;
}

void ARueExplorerPawn::ShiftFrame(const FVector3d& DeltaM)
{
	if (!Rue::Coordinates::IsFinite(DeltaM))
	{
		return;
	}
	CameraPositionM += DeltaM;
	TransitionStartPositionM += DeltaM;
	ShipPositionM += DeltaM;
	FreeAnchorId = FRueObjectId(); // the anchor belonged to the previous system's frame
}

double ARueExplorerPawn::ComfortableDistanceM(const FRueObjectId& Id) const
{
	FVector3d Position;
	double Radius = 0.0;
	return GetBodyState(Id, Position, Radius) ? Radius * 4.0 : 1.0e9;
}

FVector3d ARueExplorerPawn::FreeCameraUp(const FVector3d& PositionM) const
{
	URueSimulationSubsystem* Simulation = GetWorld() ? GetWorld()->GetSubsystem<URueSimulationSubsystem>() : nullptr;
	if (Simulation)
	{
		const FRueEphemeris& Ephemeris = Simulation->GetEphemeris();
		const TArray<FRueBodyState>& States = Simulation->GetStates();
		for (int32 Index = 0; Index < States.Num(); ++Index)
		{
			const double Radius = BodyRadiusM(Ephemeris.GetRecord(Index));
			const FVector3d Offset = PositionM - States[Index].PositionM;
			if (Radius > 0.0 && Offset.Size() < 1.2 * Radius)
			{
				return Offset.GetSafeNormal(UE_DOUBLE_SMALL_NUMBER, FVector3d(0.0, 0.0, 1.0));
			}
		}
	}
	return FVector3d(0.0, 0.0, 1.0);
}

double ARueExplorerPawn::NearestSurfaceDistanceM(const FVector3d& FromM) const
{
	URueSimulationSubsystem* Simulation = GetWorld() ? GetWorld()->GetSubsystem<URueSimulationSubsystem>() : nullptr;
	if (!Simulation)
	{
		return 1.0e9;
	}
	const FRueEphemeris& Ephemeris = Simulation->GetEphemeris();
	const TArray<FRueBodyState>& States = Simulation->GetStates();
	double Nearest = MaxCameraDistanceM;
	const URueUniverseSubsystem* Universe = GetUniverse();
	for (int32 Index = 0; Index < States.Num(); ++Index)
	{
		const FVector3d Offset = FromM - States[Index].PositionM;
		double Radius = BodyRadiusM(Ephemeris.GetRecord(Index));
		// M15: over a body with relief, the surface is the terrain (as for the ship), so speeds near mountains and basins stay sensible.
		const FRueReliefMap* Relief = Universe ? Universe->FindReliefMap(Ephemeris.GetRecord(Index).Id) : nullptr;
		if (Relief && Relief->HasHeights() && Offset.Size() < 2.0 * Radius)
		{
			Radius += Rue::Relief::SampleHeightM(*Relief, States[Index].BodyToEcliptic.Inverse().RotateVector(Offset));
		}
		Nearest = FMath::Min(Nearest, FMath::Max(Offset.Size() - Radius, 1.0));
	}
	// Galaxy scale (M7): slow down near deep-sky objects (their visual extent) and near galaxy stars.
	if (Universe)
	{
		for (const FRueCelestialBodyRecord* Record : Universe->GetGalaxyCatalog().GetAllObjects())
		{
			FVector3d Position;
			double Radius = 0.0;
			if (Universe->LocateGalaxyObject(Record->Id, Position, Radius))
			{
				// Inside a galaxy or nebula the "surface" is its extent; there, the nearest star sets the pace.
				const double Distance = (Position - FromM).Size();
				if (Distance > Radius)
				{
					Nearest = FMath::Min(Nearest, Distance - Radius);
				}
			}
		}
	}
	if (const ARueGalaxyView* GalaxyView = GetGalaxyView())
	{
		if (GalaxyView->GetNearestStarDistancePc() > 0.0)
		{
			Nearest = FMath::Min(Nearest, FMath::Max(GalaxyView->GetNearestStarDistancePc() * Rue::Units::MetersPerParsec, 1.0));
		}
	}
	return Nearest;
}

void ARueExplorerPawn::CarryWithFreeAnchor()
{
	URueSimulationSubsystem* Simulation = GetWorld() ? GetWorld()->GetSubsystem<URueSimulationSubsystem>() : nullptr;
	if (!Simulation || !FreeAnchorId.IsValid())
	{
		return;
	}
	const FRueEphemeris& Ephemeris = Simulation->GetEphemeris();
	const TArray<FRueBodyState>& States = Simulation->GetStates();

	// Carry the camera with its anchor's motion since the camera was placed (and its spin, close to the surface).
	const int32 Previous = Ephemeris.FindIndex(FreeAnchorId);
	if (States.IsValidIndex(Previous))
	{
		const FRueBodyState& State = States[Previous];
		FVector3d Offset = CameraPositionM - FreeAnchorPositionM;
		const double Radius = BodyRadiusM(Ephemeris.GetRecord(Previous));
		if (Radius > 0.0 && Offset.Size() < 1.2 * Radius)
		{
			const FQuat4d Turn = (State.BodyToEcliptic * FreeAnchorOrientation.Inverse()).GetNormalized();
			Offset = Turn.RotateVector(Offset);
			FreeLookDirection = Turn.RotateVector(FreeLookDirection);
		}
		const FVector3d Carried = State.PositionM + Offset;
		if (Rue::Coordinates::IsFinite(Carried))
		{
			CameraPositionM = Carried;
		}
	}
}

void ARueExplorerPawn::KeepFreeCameraAboveSurface()
{
	URueSimulationSubsystem* Simulation = GetWorld() ? GetWorld()->GetSubsystem<URueSimulationSubsystem>() : nullptr;
	if (!Simulation)
	{
		return;
	}
	const FRueEphemeris& Ephemeris = Simulation->GetEphemeris();
	const TArray<FRueBodyState>& States = Simulation->GetStates();
	const URueUniverseSubsystem* Universe = GetUniverse();
	for (int32 Index = 0; Index < States.Num(); ++Index)
	{
		const double Radius = BodyRadiusM(Ephemeris.GetRecord(Index));
		const FVector3d Offset = CameraPositionM - States[Index].PositionM;
		const double Distance = Offset.Size();
		if (Radius <= 0.0 || Distance >= 1.2 * Radius || Distance <= UE_DOUBLE_SMALL_NUMBER)
		{
			continue;
		}
		double Surface = Radius;
		const FRueReliefMap* Relief = Universe ? Universe->FindReliefMap(Ephemeris.GetRecord(Index).Id) : nullptr;
		if (Relief && Relief->HasHeights())
		{
			Surface += Rue::Relief::SampleHeightM(*Relief, States[Index].BodyToEcliptic.Inverse().RotateVector(Offset));
		}
		const double Lowest = Surface + FreeCameraEyeHeightM;
		if (FMath::IsFinite(Lowest) && Distance < Lowest)
		{
			CameraPositionM = States[Index].PositionM + Offset / Distance * Lowest;
		}
		return; // within 0.2 radii of one body's surface
	}
}

void ARueExplorerPawn::RecordFreeAnchor()
{
	FreeAnchorId = FRueObjectId();
	URueSimulationSubsystem* Simulation = GetWorld() ? GetWorld()->GetSubsystem<URueSimulationSubsystem>() : nullptr;
	if (!Simulation)
	{
		return;
	}
	const FRueEphemeris& Ephemeris = Simulation->GetEphemeris();
	const TArray<FRueBodyState>& States = Simulation->GetStates();
	// The body whose surface is nearest (stars of the galaxy scale do not move).
	int32 Nearest = INDEX_NONE;
	double Best = TNumericLimits<double>::Max();
	for (int32 Index = 0; Index < States.Num(); ++Index)
	{
		const double Surface = (States[Index].PositionM - CameraPositionM).Size() - BodyRadiusM(Ephemeris.GetRecord(Index));
		if (Surface < Best)
		{
			Best = Surface;
			Nearest = Index;
		}
	}
	if (Nearest == INDEX_NONE)
	{
		return;
	}
	FreeAnchorId = Ephemeris.GetRecord(Nearest).Id;
	FreeAnchorPositionM = States[Nearest].PositionM;
	FreeAnchorOrientation = States[Nearest].BodyToEcliptic;
}

FRueObjectId ARueExplorerPawn::FindNearestBodyId() const
{
	URueSimulationSubsystem* Simulation = GetWorld() ? GetWorld()->GetSubsystem<URueSimulationSubsystem>() : nullptr;
	if (!Simulation)
	{
		return FRueObjectId();
	}
	const FRueEphemeris& Ephemeris = Simulation->GetEphemeris();
	const TArray<FRueBodyState>& States = Simulation->GetStates();
	FRueObjectId Nearest;
	double Best = TNumericLimits<double>::Max();
	for (int32 Index = 0; Index < States.Num(); ++Index)
	{
		const double Surface = (States[Index].PositionM - CameraPositionM).Size() - BodyRadiusM(Ephemeris.GetRecord(Index));
		if (Surface < Best)
		{
			Best = Surface;
			Nearest = Ephemeris.GetRecord(Index).Id;
		}
	}
	// Far from the star system, anchor to the nearest deep-sky object instead (M7).
	if (const URueUniverseSubsystem* Universe = GetUniverse())
	{
		for (const FRueCelestialBodyRecord* Record : Universe->GetGalaxyCatalog().GetAllObjects())
		{
			FVector3d Position;
			double Radius = 0.0;
			if (Universe->LocateGalaxyObject(Record->Id, Position, Radius))
			{
				const double Surface = (Position - CameraPositionM).Size() - Radius;
				if (Surface > 0.0 && Surface < Best) // never the galaxy the camera is inside (the Milky Way, near the Sun)
				{
					Best = Surface;
					Nearest = Record->Id;
				}
			}
		}
	}
	return Nearest;
}

double ARueExplorerPawn::GetAltitudeAboveFocusM() const
{
	FVector3d Position;
	double Radius = 0.0;
	return GetBodyState(FocusId, Position, Radius) ? (CameraPositionM - Position).Size() - Radius : -1.0;
}

bool ARueExplorerPawn::HasFocusBody() const
{
	FVector3d Position;
	double Radius = 0.0;
	return GetBodyState(FocusId, Position, Radius);
}

FVector3d ARueExplorerPawn::GetViewDirectionDomain() const
{
	const FVector Forward = Camera->GetForwardVector();
	return FVector3d(Forward.X, -Forward.Y, Forward.Z); // Unreal -> domain axes
}

void ARueExplorerPawn::ApplyViewRotation(const FVector3d& LookDirectionDomain, const FVector3d& UpDomain)
{
	const FVector3d Look = Rue::ScaledSpace::DomainDirectionToUnreal(LookDirectionDomain).GetSafeNormal();
	FVector3d Up = Rue::ScaledSpace::DomainDirectionToUnreal(UpDomain).GetSafeNormal();
	if (Look.IsNearlyZero())
	{
		return;
	}
	if (Up.IsNearlyZero() || FMath::Abs(Look.Dot(Up)) > 0.9999)
	{
		Up = FVector3d(0.0, 0.0, 1.0); // ecliptic north (+Z is identical in both axis conventions)
	}
	Camera->SetWorldRotation(FRotationMatrix::MakeFromXZ(FVector(Look), FVector(Up)).Rotator());
}

void ARueExplorerPawn::FocusOn(const FRueObjectId& Id, double DistanceM)
{
	FVector3d TargetPosition;
	double Radius = 0.0;
	if (!GetBodyState(Id, TargetPosition, Radius))
	{
		return;
	}
	TransitionTargetId = Id;
	TransitionTargetDistanceM = DistanceM > 0.0 ? FMath::Max(DistanceM, MinimumDistanceM(Id, Radius, 1.05)) : ComfortableDistanceM(Id);
	TransitionStartPositionM = CameraPositionM;
	TransitionStartLook = GetViewDirectionDomain();
	TransitionElapsedS = 0.0;
	// Longer flights for bigger jumps in scale: 1.5 s plus 0.25 s per decade of distance ratio.
	const double Ratio = FMath::Max((TargetPosition - CameraPositionM).Size(), 1.0) / TransitionTargetDistanceM;
	TransitionDurationS = 1.5 + 0.25 * FMath::Clamp(FMath::LogX(10.0, FMath::Max(Ratio, 1.0)), 0.0, 12.0);
	bTransitioning = true;
	CameraMode = ERueCameraMode::Orbit;
}

void ARueExplorerPawn::SnapToFocus(const FRueObjectId& Id, double DistanceM, double AzimuthRad, double ElevationRad)
{
	FocusId = Id;
	OrbitDistanceM = DistanceM > 0.0 ? DistanceM : ComfortableDistanceM(Id);
	OrbitAzimuthRad = AzimuthRad;
	OrbitElevationRad = FMath::Clamp(ElevationRad, MinElevationRad, MaxElevationRad);
	bTransitioning = false;
	CameraMode = ERueCameraMode::Orbit;
	UpdateOrbitCamera();
}

void ARueExplorerPawn::SetCameraMode(ERueCameraMode Mode)
{
	if (Mode == ERueCameraMode::Ship)
	{
		EnterShip();
		return;
	}
	if (Mode == ERueCameraMode::Free && CameraMode != ERueCameraMode::Free)
	{
		FreeLookDirection = GetViewDirectionDomain();
	}
	if (Mode == ERueCameraMode::Orbit && CameraMode != ERueCameraMode::Orbit && FocusId.IsValid())
	{
		// Re-derive orbit coordinates around the focus from the current position.
		FVector3d FocusPosition;
		double Radius = 0.0;
		if (GetBodyState(FocusId, FocusPosition, Radius))
		{
			const FVector3d Offset = CameraPositionM - FocusPosition;
			OrbitDistanceM = FMath::Max(Offset.Size(), MinimumDistanceM(FocusId, Radius, 1.05));
			OrbitAzimuthRad = FMath::Atan2(Offset.Y, Offset.X);
			OrbitElevationRad = FMath::Clamp(FMath::Asin(FMath::Clamp(Offset.Z / FMath::Max(Offset.Size(), 1.0), -1.0, 1.0)), MinElevationRad, MaxElevationRad);
		}
	}
	CameraMode = Mode;
}

void ARueExplorerPawn::AddLookInput(const FVector2D& DeltaPixels)
{
	if (bTransitioning)
	{
		return;
	}
	if (CameraMode == ERueCameraMode::Ship)
	{
		// Mouse steering: pixel speed becomes a turn-rate request (mouse up = pitch up, right = yaw right).
		PendingShipRotation.Y += DeltaPixels.Y * ShipMouseGain;
		PendingShipRotation.Z += DeltaPixels.X * ShipMouseGain;
	}
	else if (CameraMode == ERueCameraMode::Orbit)
	{
		OrbitAzimuthRad -= DeltaPixels.X * LookSensitivity;
		OrbitElevationRad = FMath::Clamp(OrbitElevationRad - DeltaPixels.Y * LookSensitivity, MinElevationRad, MaxElevationRad);
	}
	else
	{
		// Yaw about the free camera's up (the local vertical near a surface, else ecliptic north), pitch about its right axis.
		const FVector3d Up = FreeCameraUp(CameraPositionM);
		FVector3d Look = FreeLookDirection.GetSafeNormal();
		Look = FQuat4d(Up, -DeltaPixels.X * LookSensitivity).RotateVector(Look);
		const FVector3d Right = Look.Cross(Up).GetSafeNormal();
		// Rotating Forward about Right by +angle tilts it towards Up, so mouse-up (Y > 0) looks up.
		const FVector3d Pitched = FQuat4d(Right, DeltaPixels.Y * LookSensitivity).RotateVector(Look);
		if (FMath::Abs(Pitched.Dot(Up)) < 0.995)
		{
			Look = Pitched;
		}
		FreeLookDirection = Look;
	}
}

void ARueExplorerPawn::AddRollInput(float Value)
{
	if (FMath::IsFinite(Value))
	{
		PendingShipRotation.X += Value;
	}
}

void ARueExplorerPawn::AddZoomInput(float WheelSteps)
{
	if (CameraMode == ERueCameraMode::Orbit && !bTransitioning)
	{
		FVector3d Position;
		double Radius = 0.0;
		const double MinDistance = GetBodyState(FocusId, Position, Radius) ? MinimumDistanceM(FocusId, Radius, 1.02) : MinCameraDistanceM;
		OrbitDistanceM = FMath::Clamp(OrbitDistanceM * FMath::Exp(-0.18 * WheelSteps), MinDistance, MaxCameraDistanceM);
	}
	else if (CameraMode != ERueCameraMode::Orbit)
	{
		MoveSpeedMultiplier = FMath::Clamp(MoveSpeedMultiplier * FMath::Exp(0.25f * WheelSteps), 0.01f, 100.0f);
	}
}

void ARueExplorerPawn::AddMoveInput(const FVector& LocalDirection)
{
	PendingMove += LocalDirection;
}

void ARueExplorerPawn::UpdateOrbitCamera()
{
	FVector3d FocusPosition;
	double Radius = 0.0;
	if (!GetBodyState(FocusId, FocusPosition, Radius))
	{
		return;
	}
	OrbitDistanceM = FMath::Max(OrbitDistanceM, MinimumDistanceM(FocusId, Radius, 1.02));
	CameraPositionM = FocusPosition + OrbitOffset(OrbitDistanceM, OrbitAzimuthRad, OrbitElevationRad);
	ApplyViewRotation(FocusPosition - CameraPositionM);
}

// --- Spacecraft -----------------------------------------------------------------------------

bool ARueExplorerPawn::MakeFlightBody(FRueFlightBody& OutBody, FVector3d& OutBodyPositionM) const
{
	URueSimulationSubsystem* Simulation = GetWorld() ? GetWorld()->GetSubsystem<URueSimulationSubsystem>() : nullptr;
	if (!Simulation)
	{
		return false;
	}
	const FRueEphemeris& Ephemeris = Simulation->GetEphemeris();
	const TArray<FRueBodyState>& States = Simulation->GetStates();
	const int32 Index = Ephemeris.FindIndex(ShipReferenceId);
	if (!States.IsValidIndex(Index))
	{
		return false;
	}
	OutBody.RadiusM = BodyRadiusM(Ephemeris.GetRecord(Index));
	OutBody.BodyToEcliptic = States[Index].BodyToEcliptic;
	// M13: land on the terrain where the body has an elevation grid.
	const URueUniverseSubsystem* Universe = GetUniverse();
	const FRueReliefMap* Relief = Universe ? Universe->FindReliefMap(Ephemeris.GetRecord(Index).Id) : nullptr;
	OutBody.Relief = Relief && Relief->HasHeights() ? Relief : nullptr;
	OutBodyPositionM = States[Index].PositionM;
	OutBody.SpeedReferenceDistanceM = NearestSurfaceDistanceM(OutBodyPositionM + Ship.PositionM);
	return true;
}

bool ARueExplorerPawn::EnterShip(FString* OutMessage)
{
	URueSimulationSubsystem* Simulation = GetWorld() ? GetWorld()->GetSubsystem<URueSimulationSubsystem>() : nullptr;
	if (!Simulation || Simulation->GetStates().IsEmpty())
	{
		if (OutMessage)
		{
			*OutMessage = TEXT("No star system loaded.");
		}
		return false;
	}
	bTransitioning = false;
	const FRueEphemeris& Ephemeris = Simulation->GetEphemeris();
	const TArray<FRueBodyState>& States = Simulation->GetStates();

	// M15: near a parked ship (within 100 km), V gets back into it instead of launching a new one.
	FVector3d ParkedM;
	FQuat4d ParkedOrientation;
	if (GetParkedShip(ParkedM, ParkedOrientation) && (ParkedM - CameraPositionM).Size() < 1.0e5)
	{
		CameraMode = ERueCameraMode::Ship;
		FocusId = ShipReferenceId;
		PendingShipRotation = FVector3d::ZeroVector;
		UpdateShipCamera();
		if (OutMessage)
		{
			const int32 Reference = Ephemeris.FindIndex(ShipReferenceId);
			*OutMessage = FString::Printf(TEXT("Back in your ship on %s. Press J to lift off."), Reference != INDEX_NONE ? *Ephemeris.GetRecord(Reference).Name : TEXT("the surface"));
		}
		return true;
	}

	// The ship appears ahead of the camera, so the chase camera starts where the view was.
	FVector3d Look = GetViewDirectionDomain().GetSafeNormal();
	if (Look.IsNearlyZero())
	{
		Look = FVector3d(1.0, 0.0, 0.0);
	}
	FVector3d Position = CameraPositionM + Look * ChaseDistanceM;

	TArray<FVector3d> Positions;
	TArray<double> Gm;
	for (int32 Index = 0; Index < States.Num(); ++Index)
	{
		Positions.Add(States[Index].PositionM);
		Gm.Add(GravitationalParameter(Ephemeris.GetRecord(Index)));
	}
	int32 Reference = Rue::Flight::SelectDominantBody(Position, Positions, Gm, INDEX_NONE);
	if (Reference == INDEX_NONE)
	{
		Reference = FMath::Max(0, Ephemeris.FindIndex(FindNearestBodyId()));
	}
	// The minimum spawn height is above the terrain where the body has relief (M13).
	FRueFlightBody SpawnBody;
	SpawnBody.RadiusM = BodyRadiusM(Ephemeris.GetRecord(Reference));
	SpawnBody.BodyToEcliptic = States[Reference].BodyToEcliptic;
	const URueUniverseSubsystem* Universe = GetUniverse();
	const FRueReliefMap* Relief = Universe ? Universe->FindReliefMap(Ephemeris.GetRecord(Reference).Id) : nullptr;
	SpawnBody.Relief = Relief && Relief->HasHeights() ? Relief : nullptr;
	FVector3d Relative = Position - States[Reference].PositionM;
	const FVector3d SpawnUp = Relative.GetSafeNormal(UE_DOUBLE_SMALL_NUMBER, FVector3d(0.0, 0.0, 1.0));
	const double Surface = Rue::Flight::SurfaceRadiusM(SpawnBody, SpawnUp);
	if (Relative.Size() < Surface + MinShipSpawnHeightM)
	{
		Relative = SpawnUp * (Surface + MinShipSpawnHeightM);
	}

	Ship = FRueShipState();
	Ship.PositionM = Relative;
	Ship.Orientation = FRotationMatrix::MakeFromXZ(FVector(Look), FVector(0.0, 0.0, 1.0)).ToQuat();
	ShipReferenceId = Ephemeris.GetRecord(Reference).Id;
	FocusId = ShipReferenceId;
	CameraMode = ERueCameraMode::Ship;
	PendingShipRotation = FVector3d::ZeroVector;
	UpdateShipCamera();
	if (OutMessage)
	{
		*OutMessage = FString::Printf(TEXT("Ship launched near %s. Assisted flight: speed scales with distance to the nearest surface."),
			*Ephemeris.GetRecord(Reference).Name);
	}
	return true;
}

void ARueExplorerPawn::ExitShip()
{
	if (CameraMode != ERueCameraMode::Ship)
	{
		return;
	}
	FreeLookDirection = GetViewDirectionDomain();
	CameraMode = ERueCameraMode::Free;
}

FString ARueExplorerPawn::ToggleLanding()
{
	if (CameraMode != ERueCameraMode::Ship)
	{
		return TEXT("Landing needs the ship (V).");
	}
	FRueFlightBody Body;
	FVector3d BodyPosition;
	if (!MakeFlightBody(Body, BodyPosition))
	{
		return TEXT("No reference body for landing.");
	}
	if (Ship.Phase == ERueShipPhase::Landed)
	{
		Rue::Flight::TakeOff(Ship, Body);
		return TEXT("Lift-off.");
	}
	if (Ship.Phase == ERueShipPhase::Landing)
	{
		Rue::Flight::TakeOff(Ship, Body); // cancels the autopilot
		return TEXT("Landing autopilot cancelled.");
	}
	FString Reason;
	if (!Rue::Flight::BeginLanding(Ship, Body, &Reason))
	{
		return Reason;
	}
	return TEXT("Landing autopilot engaged (manual input cancels it).");
}

double ARueExplorerPawn::GetShipAltitudeM() const
{
	FRueFlightBody Body;
	FVector3d BodyPosition;
	return MakeFlightBody(Body, BodyPosition) ? Rue::Flight::AltitudeM(Ship, Body) : -1.0;
}

bool ARueExplorerPawn::GetParkedShip(FVector3d& OutShipM, FQuat4d& OutOrientation) const
{
	if (CameraMode == ERueCameraMode::Ship || Ship.Phase != ERueShipPhase::Landed)
	{
		return false;
	}
	FRueFlightBody Body;
	FVector3d BodyPosition;
	if (!MakeFlightBody(Body, BodyPosition))
	{
		return false;
	}
	// On the terrain, as the flight model's landed branch would re-settle it (a pose saved or placed on the mean sphere).
	const FVector3d Direction = Ship.LandedBodyFixedM.GetSafeNormal(UE_DOUBLE_SMALL_NUMBER, FVector3d(0.0, 0.0, 1.0));
	const FVector3d Landed = Direction * (Rue::Flight::SurfaceRadiusBodyFixedM(Body, Direction) + FRueFlightTuning().ClearanceM);
	OutShipM = BodyPosition + Body.BodyToEcliptic.RotateVector(Landed);
	OutOrientation = (Body.BodyToEcliptic * Ship.LandedBodyFixedOrientation).GetNormalized();
	return true;
}

bool ARueExplorerPawn::GetShipGroundElevation(double& OutElevationM, FString& OutModel) const
{
	FRueFlightBody Body;
	FVector3d BodyPosition;
	if (!MakeFlightBody(Body, BodyPosition) || !Body.Relief)
	{
		return false;
	}
	OutElevationM = Rue::Relief::SampleHeightM(*Body.Relief, Body.BodyToEcliptic.Inverse().RotateVector(Ship.PositionM));
	OutModel = Body.Relief->Model;
	return true;
}

void ARueExplorerPawn::TickShip(float DeltaSeconds)
{
	URueSimulationSubsystem* Simulation = GetWorld()->GetSubsystem<URueSimulationSubsystem>();
	FRueFlightBody Body;
	FVector3d BodyPosition;
	if (!Simulation || !MakeFlightBody(Body, BodyPosition))
	{
		ExitShip();
		return;
	}

	FRueShipInput Input;
	Input.Translation = FVector3d(PendingMove.X, PendingMove.Y, PendingMove.Z);
	Input.Rotation = PendingShipRotation;
	Input.bBoost = bBoost;
	Input.SpeedMultiplier = MoveSpeedMultiplier;
	const ERueFlightEvent Event = Rue::Flight::Step(Ship, Input, Body, DeltaSeconds);
	if (Event != ERueFlightEvent::None)
	{
		LastFlightEvent = Event;
		++FlightEventCount;
	}

	// Follow the dominant body (not while landed), so accelerated time keeps the ship with it.
	if (Ship.Phase != ERueShipPhase::Landed)
	{
		const FRueEphemeris& Ephemeris = Simulation->GetEphemeris();
		const TArray<FRueBodyState>& States = Simulation->GetStates();
		const int32 Current = Ephemeris.FindIndex(ShipReferenceId);
		TArray<FVector3d> Positions;
		TArray<double> Gm;
		for (int32 Index = 0; Index < States.Num(); ++Index)
		{
			Positions.Add(States[Index].PositionM);
			Gm.Add(GravitationalParameter(Ephemeris.GetRecord(Index)));
		}
		const int32 Dominant = Rue::Flight::SelectDominantBody(BodyPosition + Ship.PositionM, Positions, Gm, Current);
		if (Dominant != INDEX_NONE && Dominant != Current && States.IsValidIndex(Current))
		{
			Rue::Flight::Rebase(Ship, States[Current].PositionM, States[Current].VelocityMPerS, States[Dominant].PositionM, States[Dominant].VelocityMPerS);
			ShipReferenceId = Ephemeris.GetRecord(Dominant).Id;
		}
	}
	FocusId = ShipReferenceId;
	UpdateShipCamera();
}

void ARueExplorerPawn::UpdateShipCamera()
{
	FRueFlightBody Body;
	FVector3d BodyPosition;
	if (!MakeFlightBody(Body, BodyPosition))
	{
		return;
	}
	if (Ship.Phase == ERueShipPhase::Landed)
	{
		// Keep the landed pose current even when no step has run yet (e.g. right after loading).
		Ship.PositionM = Body.BodyToEcliptic.RotateVector(Ship.LandedBodyFixedM);
		Ship.Orientation = (Body.BodyToEcliptic * Ship.LandedBodyFixedOrientation).GetNormalized();
	}
	ShipPositionM = BodyPosition + Ship.PositionM;
	const FVector3d Forward = Ship.Orientation.GetAxisX();
	const FVector3d Up = Ship.Orientation.GetAxisZ();
	CameraPositionM = ShipPositionM - Forward * ChaseDistanceM + Up * ChaseHeightM;
	ApplyViewRotation(ShipPositionM + Forward * ChaseLookAheadM - CameraPositionM, Up);
}

// --- Saved views ----------------------------------------------------------------------------

FRueSavedView ARueExplorerPawn::CaptureView() const
{
	FRueSavedView View;
	View.SpeedMultiplier = FMath::Clamp(static_cast<double>(MoveSpeedMultiplier), 0.01, 100.0);
	View.LookDirection = GetViewDirectionDomain().GetSafeNormal(UE_DOUBLE_SMALL_NUMBER, FVector3d(-1.0, 0.0, 0.0));
	View.OrbitDistanceM = FMath::Max(OrbitDistanceM, 1.0);
	View.OrbitAzimuthRad = FMath::IsFinite(OrbitAzimuthRad) ? FMath::UnwindRadians(OrbitAzimuthRad) : 0.0;
	View.OrbitElevationRad = FMath::Clamp(OrbitElevationRad, MinElevationRad, MaxElevationRad);

	if (CameraMode == ERueCameraMode::Ship)
	{
		View.Mode = ERueSavedViewMode::Ship;
		View.AnchorId = ShipReferenceId;
		View.OffsetFromAnchorM = Ship.PositionM;
		View.ShipPhase = ToSaved(Ship.Phase);
		View.ShipOrientation = Ship.Orientation.GetNormalized();
		View.ShipVelocityMPerS = Ship.VelocityMPerS;
		View.ShipLandedBodyFixedM = Ship.LandedBodyFixedM;
		View.ShipLandedBodyFixedOrientation = Ship.LandedBodyFixedOrientation.GetNormalized();
		return View;
	}
	// Mid-transition the orbit parameters describe the old focus: store the current pose as a free view.
	const bool bOrbit = CameraMode == ERueCameraMode::Orbit && !bTransitioning && FocusId.IsValid();
	View.Mode = bOrbit ? ERueSavedViewMode::Orbit : ERueSavedViewMode::Free;
	View.AnchorId = bOrbit ? FocusId : FindNearestBodyId();
	FVector3d AnchorPosition;
	double Radius = 0.0;
	if (GetBodyState(View.AnchorId, AnchorPosition, Radius))
	{
		View.OffsetFromAnchorM = CameraPositionM - AnchorPosition;
	}
	return View;
}

bool ARueExplorerPawn::ApplyView(const FRueSavedView& View, FString* OutError)
{
	FVector3d AnchorPosition;
	double Radius = 0.0;
	if (!GetBodyState(View.AnchorId, AnchorPosition, Radius))
	{
		if (OutError)
		{
			*OutError = FString::Printf(TEXT("View anchor '%s' is not in the loaded catalog."), *View.AnchorId.ToString());
		}
		return false;
	}
	bTransitioning = false;
	MoveSpeedMultiplier = static_cast<float>(FMath::Clamp(View.SpeedMultiplier, 0.01, 100.0));
	PendingMove = FVector::ZeroVector;
	PendingShipRotation = FVector3d::ZeroVector;
	switch (View.Mode)
	{
	case ERueSavedViewMode::Orbit:
		SnapToFocus(View.AnchorId, View.OrbitDistanceM, View.OrbitAzimuthRad, View.OrbitElevationRad);
		break;
	case ERueSavedViewMode::Free:
		FocusId = View.AnchorId;
		OrbitDistanceM = View.OrbitDistanceM;
		OrbitAzimuthRad = View.OrbitAzimuthRad;
		OrbitElevationRad = View.OrbitElevationRad;
		CameraPositionM = AnchorPosition + View.OffsetFromAnchorM;
		FreeLookDirection = View.LookDirection.GetSafeNormal(UE_DOUBLE_SMALL_NUMBER, FVector3d(-1.0, 0.0, 0.0));
		CameraMode = ERueCameraMode::Free;
		ApplyViewRotation(FreeLookDirection, FreeCameraUp(CameraPositionM));
		break;
	case ERueSavedViewMode::Ship:
		Ship = FRueShipState();
		Ship.PositionM = View.OffsetFromAnchorM;
		Ship.VelocityMPerS = View.ShipVelocityMPerS;
		Ship.Orientation = View.ShipOrientation.GetNormalized();
		Ship.Phase = FromSaved(View.ShipPhase);
		Ship.LandedBodyFixedM = View.ShipLandedBodyFixedM;
		Ship.LandedBodyFixedOrientation = View.ShipLandedBodyFixedOrientation.GetNormalized();
		ShipReferenceId = View.AnchorId;
		FocusId = View.AnchorId;
		CameraMode = ERueCameraMode::Ship;
		UpdateShipCamera();
		break;
	}
	RecordFreeAnchor(); // the pose was placed with the current states
	return true;
}

// --- Tick -----------------------------------------------------------------------------------

void ARueExplorerPawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	SetActorLocation(FVector::ZeroVector); // camera-relative rendering: the pawn never leaves the origin

	if (bTransitioning)
	{
		FVector3d TargetPosition;
		double Radius = 0.0;
		if (!GetBodyState(TransitionTargetId, TargetPosition, Radius))
		{
			bTransitioning = false;
			return;
		}
		TransitionElapsedS += DeltaSeconds;
		const double S = SmoothStep01(TransitionElapsedS / TransitionDurationS);

		// Arrive on the side we approach from; the remaining distance shrinks geometrically (log-speed flight).
		FVector3d ApproachDir = (TransitionStartPositionM - TargetPosition).GetSafeNormal();
		if (ApproachDir.IsNearlyZero())
		{
			ApproachDir = FVector3d(1.0, 0.0, 0.3).GetSafeNormal();
		}
		const FVector3d End = TargetPosition + ApproachDir * TransitionTargetDistanceM;
		const double StartGap = FMath::Max((TransitionStartPositionM - End).Size(), 1.0);
		const double Gap = StartGap * FMath::Pow(1.0 / StartGap, S); // StartGap -> 1 m
		const FVector3d FromEnd = (TransitionStartPositionM - End).GetSafeNormal();
		CameraPositionM = S >= 1.0 ? End : End + FromEnd * Gap;

		const FVector3d ToTarget = (TargetPosition - CameraPositionM).GetSafeNormal();
		const FQuat4d From = FRotationMatrix::MakeFromXZ(FVector(TransitionStartLook), FVector::UpVector).ToQuat();
		const FQuat4d To = FRotationMatrix::MakeFromXZ(FVector(ToTarget), FVector::UpVector).ToQuat();
		ApplyViewRotation(FQuat4d::Slerp(From, To, FMath::Min(1.0, S * 1.6)).GetForwardVector());

		if (S >= 1.0)
		{
			bTransitioning = false;
			FocusId = TransitionTargetId;
			OrbitDistanceM = TransitionTargetDistanceM;
			OrbitAzimuthRad = FMath::Atan2(ApproachDir.Y, ApproachDir.X);
			OrbitElevationRad = FMath::Clamp(FMath::Asin(FMath::Clamp(ApproachDir.Z, -1.0, 1.0)), MinElevationRad, MaxElevationRad);
		}
		RecordFreeAnchor();
		return;
	}

	if (CameraMode == ERueCameraMode::Orbit)
	{
		UpdateOrbitCamera();
	}
	else if (CameraMode == ERueCameraMode::Ship)
	{
		TickShip(DeltaSeconds);
	}
	else
	{
		CarryWithFreeAnchor();
		// Near a surface the free camera keeps a level horizon (local vertical); elsewhere ecliptic north is up.
		const FVector3d Up = FreeCameraUp(CameraPositionM);
		const FVector3d Forward = FreeLookDirection.GetSafeNormal();
		const FVector3d Right = Forward.Cross(Up).GetSafeNormal(UE_DOUBLE_SMALL_NUMBER, FVector3d(0.0, -1.0, 0.0));
		const double Speed = FMath::Max(NearestSurfaceDistanceM(CameraPositionM), MinFreeSpeedDistanceM) * 0.6 * MoveSpeedMultiplier * (bBoost ? 10.0 : 1.0);
		// LocalDirection: X forward, Y right, Z up. In right-handed domain axes Forward x Up points right.
		const FVector3d Move = Forward * PendingMove.X + Right * PendingMove.Y + Up * PendingMove.Z;
		CameraPositionM += Move * Speed * DeltaSeconds;
		KeepFreeCameraAboveSurface();
		ApplyViewRotation(Forward, Up);
	}
	RecordFreeAnchor();
	PendingMove = FVector::ZeroVector;
	PendingShipRotation = FVector3d::ZeroVector;
}
