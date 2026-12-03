#include "Rendering/RueSystemView.h"

#include "Astronomy/RueOrbit.h"
#include "Astronomy/RueRotation.h"
#include "Astronomy/RueUnits.h"
#include "Camera/PlayerCameraManager.h"
#include "Catalog/RueReliefMaps.h"
#include "Components/DirectionalLightComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "Core/RueUniverseSubsystem.h"
#include "Components/LineBatchComponent.h"
#include "Exploration/RueFlightModel.h"
#include "Components/StaticMeshComponent.h"
#include "Core/RueSelectionSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Exploration/RueExplorerPawn.h"
#include "Exploration/RuePlayerController.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Math/RandomStream.h"
#include "ProceduralMeshComponent.h"
#include "Rendering/RueAssets.h"
#include "Rendering/RueScaledSpace.h"
#include "Rendering/RueSpacecraftView.h"
#include "Simulation/RueEphemeris.h"
#include "Simulation/RueSimulationSubsystem.h"
#include "UniverseExplorer.h"

namespace
{
	const TCHAR* SphereMeshPath = TEXT("/Engine/BasicShapes/Sphere.Sphere");
	const TCHAR* PlaneMeshPath = TEXT("/Engine/BasicShapes/Plane.Plane");
	const TCHAR* BodyMaterialPath = TEXT("/Game/Generated/Materials/M_RueBody.M_RueBody");
	const TCHAR* StarMaterialPath = TEXT("/Game/Generated/Materials/M_RueStar.M_RueStar");
	const TCHAR* RingMaterialPath = TEXT("/Game/Generated/Materials/M_RueRing.M_RueRing");
	const TCHAR* GlowMaterialPath = TEXT("/Game/Generated/Materials/M_RueGlow.M_RueGlow");
	const TCHAR* StarfieldMaterialPath = TEXT("/Game/Generated/Materials/M_RueStarfield.M_RueStarfield");
	const TCHAR* AtmosphereMaterialPath = TEXT("/Game/Generated/Materials/M_RueAtmosphere.M_RueAtmosphere");
	const TCHAR* CloudMaterialPath = TEXT("/Game/Generated/Materials/M_RueClouds.M_RueClouds");

	/** Shell radii relative to the body (illustrative presentation, not atmospheric scale heights). */
	constexpr double AtmosphereShellScale = 1.025;
	constexpr double CloudShellScale = 1.008;

	/** Engine basic shapes: sphere radius 50 uu, plane 100 x 100 uu in XY. */
	constexpr double BasicShapeHalfSizeUU = 50.0;
	/** Background star shell, beyond every compressed body distance (< UE large-world limit). */
	constexpr double SkyRadiusUU = 4.0e11;
	constexpr int32 BackgroundStarCount = 6000;
	constexpr int32 BackgroundStarSeed = 20261130;
	constexpr int32 OrbitSegments = 192;

	FLinearColor Linear(const FColor& Color)
	{
		return FLinearColor::FromSRGBColor(Color);
	}

	FVector ToVector(const FVector3d& V)
	{
		return FVector(V.X, V.Y, V.Z);
	}

	double MeanRadiusM(const FRueCelestialBodyRecord& Record)
	{
		return Record.MeanRadiusM.Get(Record.Radii.IsSet() ? Record.Radii->EquatorialAM : 1.0e6);
	}

	/** A body's GM (m^3/s^2): the sourced value, else derived from its mass; 0 when unknown. */
	double GravitationalParameterOf(const FRueCelestialBodyRecord& Record)
	{
		if (Record.GravitationalParameterM3S2.IsSet())
		{
			return *Record.GravitationalParameterM3S2;
		}
		return Record.MassKg.IsSet() ? *Record.MassKg * Rue::Units::GravitationalConstant : 0.0;
	}

	void ApplyBodyStyle(UMaterialInstanceDynamic* Material, const FRuePresentation& Presentation)
	{
		Material->SetVectorParameterValue(TEXT("BaseColor"), Linear(Presentation.Color));
		Material->SetVectorParameterValue(TEXT("SecondaryColor"), Linear(Presentation.SecondaryColor));
		Material->SetVectorParameterValue(TEXT("AtmosphereColor"), Linear(Presentation.AtmosphereColor.Get(Presentation.Color)));
		Material->SetScalarParameterValue(TEXT("AtmosphereStrength"), static_cast<float>(Presentation.AtmosphereStrength));
		struct FStyle { float Bands, BandFrequency, Noise, NoiseScale, Threshold; };
		FStyle Style = { 0.0f, 14.0f, 0.55f, 4.0f, 0.0f };
		switch (Presentation.Style)
		{
		case ERuePresentationStyle::EarthLike: Style = { 0.0f, 14.0f, 1.0f, 2.2f, 0.08f }; break;
		case ERuePresentationStyle::Cloudy: Style = { 0.18f, 6.0f, 0.25f, 3.0f, 0.0f }; break;
		case ERuePresentationStyle::GasGiant: Style = { 0.6f, 9.0f, 0.1f, 5.0f, 0.0f }; break;
		case ERuePresentationStyle::IceGiant: Style = { 0.18f, 10.0f, 0.05f, 3.0f, 0.0f }; break;
		default: break;
		}
		Material->SetScalarParameterValue(TEXT("BandStrength"), Style.Bands);
		Material->SetScalarParameterValue(TEXT("BandFrequency"), Style.BandFrequency);
		Material->SetScalarParameterValue(TEXT("NoiseStrength"), Style.Noise);
		Material->SetScalarParameterValue(TEXT("NoiseScale"), Style.NoiseScale);
		Material->SetScalarParameterValue(TEXT("NoiseThreshold"), Style.Threshold);
	}

	FRuePresentation DefaultPresentation(ERueObjectType Type)
	{
		FRuePresentation Presentation;
		Presentation.Style = Type == ERueObjectType::Star ? ERuePresentationStyle::Star : ERuePresentationStyle::Rocky;
		Presentation.Color = Type == ERueObjectType::Star ? FColor(255, 242, 214) : FColor(150, 150, 150);
		Presentation.SecondaryColor = FColor(100, 100, 100);
		return Presentation;
	}
}

bool Rue::SystemView::OsculatingElementsFromState(const FVector3d& PositionRelativeToParentM, const FVector3d& VelocityRelativeToParentMPerS,
	double GravitationalParameterM3S2, double TimeSecondsSinceJ2000, FRueOrbitalElements& OutElements)
{
	const FVector3d& R = PositionRelativeToParentM;
	const FVector3d& V = VelocityRelativeToParentMPerS;
	const double Mu = GravitationalParameterM3S2;
	const double Distance = R.Size();
	const double SpeedSquared = V.SizeSquared();
	const FVector3d AngularMomentum = R.Cross(V);
	const double AngularMomentumSize = AngularMomentum.Size();
	if (!FMath::IsFinite(Mu) || !FMath::IsFinite(Distance) || !FMath::IsFinite(SpeedSquared) || !FMath::IsFinite(AngularMomentumSize)
		|| !FMath::IsFinite(TimeSecondsSinceJ2000) || !(Mu > 0.0) || !(Distance > 0.0) || !(AngularMomentumSize > 0.0))
	{
		return false; // no parent GM, at the parent, radial motion or non-finite input
	}
	const double InverseA = 2.0 / Distance - SpeedSquared / Mu; // vis-viva
	if (!(InverseA > 0.0))
	{
		return false; // parabolic or hyperbolic: no closed path
	}
	const double RadialSpeedTimesDistance = R.Dot(V);
	const FVector3d EccentricityVector = (R * (SpeedSquared - Mu / Distance) - V * RadialSpeedTimesDistance) / Mu;
	const double Eccentricity = EccentricityVector.Size();
	if (!(Eccentricity < 1.0))
	{
		return false;
	}

	// Orientation from the orbit normal W. The node lies on +X for an orbit in the reference plane (Earth's ecliptic
	// inclination is ~0, where the node is undefined); the argument of periapsis is measured from the node actually used,
	// in the orbit plane, so the periapsis direction is reproduced however poorly the node itself is conditioned.
	const FVector3d W = AngularMomentum / AngularMomentumSize;
	const double SinInclination = FMath::Sqrt(W.X * W.X + W.Y * W.Y);
	const double Inclination = FMath::Atan2(SinInclination, W.Z);
	const double Node = SinInclination > 0.0 ? FMath::Atan2(W.X, -W.Y) : 0.0;
	const FVector3d NodeAxis(FMath::Cos(Node), FMath::Sin(Node), 0.0);
	const FVector3d PlaneAxis = W.Cross(NodeAxis); // 90 deg ahead of the node, in the orbit plane
	// A circular orbit has no periapsis: measure from the body itself (it is then at eccentric anomaly 0).
	const FVector3d PeriapsisDirection = Eccentricity > 1.0e-12 ? EccentricityVector / Eccentricity : R / Distance;
	const double ArgumentOfPeriapsis = FMath::Atan2(PeriapsisDirection.Dot(PlaneAxis), PeriapsisDirection.Dot(NodeAxis));
	// The body's true anomaly from the periapsis the elements describe, so the propagated body lies along R.
	const FVector3d P = NodeAxis * FMath::Cos(ArgumentOfPeriapsis) + PlaneAxis * FMath::Sin(ArgumentOfPeriapsis);
	const FVector3d Q = W.Cross(P);
	const double TrueAnomaly = FMath::Atan2(R.Dot(Q), R.Dot(P));
	const double EccentricAnomaly = FMath::Atan2(FMath::Sqrt(1.0 - Eccentricity * Eccentricity) * FMath::Sin(TrueAnomaly), Eccentricity + FMath::Cos(TrueAnomaly));

	OutElements = FRueOrbitalElements();
	OutElements.Model = TEXT("osculating");
	OutElements.ReferenceFrame = TEXT("ecliptic-j2000");
	OutElements.EpochSecondsSinceJ2000 = TimeSecondsSinceJ2000;
	OutElements.SemiMajorAxisM = 1.0 / InverseA;
	OutElements.Eccentricity = Eccentricity;
	OutElements.InclinationRad = Inclination;
	OutElements.LongitudeOfAscendingNodeRad = Node;
	OutElements.ArgumentOfPeriapsisRad = ArgumentOfPeriapsis;
	OutElements.MeanAnomalyAtEpochRad = EccentricAnomaly - Eccentricity * FMath::Sin(EccentricAnomaly);
	OutElements.MeanMotionRadPerS = FMath::Sqrt(Mu * InverseA * InverseA * InverseA);
	return true;
}

bool Rue::SystemView::SampleDrawnOrbitPath(const FRueOrbitalElements& CatalogElements, double ParentGravitationalParameterM3S2,
	double BodyGravitationalParameterM3S2, const FRueBodyState& State, double TimeSecondsSinceJ2000, int32 NumPoints,
	TArray<FVector3d>& OutPathM, int32* OutBodyIndex)
{
	int32 BodyIndex = INDEX_NONE;
	bool bSampled = false;
	if ((State.StateSource == ERueStateSource::Table || State.StateSource == ERueStateSource::NBody) && State.bOrbitEvaluated)
	{
		// M8: the Moon table or the N-body model placed the body, not its catalog elements (they differ by up to 15,000 km
		// for the Moon). Its osculating ellipse is tangent to its motion and has the parent at a focus.
		const double SystemGravitationalParameterM3S2 = ParentGravitationalParameterM3S2 + FMath::Max(0.0, BodyGravitationalParameterM3S2);
		FRueOrbitalElements Osculating;
		bSampled = OsculatingElementsFromState(State.PositionRelativeToParentM, State.VelocityRelativeToParentMPerS, SystemGravitationalParameterM3S2,
				TimeSecondsSinceJ2000, Osculating)
			&& Rue::Orbit::SampleOrbitPathAroundBody(Osculating, SystemGravitationalParameterM3S2, TimeSecondsSinceJ2000, NumPoints, OutPathM, &BodyIndex);
	}
	if (!bSampled && !Rue::Orbit::SampleOrbitPathAroundBody(CatalogElements, ParentGravitationalParameterM3S2, TimeSecondsSinceJ2000, NumPoints, OutPathM, &BodyIndex))
	{
		return false;
	}
	if (State.bOrbitEvaluated && OutPathM.IsValidIndex(BodyIndex))
	{
		// ADR-020: the line passes exactly through the drawn body. On the catalog orbit this moves nothing; on the osculating
		// ellipse it only removes rounding; for an overridden state with no closed orbit it moves the catalog ellipse onto it.
		const FVector3d ShiftM = State.PositionRelativeToParentM - OutPathM[BodyIndex];
		if (ShiftM.ContainsNaN())
		{
			OutPathM.Reset();
			return false;
		}
		for (FVector3d& Point : OutPathM)
		{
			Point += ShiftM;
		}
	}
	if (OutBodyIndex)
	{
		*OutBodyIndex = BodyIndex;
	}
	return true;
}

double Rue::SystemView::InsideBodyRadiusM(double MeanSphereRadiusM, double LowestTerrainHeightM)
{
	return MeanSphereRadiusM + FMath::Min(0.0, LowestTerrainHeightM);
}

double Rue::SystemView::GlobeScaleUnderPatch(double MeanSphereRadiusM, double LargestSemiAxisM, double LowestTerrainHeightM)
{
	if (!(MeanSphereRadiusM > 0.0) || !(LargestSemiAxisM > 0.0))
	{
		return 1.0;
	}
	const double LowestGroundM = InsideBodyRadiusM(MeanSphereRadiusM, LowestTerrainHeightM);
	return FMath::Max(0.5, FMath::Min(1.0, LowestGroundM / LargestSemiAxisM) - 0.002);
}

double Rue::SystemView::DrawnRadiusAlongM(const FVector3d& RadiiM, const FVector3d& DirectionBodyFixed)
{
	const double LargestSemiAxisM = RadiiM.GetMax();
	const FVector3d Unit = DirectionBodyFixed.GetSafeNormal();
	if (Unit.IsZero() || !(RadiiM.X > 0.0) || !(RadiiM.Y > 0.0) || !(RadiiM.Z > 0.0))
	{
		return LargestSemiAxisM;
	}
	// The ray r * Unit meets (x/A)^2 + (y/B)^2 + (z/C)^2 = 1 at r = 1 / sqrt((Ux/A)^2 + (Uy/B)^2 + (Uz/C)^2).
	const double InverseRadiusSquared = FMath::Square(Unit.X / RadiiM.X) + FMath::Square(Unit.Y / RadiiM.Y) + FMath::Square(Unit.Z / RadiiM.Z);
	return InverseRadiusSquared > 0.0 && FMath::IsFinite(InverseRadiusSquared) ? 1.0 / FMath::Sqrt(InverseRadiusSquared) : LargestSemiAxisM;
}

double Rue::SystemView::PatchAltitudeThresholdM(double MaxPatchAltitudeM, double MeanSphereRadiusM, double DrawnRadiusTowardsCameraM)
{
	return FMath::Min(MaxPatchAltitudeM, 0.1 * MeanSphereRadiusM) + FMath::Max(0.0, DrawnRadiusTowardsCameraM - MeanSphereRadiusM);
}

double Rue::SystemView::HorizonAngleRad(double MeanSphereRadiusM, double AltitudeM)
{
	return FMath::Acos(FMath::Clamp(MeanSphereRadiusM / (MeanSphereRadiusM + AltitudeM), -1.0, 1.0));
}

double Rue::SystemView::PatchCapRadiusRad(double MeanSphereRadiusM, double AltitudeM)
{
	return FMath::Clamp(HorizonAngleRad(MeanSphereRadiusM, AltitudeM) * 1.3, 0.002, 0.6);
}

bool Rue::SystemView::NeedsPatchRebuild(double BuiltCapRadiusRad, double BuiltAltitudeM, double MovedRad, double MeanSphereRadiusM, double AltitudeM)
{
	// F28: the globe beneath the patch is sunk, so the cap must keep reaching past the horizon on every side (a climb
	// combined with a sideways move can leave it short before either alone calls for a rebuild).
	const double HorizonRad = HorizonAngleRad(MeanSphereRadiusM, AltitudeM);
	const bool bShortOfHorizon = BuiltCapRadiusRad - MovedRad < 1.1 * HorizonRad && PatchCapRadiusRad(MeanSphereRadiusM, AltitudeM) >= 1.1 * HorizonRad;
	return bShortOfHorizon || MovedRad > 0.15 * BuiltCapRadiusRad || AltitudeM > 2.0 * BuiltAltitudeM || AltitudeM < 0.5 * BuiltAltitudeM;
}

ARueSystemView::ARueSystemView()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	OrbitLines = CreateDefaultSubobject<ULineBatchComponent>(TEXT("OrbitLines"));
	OrbitLines->SetupAttachment(RootComponent);
	EclipsePathLines = CreateDefaultSubobject<ULineBatchComponent>(TEXT("EclipsePathLines"));
	EclipsePathLines->SetupAttachment(RootComponent);
	Starfield = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Starfield"));
	Starfield->SetupAttachment(RootComponent);
	Starfield->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Starfield->SetCastShadow(false);
	SurfacePatch = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("SurfacePatch"));
	SurfacePatch->SetupAttachment(RootComponent);
	SurfacePatch->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SurfacePatch->SetCastShadow(false);
	SurfacePatch->SetVisibility(false);
	SetActorEnableCollision(false);
}

void ARueSystemView::BeginPlay()
{
	Super::BeginPlay();
	SetActorLocation(FVector::ZeroVector);
	BuildStarfield();
	RebuildIfNeeded();
}

UStaticMeshComponent* ARueSystemView::MakeMeshComponent(UStaticMesh* Mesh, UMaterialInterface* Material, const TCHAR* Name)
{
	UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(this, MakeUniqueObjectName(this, UStaticMeshComponent::StaticClass(), Name));
	Component->SetStaticMesh(Mesh);
	Component->SetMobility(EComponentMobility::Movable);
	Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Component->SetCastShadow(false);
	Component->bReceivesDecals = false;
	Component->SetupAttachment(RootComponent);
	Component->RegisterComponent();
	if (Material)
	{
		Component->SetMaterial(0, Material);
	}
	OwnedComponents.Add(Component);
	return Component;
}

void ARueSystemView::RebuildIfNeeded()
{
	URueSimulationSubsystem* Simulation = GetWorld() ? GetWorld()->GetSubsystem<URueSimulationSubsystem>() : nullptr;
	if (!Simulation)
	{
		return;
	}
	const FRueEphemeris& Ephemeris = Simulation->GetEphemeris();
	const uint32 Revision = Simulation->GetCatalogRevision();
	if (Revision == BuiltCatalogRevision)
	{
		return;
	}

	for (UStaticMeshComponent* Component : OwnedComponents)
	{
		if (Component)
		{
			Component->DestroyComponent();
		}
	}
	OwnedComponents.Reset();
	OwnedMaterials.Reset();
	Visuals.Reset();

	SphereLod0 = Rue::Assets::LoadGeneratedMesh(Rue::Assets::PlanetSphereLod0, SphereMeshPath);
	SphereLod1 = Rue::Assets::LoadGeneratedMesh(Rue::Assets::PlanetSphereLod1, SphereMeshPath);
	UStaticMesh* Sphere = SphereLod1;
	UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, PlaneMeshPath);
	UStaticMesh* RingMesh = Rue::Assets::LoadGeneratedMesh(Rue::Assets::PlanetRing, PlaneMeshPath);
	UMaterialInterface* BodyMaterial = LoadObject<UMaterialInterface>(nullptr, BodyMaterialPath);
	UMaterialInterface* StarMaterial = LoadObject<UMaterialInterface>(nullptr, StarMaterialPath);
	UMaterialInterface* RingMaterial = LoadObject<UMaterialInterface>(nullptr, RingMaterialPath);
	UMaterialInterface* GlowMaterial = LoadObject<UMaterialInterface>(nullptr, GlowMaterialPath);
	UMaterialInterface* AtmosphereMaterial = LoadObject<UMaterialInterface>(nullptr, AtmosphereMaterialPath); // optional (M4)
	UMaterialInterface* CloudMaterial = LoadObject<UMaterialInterface>(nullptr, CloudMaterialPath);           // optional (M4)
	if (!Sphere || !Plane || !BodyMaterial || !StarMaterial || !RingMaterial || !GlowMaterial)
	{
		UE_LOG(LogRue, Error, TEXT("System view: missing meshes or generated materials (run Tools/Unreal/run_python.ps1 Tools/Unreal/create_materials.py)"));
		return;
	}

	for (int32 Index = 0; Index < Ephemeris.Num(); ++Index)
	{
		const FRueCelestialBodyRecord& Record = Ephemeris.GetRecord(Index);
		const FRuePresentation Presentation = Record.Presentation.Get(DefaultPresentation(Record.ObjectType));
		FBodyVisual& Visual = Visuals.AddDefaulted_GetRef();
		Visual.EphemerisIndex = Index;
		Visual.bIsStar = Record.ObjectType == ERueObjectType::Star;
		const double Mean = MeanRadiusM(Record);
		Visual.RadiiM = Record.Radii.IsSet() ? FVector3d(Record.Radii->EquatorialAM, Record.Radii->EquatorialBM, Record.Radii->PolarM) : FVector3d(Mean, Mean, Mean);
		if (Record.ObjectType == ERueObjectType::Spacecraft)
		{
			// M8: the Blender station mesh at true size, keeping its imported (lit) materials.
			Visual.bIsSpacecraft = true;
			Visual.Mesh = MakeMeshComponent(Rue::Assets::LoadGeneratedMesh(Rue::Assets::SpaceStation, SphereMeshPath), nullptr,
				*FString::Printf(TEXT("Spacecraft_%s"), *Record.Id.ToString()));
			continue;
		}

		UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Visual.bIsStar ? StarMaterial : BodyMaterial, this);
		OwnedMaterials.Add(Material);
		if (Visual.bIsStar)
		{
			Material->SetVectorParameterValue(TEXT("StarColor"), Linear(Presentation.Color));
			Material->SetScalarParameterValue(TEXT("StarIntensity"), 6.0f);
			Material->SetScalarParameterValue(TEXT("LimbDarkening"), 0.6f);

			Visual.GlowMaterial = UMaterialInstanceDynamic::Create(GlowMaterial, this);
			OwnedMaterials.Add(Visual.GlowMaterial);
			Visual.GlowMaterial->SetVectorParameterValue(TEXT("GlowColor"), Linear(Presentation.SecondaryColor));
			Visual.GlowMaterial->SetScalarParameterValue(TEXT("GlowIntensity"), 1.2f);
			Visual.GlowMaterial->SetScalarParameterValue(TEXT("GlowFalloff"), 3.2f);
			Visual.Glow = MakeMeshComponent(Plane, Visual.GlowMaterial, TEXT("Glow"));
			Visual.Glow->SetTranslucentSortPriority(10);
		}
		else
		{
			ApplyBodyStyle(Material, Presentation);
			// M12: mapped imagery where the body has a surface map and its texture is imported.
			const URueUniverseSubsystem* MapSource = GetGameInstance() ? GetGameInstance()->GetSubsystem<URueUniverseSubsystem>() : nullptr;
			const FRueSurfaceMap* SurfaceMap = MapSource ? MapSource->FindSurfaceMap(Record.Id) : nullptr;
			if (SurfaceMap)
			{
				if (UTexture2D* MapTexture = LoadObject<UTexture2D>(nullptr, *SurfaceMap->TextureObjectPath()))
				{
					Material->SetTextureParameterValue(TEXT("SurfaceMap"), MapTexture);
					Material->SetScalarParameterValue(TEXT("MapStrength"), 1.0f);
					Material->SetScalarParameterValue(TEXT("MapLongitudeLeftRad"), static_cast<float>(FMath::DegreesToRadians(SurfaceMap->LongitudeAtLeftEdgeDeg)));
					Material->SetScalarParameterValue(TEXT("MapEastToRight"), SurfaceMap->bEastToRight ? 1.0f : -1.0f);
					Visual.bMapped = true;
				}
				else
				{
					UE_LOG(LogRue, Warning, TEXT("Surface map texture %s for %s is missing (run Tools/Unreal/run_python.ps1 Tools/Unreal/import_textures.py); procedural look kept."),
						*SurfaceMap->TexturePath, *Record.Id.ToString());
				}
			}
			// M13: terrain relief where the body has an elevation grid. F86: the grid alone shapes the drawn ground (the
			// near-surface patch, the globe sunk below its deepest terrain), as it shapes the flight model's and the free
			// camera's surface, so landings never follow terrain that is not drawn. The slope map only shades it; the
			// material's relief node assumes the build's layout (-180 deg at the left edge, east to the right).
			const FRueReliefMap* Relief = MapSource ? MapSource->FindReliefMap(Record.Id) : nullptr;
			if (Relief && Relief->HasHeights())
			{
				Visual.Relief = Relief;
				UTexture2D* ReliefTexture = LoadObject<UTexture2D>(nullptr, *Relief->NormalTextureObjectPath());
				if (!ReliefTexture)
				{
					UE_LOG(LogRue, Warning, TEXT("Relief texture %s for %s is missing (run Tools/Unreal/run_python.ps1 Tools/Unreal/import_textures.py); its slopes are not shaded (the ground still follows the elevation grid)."),
						*Relief->NormalTexturePath, *Record.Id.ToString());
				}
				else if (Relief->LongitudeAtLeftEdgeDeg != -180.0 || !Relief->bEastToRight)
				{
					UE_LOG(LogRue, Warning, TEXT("Relief map of %s is not laid out from -180 deg eastwards; its slopes are not shaded (the ground still follows the elevation grid)."), *Record.Id.ToString());
				}
				else
				{
					Material->SetTextureParameterValue(TEXT("ReliefMap"), ReliefTexture);
					Material->SetScalarParameterValue(TEXT("ReliefStrength"), 1.0f);
					Material->SetScalarParameterValue(TEXT("ReliefMaxSlope"), static_cast<float>(Relief->MaxSlope));
					Visual.bReliefShaded = true;
				}
			}
			if (AtmosphereMaterial && Presentation.AtmosphereColor.IsSet() && Presentation.AtmosphereStrength > 0.0)
			{
				Visual.AtmosphereMaterial = UMaterialInstanceDynamic::Create(AtmosphereMaterial, this);
				OwnedMaterials.Add(Visual.AtmosphereMaterial);
				Visual.AtmosphereMaterial->SetVectorParameterValue(TEXT("AtmosphereColor"), Linear(*Presentation.AtmosphereColor));
				Visual.AtmosphereMaterial->SetScalarParameterValue(TEXT("AtmosphereStrength"), static_cast<float>(1.6 * Presentation.AtmosphereStrength));
				Visual.Atmosphere = MakeMeshComponent(SphereLod1, Visual.AtmosphereMaterial, TEXT("Atmosphere"));
					Visual.Atmosphere->SetTranslucentSortPriority(2); // shells share the body centre: fixed order clouds < atmosphere < rings
			}
			// The illustrative cloud shell is only for bodies without a map: over observed imagery its noise cells would
			// hide the data (M12). Earth's map is the cloud-free Blue Marble land and ocean layer.
			if (CloudMaterial && Presentation.Style == ERuePresentationStyle::EarthLike && !Visual.bMapped)
			{
				Visual.CloudMaterial = UMaterialInstanceDynamic::Create(CloudMaterial, this);
				OwnedMaterials.Add(Visual.CloudMaterial);
					// Illustrative cloud field: ~20% opaque cover in smaller cells (tuned in the M4 gallery review).
					Visual.CloudMaterial->SetScalarParameterValue(TEXT("CloudScale"), 7.0f);
					Visual.CloudMaterial->SetScalarParameterValue(TEXT("CloudCoverage"), 0.28f);
					Visual.CloudMaterial->SetScalarParameterValue(TEXT("CloudOpacity"), 0.8f);
				Visual.Clouds = MakeMeshComponent(SphereLod1, Visual.CloudMaterial, TEXT("Clouds"));
					Visual.Clouds->SetTranslucentSortPriority(1);
			}
		}
		Visual.Material = Material;
		Visual.Mesh = MakeMeshComponent(Sphere, Material, *FString::Printf(TEXT("Body_%s"), *Record.Id.ToString()));

		if (Record.Rings.IsSet())
		{
			const FRueRingSystem& Rings = Record.Rings->Value;
			Visual.RingOuterRadiusM = Rings.OuterRadiusM;
			Visual.RingMaterial = UMaterialInstanceDynamic::Create(RingMaterial, this);
			OwnedMaterials.Add(Visual.RingMaterial);
			auto BandEdge = [&Rings](const TCHAR* Name, bool bOuter, double Fallback)
			{
				for (const FRueRingBand& Band : Rings.Bands)
				{
					if (Band.Name == Name)
					{
						return (bOuter ? Band.OuterRadiusM : Band.InnerRadiusM) / Rings.OuterRadiusM;
					}
				}
				return Fallback;
			};
			Visual.RingMaterial->SetScalarParameterValue(TEXT("InnerFraction"), static_cast<float>(Rings.InnerRadiusM / Rings.OuterRadiusM));
			Visual.RingMaterial->SetVectorParameterValue(TEXT("RingEdges"), FLinearColor(
				static_cast<float>(BandEdge(TEXT("C"), true, 0.672)), static_cast<float>(BandEdge(TEXT("B"), true, 0.859)),
				static_cast<float>(BandEdge(TEXT("A"), false, 0.894)), 1.0f));
			Visual.RingMaterial->SetVectorParameterValue(TEXT("RingColor"), Linear(Presentation.Color));
			Visual.Ring = MakeMeshComponent(RingMesh, Visual.RingMaterial, TEXT("Rings"));
				Visual.Ring->SetTranslucentSortPriority(3);
		}
	}
	BuiltCatalogRevision = Revision;
	UE_LOG(LogRue, Log, TEXT("System view built: %d bodies"), Visuals.Num());
}

void ARueSystemView::BuildStarfield()
{
	UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, StarfieldMaterialPath);
	FRandomStream Random(BackgroundStarSeed);

	// Concentrate procedural stars towards the real galactic plane (north galactic pole: RA 192.85948, Dec 27.12825, ICRF).
	const double PoleRa = FMath::DegreesToRadians(192.85948), PoleDec = FMath::DegreesToRadians(27.12825);
	const FVector3d GalacticNorth = Rue::Rotation::IcrfToEclipticJ2000().RotateVector(
		FVector3d(FMath::Cos(PoleDec) * FMath::Cos(PoleRa), FMath::Cos(PoleDec) * FMath::Sin(PoleRa), FMath::Sin(PoleDec)));
	const FVector3d AxisX = GalacticNorth.Cross(FVector3d(0.0, 0.0, 1.0)).GetSafeNormal();
	const FVector3d AxisY = GalacticNorth.Cross(AxisX);

	TArray<FVector> Vertices;
	TArray<int32> Triangles;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	TArray<FLinearColor> Colors;
	TArray<FProcMeshTangent> Tangents;
	for (int32 Star = 0; Star < BackgroundStarCount; ++Star)
	{
		FVector3d Direction;
		if (Random.FRand() < 0.65f)
		{
			const double Longitude = Random.FRandRange(0.0f, 2.0f * PI);
			const double Latitude = (Random.FRand() < 0.5f ? -1.0 : 1.0) * -0.18 * FMath::Loge(FMath::Max(1.0e-6, static_cast<double>(Random.FRand())));
			const double ClampedLat = FMath::Clamp(Latitude, -UE_DOUBLE_HALF_PI, UE_DOUBLE_HALF_PI);
			Direction = (AxisX * FMath::Cos(Longitude) + AxisY * FMath::Sin(Longitude)) * FMath::Cos(ClampedLat) + GalacticNorth * FMath::Sin(ClampedLat);
		}
		else
		{
			Direction = FVector3d(Random.GetUnitVector());
		}
		const FVector3d Center = Rue::ScaledSpace::DomainDirectionToUnreal(Direction.GetSafeNormal()) * SkyRadiusUU;
		const double Brightness = FMath::Pow(static_cast<double>(Random.FRand()), 3.0);
		const double SizeRad = 0.0008 * (0.6 + 1.4 * Brightness);
		const FVector3d Up = FMath::Abs(Center.GetSafeNormal().Z) < 0.9 ? FVector3d(0, 0, 1) : FVector3d(1, 0, 0);
		const FVector3d U = Center.GetSafeNormal().Cross(Up).GetSafeNormal();
		const FVector3d V = Center.GetSafeNormal().Cross(U);
		const float Pick = Random.FRand();
		const FLinearColor Tint = Pick < 0.3f ? FLinearColor(0.72f, 0.82f, 1.0f) : (Pick < 0.7f ? FLinearColor(1.0f, 1.0f, 1.0f) : FLinearColor(1.0f, 0.84f, 0.62f));
		const FLinearColor Color = Tint * static_cast<float>(0.12 + 1.6 * Brightness);
		const int32 Base = Vertices.Num();
		for (int32 Corner = 0; Corner < 3; ++Corner)
		{
			const double Angle = Corner * UE_DOUBLE_TWO_PI / 3.0;
			Vertices.Add(ToVector(Center + (U * FMath::Cos(Angle) + V * FMath::Sin(Angle)) * (SkyRadiusUU * SizeRad)));
			Normals.Add(ToVector(-Center.GetSafeNormal()));
			UVs.Add(FVector2D(0.5, 0.5));
			Colors.Add(Color);
		}
		Triangles.Append({ Base, Base + 1, Base + 2 });
	}
	Starfield->CreateMeshSection_LinearColor(0, Vertices, Triangles, Normals, UVs, Colors, Tangents, false);
	if (Material)
	{
		Starfield->SetMaterial(0, Material);
	}
}

void ARueSystemView::SetBackgroundStarsVisible(bool bVisible)
{
	if (Starfield)
	{
		Starfield->SetVisibility(bVisible);
	}
}

double ARueSystemView::PixelsPerRadian() const
{
	double ViewportWidth = 1280.0;
	if (GEngine && GEngine->GameViewport)
	{
		FVector2D Size;
		GEngine->GameViewport->GetViewportSize(Size);
		ViewportWidth = Size.X > 1.0 ? Size.X : ViewportWidth;
	}
	double FovDeg = 60.0;
	if (const APlayerController* Controller = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr)
	{
		if (Controller->PlayerCameraManager)
		{
			FovDeg = Controller->PlayerCameraManager->GetFOVAngle();
		}
	}
	return (ViewportWidth * 0.5) / FMath::Tan(FMath::DegreesToRadians(FovDeg * 0.5));
}

void ARueSystemView::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	SetActorLocation(FVector::ZeroVector);
	RebuildIfNeeded();

	URueSimulationSubsystem* Simulation = GetWorld()->GetSubsystem<URueSimulationSubsystem>();
	if (!Simulation)
	{
		return;
	}
	const FRueEphemeris& Ephemeris = Simulation->GetEphemeris();
	const TArray<FRueBodyState>& States = Simulation->GetStates();
	if (States.Num() != Visuals.Num())
	{
		return;
	}

	const APlayerController* Controller = GetWorld()->GetFirstPlayerController();
	const ARueExplorerPawn* Pawn = Controller ? Cast<ARueExplorerPawn>(Controller->GetPawn()) : nullptr;
	const FVector3d CameraM = Pawn ? Pawn->GetCameraPositionM() : FVector3d(0.0, -2.0e11, 5.0e10);
	const int32 StarIndex = Ephemeris.GetPrimaryStarIndex();
	const FVector3d StarPositionM = States.IsValidIndex(StarIndex) ? States[StarIndex].PositionM : FVector3d::ZeroVector;
	const double PixelsPerRad = PixelsPerRadian();

	int32 SelectedIndex = INDEX_NONE;
	if (const URueSelectionSubsystem* Selection = GetWorld()->GetSubsystem<URueSelectionSubsystem>())
	{
		SelectedIndex = Selection->HasSelection() ? Ephemeris.FindIndex(Selection->GetSelected()) : INDEX_NONE;
	}

	// F32: this frame's near-surface patch is decided before the bodies are placed, so a globe sinks below the patch in
	// the very frame the patch appears, and is back to size in the frame it goes.
	UpdateSurfacePatch(CameraM);

	Placements.SetNum(Visuals.Num());
	bool bSpacecraftLit = false;
	bool bSpacecraftShadowed = false;
	FVector SpacecraftLightDirection = FVector::ForwardVector;
	for (int32 VisualIndex = 0; VisualIndex < Visuals.Num(); ++VisualIndex)
	{
		FBodyVisual& Visual = Visuals[VisualIndex];
		const FRueBodyState& State = States[Visual.EphemerisIndex];
		const FRueCelestialBodyRecord& Record = Ephemeris.GetRecord(Visual.EphemerisIndex);
		const Rue::ScaledSpace::FPlacement Placement = Rue::ScaledSpace::Place(State.PositionM - CameraM);
		const double MeanRadius = MeanRadiusM(Record);
		const double AngularRadius = Placement.DistanceM > MeanRadius ? FMath::Asin(MeanRadius / Placement.DistanceM) : UE_DOUBLE_HALF_PI;
		const double PixelRadius = AngularRadius * PixelsPerRad;

		const FQuat Rotation = FQuat(Rue::ScaledSpace::DomainRotationToUnreal(State.BodyToEcliptic));
		const FVector Location = ToVector(Placement.PositionUU);
		if (Visual.bIsSpacecraft)
		{
			// F31: an open structure (hub, ring, spokes, arrays). Its mean radius is half its largest extent (picking,
			// markers), not a solid surface: a camera within it can be beside or between its parts. So the mesh is drawn by
			// its pixel size alone, and within that radius the placement has no occluding disc (a 90 deg disc would hide
			// every marker in the station's half of the sky).
			const bool bInsideBound = !(Placement.DistanceM > MeanRadius);
			const bool bCraftVisible = PixelRadius >= MinMeshPixelRadius;
			// Solar arrays (+Z of the mesh) face the star; true size (the mesh is authored in metres -> cm).
			const FVector3d ToStarDomain = (StarPositionM - State.PositionM).GetSafeNormal();
			const FVector ToStar = ToVector(Rue::ScaledSpace::DomainDirectionToUnreal(ToStarDomain));
			Visual.Mesh->SetVisibility(bCraftVisible);
			if (bCraftVisible)
			{
				Visual.Mesh->SetWorldTransform(FTransform(FRotationMatrix::MakeFromZ(ToStar).ToQuat(), Location, FVector(Placement.SizeScale)));
				bSpacecraftLit = true;
				bool bShadowed = false;
				for (int32 Other = 0; Other < States.Num() && !bShadowed; ++Other)
				{
					bShadowed = Other != StarIndex && Other != Visual.EphemerisIndex
						&& Rue::Flight::IsInShadow(State.PositionM, States[Other].PositionM, MeanRadiusM(Ephemeris.GetRecord(Other)), ToStarDomain);
				}
				SpacecraftLightDirection = FVector(Rue::ScaledSpace::DomainDirectionToUnreal(-ToStarDomain));
				bSpacecraftShadowed |= bShadowed;
			}
			FRueBodyPlacement& Out = Placements[VisualIndex];
			Out.Id = Record.Id;
			Out.Name = Record.Name;
			Out.EphemerisIndex = Visual.EphemerisIndex;
			Out.PositionUU = Location;
			Out.DistanceM = Placement.DistanceM;
			Out.AngularRadiusRad = bInsideBound ? 0.0 : AngularRadius;
			Out.bMeshVisible = bCraftVisible;
			Out.bIsStar = false;
			Out.Depth = Ephemeris.GetDepth(Visual.EphemerisIndex);
			continue;
		}
		// F30: the camera is inside a solid body only below its lowest drawn ground (the deepest terrain of a body with an
		// elevation grid): standing in a basin it is drawn, and its disc keeps hiding the markers below the horizon.
		const double LowestTerrainHeightM = Visual.Relief ? static_cast<double>(Visual.Relief->MinHeightM) : 0.0;
		const bool bMeshVisible = PixelRadius >= MinMeshPixelRadius && Placement.DistanceM > Rue::SystemView::InsideBodyRadiusM(MeanRadius, LowestTerrainHeightM);
		// The shells and rings follow the true radii. M13/F28: while the near-surface patch is shown (it covers the whole
		// visible surface), the globe of that body sinks below it, along its largest semi-axis, so that it cannot hide
		// basin floors or the ground of an oblate body; F97: only the solid globe sinks, not the shells above the horizon.
		const FVector3d BodyScaleUU = Visual.RadiiM * (Placement.SizeScale * 100.0 / BasicShapeHalfSizeUU);
		const FVector3d GlobeScaleUU = Visual.EphemerisIndex == PatchEphemerisIndex
			? BodyScaleUU * Rue::SystemView::GlobeScaleUnderPatch(MeanRadius, Visual.RadiiM.GetMax(), LowestTerrainHeightM) : BodyScaleUU;
		UStaticMesh* const SphereForSize = PixelRadius > SphereLod0MinPixelRadius ? SphereLod0 : SphereLod1;
		Visual.Mesh->SetVisibility(bMeshVisible);
		if (bMeshVisible)
		{
			Visual.Mesh->SetStaticMesh(SphereForSize); // no-op when unchanged
			Visual.Mesh->SetWorldTransform(FTransform(Rotation, Location, ToVector(GlobeScaleUU)));
		}

		// Lighting comes from the true direction of the star, independent of the compressed placement.
		const FVector3d ToStarDomain = (StarPositionM - State.PositionM).GetSafeNormal();
		const FVector ToStar = ToVector(Rue::ScaledSpace::DomainDirectionToUnreal(ToStarDomain));
		const FLinearColor SunParam(ToStar.X, ToStar.Y, ToStar.Z, 0.0f);
		if (!Visual.bIsStar)
		{
			Visual.Material->SetVectorParameterValue(TEXT("SunDirection"), SunParam);
		}

		// M8 eclipse shadow: the body closest to this one's Sun line, in front of it, within reach of the
		// penumbra (true geometry; the material gets it in receiver radii). Distance 0 disables it.
		FLinearColor OccluderDirection(1.0f, 0.0f, 0.0f, 0.0f), OccluderParams(0.0f, 0.0f, 0.0f, 0.0f), ShadowTint(0.0f, 0.0f, 0.0f, 0.0f);
		FRueObjectId ShadowOccluderId;
		if (!Visual.bIsStar && States.IsValidIndex(StarIndex) && MeanRadius > 0.0)
		{
			const double StarDistance = FVector3d::Distance(StarPositionM, State.PositionM);
			const double SunAngularRadius = FMath::Asin(FMath::Min(1.0, MeanRadiusM(Ephemeris.GetRecord(StarIndex)) / FMath::Max(StarDistance, 1.0)));
			const double TanSun = FMath::Tan(SunAngularRadius);
			double BestScore = 1.0;
			const FBodyVisual* Best = nullptr;
			FVector3d BestOffset = FVector3d::ZeroVector;
			for (const FBodyVisual& Other : Visuals)
			{
				if (&Other == &Visual || Other.bIsStar || Other.bIsSpacecraft)
				{
					continue;
				}
				const FVector3d Offset = States[Other.EphemerisIndex].PositionM - State.PositionM;
				const double Along = FVector3d::DotProduct(Offset, ToStarDomain);
				if (Along <= 0.0)
				{
					continue;
				}
				const double Perpendicular = (Offset - ToStarDomain * Along).Size();
				const double Reach = MeanRadius + MeanRadiusM(Ephemeris.GetRecord(Other.EphemerisIndex)) + Along * TanSun;
				if (Perpendicular / Reach < BestScore)
				{
					BestScore = Perpendicular / Reach;
					Best = &Other;
					BestOffset = Offset;
				}
			}
			if (Best)
			{
				const FRueCelestialBodyRecord& Occluder = Ephemeris.GetRecord(Best->EphemerisIndex);
				ShadowOccluderId = Occluder.Id;
				const FVector Direction = ToVector(Rue::ScaledSpace::DomainDirectionToUnreal(BestOffset.GetSafeNormal()));
				OccluderDirection = FLinearColor(Direction.X, Direction.Y, Direction.Z, 0.0f);
				OccluderParams = FLinearColor(static_cast<float>(BestOffset.Size() / MeanRadius), static_cast<float>(MeanRadiusM(Occluder) / MeanRadius),
					static_cast<float>(SunAngularRadius), 0.0f);
				// Illustrative: an occluder with an atmosphere refracts reddened light into its umbra.
				if (Occluder.Presentation.IsSet() && Occluder.Presentation->AtmosphereStrength > 0.0)
				{
					ShadowTint = FLinearColor(0.10f, 0.025f, 0.008f, 0.0f);
				}
			}
			for (UMaterialInstanceDynamic* Target : { Visual.Material.Get(), Visual.AtmosphereMaterial.Get(), Visual.CloudMaterial.Get() })
			{
				if (Target)
				{
					Target->SetVectorParameterValue(TEXT("OccluderDirection"), OccluderDirection);
					Target->SetVectorParameterValue(TEXT("OccluderParams"), OccluderParams);
				}
			}
			Visual.Material->SetVectorParameterValue(TEXT("ShadowTint"), ShadowTint);
		}

		// M4 shells: same transform and LOD as the body, slightly larger than its true radii (F97: not sunk with the globe).
		auto UpdateShell = [&](UStaticMeshComponent* Shell, UMaterialInstanceDynamic* ShellMaterial, double Factor)
		{
			if (!Shell)
			{
				return;
			}
			Shell->SetVisibility(bMeshVisible);
			if (bMeshVisible)
			{
				Shell->SetStaticMesh(SphereForSize);
				Shell->SetWorldTransform(FTransform(Rotation, Location, ToVector(BodyScaleUU * Factor)));
				ShellMaterial->SetVectorParameterValue(TEXT("SunDirection"), SunParam);
			}
		};
		UpdateShell(Visual.Atmosphere, Visual.AtmosphereMaterial, AtmosphereShellScale);
		UpdateShell(Visual.Clouds, Visual.CloudMaterial, CloudShellScale);

		if (Visual.Ring)
		{
			const double RingPixels = PixelRadius * Visual.RingOuterRadiusM / MeanRadius;
			const bool bRingVisible = RingPixels >= 1.0;
			Visual.Ring->SetVisibility(bRingVisible);
			if (bRingVisible)
			{
				const double RingScale = Visual.RingOuterRadiusM * Placement.SizeScale * 100.0 / BasicShapeHalfSizeUU;
				Visual.Ring->SetWorldTransform(FTransform(Rotation, Location, FVector(RingScale)));
				const double Elevation = FMath::Abs(FVector(Rotation.GetUpVector()).Dot(ToStar));
				Visual.RingMaterial->SetScalarParameterValue(TEXT("RingLight"), static_cast<float>(0.25 + 0.75 * Elevation));
				// Analytic planet shadow (M4): camera-relative world position == render position (camera at origin).
				Visual.RingMaterial->SetVectorParameterValue(TEXT("PlanetCenter"), FLinearColor(Location.X, Location.Y, Location.Z, 0.0f));
				Visual.RingMaterial->SetScalarParameterValue(TEXT("PlanetRadius"), static_cast<float>(Visual.RadiiM.X * Placement.SizeScale * 100.0));
				Visual.RingMaterial->SetVectorParameterValue(TEXT("SunDirection"), SunParam);
			}
		}

		if (Visual.Glow)
		{
			// Keep a minimum apparent size so the star stays visible from the outer system.
			const double DistanceUU = Placement.PositionUU.Size();
			const double GlowRadiusUU = FMath::Max(MeanRadius * Placement.SizeScale * 100.0 * 2.6, DistanceUU * 0.02);
			const FRotator Facing = FRotationMatrix::MakeFromZ(-Location).Rotator();
			Visual.Glow->SetWorldTransform(FTransform(Facing, Location, FVector(GlowRadiusUU / BasicShapeHalfSizeUU)));
		}

		FRueBodyPlacement& Out = Placements[VisualIndex];
		Out.Id = Record.Id;
		Out.Name = Record.Name;
		Out.EphemerisIndex = Visual.EphemerisIndex;
		Out.PositionUU = Location;
		Out.DistanceM = Placement.DistanceM;
		Out.AngularRadiusRad = AngularRadius;
		Out.bMeshVisible = bMeshVisible;
		Out.bIsStar = Visual.bIsStar;
		Out.Depth = Ephemeris.GetDepth(Visual.EphemerisIndex);
		Out.ShadowOccluderId = ShadowOccluderId;
	}

	// M8: one key light for catalog spacecraft. F29: off while the player's ship lights the scene (flown, or parked near
	// the camera; the same rule switches the ship's own lights), so a station is lit once, and a ship parked far away
	// (on the Moon) no longer lights it inside Earth's umbra.
	if (!SpacecraftLight)
	{
		SpacecraftLight = NewObject<UDirectionalLightComponent>(this, TEXT("SpacecraftLight"));
		SpacecraftLight->SetMobility(EComponentMobility::Movable);
		SpacecraftLight->SetCastShadows(true);
		SpacecraftLight->SetAtmosphereSunLight(false);
		SpacecraftLight->ForwardShadingPriority = 0;
		SpacecraftLight->SetupAttachment(RootComponent);
		SpacecraftLight->RegisterComponent();
	}
	const bool bShipLights = bSpacecraftLit && ARueSpacecraftView::IsShipLightingScene(Pawn); // asked only while a craft is drawn
	SpacecraftLight->SetWorldRotation(SpacecraftLightDirection.Rotation());
	SpacecraftLight->SetIntensity(bSpacecraftLit && !bSpacecraftShadowed && !bShipLights ? SpacecraftLightLux : 0.0f);

	UpdateOrbitLines(CameraM, SelectedIndex);
	UpdateEclipsePath(CameraM);
}

void ARueSystemView::UpdateEclipsePath(const FVector3d& CameraPositionM)
{
	EclipsePathLines->Flush();
	EclipsePathSegments = 0;
	URueSimulationSubsystem* Simulation = GetWorld()->GetSubsystem<URueSimulationSubsystem>();
	const double Time = Simulation->GetStatesTime();
	const FRueSolarEclipseGround* Path = Simulation->FindActiveEclipsePath(Time);
	const FRueEphemeris& Ephemeris = Simulation->GetEphemeris();
	const int32 EarthIndex = Path ? Ephemeris.FindIndex(Simulation->GetEclipseSource().GetPlanetId()) : INDEX_NONE;
	if (!Path || EarthIndex == INDEX_NONE || !Ephemeris.GetRecord(EarthIndex).Rotation.IsSet())
	{
		return;
	}
	const FRueBodyState& Earth = Simulation->GetStates()[EarthIndex];
	const FRueRotationElements& Rotation = Ephemeris.GetRecord(EarthIndex).Rotation->Value;
	// Drawn like the globe itself: placed at the planet's scaled-space position, offsets scaled with it,
	// so the line stays on the rendered surface at any distance. Each point is fixed on the ground: its
	// body-fixed position at its own instant, shown with Earth's current orientation, 0.2% above the surface.
	const Rue::ScaledSpace::FPlacement Centre = Rue::ScaledSpace::Place(Earth.PositionM - CameraPositionM);
	const double UnitsPerMetre = Centre.SizeScale * 100.0;
	TArray<FBatchedLine> Lines;
	FVector Previous = FVector::ZeroVector;
	for (int32 Point = 0; Point < Path->CentralLineTimes.Num(); ++Point)
	{
		const FVector3d BodyFixed = Rue::Rotation::BodyFixedToEclipticJ2000(Rotation, Path->CentralLineTimes[Point]).Inverse().RotateVector(Path->CentralLineEclipticM[Point]);
		const FVector3d Offset = Earth.BodyToEcliptic.RotateVector(BodyFixed * 1.002);
		const FVector Current = ToVector(Centre.PositionUU + Rue::ScaledSpace::DomainDirectionToUnreal(Offset) * UnitsPerMetre);
		if (Point > 0)
		{
			// The part of the track the shadow has already crossed is drawn brighter.
			const bool bCrossed = Path->CentralLineTimes[Point] <= Time;
			Lines.Emplace(Previous, Current, bCrossed ? FLinearColor(1.0f, 0.55f, 0.15f, 1.0f) : FLinearColor(0.95f, 0.72f, 0.29f, 0.55f), 0.0f, 0.0f, SDPG_World);
		}
		Previous = Current;
	}
	EclipsePathSegments = Lines.Num();
	EclipsePathLines->DrawLines(Lines);
}

void ARueSystemView::UpdateSurfacePatch(const FVector3d& CameraPositionM)
{
	URueSimulationSubsystem* Simulation = GetWorld()->GetSubsystem<URueSimulationSubsystem>();
	const FRueEphemeris& Ephemeris = Simulation->GetEphemeris();
	const TArray<FRueBodyState>& States = Simulation->GetStates();
	if (PatchCatalogRevision != BuiltCatalogRevision)
	{
		PatchCatalogRevision = BuiltCatalogRevision;
		PatchEphemerisIndex = INDEX_NONE;
	}

	// Nearest solid body (stars are skipped) by altitude above its mean surface.
	int32 BestVisual = INDEX_NONE;
	double BestAltitude = TNumericLimits<double>::Max();
	for (int32 VisualIndex = 0; VisualIndex < Visuals.Num(); ++VisualIndex)
	{
		const FBodyVisual& Visual = Visuals[VisualIndex];
		if (Visual.bIsStar || Visual.bIsSpacecraft || !States.IsValidIndex(Visual.EphemerisIndex))
		{
			continue;
		}
		const double Altitude = (CameraPositionM - States[Visual.EphemerisIndex].PositionM).Size() - MeanRadiusM(Ephemeris.GetRecord(Visual.EphemerisIndex));
		if (Altitude < BestAltitude)
		{
			BestAltitude = Altitude;
			BestVisual = VisualIndex;
		}
	}
	const int32 Body = BestVisual != INDEX_NONE ? Visuals[BestVisual].EphemerisIndex : INDEX_NONE;
	const double Radius = Body != INDEX_NONE ? MeanRadiusM(Ephemeris.GetRecord(Body)) : 0.0;
	// The camera's sub-point direction in the body's axes: the centre of the patch.
	const FVector3d CentreBodyFixed = Body != INDEX_NONE
		? States[Body].BodyToEcliptic.Inverse().RotateVector((CameraPositionM - States[Body].PositionM).GetSafeNormal()) : FVector3d::ZeroVector;
	// F28: the threshold includes how far the drawn (triaxial, single-sided) globe rises above the mean sphere towards the
	// camera, so a camera inside that globe sees the patch on the mean sphere, the surface the camera and the ship stop on;
	// over a flattened pole, below the mean sphere, it stays the M5 threshold.
	if (Body == INDEX_NONE || BestAltitude > Rue::SystemView::PatchAltitudeThresholdM(PatchMaxAltitudeM, Radius,
		Rue::SystemView::DrawnRadiusAlongM(Visuals[BestVisual].RadiiM, CentreBodyFixed)))
	{
		SurfacePatch->SetVisibility(false);
		PatchEphemerisIndex = INDEX_NONE;
		return;
	}

	const FRueBodyState& State = States[Body];
	// Size the cap from at least 500 m altitude so small height changes near the ground do not rebuild it.
	const double Altitude = FMath::Max(BestAltitude, 500.0);
	const double AngularRadius = Rue::SystemView::PatchCapRadiusRad(Radius, Altitude);
	const double MovedRad = FMath::Acos(FMath::Clamp(CentreBodyFixed.Dot(PatchCentreBodyFixed), -1.0, 1.0));
	if (Body != PatchEphemerisIndex || Rue::SystemView::NeedsPatchRebuild(PatchAngularRadiusRad, PatchBuiltAltitudeM, MovedRad, Radius, Altitude))
	{
		BuildSurfacePatch(Radius, CentreBodyFixed, AngularRadius, Visuals[BestVisual].Relief);
		SurfacePatch->SetMaterial(0, Visuals[BestVisual].Material);
		PatchEphemerisIndex = Body;
		PatchCentreBodyFixed = CentreBodyFixed;
		PatchAngularRadiusRad = AngularRadius;
		PatchBuiltAltitudeM = Altitude;
	}
	// Body-centred component: the body centre is within the true-scale range whenever the camera is this close.
	const Rue::ScaledSpace::FPlacement Placement = Rue::ScaledSpace::Place(State.PositionM - CameraPositionM);
	SurfacePatch->SetWorldTransform(FTransform(FQuat(Rue::ScaledSpace::DomainRotationToUnreal(State.BodyToEcliptic)),
		ToVector(Placement.PositionUU), FVector(Placement.SizeScale)));
	SurfacePatch->SetVisibility(true);
}

TArray<FRueObjectId> ARueSystemView::GetReliefBodyIds() const
{
	TArray<FRueObjectId> Ids;
	URueSimulationSubsystem* Simulation = GetWorld() ? GetWorld()->GetSubsystem<URueSimulationSubsystem>() : nullptr;
	for (const FBodyVisual& Visual : Visuals)
	{
		if (Visual.bReliefShaded && Simulation && Visual.EphemerisIndex >= 0 && Visual.EphemerisIndex < Simulation->GetEphemeris().Num())
		{
			Ids.Add(Simulation->GetEphemeris().GetRecord(Visual.EphemerisIndex).Id);
		}
	}
	return Ids;
}

TArray<FRueObjectId> ARueSystemView::GetMappedBodyIds() const
{
	TArray<FRueObjectId> Ids;
	URueSimulationSubsystem* Simulation = GetWorld() ? GetWorld()->GetSubsystem<URueSimulationSubsystem>() : nullptr;
	for (const FBodyVisual& Visual : Visuals)
	{
		if (Visual.bMapped && Simulation && Visual.EphemerisIndex >= 0 && Visual.EphemerisIndex < Simulation->GetEphemeris().Num())
		{
			Ids.Add(Simulation->GetEphemeris().GetRecord(Visual.EphemerisIndex).Id);
		}
	}
	return Ids;
}

void ARueSystemView::GetBodyDrawScales(int32 EphemerisIndex, FVector& OutGlobeScale, FVector& OutAtmosphereScale) const
{
	OutGlobeScale = FVector::ZeroVector;
	OutAtmosphereScale = FVector::ZeroVector;
	for (const FBodyVisual& Visual : Visuals)
	{
		if (Visual.EphemerisIndex != EphemerisIndex)
		{
			continue;
		}
		if (Visual.Mesh && Visual.Mesh->IsVisible())
		{
			OutGlobeScale = Visual.Mesh->GetComponentScale();
		}
		if (Visual.Atmosphere && Visual.Atmosphere->IsVisible())
		{
			OutAtmosphereScale = Visual.Atmosphere->GetComponentScale();
		}
		return;
	}
}

void ARueSystemView::BuildSurfacePatch(double RadiusM, const FVector3d& CentreDirectionBodyFixed, double AngularRadiusRad, const FRueReliefMap* Relief)
{
	// Rings spaced quadratically: about 1/2300 of the cap radius at the centre, coarser towards the horizon.
	constexpr int32 Rings = 48;
	constexpr int32 Segments = 96;
	const FVector3d Centre = CentreDirectionBodyFixed.GetSafeNormal();
	const FVector3d E1 = (FMath::Abs(Centre.Z) < 0.9 ? Centre.Cross(FVector3d(0.0, 0.0, 1.0)) : Centre.Cross(FVector3d(1.0, 0.0, 0.0))).GetSafeNormal();
	const FVector3d E2 = Centre.Cross(E1);

	TArray<FVector> Vertices;
	TArray<FVector> Normals;
	TArray<int32> Triangles;
	Vertices.Reserve(1 + Rings * Segments);
	Normals.Reserve(1 + Rings * Segments);
	Triangles.Reserve(3 * Segments * (2 * Rings - 1));
	// Vertices lie on the sphere (or, with relief, at the mean radius plus the elevation grid's height: the same
	// surface the flight model lands on), in the body's (Unreal-axis) local frame, in cm. The body material
	// derives its pattern and relief shading from the normalised local position, so the patch matches the globe;
	// the normals stay radial because the slope map shades the terrain.
	const bool bRelief = Relief && Relief->HasHeights();
	auto AddVertex = [&](const FVector3d& Direction)
	{
		const FVector3d Unit = Direction.GetSafeNormal();
		const double Radius = bRelief ? RadiusM + Rue::Relief::SampleHeightM(*Relief, Unit) : RadiusM;
		const FVector3d Local = Rue::ScaledSpace::DomainDirectionToUnreal(Unit);
		Vertices.Add(ToVector(Local * (Radius * 100.0)));
		Normals.Add(ToVector(Local));
	};
	AddVertex(Centre);
	PatchCentreRadiusM = bRelief ? RadiusM + Rue::Relief::SampleHeightM(*Relief, Centre) : RadiusM;
	for (int32 Ring = 1; Ring <= Rings; ++Ring)
	{
		const double Theta = AngularRadiusRad * FMath::Square(static_cast<double>(Ring) / Rings);
		for (int32 Segment = 0; Segment < Segments; ++Segment)
		{
			const double Phi = UE_DOUBLE_TWO_PI * Segment / Segments;
			AddVertex(Centre * FMath::Cos(Theta) + (E1 * FMath::Cos(Phi) + E2 * FMath::Sin(Phi)) * FMath::Sin(Theta));
		}
	}
	auto VertexIndex = [](int32 Ring, int32 Segment) { return 1 + (Ring - 1) * Segments + Segment % Segments; };
	auto AddTriangle = [&](int32 A, int32 B, int32 C)
	{
		// Unreal front faces appear clockwise to the viewer, i.e. (B - A) x (C - A) points away from an outside viewer.
		const FVector3d Normal = FVector3d(Vertices[B] - Vertices[A]).Cross(FVector3d(Vertices[C] - Vertices[A]));
		if (Normal.Dot(FVector3d(Normals[A])) < 0.0)
		{
			Triangles.Append({ A, B, C });
		}
		else
		{
			Triangles.Append({ A, C, B });
		}
	};
	for (int32 Segment = 0; Segment < Segments; ++Segment)
	{
		AddTriangle(0, VertexIndex(1, Segment), VertexIndex(1, Segment + 1));
	}
	for (int32 Ring = 1; Ring < Rings; ++Ring)
	{
		for (int32 Segment = 0; Segment < Segments; ++Segment)
		{
			const int32 A = VertexIndex(Ring, Segment), B = VertexIndex(Ring, Segment + 1);
			const int32 C = VertexIndex(Ring + 1, Segment), D = VertexIndex(Ring + 1, Segment + 1);
			AddTriangle(A, C, B);
			AddTriangle(B, C, D);
		}
	}
	SurfacePatch->CreateMeshSection_LinearColor(0, Vertices, Triangles, Normals, TArray<FVector2D>(), TArray<FLinearColor>(), TArray<FProcMeshTangent>(), false);
}

void ARueSystemView::UpdateOrbitLines(const FVector3d& CameraPositionM, int32 SelectedIndex)
{
	OrbitLines->Flush();
	OrbitLinesDrawn.Reset();
	// Near a surface (patch active) heliocentric orbit overlays only clutter the horizon view.
	if (PatchEphemerisIndex != INDEX_NONE)
	{
		return;
	}
	// F120: every line while orbit lines are on (O), else none, except the lines the inspector showed or hid on their own
	// (ARuePlayerController::IsOrbitShown).
	const ARuePlayerController* RueController = Cast<ARuePlayerController>(GetWorld()->GetFirstPlayerController());
	URueSimulationSubsystem* Simulation = GetWorld()->GetSubsystem<URueSimulationSubsystem>();
	const FRueEphemeris& Ephemeris = Simulation->GetEphemeris();
	const TArray<FRueBodyState>& States = Simulation->GetStates();
	const double Time = Simulation->GetStatesTime();

	TArray<FBatchedLine> Lines;
	TArray<FVector3d> Path;
	for (int32 Index = 0; Index < Ephemeris.Num(); ++Index)
	{
		const FRueCelestialBodyRecord& Record = Ephemeris.GetRecord(Index);
		if (!(RueController ? RueController->IsOrbitShown(Record.Id) : bOrbitsVisible))
		{
			continue;
		}
		const int32 Parent = Ephemeris.GetParentIndex(Index);
		// F1: through the drawn body whatever placed it (its catalog elements, the Moon table or the N-body model).
		if (!Record.Orbit.IsSet() || Parent == INDEX_NONE || !States.IsValidIndex(Index) || !States.IsValidIndex(Parent)
			|| !Rue::SystemView::SampleDrawnOrbitPath(Record.Orbit->Value, Ephemeris.GetParentGravitationalParameter(Index), GravitationalParameterOf(Record),
				States[Index], Time, OrbitSegments, Path))
		{
			continue;
		}
		const bool bSelected = Index == SelectedIndex;
		const float Alpha = bSelected ? 0.95f : (Ephemeris.GetDepth(Index) > 1 ? 0.18f : 0.32f);
		const FLinearColor Color = bSelected ? FLinearColor(0.30f, 0.79f, 0.94f, Alpha) : FLinearColor(0.43f, 0.66f, 1.0f, Alpha);
		const FVector3d ParentM = States[Parent].PositionM;
		FVector Previous = ToVector(Rue::ScaledSpace::Place(ParentM + Path[0] - CameraPositionM).PositionUU);
		for (int32 Point = 1; Point < Path.Num(); ++Point)
		{
			const FVector Current = ToVector(Rue::ScaledSpace::Place(ParentM + Path[Point] - CameraPositionM).PositionUU);
			Lines.Emplace(Previous, Current, Color, 0.0f, 0.0f, SDPG_World);
			Previous = Current;
		}
		OrbitLinesDrawn.Add(Record.Id);
	}
	OrbitLines->DrawLines(Lines);
}
