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
struct FRueOrbitalElements;
struct FRueBodyState;

/** Pure presentation rules of the star-system view (no world; unit-tested). */
namespace Rue::SystemView
{
	/**
	 * Osculating two-body elements of a parent-relative state (ecliptic J2000; m, m/s) at TimeSecondsSinceJ2000: epoch at
	 * that time, no rates, explicit mean motion; GravitationalParameterM3S2 is the parent's GM plus the body's. The
	 * orientation comes from the orbit normal and the periapsis vector (node on +X for an orbit in the reference plane,
	 * such as Earth's), so propagating the elements to that time gives the state back. False for a non-finite input, a
	 * body at its parent or moving radially, or an unbound (parabolic, hyperbolic) state.
	 */
	UNIVERSEEXPLORER_API bool OsculatingElementsFromState(const FVector3d& PositionRelativeToParentM, const FVector3d& VelocityRelativeToParentMPerS,
		double GravitationalParameterM3S2, double TimeSecondsSinceJ2000, FRueOrbitalElements& OutElements);

	/**
	 * The orbit line drawn for a body, relative to its parent (m; ADR-020): a closed loop that passes exactly through the
	 * body's drawn position, refined around it (Rue::Orbit::SampleOrbitPathAroundBody). A body placed by its catalog
	 * elements gets their ellipse. F1: a body placed by another model (M8: the Moon table, the N-body integrator) gets the
	 * osculating ellipse of its actual state (GM of the parent plus the body's), or, when that state is no closed orbit,
	 * the catalog ellipse moved onto it. OutBodyIndex (optional) receives the index of the body's position in the path.
	 */
	UNIVERSEEXPLORER_API bool SampleDrawnOrbitPath(const FRueOrbitalElements& CatalogElements, double ParentGravitationalParameterM3S2,
		double BodyGravitationalParameterM3S2, const FRueBodyState& State, double TimeSecondsSinceJ2000, int32 NumPoints,
		TArray<FVector3d>& OutPathM, int32* OutBodyIndex = nullptr);

	/**
	 * Distance from a solid body's centre (m) below which the camera is inside it: its lowest drawn ground. F30: that is
	 * the deepest terrain for a body with an elevation grid (LowestTerrainHeightM < 0): in a basin (M13) the camera stands
	 * below the mean sphere on drawn ground (the patch; the globe is sunk below it), which keeps hiding the HUD markers
	 * below the horizon (ADR-021).
	 */
	UNIVERSEEXPLORER_API double InsideBodyRadiusM(double MeanSphereRadiusM, double LowestTerrainHeightM);

	/**
	 * Scale applied to a globe while its near-surface patch is shown (M13; F28: every body, not only relief bodies): the
	 * drawn ellipsoid's largest semi-axis goes below the lowest drawn ground (the deepest terrain, else the mean sphere)
	 * with 0.2 % more for the sphere mesh's facets, so the globe never hides the patch; never below half size, 1 when the
	 * radii are unknown. Only the solid globe sinks (F97): atmosphere and cloud shells keep the true radii.
	 */
	UNIVERSEEXPLORER_API double GlobeScaleUnderPatch(double MeanSphereRadiusM, double LargestSemiAxisM, double LowestTerrainHeightM);

	/**
	 * Distance from a drawn globe's centre to its surface (m) along a body-fixed direction (any length): the globe is the
	 * ellipsoid with the semi-axes RadiiM on the body-fixed X, Y and Z (polar) axes. The largest semi-axis for a zero or
	 * non-finite direction or unknown radii.
	 */
	UNIVERSEEXPLORER_API double DrawnRadiusAlongM(const FVector3d& RadiiM, const FVector3d& DirectionBodyFixed);

	/**
	 * Altitude above the mean sphere (m) below which the nearest body gets the near-surface patch: MaxPatchAltitudeM, at
	 * most 0.1 radius (the cap then covers 1.3 horizon radii), plus how far the drawn globe rises above the mean sphere
	 * towards the camera (DrawnRadiusTowardsCameraM, from DrawnRadiusAlongM). F28: the globe is single-sided and vanishes
	 * from inside, and Jupiter's and Saturn's drawn equators lie 1,581 and 2,036 km above their mean spheres, so a camera
	 * inside the drawn globe always gets the patch (and the globe sunk below it); over a flattened pole, which lies below
	 * the mean sphere, the M5 threshold stays.
	 */
	UNIVERSEEXPLORER_API double PatchAltitudeThresholdM(double MaxPatchAltitudeM, double MeanSphereRadiusM, double DrawnRadiusTowardsCameraM);

	/** Angle at a body's centre (rad) from the sub-point of a camera AltitudeM above its mean sphere to that camera's horizon. */
	UNIVERSEEXPLORER_API double HorizonAngleRad(double MeanSphereRadiusM, double AltitudeM);

	/** Angular radius (rad) of the near-surface patch built for a camera AltitudeM above the mean sphere: 1.3 horizon radii, within [0.002, 0.6]. */
	UNIVERSEEXPLORER_API double PatchCapRadiusRad(double MeanSphereRadiusM, double AltitudeM);

	/**
	 * True when a near-surface patch built with a cap of BuiltCapRadiusRad for a camera BuiltAltitudeM above the mean
	 * sphere must be rebuilt for the camera now AltitudeM above it, its sub-point MovedRad from the cap's centre: the
	 * sub-point moved more than 0.15 cap radii, the altitude doubled or halved, or (F28: the globe beneath is sunk) the
	 * cap no longer reaches 1.1 horizon radii on every side while a new cap would. A cap held at its 0.6 rad limit is not
	 * rebuilt for falling short, which would rebuild it every frame.
	 */
	UNIVERSEEXPLORER_API bool NeedsPatchRebuild(double BuiltCapRadiusRad, double BuiltAltitudeM, double MovedRad, double MeanSphereRadiusM, double AltitudeM);
}

/** Per-body result of the representation pass, used by the HUD (labels/markers) and picking. */
struct FRueBodyPlacement
{
	FRueObjectId Id;
	FString Name;
	int32 EphemerisIndex = INDEX_NONE;
	/** Render position (Unreal units, camera at origin). */
	FVector PositionUU = FVector::ZeroVector;
	/**
	 * True distance from the camera (m) and true angular radius (rad): pi/2 inside a solid body's mean sphere; 0 inside a
	 * catalog spacecraft's bounding radius (an open structure hides no markers, F31).
	 */
	double DistanceM = 0.0;
	double AngularRadiusRad = 0.0;
	/** The body's mesh is drawn this frame; the HUD then uses its disc as an occluder. */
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

	/** The global orbit-line toggle (O). F120: the player controller can show or hide single lines against it (IsOrbitShown). */
	void SetOrbitsVisible(bool bVisible) { bOrbitsVisible = bVisible; }
	bool AreOrbitsVisible() const { return bOrbitsVisible; }
	/** Tests (F120): the bodies whose orbit line was drawn this frame. */
	const TArray<FRueObjectId>& GetOrbitLinesDrawn() const { return OrbitLinesDrawn; }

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
	/**
	 * Tests: world scales of a body's globe and of its atmosphere shell as last placed (each zero while not drawn, or
	 * without a shell). F28/F97: while the near-surface patch is shown only the globe is sunk.
	 */
	void GetBodyDrawScales(int32 EphemerisIndex, FVector& OutGlobeScale, FVector& OutAtmosphereScale) const;

	/** The fixed procedural background sky (pre-M7); hidden once the 3D galaxy view is drawn. */
	void SetBackgroundStarsVisible(bool bVisible);

	/**
	 * The near-surface patch is shown below this altitude above the mean sphere (at most 0.1 radius), plus how far the
	 * drawn globe rises above the mean sphere towards the camera (F28: Rue::SystemView::PatchAltitudeThresholdM).
	 */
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
		/**
		 * M13: the elevation grid that shapes the drawn ground (the patch's elevations, the globe sunk below its deepest
		 * terrain): F86, set whenever the body has one, as the flight model and the free camera use it; owned by the
		 * universe subsystem.
		 */
		const FRueReliefMap* Relief = nullptr;
		/** M13: the body material shades the relief from its slope map (texture imported, layout supported). */
		bool bReliefShaded = false;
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
	/**
	 * Key light for catalog spacecraft (lit meshes), from the star; off in a body's umbra or while the player's ship lights
	 * the scene (F29: flown, or parked near the camera; ARueSpacecraftView::IsShipLightingScene).
	 */
	UPROPERTY()
	TObjectPtr<class UDirectionalLightComponent> SpacecraftLight;
	/**
	 * Near-surface patch (M5 landing prototype): below PatchMaxAltitudeM (plus the drawn globe's height above the mean
	 * sphere towards the camera, F28) the nearest body gets a spherical cap built on its true radius around the camera's
	 * sub-point, because the sphere mesh's facets sag hundreds of metres below the true surface. Same material as the
	 * body. F32: runs before the body loop, which sinks that body's globe below the patch in the same frame.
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
	TArray<FRueObjectId> OrbitLinesDrawn;
};
