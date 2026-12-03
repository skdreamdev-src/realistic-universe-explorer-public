#include "Exploration/RueExplorationSubsystem.h"

#include "Core/RueClockSubsystem.h"
#include "Core/RueSelectionSubsystem.h"
#include "Core/RueUniverseSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Exploration/RueExplorerPawn.h"
#include "Exploration/RuePlayerController.h"
#include "GameFramework/PlayerController.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Simulation/RueSimulationSubsystem.h"
#include "UniverseExplorer.h"

namespace
{
	constexpr double DiscoveryCheckIntervalS = 0.25;

	double BodyRadiusM(const FRueCelestialBodyRecord& Record)
	{
		return Record.MeanRadiusM.Get(Record.Radii.IsSet() ? Record.Radii->EquatorialAM : 1.0e6);
	}

	/** The active star system, captured before a load or bookmark jump that may switch systems for its checks. */
	struct FRueActiveSystemSnapshot
	{
		TOptional<FRueObjectId> GalaxyStarId;
		TOptional<uint64> Seed;
		uint32 CatalogRevision = 0;
	};

	FRueActiveSystemSnapshot CaptureActiveSystem(const URueUniverseSubsystem& Universe)
	{
		FRueActiveSystemSnapshot Snapshot;
		if (Universe.GetActiveGalaxyStar().IsSet())
		{
			Snapshot.GalaxyStarId = Universe.GetActiveGalaxyStar()->Id;
		}
		Snapshot.Seed = Universe.GetActiveProceduralSeed();
		Snapshot.CatalogRevision = Universe.GetCatalog().GetRevision();
		return Snapshot;
	}

	/**
	 * Undoes a star-system switch made since the snapshot (the catalog changed), so a failed load or jump changes nothing
	 * (ADR-021). Generation is deterministic and the system returns to the same galactic origin, so the camera's
	 * coordinates, its focus and the selection are valid again without a frame shift.
	 */
	void RestoreActiveSystem(URueUniverseSubsystem& Universe, const FRueActiveSystemSnapshot& Snapshot)
	{
		if (Universe.GetCatalog().GetRevision() == Snapshot.CatalogRevision)
		{
			return;
		}
		FString Error;
		const bool bRestored = Snapshot.GalaxyStarId.IsSet() ? Universe.ActivateGalaxyStarSystem(*Snapshot.GalaxyStarId, &Error)
			: (Snapshot.Seed.IsSet() ? Universe.ActivateProceduralSystem(*Snapshot.Seed, &Error) : Universe.ActivateStartupSystem());
		UE_CLOG(!bRestored, LogRue, Warning, TEXT("The star system from before the failed load could not be restored: %s"), *Error);
	}
}

bool URueExplorationSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId URueExplorationSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(URueExplorationSubsystem, STATGROUP_Tickables);
}

ARueExplorerPawn* URueExplorationSubsystem::GetExplorerPawn() const
{
	const APlayerController* Controller = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	return Controller ? Cast<ARueExplorerPawn>(Controller->GetPawn()) : nullptr;
}

void URueExplorationSubsystem::Tick(float DeltaTime)
{
	const double Now = FPlatformTime::Seconds();
	if (Now >= NextDiscoveryCheckS)
	{
		NextDiscoveryCheckS = Now + DiscoveryCheckIntervalS;
		UpdateDiscoveries();
	}
}

void URueExplorationSubsystem::UpdateDiscoveries()
{
	// Before the opening view is placed the camera position is a placeholder; it must not count as a visit.
	const ARuePlayerController* Controller = GetWorld() ? Cast<ARuePlayerController>(GetWorld()->GetFirstPlayerController()) : nullptr;
	if (!Controller || !Controller->HasInitialView())
	{
		return;
	}
	const ARueExplorerPawn* Pawn = GetExplorerPawn();
	URueSimulationSubsystem* Simulation = GetWorld()->GetSubsystem<URueSimulationSubsystem>();
	if (!Pawn || !Simulation)
	{
		return;
	}
	const FVector3d Position = Pawn->IsShipActive() ? Pawn->GetShipPositionM() : Pawn->GetCameraPositionM();
	const FRueEphemeris& Ephemeris = Simulation->GetEphemeris();
	const TArray<FRueBodyState>& States = Simulation->GetStates();
	for (int32 Index = 0; Index < States.Num(); ++Index)
	{
		const FRueCelestialBodyRecord& Record = Ephemeris.GetRecord(Index);
		if ((States[Index].PositionM - Position).Size() < DiscoveryRadiusFactor * BodyRadiusM(Record)
			&& Log.RecordDiscovery(Record.Id, Simulation->GetStatesTime(), FDateTime::UtcNow().ToIso8601()))
		{
			++LogRevision;
			PostMessage(FString::Printf(TEXT("Visited %s - added to the discovery log."), *Record.Name));
		}
	}
}

void URueExplorationSubsystem::PostMessage(const FString& Text, bool bWarning)
{
	Message = Text;
	MessageTimeS = FPlatformTime::Seconds();
	bMessageWarning = bWarning;
	if (bWarning)
	{
		UE_LOG(LogRue, Warning, TEXT("%s"), *Text);
	}
	else
	{
		UE_LOG(LogRue, Display, TEXT("%s"), *Text);
	}
}

int32 URueExplorationSubsystem::AddBookmark(const FString& Name)
{
	const ARueExplorerPawn* Pawn = GetExplorerPawn();
	return Pawn ? AddBookmarkView(Name, Pawn->CaptureView()) : INDEX_NONE;
}

int32 URueExplorationSubsystem::AddBookmarkView(const FString& Name, const FRueSavedView& View)
{
	const URueClockSubsystem* Clock = GetWorld()->GetSubsystem<URueClockSubsystem>();
	if (!Clock)
	{
		return INDEX_NONE;
	}
	FRueBookmark Bookmark;
	Bookmark.Name = Name;
	Bookmark.View = View;
	Bookmark.CreatedAtSecondsSinceJ2000 = Clock->GetClock().GetSecondsSinceJ2000();
	TArray<FString> Errors;
	FRueExplorationState Probe;
	Probe.View = Bookmark.View;
	if (!Rue::Save::Validate(Probe, Errors))
	{
		PostMessage(TEXT("Cannot bookmark this view: ") + Errors[0], true);
		return INDEX_NONE;
	}
	FString Error;
	const int32 Index = Log.AddBookmark(MoveTemp(Bookmark), &Error);
	if (Index == INDEX_NONE)
	{
		PostMessage(Error, true);
		return INDEX_NONE;
	}
	++LogRevision;
	PostMessage(FString::Printf(TEXT("Bookmarked \"%s\"."), *Log.Bookmarks[Index].Name));
	return Index;
}

bool URueExplorationSubsystem::GoToBookmark(int32 Index)
{
	ARueExplorerPawn* Pawn = GetExplorerPawn();
	if (!Pawn || !Log.Bookmarks.IsValidIndex(Index))
	{
		return false;
	}
	FString Error;
	URueUniverseSubsystem* Universe = GetWorld()->GetGameInstance() ? GetWorld()->GetGameInstance()->GetSubsystem<URueUniverseSubsystem>() : nullptr;
	// EnsureObjectLoaded may switch star systems for the anchor: a failed jump switches back, so it changes nothing.
	const FRueActiveSystemSnapshot SystemBefore = Universe ? CaptureActiveSystem(*Universe) : FRueActiveSystemSnapshot();
	auto Fail = [this, Universe, &SystemBefore, Index](const FString& Text)
	{
		if (Universe)
		{
			RestoreActiveSystem(*Universe, SystemBefore);
		}
		PostMessage(FString::Printf(TEXT("Bookmark \"%s\": %s"), *Log.Bookmarks[Index].Name, *Text), true);
		return false;
	};
	if (Universe && !Universe->EnsureObjectLoaded(Log.Bookmarks[Index].View.AnchorId, &Error))
	{
		return Fail(Error);
	}
	if (!Pawn->ApplyView(Log.Bookmarks[Index].View, &Error))
	{
		return Fail(Error);
	}
	PostMessage(FString::Printf(TEXT("Bookmark \"%s\"."), *Log.Bookmarks[Index].Name));
	return true;
}

bool URueExplorationSubsystem::RemoveBookmark(int32 Index)
{
	const FString Name = Log.Bookmarks.IsValidIndex(Index) ? Log.Bookmarks[Index].Name : FString();
	if (!Log.RemoveBookmark(Index))
	{
		return false;
	}
	++LogRevision;
	PostMessage(FString::Printf(TEXT("Removed bookmark \"%s\"."), *Name));
	return true;
}

FRueExplorationState URueExplorationSubsystem::CaptureState() const
{
	FRueExplorationState State;
	State.SavedAtUtc = FDateTime::UtcNow().ToIso8601();
	UWorld* World = GetWorld();
	if (const URueUniverseSubsystem* Universe = World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<URueUniverseSubsystem>() : nullptr)
	{
		for (const FRueCelestialBodyRecord* Record : Universe->GetCatalog().GetAllObjects())
		{
			if (const FRueCatalogDataset* Dataset = Universe->GetCatalog().FindDatasetContaining(Record->Id))
			{
				State.DatasetIds.AddUnique(Dataset->DatasetId);
			}
		}
	}
	if (const URueClockSubsystem* Clock = World->GetSubsystem<URueClockSubsystem>())
	{
		State.SimulationSecondsSinceJ2000 = Clock->GetClock().GetSecondsSinceJ2000();
		State.ClockRate = Clock->GetClock().GetRate();
		State.bClockPaused = Clock->GetClock().IsPaused();
	}
	if (const ARueExplorerPawn* Pawn = GetExplorerPawn())
	{
		State.View = Pawn->CaptureView();
	}
	if (const URueSelectionSubsystem* Selection = World->GetSubsystem<URueSelectionSubsystem>())
	{
		State.SelectedId = Selection->HasSelection() ? Selection->GetSelected() : FRueObjectId();
	}
	State.Log = Log;
	return State;
}

bool URueExplorationSubsystem::ApplyState(const FRueExplorationState& State, TArray<FString>& OutWarnings, FString* OutError)
{
	auto Fail = [OutError](const FString& Text)
	{
		if (OutError)
		{
			*OutError = Text;
		}
		return false;
	};
	UWorld* World = GetWorld();
	URueClockSubsystem* Clock = World->GetSubsystem<URueClockSubsystem>();
	URueSimulationSubsystem* Simulation = World->GetSubsystem<URueSimulationSubsystem>();
	URueSelectionSubsystem* Selection = World->GetSubsystem<URueSelectionSubsystem>();
	ARueExplorerPawn* Pawn = GetExplorerPawn();
	URueUniverseSubsystem* Universe = World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<URueUniverseSubsystem>() : nullptr;
	if (!Clock || !Simulation || !Selection || !Pawn || !Universe)
	{
		return Fail(TEXT("The game world is not ready."));
	}

	// 1) Checks before changing anything.
	TArray<FString> Errors;
	if (!Rue::Save::Validate(State, Errors))
	{
		return Fail(Errors[0]);
	}
	const FRueClockConfig& Config = Clock->GetClock().GetConfig();
	if (State.SimulationSecondsSinceJ2000 < Config.MinSecondsSinceJ2000 || State.SimulationSecondsSinceJ2000 > Config.MaxSecondsSinceJ2000)
	{
		return Fail(TEXT("The saved simulation time is outside the supported range."));
	}
	// The save may belong to another star system: procedural systems are regenerated from the seed in their IDs (M6),
	// galaxy-star systems from their star ID (M7). The saved system comes first, so a view anchored to a deep-sky
	// object or a galaxy star is restored in the right system. The anchor can only be checked in that system: when a
	// check fails after a switch, the previous system is restored, so a rejected load still changes nothing.
	const FRueActiveSystemSnapshot SystemBefore = CaptureActiveSystem(*Universe);
	auto FailAndRestore = [&Fail, Universe, &SystemBefore](const FString& Text)
	{
		RestoreActiveSystem(*Universe, SystemBefore);
		return Fail(Text);
	};
	FString SystemError;
	if (!State.DatasetIds.IsEmpty() && !Universe->GetCatalog().FindDataset(State.DatasetIds[0]) && !Universe->EnsureDatasetLoaded(State.DatasetIds[0], &SystemError))
	{
		return FailAndRestore(SystemError);
	}
	auto AnchorAvailable = [&]()
	{
		return Simulation->GetEphemeris().FindIndex(State.View.AnchorId) != INDEX_NONE || Universe->IsKnownObject(State.View.AnchorId);
	};
	if (!AnchorAvailable() && !Universe->EnsureObjectLoaded(State.View.AnchorId, &SystemError))
	{
		return FailAndRestore(SystemError);
	}
	if (!AnchorAvailable())
	{
		return FailAndRestore(FString::Printf(TEXT("The saved view is anchored to '%s', which is not in the loaded catalog."), *State.View.AnchorId.ToString()));
	}
	for (const FRueObjectId& Dataset : State.DatasetIds)
	{
		if (!Universe->GetCatalog().FindDataset(Dataset))
		{
			OutWarnings.Add(FString::Printf(TEXT("Dataset '%s' from the save is not loaded."), *Dataset.ToString()));
		}
	}

	// 2) Clock. The range was checked, so setting the time cannot be rejected.
	const double Time = State.SimulationSecondsSinceJ2000;
	if (Clock->ApplyControl(TEXT("LoadTime"), [Time](FRueSimulationClock& C) { return C.SetSecondsSinceJ2000(Time); }) != ERueClockResult::Ok)
	{
		return FailAndRestore(TEXT("The clock rejected the saved time."));
	}
	const double Rate = State.ClockRate;
	if (Clock->ApplyControl(TEXT("LoadRate"), [Rate](FRueSimulationClock& C) { return C.SetRate(Rate); }) != ERueClockResult::Ok)
	{
		OutWarnings.Add(FString::Printf(TEXT("Saved rate %g is outside the supported range; the current rate is kept."), Rate));
	}
	const bool bPaused = State.bClockPaused;
	Clock->ApplyControl(TEXT("LoadPause"), [bPaused](FRueSimulationClock& C) { bPaused ? C.Pause() : C.Resume(); return ERueClockResult::Ok; });

	// 3) View, evaluated at the restored time (the anchor was checked above).
	FString ViewError;
	if (!Pawn->ApplyView(State.View, &ViewError))
	{
		OutWarnings.Add(ViewError);
	}

	// 4) Selection.
	if (!State.SelectedId.IsValid())
	{
		Selection->ClearSelection();
	}
	else
	{
		FString SelectError;
		if (!Selection->Select(State.SelectedId, &SelectError))
		{
			Selection->ClearSelection();
			OutWarnings.Add(FString::Printf(TEXT("Saved selection '%s' is not available: %s"), *State.SelectedId.ToString(), *SelectError));
		}
	}

	// 5) Log (entries for objects that are not loaded are kept: they are history).
	Log = State.Log;
	++LogRevision;
	return true;
}

bool URueExplorationSubsystem::SaveToSlot(const FString& Slot)
{
	if (!Rue::Save::IsValidSlotName(Slot))
	{
		PostMessage(FString::Printf(TEXT("Invalid save slot name '%s' (use letters, digits, '-' and '_', up to 32)."), *Slot), true);
		return false;
	}
	const FRueExplorationState State = CaptureState();
	TArray<FString> Errors;
	if (!Rue::Save::Validate(State, Errors))
	{
		PostMessage(TEXT("Nothing saved: ") + Errors[0], true);
		return false;
	}
	FString Error;
	const FString Path = Rue::Save::SlotPath(Slot);
	if (!Rue::Save::WriteFileAtomic(Path, Rue::Save::ToJson(State), &Error))
	{
		PostMessage(TEXT("Save failed: ") + Error, true);
		return false;
	}
	PostMessage(FString::Printf(TEXT("Saved \"%s\" (%s)."), *Slot, *FRueSimulationClock::FormatTdbCalendar(State.SimulationSecondsSinceJ2000)));
	return true;
}

bool URueExplorationSubsystem::LoadFromSlot(const FString& Slot)
{
	if (!Rue::Save::IsValidSlotName(Slot))
	{
		PostMessage(FString::Printf(TEXT("Invalid save slot name '%s'."), *Slot), true);
		return false;
	}
	const FString Path = Rue::Save::SlotPath(Slot);
	FString Text;
	if (!FPaths::FileExists(Path) || !FFileHelper::LoadFileToString(Text, *Path))
	{
		PostMessage(FString::Printf(TEXT("No save named \"%s\" yet."), *Slot), true);
		return false;
	}
	FRueExplorationState State;
	TArray<FString> Errors, Warnings;
	if (!Rue::Save::FromJson(Text, State, Errors, &Warnings))
	{
		for (const FString& Line : Errors)
		{
			UE_LOG(LogRue, Warning, TEXT("Load %s: %s"), *Slot, *Line);
		}
		PostMessage(FString::Printf(TEXT("Save \"%s\" is invalid and was not loaded: %s%s"), *Slot, *Errors[0],
			Errors.Num() > 1 ? *FString::Printf(TEXT(" (+%d more in the log)"), Errors.Num() - 1) : TEXT("")), true);
		return false;
	}
	FString Error;
	if (!ApplyState(State, Warnings, &Error))
	{
		PostMessage(FString::Printf(TEXT("Save \"%s\" was not loaded: %s"), *Slot, *Error), true);
		return false;
	}
	for (const FString& Line : Warnings)
	{
		UE_LOG(LogRue, Warning, TEXT("Load %s: %s"), *Slot, *Line);
	}
	PostMessage(FString::Printf(TEXT("Loaded \"%s\" (%s)%s."), *Slot, *FRueSimulationClock::FormatTdbCalendar(State.SimulationSecondsSinceJ2000),
		Warnings.IsEmpty() ? TEXT("") : *FString::Printf(TEXT(" with %d warning(s), see the log"), Warnings.Num())), !Warnings.IsEmpty());
	return true;
}
