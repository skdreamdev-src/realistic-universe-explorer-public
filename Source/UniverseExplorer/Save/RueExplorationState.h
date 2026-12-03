#pragma once

#include "CoreMinimal.h"
#include "Core/RueObjectId.h"

/**
 * Saved exploration state (RUE-015) and the exploration log (bookmarks, discoveries).
 * Pure C++ data with a versioned, human-readable JSON form ("rue.exploration-state").
 * Reading is all-or-nothing: any invalid value fails the whole load and nothing is applied.
 * All vectors are ecliptic-J2000 domain axes in SI units (metres, radians, seconds), except the body-fixed ones: the ship's
 * landed pose, and a free view marked "bodyFixed" (FRueSavedView::bBodyFixed).
 */
enum class ERueSavedViewMode : uint8
{
	Orbit,
	Free,
	Ship
};

enum class ERueSavedShipPhase : uint8
{
	Flying,
	Landing,
	Landed
};

/** A camera / ship pose anchored to a body, so it stays meaningful while bodies move. */
struct FRueSavedView
{
	ERueSavedViewMode Mode = ERueSavedViewMode::Orbit;
	/** Body the offset is measured from (orbit focus, or the ship's reference body). */
	FRueObjectId AnchorId;
	/** Camera (Orbit/Free) or ship (Ship) position relative to the anchor's centre (m). */
	FVector3d OffsetFromAnchorM = FVector3d(1.0e7, 0.0, 0.0);
	/** Unit viewing direction. */
	FVector3d LookDirection = FVector3d(-1.0, 0.0, 0.0);
	/**
	 * Free mode only: OffsetFromAnchorM and LookDirection are in the anchor body's body-fixed axes, not ecliptic ones. A free
	 * camera near a surface turns with the body (M15), so its view is stored this way and returns to the same place on the
	 * ground at any later time. Written as "bodyFixed": true; absent in older files, which keep their ecliptic meaning.
	 */
	bool bBodyFixed = false;
	double OrbitDistanceM = 1.0e7;
	double OrbitAzimuthRad = 0.0;
	double OrbitElevationRad = 0.0;
	/** Free-flight / ship speed setting, [0.01, 100]. */
	double SpeedMultiplier = 1.0;

	// Ship mode only.
	ERueSavedShipPhase ShipPhase = ERueSavedShipPhase::Flying;
	FQuat4d ShipOrientation = FQuat4d::Identity;
	FVector3d ShipVelocityMPerS = FVector3d::ZeroVector;
	FVector3d ShipLandedBodyFixedM = FVector3d::ZeroVector;
	FQuat4d ShipLandedBodyFixedOrientation = FQuat4d::Identity;
};

struct FRueBookmark
{
	FString Name;
	FRueSavedView View;
	/** Simulation time when the bookmark was made (informational; going to a bookmark keeps the current time). */
	double CreatedAtSecondsSinceJ2000 = 0.0;
};

struct FRueDiscovery
{
	FRueObjectId Id;
	double FirstVisitSecondsSinceJ2000 = 0.0;
	/** Wall-clock time of the first visit, ISO 8601 UTC (informational). */
	FString FirstVisitUtc;
};

/** Bookmarks and the discovery log, with their rules (unique names, bounded sizes, first visit wins). */
struct UNIVERSEEXPLORER_API FRueExplorationLog
{
	static constexpr int32 MaxBookmarks = 200;
	static constexpr int32 MaxBookmarkNameLength = 64;
	static constexpr int32 MaxDiscoveries = 100000;

	TArray<FRueBookmark> Bookmarks;
	TArray<FRueDiscovery> Discoveries;

	/**
	 * Adds a bookmark. The name is trimmed; an empty name becomes "Bookmark N"; a duplicate name gets
	 * a " (2)", " (3)" ... suffix. Fails when the list is full or the name is invalid. Returns the index.
	 */
	int32 AddBookmark(FRueBookmark Bookmark, FString* OutError = nullptr);
	bool RemoveBookmark(int32 Index);

	/** Records a first visit. Returns true only when the object was not discovered before. */
	bool RecordDiscovery(const FRueObjectId& Id, double SimulationSecondsSinceJ2000, const FString& WallClockUtc);
	bool HasDiscovered(const FRueObjectId& Id) const;

	static bool IsValidBookmarkName(const FString& Name, FString* OutError = nullptr);
};

struct FRueExplorationState
{
	static constexpr int32 CurrentSchemaVersion = 1;

	int32 SchemaVersion = CurrentSchemaVersion;
	/** Wall-clock save time, ISO 8601 UTC (informational). */
	FString SavedAtUtc;
	/** Catalog dataset IDs loaded when saving; a mismatch on load is reported as a warning. */
	TArray<FRueObjectId> DatasetIds;

	double SimulationSecondsSinceJ2000 = 0.0;
	double ClockRate = 1.0;
	bool bClockPaused = false;

	FRueSavedView View;
	/** Invalid ID = nothing selected. */
	FRueObjectId SelectedId;
	FRueExplorationLog Log;
};

namespace Rue::Save
{
	inline constexpr const TCHAR* SchemaName = TEXT("rue.exploration-state");

	/**
	 * Largest view offset, orbit distance and landed-pose radius a saved view may hold (m): the camera's range (ARueExplorerPawn:
	 * the orbit zoom reaches 1e24 m from its focus, free flight 1e24 m from the active system's origin) plus the distance of an
	 * anchor within that range, with headroom. Doubles still resolve about 2e9 m there.
	 */
	inline constexpr double MaxViewDistanceM = 1.0e25;

	/** Checks every value the reader would check (finite numbers, ranges, IDs, names, sizes). */
	UNIVERSEEXPLORER_API bool Validate(const FRueExplorationState& State, TArray<FString>& OutErrors);

	/** Pretty-printed JSON. Doubles are written with 17 significant digits (exact round trip). Call Validate first. */
	UNIVERSEEXPLORER_API FString ToJson(const FRueExplorationState& State);

	/**
	 * Parses and validates. On failure returns false, fills OutErrors and leaves OutState untouched.
	 * Unknown keys are reported in OutWarnings and ignored.
	 */
	UNIVERSEEXPLORER_API bool FromJson(const FString& Text, FRueExplorationState& OutState, TArray<FString>& OutErrors, TArray<FString>* OutWarnings = nullptr);

	/** Slot names: 1..32 characters from [A-Za-z0-9_-]. */
	UNIVERSEEXPLORER_API bool IsValidSlotName(const FString& Slot);

	/** <Project>/Saved/SaveGames/<Slot>.rue.json */
	UNIVERSEEXPLORER_API FString SlotPath(const FString& Slot);

	/**
	 * Writes Text (UTF-8, no BOM) to a temporary file, keeps the previous Path as Path.bak, then moves
	 * the temporary file into place, so an interrupted save never leaves a truncated Path.
	 */
	UNIVERSEEXPLORER_API bool WriteFileAtomic(const FString& Path, const FString& Text, FString* OutError = nullptr);

	UNIVERSEEXPLORER_API const TCHAR* ViewModeName(ERueSavedViewMode Mode);
}
