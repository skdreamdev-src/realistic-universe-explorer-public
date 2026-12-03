#include "Rendering/RueGalaxyView.h"

#include "Astronomy/RueUnits.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Core/RueSelectionSubsystem.h"
#include "Core/RueUniverseSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Exploration/RueExplorerPawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Procedural/RueDeepSkyModels.h"
#include "Rendering/RueScaledSpace.h"
#include "Rendering/RueSystemView.h"
#include "UniverseExplorer.h"

namespace
{
	const TCHAR* SpriteMeshPath = TEXT("/Game/Generated/Meshes/SM_RueSprite.SM_RueSprite");
	const TCHAR* PointMaterialPath = TEXT("/Game/Generated/Materials/M_RueGalaxyPoints.M_RueGalaxyPoints");
	constexpr int32 FloatsPerInstance = 8;
	constexpr int32 MaxConcurrentBuilds = 3;
	/** Galaxy-star markers appear only once the camera is this far from the active system's origin (m): about 1,000 au. */
	constexpr double StarMarkerMinDistanceFromSystemM = 1.5e14;
	/**
	 * Interstellar extinction for the Milky Way's integrated light seen from inside its disc: an e-folding
	 * length of 1.5 kpc (~0.7 mag/kpc in V, a typical mid-plane value). Approximate, display only.
	 */
	constexpr double DustLengthPc = 1500.0;

	TAutoConsoleVariable<int32> CVarGalaxyEnable(TEXT("rue.Galaxy.Enable"), 1,
		TEXT("Draw the galaxy-scale layers (1) or hide them (0); used to measure their frame cost."));

	void PackInstance(TArray<float>& Out, const FVector3d& OffsetUnrealPc, double LuminositySolar, double RadiusPc, const FLinearColor& Color)
	{
		Out.Add(static_cast<float>(OffsetUnrealPc.X));
		Out.Add(static_cast<float>(OffsetUnrealPc.Y));
		Out.Add(static_cast<float>(OffsetUnrealPc.Z));
		Out.Add(static_cast<float>(FMath::LogX(10.0, FMath::Max(LuminositySolar, 1.0e-30))));
		Out.Add(static_cast<float>(RadiusPc));
		Out.Add(Color.R);
		Out.Add(Color.G);
		Out.Add(Color.B);
	}

	/** Galactocentric vector (pc) -> the active system's ecliptic axes -> Unreal axes (Y mirrored). */
	FVector3d GalactocentricToUnreal(const Rue::Galactic::FRueRotation3& EclipticToGalactocentric, const FVector3d& Vector)
	{
		const FVector3d System = EclipticToGalactocentric.ApplyInverse(Vector);
		return FVector3d(System.X, -System.Y, System.Z);
	}

	bool IsGalaxyType(const FRueCelestialBodyRecord& Record)
	{
		return Record.ObjectType == ERueObjectType::Galaxy;
	}
}

bool Rue::GalaxyView::NeedsCatalogReanchor(const FVector3d& CameraPc, const FVector3d& AnchorPc, double NearestStarDistancePc)
{
	return FMath::IsFinite(NearestStarDistancePc) && (CameraPc - AnchorPc).Size() > CatalogAnchorReach * NearestStarDistancePc;
}

bool Rue::GalaxyView::ChooseCatalogAnchor(const FVector3d& CameraPc, const FVector3d& AnchorPc, const FVector3d& SunPc, double NearestStarDistancePc,
	FVector3d& OutAnchorPc)
{
	if (!NeedsCatalogReanchor(CameraPc, SunPc, NearestStarDistancePc))
	{
		OutAnchorPc = SunPc;
	}
	else
	{
		OutAnchorPc = NeedsCatalogReanchor(CameraPc, AnchorPc, NearestStarDistancePc) ? CameraPc : AnchorPc;
	}
	return OutAnchorPc != AnchorPc;
}

bool Rue::GalaxyView::NeedsCatalogRefresh(double NearestStarDriftPc, double NearestStarDistancePc)
{
	return NearestStarDriftPc > CatalogMaxRelativeDrift * NearestStarDistancePc;
}

ARueGalaxyView::ARueGalaxyView()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetActorEnableCollision(false);
}

URueUniverseSubsystem* ARueGalaxyView::GetUniverse() const
{
	const UGameInstance* GameInstance = GetWorld() ? GetWorld()->GetGameInstance() : nullptr;
	return GameInstance ? GameInstance->GetSubsystem<URueUniverseSubsystem>() : nullptr;
}

void ARueGalaxyView::BeginPlay()
{
	Super::BeginPlay();
	SetActorLocation(FVector::ZeroVector);
}

void ARueGalaxyView::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	for (UE::Tasks::TTask<TSharedPtr<FBandBuild>>& Task : PendingBuilds)
	{
		Task.Wait(); // the tasks read the universe subsystem's model
	}
	PendingBuilds.Reset();
	PendingBands.Reset();
	Super::EndPlay(EndPlayReason);
}

FVector3d ARueGalaxyView::ToUnrealPc(const FVector3d& GalactocentricVectorPc) const
{
	const URueUniverseSubsystem* Universe = GetUniverse();
	return Universe ? GalactocentricToUnreal(Universe->GetGalacticFrame().GetEclipticToGalactocentric(), GalactocentricVectorPc) : GalactocentricVectorPc;
}

double ARueGalaxyView::PixelsPerRadian() const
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

ARueGalaxyView::FLayer& ARueGalaxyView::AddLayer(ELayerKind Kind, const FString& Name, float Exposure, float MinPixels, float MaxPixels)
{
	UInstancedStaticMeshComponent* Component = NewObject<UInstancedStaticMeshComponent>(this, MakeUniqueObjectName(this, UInstancedStaticMeshComponent::StaticClass(), FName(*Name)));
	Component->SetStaticMesh(SpriteMesh);
	Component->SetMobility(EComponentMobility::Movable);
	Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Component->SetCastShadow(false);
	Component->bReceivesDecals = false;
	Component->SetCanEverAffectNavigation(false);
	Component->SetTranslucentSortPriority(-10); // behind every star-system shell
	Component->SetupAttachment(RootComponent);
	Component->RegisterComponent();
	Component->SetNumCustomDataFloats(FloatsPerInstance);
	UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(PointMaterial, this);
	Material->SetScalarParameterValue(TEXT("Exposure"), Exposure);
	Material->SetScalarParameterValue(TEXT("MinPixels"), MinPixels);
	Material->SetScalarParameterValue(TEXT("MaxPixels"), MaxPixels);
	Component->SetMaterial(0, Material);
	OwnedComponents.Add(Component);
	OwnedMaterials.Add(Material);

	FLayer& Layer = Layers.AddDefaulted_GetRef();
	Layer.Kind = Kind;
	Layer.Component = Component;
	Layer.Material = Material;
	Layer.BaseExposure = Exposure;
	return Layer;
}

void ARueGalaxyView::FillLayer(FLayer& Layer, const TArray<float>& CustomData)
{
	UInstancedStaticMeshComponent* Component = Layer.Component;
	const int32 Count = CustomData.Num() / FloatsPerInstance;
	Component->ClearInstances();
	Layer.Instances = Count;
	if (Count == 0)
	{
		Component->SetVisibility(false);
		return;
	}
	Component->PreAllocateInstancesMemory(Count);
	TArray<FTransform> Transforms;
	Transforms.Init(FTransform::Identity, Count);
	Component->AddInstances(Transforms, false, false, false);
	Component->SetCustomData(0, Count - 1, MakeArrayView(CustomData.GetData(), Count * FloatsPerInstance), true);
	Component->SetVisibility(true);
}

void ARueGalaxyView::PackCatalogStars(double SecondsSinceJ2000, const FVector3d& AnchorPc, TArray<float>& OutData, TArray<FVector3d>& OutPositionsPc) const
{
	const URueUniverseSubsystem* Universe = GetUniverse();
	const FRueStarCatalog& Catalog = Universe->GetStarCatalog();
	const FRueGalacticFrame& Frame = Universe->GetGalacticFrame();
	const Rue::Galactic::FRueRotation3& EclipticToGc = Frame.GetEclipticToGalactocentric();
	const Rue::Galactic::FRueRotation3& IcrsToGc = Frame.GetIcrsToGalactocentric();
	// F55: each offset from the anchor is formed in double and cast to float last; (Sun - anchor) + (star - Sun) keeps the
	// Sun-anchored offsets exactly as before.
	const FVector3d SunFromAnchorPc = Frame.GetSunPositionPc() - AnchorPc;
	OutData.Reset(Catalog.GetStars().Num() * FloatsPerInstance);
	OutPositionsPc.Reset(Catalog.GetStars().Num());
	for (const FRueCatalogStar& Star : Catalog.GetStars())
	{
		// The luminosity is fixed by the catalogue magnitude and distance; the distance changes (slightly) with the motion.
		const FVector3d FromSunPc = IcrsToGc.Apply(Catalog.IcrsPositionPcAt(Star, SecondsSinceJ2000));
		OutPositionsPc.Add(Frame.GetSunPositionPc() + FromSunPc);
		PackInstance(OutData, GalactocentricToUnreal(EclipticToGc, SunFromAnchorPc + FromSunPc), FRueStarCatalog::LuminositySolarV(Star.ApparentMagnitudeV, Star.DistancePc), 0.0,
			FRueStarCatalog::ColorFromBV(Star.ColorIndexBV));
	}
}

void ARueGalaxyView::UpdateCatalogStars(const FVector3d& CameraPc)
{
	const URueUniverseSubsystem* Universe = GetUniverse();
	if (CatalogLayer == INDEX_NONE || !Universe || CatalogStarsPc.IsEmpty() || CatalogStarsPc.Num() != Universe->GetStarCatalog().GetStars().Num())
	{
		return;
	}
	const FRueStarCatalog& Catalog = Universe->GetStarCatalog();
	const double TimeS = Universe->GetSimulationSecondsSinceJ2000();

	// F55: the catalogue star nearest the camera, every frame (a fly-to closes in on a star within a few frames).
	int32 Nearest = INDEX_NONE;
	double NearestSq = TNumericLimits<double>::Max();
	for (int32 Index = 0; Index < CatalogStarsPc.Num(); ++Index)
	{
		const double DistanceSq = (CatalogStarsPc[Index] - CameraPc).SizeSquared();
		if (DistanceSq < NearestSq)
		{
			NearestSq = DistanceSq;
			Nearest = Index;
		}
	}
	if (Nearest == INDEX_NONE)
	{
		return;
	}
	const FRueGalacticFrame& Frame = Universe->GetGalacticFrame();
	const FVector3d NearestNowPc = Frame.GetSunPositionPc() + Frame.GetIcrsToGalactocentric().Apply(Catalog.IcrsPositionPcAt(Catalog.GetStars()[Nearest], TimeS));
	const double NearestDistancePc = (NearestNowPc - CameraPc).Size();
	FLayer& Layer = Layers[CatalogLayer];
	// Close to a star the layer is packed around the camera (around the Sun again once back within its reach), and follows
	// that star's proper motion within about a pixel.
	FVector3d AnchorPc = Layer.AnchorPc;
	const bool bReanchor = Rue::GalaxyView::ChooseCatalogAnchor(CameraPc, Layer.AnchorPc, Frame.GetSunPositionPc(), NearestDistancePc, AnchorPc);
	bool bRepack = bReanchor || Rue::GalaxyView::NeedsCatalogRefresh((NearestNowPc - CatalogStarsPc[Nearest]).Size(), NearestDistancePc);
	const double NowRealS = FPlatformTime::Seconds();
	if (!bRepack && NowRealS >= NextCatalogCheckRealS)
	{
		// M10: every star follows the date in steps of at most CatalogRepackSeconds (checked four times a second).
		NextCatalogCheckRealS = NowRealS + 0.25;
		bRepack = FMath::Abs(TimeS - CatalogStarsTimeS) >= CatalogRepackSeconds;
	}
	if (!bRepack)
	{
		return;
	}
	TArray<float> Data;
	TArray<FVector3d> PositionsPc;
	PackCatalogStars(TimeS, AnchorPc, Data, PositionsPc);
	if (Layer.Component && Data.Num() == Layer.Instances * FloatsPerInstance && Layer.Instances > 0)
	{
		Layer.Component->SetCustomData(0, Layer.Instances - 1, MakeArrayView(Data.GetData(), Data.Num()), true);
		Layer.AnchorPc = AnchorPc; // Tick sends the anchor-to-camera vector after this
		CatalogStarsTimeS = TimeS;
		CatalogStarsPc = MoveTemp(PositionsPc);
	}
}

bool ARueGalaxyView::GetCatalogAnchorPc(FVector3d& OutAnchorPc) const
{
	if (!Layers.IsValidIndex(CatalogLayer))
	{
		return false;
	}
	OutAnchorPc = Layers[CatalogLayer].AnchorPc;
	return true;
}

bool ARueGalaxyView::GetCatalogStarSpriteVectorsPc(int32 StarIndex, const FVector3d& CameraPc, FVector3d& OutDrawnPc, FVector3d& OutTruePc) const
{
	if (!Layers.IsValidIndex(CatalogLayer) || !CatalogStarsPc.IsValidIndex(StarIndex))
	{
		return false;
	}
	const FLayer& Layer = Layers[CatalogLayer];
	const UInstancedStaticMeshComponent* Component = Layer.Component;
	const int32 First = StarIndex * FloatsPerInstance;
	if (!Component || Component->NumCustomDataFloats != FloatsPerInstance || !Component->PerInstanceSMCustomData.IsValidIndex(First + 2))
	{
		return false;
	}
	// What the GPU adds: the anchor-to-camera vector as Tick sends it (float) and the packed offset (float).
	const FVector3d AnchorFromCameraPc = ToUnrealPc(Layer.AnchorPc - CameraPc);
	const FVector3f DrawnPc = FVector3f(static_cast<float>(AnchorFromCameraPc.X), static_cast<float>(AnchorFromCameraPc.Y), static_cast<float>(AnchorFromCameraPc.Z))
		+ FVector3f(Component->PerInstanceSMCustomData[First], Component->PerInstanceSMCustomData[First + 1], Component->PerInstanceSMCustomData[First + 2]);
	OutDrawnPc = FVector3d(DrawnPc);
	OutTruePc = ToUnrealPc(CatalogStarsPc[StarIndex] - CameraPc);
	return true;
}

bool ARueGalaxyView::CreateLayers()
{
	URueUniverseSubsystem* Universe = GetUniverse();
	const FRueGalaxyModel* Model = Universe ? Universe->GetGalaxyModel() : nullptr;
	if (!Model || !Universe->GetGalacticFrame().IsValid())
	{
		UE_LOG(LogRue, Warning, TEXT("Galaxy view: no galaxy model (see the universe log); galaxy-scale rendering is off."));
		return false;
	}
	SpriteMesh = LoadObject<UStaticMesh>(nullptr, SpriteMeshPath);
	PointMaterial = LoadObject<UMaterialInterface>(nullptr, PointMaterialPath);
	if (!SpriteMesh || !PointMaterial)
	{
		UE_LOG(LogRue, Error, TEXT("Galaxy view: missing SM_RueSprite or M_RueGalaxyPoints (run Tools/Unreal/run_python.ps1 Tools/Unreal/create_materials.py)"));
		return false;
	}
	const double StartS = FPlatformTime::Seconds();
	const FRueGalacticFrame& Frame = Universe->GetGalacticFrame();
	const Rue::Galactic::FRueRotation3& EclipticToGc = Frame.GetEclipticToGalactocentric();
	TArray<FRueGalaxyParticle> Particles;
	TArray<float> Data;

	// 1) Integrated light of the Milky Way, anchored at the Galactic centre.
	Model->GenerateIntegratedLight(Particles);
	Data.Reset(Particles.Num() * FloatsPerInstance);
	for (const FRueGalaxyParticle& Particle : Particles)
	{
		PackInstance(Data, GalactocentricToUnreal(EclipticToGc, Particle.PositionPc), Particle.LuminositySolar, Particle.RadiusPc, Particle.Color);
	}
	FLayer& Light = AddLayer(ELayerKind::IntegratedLight, TEXT("MilkyWayLight"), GalaxyLightExposure, 1.3f, 1.3f);
	Light.Material->SetScalarParameterValue(TEXT("FadeNearPc"), MilkyWayFadeNearPc);
	FRueObjectId::TryParse(Rue::Galaxy::HomeGalaxyId, Light.ObjectId);
	FillLayer(Light, Data);
	Stats.ParticleInstances += Light.Instances;
	MilkyWayLayer = Layers.Num() - 1;
	MilkyWayData = Data;

	// 2) Real deep-sky objects: illustrative particles inside their sourced envelope, at their sourced position.
	for (const FRueCelestialBodyRecord* Record : Universe->GetGalaxyCatalog().GetAllObjects())
	{
		if (!Record->Astrometry.IsSet() || !Record->Morphology.IsSet() || Record->Id.ToString() == Rue::Galaxy::HomeGalaxyId)
		{
			continue;
		}
		const uint64 Seed = Rue::DeepSky::SeedFor(Record->Id, Model->GetProfile().Seed);
		Rue::DeepSky::GenerateParticles(*Record, Model->GetStarProfile(), Seed, Particles);
		const Rue::Galactic::FRueRotation3 Axes = Rue::DeepSky::ObjectAxesInIcrs(*Record, Seed);
		const Rue::Galactic::FRueRotation3& IcrsToGc = Frame.GetIcrsToGalactocentric();
		// Full layer, and a reduced layer (every 8th particle, 8x luminosity, larger) for small apparent sizes.
		constexpr int32 ReducedStride = 8;
		TArray<float> Reduced;
		Data.Reset(Particles.Num() * FloatsPerInstance);
		for (int32 Index = 0; Index < Particles.Num(); ++Index)
		{
			const FRueGalaxyParticle& Particle = Particles[Index];
			const FVector3d Offset = GalactocentricToUnreal(EclipticToGc, IcrsToGc.Apply(Axes.ApplyInverse(Particle.PositionPc)));
			PackInstance(Data, Offset, Particle.LuminositySolar, Particle.RadiusPc, Particle.Color);
			if (Index % ReducedStride == 0)
			{
				PackInstance(Reduced, Offset, Particle.LuminositySolar * ReducedStride, Particle.RadiusPc * 2.0, Particle.Color);
			}
		}
		const FRueAstrometry& Astrometry = Record->Astrometry->Value;
		const FVector3d AnchorPc = Frame.SkyToGalactocentricPc(Astrometry.RightAscensionRad, Astrometry.DeclinationRad, Astrometry.DistanceM / Rue::Units::MetersPerParsec);
		for (const bool bReduced : { false, true })
		{
			const float Exposure = IsGalaxyType(*Record) ? GalaxyLightExposure : (Record->ObjectType == ERueObjectType::Nebula ? NebulaExposure : StarExposure);
			FLayer& Layer = AddLayer(ELayerKind::DeepSky, (bReduced ? TEXT("DeepSkyLod1_") : TEXT("DeepSky_")) + Record->Id.ToString(),
				Exposure, 1.3f, IsGalaxyType(*Record) ? 1.3f : 4.0f);
			Layer.AnchorPc = AnchorPc;
			Layer.ObjectId = Record->Id;
			Layer.VisualRadiusPc = Record->Morphology->Value.VisualRadiusM / Rue::Units::MetersPerParsec;
			Layer.bReducedLod = bReduced;
			FillLayer(Layer, bReduced ? Reduced : Data);
			Stats.ParticleInstances += bReduced ? 0 : Layer.Instances;
		}
	}

	// 3) The real naked-eye sky (M8): Hipparcos stars brighter than V 6.5, anchored at the Sun. The
	//    luminosity reproduces the catalogue's V magnitude from the Sun; colour from B-V. M10: placed at
	//    the simulation date by their proper motions (UpdateCatalogStars follows the clock; F55: and
	//    moves the anchor to the camera when it comes close to one of them, back to the Sun after).
	if (Universe->GetStarCatalog().IsValid())
	{
		CatalogStarsTimeS = Universe->GetSimulationSecondsSinceJ2000();
		PackCatalogStars(CatalogStarsTimeS, Frame.GetSunPositionPc(), Data, CatalogStarsPc);
		FLayer& Catalog = AddLayer(ELayerKind::DeepSky, TEXT("CatalogStars"), StarExposure, 1.3f, StarMaxPixels);
		Catalog.Material->SetScalarParameterValue(TEXT("BoostSlope"), StarBoostSlope);
		Catalog.AnchorPc = Frame.GetSunPositionPc();
		Catalog.bCatalogStars = true;
		FillLayer(Catalog, Data);
		Stats.StarInstances += Catalog.Instances;
		CatalogLayer = Layers.Num() - 1;
	}

	// 4) The Sun as a galaxy point, shown while another star system is loaded.
	{
		Data.Reset();
		PackInstance(Data, FVector3d::ZeroVector, 1.0, 0.0, FLinearColor::FromSRGBColor(FColor(255, 242, 214)));
		FLayer& Sun = AddLayer(ELayerKind::DeepSky, TEXT("Sun"), StarExposure, 1.3f, StarMaxPixels);
		Sun.Material->SetScalarParameterValue(TEXT("BoostSlope"), StarBoostSlope);
		Sun.AnchorPc = Frame.GetSunPositionPc();
		Sun.ObjectId = Universe->GetHomeStarId();
		FillLayer(Sun, Data);
		SunLayer = Layers.Num() - 1;
	}

	// 5) One (initially empty) layer per luminosity band; filled by background builds around the camera.
	const int32 NumBands = Model->GetBands().Num();
	BandLayers.SetNum(NumBands);
	BuiltCameraCells.Init(FIntVector::ZeroValue, NumBands);
	BandBuilt.Init(false, NumBands);
	BandStars.SetNum(NumBands);
	for (int32 Band = 0; Band < NumBands; ++Band)
	{
		BandLayers[Band] = Layers.Num();
		FLayer& Layer = AddLayer(ELayerKind::StarBand, TEXT("StarBand_") + Model->BandKey(Band), StarExposure, 1.3f, StarMaxPixels);
		Layer.Material->SetScalarParameterValue(TEXT("BoostSlope"), StarBoostSlope);
		Layer.Band = Band;
	}

	ApplyQualityToLayers();
	ApplyExposures();

	// The 3D galaxy replaces the star-system view's fixed background sky.
	for (TActorIterator<ARueSystemView> It(GetWorld()); It; ++It)
	{
		It->SetBackgroundStarsVisible(false);
	}
	UE_LOG(LogRue, Log, TEXT("Galaxy view built: %d layers, %d particle instances in %.2f s"), Layers.Num(), Stats.ParticleInstances, FPlatformTime::Seconds() - StartS);
	return true;
}

void ARueGalaxyView::SetQualityLevel(ERueQualityLevel Level)
{
	if (Level == QualityLevel)
	{
		return;
	}
	QualityLevel = Level;
	if (bReady)
	{
		ApplyQualityToLayers();
	}
}

void ARueGalaxyView::SetEnhancedVisibility(bool bEnhanced)
{
	if (bEnhanced == bEnhancedVisibility)
	{
		return;
	}
	bEnhancedVisibility = bEnhanced;
	if (bReady)
	{
		ApplyExposures();
	}
}

void ARueGalaxyView::ApplyExposures()
{
	for (FLayer& Layer : Layers)
	{
		if (Layer.Material && Layer.BaseExposure > StarExposure)
		{
			Layer.Material->SetScalarParameterValue(TEXT("Exposure"), bEnhancedVisibility ? Layer.BaseExposure : StarExposure);
		}
	}
}

void ARueGalaxyView::ApplyQualityToLayers()
{
	ReducedBelowPixels = QualityLevel == ERueQualityLevel::Low ? 1.0e9 : (QualityLevel == ERueQualityLevel::Medium ? 48.0 : 24.0);
	if (Layers.IsValidIndex(MilkyWayLayer) && !MilkyWayData.IsEmpty())
	{
		const int32 Stride = QualityLevel == ERueQualityLevel::Low ? 2 : 1;
		TArray<float> Data;
		Data.Reserve(MilkyWayData.Num() / Stride);
		const int32 Count = MilkyWayData.Num() / FloatsPerInstance;
		const float LogStride = static_cast<float>(FMath::LogX(10.0, static_cast<double>(Stride)));
		for (int32 Index = 0; Index < Count; Index += Stride)
		{
			const float* Instance = &MilkyWayData[Index * FloatsPerInstance];
			for (int32 Float = 0; Float < FloatsPerInstance; ++Float)
			{
				Data.Add(Float == 3 ? Instance[Float] + LogStride : Instance[Float]); // [3] = log10 L: same total light
			}
		}
		FillLayer(Layers[MilkyWayLayer], Data);
	}
	// Band stars are filtered by radius when they are rebuilt (F65: builds in flight filtered with the old radius).
	for (bool& bBuilt : BandBuilt)
	{
		bBuilt = false;
	}
	++BandGeneration;
}

void ARueGalaxyView::UpdateBands(const FVector3d& CameraPc)
{
	URueUniverseSubsystem* Universe = GetUniverse();
	const FRueGalaxyModel* Model = Universe ? Universe->GetGalaxyModel() : nullptr;
	if (!Model)
	{
		return;
	}
	// Apply finished builds.
	for (int32 Index = PendingBuilds.Num() - 1; Index >= 0; --Index)
	{
		if (PendingBuilds[Index].IsCompleted())
		{
			const TSharedPtr<FBandBuild> Build = PendingBuilds[Index].GetResult();
			if (Build.IsValid())
			{
				ApplyBandBuild(*Build);
			}
			PendingBuilds.RemoveAtSwap(Index);
			PendingBands.RemoveAtSwap(Index);
		}
	}
	// A newly visited galaxy star must disappear from its band (the star-system view draws it). F65: builds still in
	// flight filtered with the previous star; the new generation makes them land as not built, so they are launched again.
	const FString ActiveStar = Universe->GetActiveGalaxyStar().IsSet() ? Universe->GetActiveGalaxyStar()->Id.ToString() : FString();
	if (ActiveStar != BuiltForActiveStar)
	{
		BuiltForActiveStar = ActiveStar;
		for (bool& bBuilt : BandBuilt)
		{
			bBuilt = false;
		}
		++BandGeneration;
	}
	const TOptional<FRueGalaxyStar> Excluded = Universe->GetActiveGalaxyStar();
	const Rue::Galactic::FRueRotation3 EclipticToGc = Universe->GetGalacticFrame().GetEclipticToGalactocentric();
	const uint32 BuildGeneration = BandGeneration;
	for (int32 Band = 0; Band < Model->GetBands().Num() && PendingBuilds.Num() < MaxConcurrentBuilds; ++Band)
	{
		const double Edge = Model->GetBands()[Band].CellEdgePc;
		const FIntVector CameraCell(FMath::FloorToInt(CameraPc.X / Edge), FMath::FloorToInt(CameraPc.Y / Edge), FMath::FloorToInt(CameraPc.Z / Edge));
		if ((BandBuilt[Band] && CameraCell == BuiltCameraCells[Band]) || PendingBands.Contains(Band))
		{
			continue;
		}
		PendingBands.Add(Band);
		// Quality below High keeps a fraction of each band radius; High keeps every generated star (as in M7/M8).
		const double KeepRadiusPc = BandRadiusScale() < 1.0 ? Model->GetBands()[Band].GenerationRadiusPc * BandRadiusScale() : TNumericLimits<double>::Max();
		PendingBuilds.Add(UE::Tasks::Launch(UE_SOURCE_LOCATION, [Model, Band, CameraPc, CameraCell, Excluded, EclipticToGc, KeepRadiusPc, BuildGeneration]()
		{
			TSharedPtr<FBandBuild> Build = MakeShared<FBandBuild>();
			Build->Band = Band;
			Build->Generation = BuildGeneration;
			Build->AnchorPc = CameraPc;
			Build->CameraCell = CameraCell;
			TArray<FIntVector> Cells;
			Model->CellsAround(Band, CameraPc, Cells);
			TArray<FRueGalaxyStar> Stars;
			for (const FIntVector& Cell : Cells)
			{
				const FRueGalaxyCellKey Key{ Band, Cell };
				Model->GenerateCell(Key, Stars, false);
				for (const FRueGalaxyStar& Star : Stars)
				{
					if ((Excluded.IsSet() && Excluded->Cell == Key && Excluded->Index == Star.Index) || Model->IsReplacedByRealSky(Star)
						|| (KeepRadiusPc < TNumericLimits<double>::Max() && (Star.PositionPc - CameraPc).SizeSquared() > KeepRadiusPc * KeepRadiusPc))
					{
						continue; // the visited star is drawn by the system view; naked-eye ones by the real catalog (M8)
					}
					PackInstance(Build->CustomData, GalactocentricToUnreal(EclipticToGc, Star.PositionPc - CameraPc), Star.Star.LuminositySolar, 0.0,
						FLinearColor::FromSRGBColor(Star.Color));
					FStarRef& Ref = Build->Stars.AddDefaulted_GetRef();
					Ref.Cell = Key;
					Ref.Index = Star.Index;
					Ref.PositionPc = Star.PositionPc;
					Ref.LuminositySolar = static_cast<float>(Star.Star.LuminositySolar);
				}
			}
			return Build;
		}));
	}
}

void ARueGalaxyView::ApplyBandBuild(const FBandBuild& Build)
{
	if (!BandLayers.IsValidIndex(Build.Band))
	{
		return;
	}
	FLayer& Layer = Layers[BandLayers[Build.Band]];
	Layer.AnchorPc = Build.AnchorPc;
	FillLayer(Layer, Build.CustomData);
	BandStars[Build.Band] = Build.Stars;
	BuiltCameraCells[Build.Band] = Build.CameraCell;
	// F65: a build launched before the visited star or the quality changed still fills the layer (better than an older
	// one), but is not current: UpdateBands launches the band again, in the same call, with the present filter.
	BandBuilt[Build.Band] = Build.Generation == BandGeneration;
	++Stats.BandRebuilds;
}

bool ARueGalaxyView::IsSettled() const
{
	if (!bReady || !PendingBuilds.IsEmpty())
	{
		return false;
	}
	for (const bool bBuilt : BandBuilt)
	{
		if (!bBuilt)
		{
			return false;
		}
	}
	return true;
}

void ARueGalaxyView::UpdateMarkers(const FVector3d& CameraPc, const FVector3d& CameraSystemM)
{
	URueUniverseSubsystem* Universe = GetUniverse();
	const FRueGalaxyModel* Model = Universe ? Universe->GetGalaxyModel() : nullptr;
	Markers.Reset();
	if (!Model)
	{
		return;
	}
	auto AddMarker = [&](const FRueObjectId& Id, const FString& Name, ERueObjectType Type, bool bDeepSky, const FVector3d& PositionSystemM, double RadiusM)
	{
		const Rue::ScaledSpace::FPlacement Placement = Rue::ScaledSpace::Place(PositionSystemM - CameraSystemM);
		FRueGalaxyMarker& Marker = Markers.AddDefaulted_GetRef();
		Marker.Id = Id;
		Marker.Name = Name;
		Marker.ObjectType = Type;
		Marker.bDeepSky = bDeepSky;
		Marker.PositionUU = FVector(Placement.PositionUU);
		Marker.DistanceM = Placement.DistanceM;
		Marker.AngularRadiusRad = Placement.DistanceM > RadiusM ? FMath::Asin(RadiusM / Placement.DistanceM) : UE_DOUBLE_HALF_PI;
	};

	// Deep-sky objects: always. Named catalog stars (M8): when selected, or brighter than V 1.5 from the camera
	// (about twenty from the Solar System: Sirius, Canopus, Arcturus...).
	FRueObjectId SelectedNow;
	if (const URueSelectionSubsystem* Selection = GetWorld()->GetSubsystem<URueSelectionSubsystem>())
	{
		SelectedNow = Selection->HasSelection() ? Selection->GetSelected() : FRueObjectId();
	}
	for (const FRueCelestialBodyRecord* Record : Universe->GetGalaxyCatalog().GetAllObjects())
	{
		FVector3d PositionM;
		double RadiusM = 0.0;
		if (!Universe->LocateGalaxyObject(Record->Id, PositionM, RadiusM))
		{
			continue;
		}
		if (Record->ObjectType == ERueObjectType::Star && Record->Id != SelectedNow)
		{
			if (!Record->Photometry.IsSet() || !Record->Astrometry.IsSet())
			{
				continue;
			}
			const double FromCameraM = FMath::Max((PositionM - CameraSystemM).Size(), 1.0);
			const double ApparentV = Record->Photometry->Value.ApparentMagnitudeV + 5.0 * FMath::LogX(10.0, FromCameraM / Record->Astrometry->Value.DistanceM);
			if (ApparentV > 1.5)
			{
				continue;
			}
		}
		AddMarker(Record->Id, Record->Name, Record->ObjectType, true, PositionM, RadiusM);
	}

	// The Sun, while another system is loaded (the way home).
	{
		FVector3d SunM;
		double RadiusM = 0.0;
		if (Universe->GetActiveProceduralSeed().IsSet() && Universe->LocateGalaxyObject(Universe->GetHomeStarId(), SunM, RadiusM))
		{
			AddMarker(Universe->GetHomeStarId(), Universe->GetHomeStarName() + TEXT(" (home)"), ERueObjectType::Star, false, SunM, RadiusM);
		}
	}

	// Galaxy stars: the selected one always; nearby and bright ones once the camera has left its star system.
	FRueObjectId Selected;
	if (const URueSelectionSubsystem* Selection = GetWorld()->GetSubsystem<URueSelectionSubsystem>())
	{
		Selected = Selection->HasSelection() ? Selection->GetSelected() : FRueObjectId();
	}
	FRueGalaxyStar SelectedStar;
	const bool bSelectedStar = Selected.IsValid() && Universe->IsGalaxyStarOrSystemId(Selected) && Universe->FindGalaxyStar(Selected, SelectedStar);
	if (bSelectedStar)
	{
		AddMarker(SelectedStar.Id, SelectedStar.Name, ERueObjectType::Star, false, Universe->GalactocentricPcToSystemM(SelectedStar.PositionPc), SelectedStar.Star.RadiusSolar * 6.957e8);
	}

	// Nearest generated star (flight speed, automatic system entry).
	const FStarRef* Nearest = nullptr;
	double NearestSq = TNumericLimits<double>::Max();
	for (const TArray<FStarRef>& Stars : BandStars)
	{
		for (const FStarRef& Ref : Stars)
		{
			const double DistanceSq = (Ref.PositionPc - CameraPc).SizeSquared();
			if (DistanceSq < NearestSq)
			{
				NearestSq = DistanceSq;
				Nearest = &Ref;
			}
		}
	}
	NearestStarDistancePc = Nearest ? FMath::Sqrt(NearestSq) : -1.0;
	NearestStarId = Nearest ? Model->MakeStarId(Nearest->Cell, Nearest->Index) : FRueObjectId();

	if (CameraSystemM.Size() < StarMarkerMinDistanceFromSystemM)
	{
		return;
	}
	// Top MaxStarMarkers by score (a short sorted list; the population is ~1e5 stars).
	struct FCandidate { const FStarRef* Ref; double Score; };
	TArray<FCandidate> Candidates;
	for (const TArray<FStarRef>& Stars : BandStars)
	{
		for (const FStarRef& Ref : Stars)
		{
			const double DistanceSq = FMath::Max((Ref.PositionPc - CameraPc).SizeSquared(), 1.0e-12);
			// Nearby stars rank first, then by apparent brightness.
			const double Score = Ref.LuminositySolar / DistanceSq + (DistanceSq <= MarkerProximityPc * MarkerProximityPc ? 1.0e6 / DistanceSq : 0.0);
			if (Candidates.Num() == MaxStarMarkers && Score <= Candidates.Last().Score)
			{
				continue;
			}
			int32 Insert = Candidates.Num();
			while (Insert > 0 && Candidates[Insert - 1].Score < Score)
			{
				--Insert;
			}
			Candidates.Insert({ &Ref, Score }, Insert);
			if (Candidates.Num() > MaxStarMarkers)
			{
				Candidates.Pop(EAllowShrinking::No);
			}
		}
	}
	const int32 Keep = Candidates.Num();
	for (int32 Index = 0; Index < Keep; ++Index)
	{
		FRueGalaxyStar Star;
		const FRueObjectId Id = Model->MakeStarId(Candidates[Index].Ref->Cell, Candidates[Index].Ref->Index);
		if (Id != Selected && Universe->FindGalaxyStar(Id, Star))
		{
			AddMarker(Star.Id, Star.Name, ERueObjectType::Star, false, Universe->GalactocentricPcToSystemM(Star.PositionPc), Star.Star.RadiusSolar * 6.957e8);
		}
	}
}

void ARueGalaxyView::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	SetActorLocation(FVector::ZeroVector);
	if (!bReady)
	{
		if (bCreateAttempted)
		{
			return;
		}
		bCreateAttempted = true;
		bReady = CreateLayers();
		if (!bReady)
		{
			return;
		}
	}
	URueUniverseSubsystem* Universe = GetUniverse();
	const APlayerController* Controller = GetWorld()->GetFirstPlayerController();
	const ARueExplorerPawn* Pawn = Controller ? Cast<ARueExplorerPawn>(Controller->GetPawn()) : nullptr;
	if (!Universe || !Pawn)
	{
		return;
	}
	const FVector3d CameraSystemM = Pawn->GetCameraPositionM();
	const FVector3d CameraPc = Universe->SystemToGalactocentricPc(CameraSystemM);
	UpdateBands(CameraPc);
	UpdateCatalogStars(CameraPc);

	const bool bEnabled = CVarGalaxyEnable.GetValueOnGameThread() != 0;
	const double PixelsPerRad = PixelsPerRadian();
	const float PixelAngle = static_cast<float>(1.0 / PixelsPerRad);

	// Visibility: the debug toggle, the Sun only while another system is loaded, and the deep-sky LOD
	// (an object smaller than ReducedBelowPixels on screen draws its 1/8 subset at 8x luminosity).
	Stats.DrawnInstances = 0;
	for (int32 Index = 0; Index < Layers.Num(); ++Index)
	{
		FLayer& Layer = Layers[Index];
		bool bShow = bEnabled && Layer.Instances > 0;
		if (Index == SunLayer)
		{
			bShow &= Universe->GetActiveProceduralSeed().IsSet(); // otherwise the star-system view draws the Sun
		}
		if (Layer.VisualRadiusPc > 0.0)
		{
			const double Pixels = Layer.VisualRadiusPc / FMath::Max((Layer.AnchorPc - CameraPc).Size(), 1.0e-6) * PixelsPerRad;
			bShow &= Layer.bReducedLod ? Pixels < ReducedBelowPixels : Pixels >= ReducedBelowPixels;
		}
		if (Layer.Component->IsVisible() != bShow)
		{
			Layer.Component->SetVisibility(bShow);
		}
		Stats.DrawnInstances += bShow ? Layer.Instances : 0;
	}
	// Dust: full inside the disc (|z| < 300 pc), none above 2 kpc or beyond the disc's edge.
	if (!Layers.IsEmpty() && Layers[0].Kind == ELayerKind::IntegratedLight)
	{
		const double Outer = Universe->GetGalaxyModel()->GetProfile().DiskOuterRadiusPc;
		const double Inside = (1.0 - FMath::SmoothStep(300.0, 2000.0, FMath::Abs(CameraPc.Z)))
			* (1.0 - FMath::SmoothStep(Outer, 1.3 * Outer, FVector2d(CameraPc.X, CameraPc.Y).Size()));
		Layers[0].Material->SetScalarParameterValue(TEXT("DustPerPc"), static_cast<float>(Inside / DustLengthPc));
	}
	Stats.Layers = Layers.Num();
	Stats.StarInstances = 0;
	Stats.CatalogStarInstances = 0;
	Stats.PendingBuilds = PendingBuilds.Num();
	for (FLayer& Layer : Layers)
	{
		if (Layer.Instances == 0 || !Layer.Component->IsVisible())
		{
			continue;
		}
		const FVector3d Anchor = ToUnrealPc(Layer.AnchorPc - CameraPc);
		Layer.Material->SetVectorParameterValue(TEXT("Anchor"), FLinearColor(static_cast<float>(Anchor.X), static_cast<float>(Anchor.Y), static_cast<float>(Anchor.Z), 0.0f));
		Layer.Material->SetScalarParameterValue(TEXT("PixelAngle"), PixelAngle);
		Stats.StarInstances += (Layer.Kind == ELayerKind::StarBand || Layer.bCatalogStars) ? Layer.Instances : 0;
		Stats.CatalogStarInstances += Layer.bCatalogStars ? Layer.Instances : 0; // F92: the real-sky layer on its own
	}

	const double Now = FPlatformTime::Seconds();
	if (Now >= NextMarkerUpdateS)
	{
		NextMarkerUpdateS = Now + 0.25;
		UpdateMarkers(CameraPc, CameraSystemM);
	}
	else
	{
		// Keep marker positions current between refreshes.
		for (FRueGalaxyMarker& Marker : Markers)
		{
			FVector3d PositionM;
			double RadiusM = 0.0;
			if (Universe->LocateGalaxyObject(Marker.Id, PositionM, RadiusM))
			{
				const Rue::ScaledSpace::FPlacement Placement = Rue::ScaledSpace::Place(PositionM - CameraSystemM);
				Marker.PositionUU = FVector(Placement.PositionUU);
				Marker.DistanceM = Placement.DistanceM;
				Marker.AngularRadiusRad = Placement.DistanceM > RadiusM ? FMath::Asin(RadiusM / Placement.DistanceM) : UE_DOUBLE_HALF_PI;
			}
		}
	}
}
