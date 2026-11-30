#include "Core/RueSelectionSubsystem.h"

#include "Core/RueUniverseSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

bool URueSelectionSubsystem::Select(const FRueObjectId& Id, FString* OutError)
{
	const UGameInstance* GameInstance = GetWorld() ? GetWorld()->GetGameInstance() : nullptr;
	const URueUniverseSubsystem* Universe = GameInstance ? GameInstance->GetSubsystem<URueUniverseSubsystem>() : nullptr;
	if (!Universe)
	{
		if (OutError)
		{
			*OutError = TEXT("no universe catalog is available in this world");
		}
		return false;
	}
	// System bodies, deep-sky objects and galaxy stars (M7) are selectable.
	if (!Id.IsValid() || !Universe->IsKnownObject(Id))
	{
		if (OutError)
		{
			*OutError = FString::Printf(TEXT("object '%s' is not in the catalog"), *Id.ToString());
		}
		return false;
	}
	if (Selected != Id)
	{
		Selected = Id;
		OnSelectionChanged.Broadcast(Selected);
	}
	return true;
}

void URueSelectionSubsystem::ClearSelection()
{
	if (Selected.IsValid())
	{
		Selected = FRueObjectId();
		OnSelectionChanged.Broadcast(Selected);
	}
}

bool URueSelectionSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}
