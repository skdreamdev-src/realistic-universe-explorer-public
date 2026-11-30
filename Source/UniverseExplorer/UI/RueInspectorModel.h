#pragma once

#include "CoreMinimal.h"
#include "Simulation/RueEphemeris.h"

struct FRueInspectorRow
{
	FString Label;
	FString Value;
	/** Classification tag shown next to the value (e.g. "derived"), empty when not applicable. */
	FString Classification;
};

struct FRueInspectorSection
{
	FString Title;
	TArray<FRueInspectorRow> Rows;
};

/** Everything the object inspector shows, built from catalog truth and the current simulation state. */
struct FRueInspectorModel
{
	FString Title;
	FString Subtitle;
	TArray<FRueInspectorSection> Sections;
	/** Scientific caveats that must be visible (validity range, approximations, illustrative visuals). */
	TArray<FString> Notices;
};

namespace Rue::Inspector
{
	/** Pure function: no world access, testable. Dataset may be null. */
	UNIVERSEEXPLORER_API FRueInspectorModel Build(const FRueEphemeris& Ephemeris, const TArray<FRueBodyState>& States, int32 Index,
		const FRueCatalogDataset* Dataset, double TimeSecondsSinceJ2000);
}
