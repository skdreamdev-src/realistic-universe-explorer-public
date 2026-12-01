#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Astronomy/RueCelestialTypes.h"
#include "Core/RueObjectId.h"
#include "Core/RueUserSettings.h"
#include "Procedural/RueGalaxyModel.h"
#include "Tasks/Task.h"
#include "RueGalaxyView.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMesh;
class URueUniverseSubsystem;

/** A galaxy-scale object worth a HUD marker: a deep-sky object or a nearby / bright galaxy star. */
struct FRueGalaxyMarker
{
	FRueObjectId Id;
	FString Name;
	ERueObjectType ObjectType = ERueObjectType::Star;
	bool bDeepSky = false;
	/** Render position (Unreal units, camera at the origin), true camera distance (m) and angular radius (rad). */
	FVector PositionUU = FVector::ZeroVector;
	double DistanceM = 0.0;
	double AngularRadiusRad = 0.0;
};

/** What the galaxy view drew last frame (developer overlay, tests, benchmark). */
struct FRueGalaxyViewStats
{
	int32 Layers = 0;
	int32 StarInstances = 0;
	int32 ParticleInstances = 0;
	/** Instances in visible layers this frame (after the deep-sky LOD and the debug toggle). */
	int32 DrawnInstances = 0;
	int32 BandRebuilds = 0;
	int32 PendingBuilds = 0;
};

/**
 * Galaxy-scale representation (M7, RUE-014/RUE-017, ADR-025). One actor, a few instanced
 * components; nothing per star:
 * - integrated light of the procedural Milky Way (one instanced layer),
 * - one particle layer per real deep-sky object (illustrative imagery at sourced positions),
 * - one layer per luminosity band of the procedural star population, rebuilt off the game thread
 *   when the camera enters another cell of that band (brightness LOD).
 * Every instance is a sprite placed on the GPU (M_RueGalaxyPoints): per-instance offsets from a
 * double-precision anchor, the anchor-to-camera vector per component, the same scaled-space distance
 * compression as the star-system view, and flux-conserving brightness.
 */
UCLASS()
class UNIVERSEEXPLORER_API ARueGalaxyView : public AActor
{
	GENERATED_BODY()

public:
	ARueGalaxyView();

	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	const TArray<FRueGalaxyMarker>& GetMarkers() const { return Markers; }
	const FRueGalaxyViewStats& GetStats() const { return Stats; }
	/** True when the layers exist (data and generated assets were available). */
	bool IsReady() const { return bReady; }
	/** True when no band build is in flight and every band matches the camera's current cells. */
	bool IsSettled() const;

	/** Nearest generated galaxy star to the camera (refreshed 4 times a second); distance < 0 when none. */
	double GetNearestStarDistancePc() const { return NearestStarDistancePc; }
	const FRueObjectId& GetNearestStarId() const { return NearestStarId; }

	/**
	 * M9 quality preset (ADR-028): High draws everything; Medium keeps band stars within 75% of each
	 * band's generation radius and switches deep-sky objects to their reduced layer below 48 px; Low
	 * keeps 50%, draws half the Milky Way light particles (each twice as bright: same total light) and
	 * always uses the reduced deep-sky layer. The real-sky layer is always complete. Render resolution
	 * is not changed (the engine's automatic value measured faster than an explicit 85%).
	 */
	void SetQualityLevel(ERueQualityLevel Level);
	ERueQualityLevel GetQualityLevel() const { return QualityLevel; }
	/** M9: enhanced visibility (display gains for galaxy light and nebulae) or realistic brightness (star exposure for everything). */
	void SetEnhancedVisibility(bool bEnhanced);
	bool IsEnhancedVisibility() const { return bEnhancedVisibility; }

	/** M10: simulation time between proper-motion updates of the catalogue stars (0.1 yr: at most 0.7 arcsec for the fastest, HIP 57939). */
	static constexpr double CatalogRepackSeconds = 0.1 * 365.25 * 86400.0;
	/** Simulation time the catalogue stars are currently placed for (tests). */
	double GetCatalogStarsTimeS() const { return CatalogStarsTimeS; }

	/** Display gains (presentation only, disclosed in the UI): stars and nebulae vs galaxy-scale integrated light. */
	float StarExposure = 25.0f;
	float GalaxyLightExposure = 3000.0f;
	/** Emission, planetary and supernova-remnant nebulae (their brightness is illustrative anyway). */
	float NebulaExposure = 400.0f;
	/** The Milky Way's own integrated light fades in between this distance and twice it (pc), so it never fogs the view from inside. */
	float MilkyWayFadeNearPc = 1000.0f;
	/**
	 * Point-star layers (the real sky, the procedural bands, the Sun): how much a bright star's sprite
	 * grows per decade of flux (flux-conserving), and its largest size (px). Deep-sky particles keep 0.35.
	 */
	float StarBoostSlope = 1.1f;
	float StarMaxPixels = 7.0f;

	/** Deep-sky objects smaller than this on screen (radius, px) draw their reduced particle layer. */
	double ReducedBelowPixels = 24.0;
	/** Galaxy stars get a HUD marker within this distance, or when among the brightest few on screen. */
	double MarkerProximityPc = 6.0;
	int32 MaxStarMarkers = 10;

protected:
	virtual void BeginPlay() override;

private:
	enum class ELayerKind : uint8 { IntegratedLight, DeepSky, StarBand };

	struct FLayer
	{
		ELayerKind Kind = ELayerKind::StarBand;
		TObjectPtr<UInstancedStaticMeshComponent> Component;
		TObjectPtr<UMaterialInstanceDynamic> Material;
		/** Galactocentric anchor (pc) the instance offsets are relative to. */
		FVector3d AnchorPc = FVector3d::ZeroVector;
		int32 Instances = 0;
		int32 Band = INDEX_NONE;
		FRueObjectId ObjectId;
		/** Deep-sky LOD: the object's visual radius (pc), and whether this is its reduced (1/8) layer. 0 = no LOD. */
		double VisualRadiusPc = 0.0;
		bool bReducedLod = false;
		/** M8: the real-sky (catalogue) layer counts as star instances. */
		bool bCatalogStars = false;
		/** M9: the layer's display-gain exposure; realistic brightness uses StarExposure instead when it is larger. */
		float BaseExposure = 0.0f;
	};

	/** Light-weight reference to a generated band star (for markers). */
	struct FStarRef
	{
		FRueGalaxyCellKey Cell;
		int32 Index = 0;
		FVector3d PositionPc = FVector3d::ZeroVector;
		float LuminositySolar = 0.0f;
	};

	struct FBandBuild
	{
		int32 Band = INDEX_NONE;
		FVector3d AnchorPc = FVector3d::ZeroVector;
		FIntVector CameraCell = FIntVector::ZeroValue;
		TArray<float> CustomData;
		TArray<FStarRef> Stars;
	};

	bool CreateLayers();
	/** M10: packs the catalogue stars at a simulation time (proper motion), offsets from the Sun. */
	void PackCatalogStars(double SecondsSinceJ2000, TArray<float>& OutData) const;
	/** M10: re-packs the catalogue layer when the date has moved on by more than CatalogRepackSeconds. */
	void UpdateCatalogStars();
	FLayer& AddLayer(ELayerKind Kind, const FString& Name, float Exposure, float MinPixels, float MaxPixels);
	void FillLayer(FLayer& Layer, const TArray<float>& CustomData);
	void UpdateBands(const FVector3d& CameraPc);
	void ApplyBandBuild(const FBandBuild& Build);
	void UpdateMarkers(const FVector3d& CameraPc, const FVector3d& CameraSystemM);
	FVector3d ToUnrealPc(const FVector3d& GalactocentricVectorPc) const;
	double PixelsPerRadian() const;
	URueUniverseSubsystem* GetUniverse() const;

	UPROPERTY()
	TObjectPtr<UStaticMesh> SpriteMesh;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> PointMaterial;

	UPROPERTY()
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> OwnedComponents;

	UPROPERTY()
	TArray<TObjectPtr<UMaterialInstanceDynamic>> OwnedMaterials;

	TArray<FLayer> Layers;
	int32 SunLayer = INDEX_NONE;
	/** M10: the catalogue-star layer and the simulation time its positions were computed for. */
	int32 CatalogLayer = INDEX_NONE;
	double CatalogStarsTimeS = 0.0;
	double NextCatalogCheckRealS = 0.0;
	/** M9: the Milky Way light layer and its full packed data (rebuilt with a stride at Low quality). */
	int32 MilkyWayLayer = INDEX_NONE;
	TArray<float> MilkyWayData;
	ERueQualityLevel QualityLevel = ERueQualityLevel::High;
	bool bEnhancedVisibility = true;
	void ApplyExposures();
	void ApplyQualityToLayers();
	double BandRadiusScale() const { return QualityLevel == ERueQualityLevel::Low ? 0.5 : (QualityLevel == ERueQualityLevel::Medium ? 0.75 : 1.0); }
	/** Per band: index into Layers, the camera cell it was built for, and its stars. */
	TArray<int32> BandLayers;
	TArray<FIntVector> BuiltCameraCells;
	TArray<bool> BandBuilt;
	TArray<TArray<FStarRef>> BandStars;
	TArray<UE::Tasks::TTask<TSharedPtr<FBandBuild>>> PendingBuilds;
	TArray<int32> PendingBands;
	FString BuiltForActiveStar;

	TArray<FRueGalaxyMarker> Markers;
	double NextMarkerUpdateS = 0.0;
	double NearestStarDistancePc = -1.0;
	FRueObjectId NearestStarId;
	FRueGalaxyViewStats Stats;
	bool bReady = false;
	bool bCreateAttempted = false;
};
