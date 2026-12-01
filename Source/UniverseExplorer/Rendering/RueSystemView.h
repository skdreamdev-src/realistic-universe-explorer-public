#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Core/RueObjectId.h"
#include "RueSystemView.generated.h"

class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class ULineBatchComponent;
class UProceduralMeshComponent;
class UStaticMesh;
class UMaterialInterface;
struct FRueReliefMap;

/** Per-body result of the representation pass, used by the HUD (labels/markers) and picking. */
struct FRueBodyPlacement
{
	FRueObjectId Id;
	FString Name;
	int32 EphemerisIndex = INDEX_NONE;
	/** Render position (Unreal units, camera at origin). */
	FVector PositionUU = FVector::ZeroVector;
	/** True distance from the camera (m) and true angular radius (rad). */
	double DistanceM = 0.0;
	double AngularRadiusRad = 0.0;
	bool bMeshVisible = false;
	bool bIsStar = false;
	int32 Depth = 0;
	/** M8: the body whose eclipse shadow the material draws on this one this frame (invalid = none). */
	FRueObjectId ShadowOccluderId;
};

/**
 * Representation manager for the loaded star system (RUE-007, RUE-014 groundwork).
 * One actor with one component set per body (not one actor per object), positioned every frame
 * from the simulation states in camera-relative scaled space. Decides per body whether a full
 * sphere mesh is worth drawing (by pixel size) or only a HUD marker.
 */
UCLASS()
class UNIVERSEEXPLORER_API ARueSystemView : public AActor
{
	GENERATED_BODY()

public:
	ARueSystemView();

	virtual void Tick(float DeltaSeconds) override;

	const TArray<FRueBodyPlacement>& GetPlacements() const { return Placements; }

	void SetOrbitsVisible(bool bVisible) { bOrbitsVisible = bVisible; }
	bool AreOrbitsVisible() const { return bOrbitsVisible; }

	/** Builds component sets when the catalog changes. Called automatically from Tick. */
	void RebuildIfNeeded();

	/** Number of body component sets (diagnostics/tests). */
	int32 GetNumBodyVisuals() const { return Visuals.Num(); }

	/** Ephemeris index of the body that currently has a near-surface patch, or INDEX_NONE. */
	int32 GetSurfacePatchBodyIndex() const { return PatchEphemerisIndex; }
	/** Radius of the near-surface patch at its centre (m), as last built; 0 before the first build. */
	double GetSurfacePatchCentreRadiusM() const { return PatchCentreRadiusM; }
	/** M13: bodies whose material shades terrain relief from a slope map. */
	TArray<FRueObjectId> GetReliefBodyIds() const;
	/** M10: line segments of the eclipse central line drawn this frame (0 when no central eclipse is under way). */
	int32 GetEclipsePathSegments() const { return EclipsePathSegments; }
	/** M12: bodies drawn with a surface map (its texture loaded and set on the body material). */
	TArray<FRueObjectId> GetMappedBodyIds() const;

	/** The fixed procedural background sky (pre-M7); hidden once the 3D galaxy view is drawn. */
	void SetBackgroundStarsVisible(bool bVisible);

	/** The near-surface patch is shown below this altitude (and below 0.1 radius). */
	double PatchMaxAltitudeM = 200000.0;

	/** Minimum projected radius in pixels before a sphere mesh is drawn (below: marker only). */
	float MinMeshPixelRadius = 0.75f;
	/** Key light for catalog spacecraft (lux, the project's manual exposure; same as the player ship, ADR-017). */
	float SpacecraftLightLux = 6.0f;

protected:
	virtual void BeginPlay() override;

private:
	struct FBodyVisual
	{
		int32 EphemerisIndex = INDEX_NONE;
		/** M12: the body material samples a surface map. */
		bool bMapped = false;
		/** M13: terrain relief (slope-map shading and the patch's elevations); owned by the universe subsystem. */
		const FRueReliefMap* Relief = nullptr;
		TObjectPtr<UStaticMeshComponent> Mesh;
		TObjectPtr<UMaterialInstanceDynamic> Material;
		TObjectPtr<UStaticMeshComponent> Ring;
		TObjectPtr<UMaterialInstanceDynamic> RingMaterial;
		TObjectPtr<UStaticMeshComponent> Glow;
		TObjectPtr<UMaterialInstanceDynamic> GlowMaterial;
		/** M4 presentation shells (only for bodies with an atmosphere / cloud layer). */
		TObjectPtr<UStaticMeshComponent> Atmosphere;
		TObjectPtr<UMaterialInstanceDynamic> AtmosphereMaterial;
		TObjectPtr<UStaticMeshComponent> Clouds;
		TObjectPtr<UMaterialInstanceDynamic> CloudMaterial;
		FVector3d RadiiM = FVector3d(1.0, 1.0, 1.0);
		double RingOuterRadiusM = 0.0;
		bool bIsStar = false;
		/** M8: catalog spacecraft (the fictional station) draw the Blender mesh with its own lit materials. */
		bool bIsSpacecraft = false;
	};

	void BuildStarfield();
	/** Key light for catalog spacecraft (lit meshes), from the star; off in a body's umbra or while the player's ship lights the scene. */
	UPROPERTY()
	TObjectPtr<class UDirectionalLightComponent> SpacecraftLight;
	/**
	 * Near-surface patch (M5 landing prototype): below PatchMaxAltitudeM the nearest body gets a
	 * spherical cap built on its true radius around the camera's sub-point, because the sphere mesh's
	 * facets sag hundreds of metres below the true surface. Same material as the body.
	 */
	void UpdateSurfacePatch(const FVector3d& CameraPositionM);
	/** Relief (may be null) raises each vertex to the mean radius plus the elevation grid's height there (M13). */
	void BuildSurfacePatch(double RadiusM, const FVector3d& CentreDirectionBodyFixed, double AngularRadiusRad, const FRueReliefMap* Relief);
	void UpdateOrbitLines(const FVector3d& CameraPositionM, int32 SelectedIndex);
	/** M10: the central line of the eclipse whose shadow is on Earth now, drawn on the globe. */
	void UpdateEclipsePath(const FVector3d& CameraPositionM);
	UStaticMeshComponent* MakeMeshComponent(UStaticMesh* Mesh, UMaterialInterface* Material, const TCHAR* Name);
	double PixelsPerRadian() const;

	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> OwnedComponents;

	UPROPERTY()
	TArray<TObjectPtr<UMaterialInstanceDynamic>> OwnedMaterials;

	UPROPERTY(VisibleAnywhere, Category = "Universe")
	TObjectPtr<ULineBatchComponent> OrbitLines;

	UPROPERTY()
	TObjectPtr<ULineBatchComponent> EclipsePathLines;
	int32 EclipsePathSegments = 0;

	UPROPERTY(VisibleAnywhere, Category = "Universe")
	TObjectPtr<UProceduralMeshComponent> Starfield;

	UPROPERTY(VisibleAnywhere, Category = "Universe")
	TObjectPtr<UProceduralMeshComponent> SurfacePatch;

	int32 PatchEphemerisIndex = INDEX_NONE;
	FVector3d PatchCentreBodyFixed = FVector3d::ZeroVector;
	double PatchAngularRadiusRad = 0.0;
	double PatchBuiltAltitudeM = 0.0;
	/** Radius of the patch's centre vertex when last built (m): the mean radius plus the elevation there. */
	double PatchCentreRadiusM = 0.0;
	uint32 PatchCatalogRevision = MAX_uint32;

	/** Blender pipeline spheres (M3): LOD0 for discs larger than SphereLod0MinPixelRadius, LOD1 otherwise. */
	UPROPERTY()
	TObjectPtr<UStaticMesh> SphereLod0;

	UPROPERTY()
	TObjectPtr<UStaticMesh> SphereLod1;

	float SphereLod0MinPixelRadius = 48.0f;

	TArray<FBodyVisual> Visuals;
	TArray<FRueBodyPlacement> Placements;
	uint32 BuiltCatalogRevision = MAX_uint32;
	bool bOrbitsVisible = true;
};
