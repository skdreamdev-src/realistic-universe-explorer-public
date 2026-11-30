#pragma once

#include "CoreMinimal.h"

class UWorld;

/** Data shown by the developer overlay, captured from the live subsystems. */
struct FRueDebugSnapshot
{
	bool bClockAvailable = false;
	double SecondsSinceJ2000 = 0.0;
	double Rate = 0.0;
	bool bPaused = false;

	/** Empty when nothing is selected. */
	FString SelectedId;
	FString SelectedName;

	bool bCatalogAvailable = false;
	int32 NumObjects = 0;
	int32 NumCatalogErrors = 0;
	int32 NumCatalogWarnings = 0;
};

namespace Rue::Debug
{
	FRueDebugSnapshot CaptureSnapshot(const UWorld* World);

	/** Overlay text, one entry per line. Pure function of the snapshot. */
	TArray<FString> BuildOverlayLines(const FRueDebugSnapshot& Snapshot);

	/** Human-readable rate, e.g. "1 h/s", "-1 d/s", "0 s/s". */
	FString FormatRate(double Rate);
}
