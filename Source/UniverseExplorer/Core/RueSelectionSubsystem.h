#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Core/RueObjectId.h"
#include "RueSelectionSubsystem.generated.h"

/**
 * Selected-object identity for a game world (RUE-006). Selection is an ID, never an Actor
 * pointer, so it survives representation and LOD changes.
 */
UCLASS()
class UNIVERSEEXPLORER_API URueSelectionSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnSelectionChanged, const FRueObjectId& /*NewSelection, invalid when cleared*/);

	/** Selects an object present in the universe catalog. Unknown IDs are rejected and the selection is unchanged. */
	bool Select(const FRueObjectId& Id, FString* OutError = nullptr);
	void ClearSelection();

	const FRueObjectId& GetSelected() const { return Selected; }
	bool HasSelection() const { return Selected.IsValid(); }

	FOnSelectionChanged OnSelectionChanged;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	FRueObjectId Selected;
};
