#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Save/RueExplorationState.h"
#include "RueExplorationSubsystem.generated.h"

class ARueExplorerPawn;

/**
 * Exploration services for a game world (M5): bookmarks, the discovery log, and saving/loading
 * the exploration state (RUE-015). Owns the log; reads and restores the clock, selection and
 * camera through their own APIs. Also carries the last user-facing message for the UI.
 */
UCLASS()
class UNIVERSEEXPLORER_API URueExplorationSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static constexpr const TCHAR* QuickSaveSlot = TEXT("quicksave");

	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	/** Bookmarks the current view. An empty name gets "Bookmark N". Returns the index or INDEX_NONE. */
	int32 AddBookmark(const FString& Name);
	/** Jumps to a bookmarked view (simulation time is unchanged). */
	bool GoToBookmark(int32 Index);
	bool RemoveBookmark(int32 Index);

	const FRueExplorationLog& GetLog() const { return Log; }
	/** Increments whenever bookmarks or discoveries change (UI lists rebuild on change). */
	uint32 GetLogRevision() const { return LogRevision; }

	/** Captures the current state (time, view, selection, log). */
	FRueExplorationState CaptureState() const;
	/** Restores a state all-or-nothing: checks time range and view anchor before changing anything. */
	bool ApplyState(const FRueExplorationState& State, TArray<FString>& OutWarnings, FString* OutError = nullptr);

	bool SaveToSlot(const FString& Slot);
	bool LoadFromSlot(const FString& Slot);

	/** Shows a message in the UI (and the log). */
	void PostMessage(const FString& Text, bool bWarning = false);
	const FString& GetMessage() const { return Message; }
	/** Wall-clock time (FPlatformTime::Seconds) when the message was posted. */
	double GetMessageTimeS() const { return MessageTimeS; }
	bool IsMessageWarning() const { return bMessageWarning; }

	/** A body counts as visited within this many radii of its centre. */
	double DiscoveryRadiusFactor = 10.0;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	ARueExplorerPawn* GetExplorerPawn() const;
	void UpdateDiscoveries();

	FRueExplorationLog Log;
	uint32 LogRevision = 0;
	FString Message;
	double MessageTimeS = -1.0e9;
	bool bMessageWarning = false;
	double NextDiscoveryCheckS = 0.0;
};
