// M5 gate: end-to-end exploration scenario in a game session (ClientContext), see TEST_PLAN.md
// "Runtime acceptance scenarios". Run with Tools/test.ps1 -Runtime.

#include "Tests/RueTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Core/RueClockSubsystem.h"
#include "Core/RueGameMode.h"
#include "Core/RueSelectionSubsystem.h"
#include "Core/RueUniverseSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Exploration/RueExplorationSubsystem.h"
#include "Exploration/RueExplorerPawn.h"
#include "Exploration/RuePlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/FileHelper.h"
#include "Rendering/RueSpacecraftView.h"
#include "Save/RueExplorationState.h"
#include "Simulation/RueSimulationSubsystem.h"
#include "Tests/AutomationCommon.h"

namespace
{
	const TCHAR* ScenarioSlot = TEXT("rue_test_scenario");
	const TCHAR* ShipSlot = TEXT("rue_test_ship");
	const TCHAR* CorruptSlot = TEXT("rue_test_corrupt");

	FRueObjectId ScenarioId(const TCHAR* Text)
	{
		FRueObjectId Id;
		FRueObjectId::TryParse(Text, Id);
		return Id;
	}

	/** Everything the steps need, fetched fresh in each step (nothing is cached across frames). */
	struct FScenarioContext
	{
		UWorld* World = nullptr;
		ARuePlayerController* Controller = nullptr;
		ARueExplorerPawn* Pawn = nullptr;
		URueExplorationSubsystem* Exploration = nullptr;
		URueClockSubsystem* Clock = nullptr;
		URueSimulationSubsystem* Simulation = nullptr;

		static FScenarioContext Get()
		{
			FScenarioContext Context;
			for (const FWorldContext& WorldContext : GEngine->GetWorldContexts())
			{
				if (WorldContext.WorldType == EWorldType::Game && WorldContext.World())
				{
					Context.World = WorldContext.World();
				}
			}
			if (Context.World)
			{
				Context.Controller = Cast<ARuePlayerController>(Context.World->GetFirstPlayerController());
				Context.Pawn = Context.Controller ? Context.Controller->GetExplorerPawn() : nullptr;
				Context.Exploration = Context.World->GetSubsystem<URueExplorationSubsystem>();
				Context.Clock = Context.World->GetSubsystem<URueClockSubsystem>();
				Context.Simulation = Context.World->GetSubsystem<URueSimulationSubsystem>();
			}
			return Context;
		}

		bool IsValid() const { return Controller && Pawn && Exploration && Clock && Simulation; }

		double Time() const { return Clock->GetClock().GetSecondsSinceJ2000(); }

		double RadiusOf(const TCHAR* Id) const
		{
			const FRueEphemeris& Ephemeris = Simulation->GetEphemeris();
			const int32 Index = Ephemeris.FindIndex(ScenarioId(Id));
			return Index == INDEX_NONE ? 0.0 : Ephemeris.GetRecord(Index).MeanRadiusM.Get(0.0);
		}

		double DistanceTo(const TCHAR* Id) const
		{
			const FRueBodyState* State = Simulation->FindState(ScenarioId(Id));
			return State ? (State->PositionM - Pawn->GetCameraPositionM()).Size() : -1.0;
		}
	};

	struct FScenarioState
	{
		double LastDistanceM = -1.0;
		double LargestIncreaseM = 0.0;
		int32 Samples = 0;
		int32 BookmarkIndex = INDEX_NONE;
		double SavedTimeS = 0.0;
		double SavedDistanceM = 0.0;
		int32 SavedDiscoveries = 0;
		double LandingStartS = 0.0;
		FVector3d LandedBodyFixedM = FVector3d::ZeroVector;
	};

	void DeleteSlot(const TCHAR* Slot)
	{
		const FString Path = Rue::Save::SlotPath(Slot);
		IFileManager::Get().Delete(*Path, false, true, true);
		IFileManager::Get().Delete(*(Path + TEXT(".bak")), false, true, true);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRueExplorationScenarioTest, "RUE.Runtime.ExplorationScenario",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FRueExplorationScenarioTest::RunTest(const FString& Parameters)
{
	const FScenarioContext Context = FScenarioContext::Get();
	if (!TestNotNull(TEXT("game world"), Context.World) || !TestTrue(TEXT("controller, pawn and subsystems"), Context.IsValid()))
	{
		return false;
	}
	const ARueGameMode* GameMode = Cast<ARueGameMode>(Context.World->GetAuthGameMode());
	TestTrue(TEXT("spacecraft view spawned"), GameMode && GameMode->GetSpacecraftView() != nullptr);
	for (const TCHAR* Slot : { ScenarioSlot, ShipSlot, CorruptSlot })
	{
		DeleteSlot(Slot);
	}
	// Paused time keeps every comparison exact; the scenario does not depend on time flowing.
	Context.Clock->ApplyControl(TEXT("ScenarioPause"), [](FRueSimulationClock& C) { C.Pause(); return ERueClockResult::Ok; });

	FAutomationTestBase* Test = this;
	const TSharedRef<FScenarioState> State = MakeShared<FScenarioState>();

	// 1) Launch: the initial scene shows Earth, selected, and the discovery log records it.
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(0.6f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test]()
	{
		const FScenarioContext C = FScenarioContext::Get();
		Test->TestEqual(TEXT("launch: Earth selected"), C.Controller->GetSelectedId().ToString(), FString(TEXT("earth")));
		Test->TestEqual(TEXT("launch: camera focused on Earth"), C.Pawn->GetFocusId().ToString(), FString(TEXT("earth")));
		Test->TestTrue(TEXT("launch: Earth in the discovery log"), C.Exploration->GetLog().HasDiscovered(ScenarioId(TEXT("earth"))));
		// Regression: the placeholder camera position before the opening shot used to "visit" the Sun.
		Test->TestFalse(TEXT("launch: the Sun is not visited"), C.Exploration->GetLog().HasDiscovered(ScenarioId(TEXT("sol"))));
		return true;
	}));

	// 2) Search for Mars and fly there; the distance to the target must shrink monotonically (no coordinate jumps).
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test]()
	{
		const FScenarioContext C = FScenarioContext::Get();
		const URueUniverseSubsystem* Universe = C.World->GetGameInstance()->GetSubsystem<URueUniverseSubsystem>();
		const TArray<FRueSearchResult> Results = Rue::Search::Run(Universe->GetCatalog(), TEXT("Mars"), 3);
		if (!Test->TestTrue(TEXT("search finds Mars"), !Results.IsEmpty() && Results[0].Id == ScenarioId(TEXT("mars"))))
		{
			return true;
		}
		C.Controller->SelectObject(Results[0].Id);
		C.Controller->FocusOn(Results[0].Id);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FScenarioContext C = FScenarioContext::Get();
		const double Distance = C.DistanceTo(TEXT("mars"));
		if (State->LastDistanceM >= 0.0)
		{
			State->LargestIncreaseM = FMath::Max(State->LargestIncreaseM, Distance - State->LastDistanceM);
		}
		State->LastDistanceM = Distance;
		++State->Samples;
		if (C.Pawn->IsTransitioning())
		{
			return false;
		}
		Test->TestEqual(TEXT("arrived at Mars"), C.Pawn->GetFocusId().ToString(), FString(TEXT("mars")));
		Test->TestTrue(FString::Printf(TEXT("approach is monotonic over %d frames (largest increase %.3g m)"), State->Samples, State->LargestIncreaseM),
			State->Samples > 10 && State->LargestIncreaseM <= 1.0e-6 * C.DistanceTo(TEXT("mars")) + 1.0);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(0.6f));

	// 3) Discovery log, system map round trip (selection identity kept), bookmark round trip.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FScenarioContext C = FScenarioContext::Get();
		Test->TestTrue(TEXT("Mars added to the discovery log on arrival"), C.Exploration->GetLog().HasDiscovered(ScenarioId(TEXT("mars"))));

		const double DistanceBefore = C.Pawn->GetOrbitDistanceM();
		C.Controller->ToggleMapView();
		Test->TestTrue(TEXT("map: active"), C.Controller->IsMapView());
		Test->TestEqual(TEXT("map: selection kept"), C.Controller->GetSelectedId().ToString(), FString(TEXT("mars")));
		Test->TestEqual(TEXT("map: centred on the Sun"), C.Pawn->GetFocusId().ToString(), FString(TEXT("sol")));
		Test->TestTrue(TEXT("map: frames the whole system (> 10 au)"), C.Pawn->GetOrbitDistanceM() > 1.5e12);
		C.Controller->ToggleMapView();
		Test->TestFalse(TEXT("3D view restored"), C.Controller->IsMapView());
		Test->TestEqual(TEXT("3D view: focus restored"), C.Pawn->GetFocusId().ToString(), FString(TEXT("mars")));
		Test->TestTrue(TEXT("3D view: distance restored"), FMath::IsNearlyEqual(C.Pawn->GetOrbitDistanceM(), DistanceBefore, 1.0e-6 * DistanceBefore));
		Test->TestEqual(TEXT("3D view: selection kept"), C.Controller->GetSelectedId().ToString(), FString(TEXT("mars")));

		State->BookmarkIndex = C.Controller->AddBookmark(TEXT("Scenario Mars"));
		if (!Test->TestTrue(TEXT("bookmark added"), State->BookmarkIndex != INDEX_NONE))
		{
			return true;
		}
		C.Pawn->SnapToFocus(ScenarioId(TEXT("jupiter")), 5.0e8, 0.0, 0.2);
		C.Controller->GoToBookmark(State->BookmarkIndex);
		Test->TestEqual(TEXT("bookmark: back at Mars"), C.Pawn->GetFocusId().ToString(), FString(TEXT("mars")));
		Test->TestTrue(TEXT("bookmark: same distance"), FMath::IsNearlyEqual(C.Pawn->GetOrbitDistanceM(), DistanceBefore, 1.0e-6 * DistanceBefore));
		return true;
	}));

	// 4) Save, change everything, load: time, selection, view and log come back exactly.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FScenarioContext C = FScenarioContext::Get();
		State->SavedTimeS = C.Time();
		State->SavedDistanceM = C.Pawn->GetOrbitDistanceM();
		State->SavedDiscoveries = C.Exploration->GetLog().Discoveries.Num();
		Test->TestTrue(TEXT("save written"), C.Controller->SaveToSlot(ScenarioSlot) && FPaths::FileExists(Rue::Save::SlotPath(ScenarioSlot)));

		C.Clock->ApplyControl(TEXT("ScenarioStep"), [](FRueSimulationClock& Clock) { return Clock.Step(10.0 * 86400.0); });
		C.Controller->SelectObject(ScenarioId(TEXT("venus")));
		C.Pawn->SnapToFocus(ScenarioId(TEXT("venus")), 3.0e7, 1.0, 0.1);
		C.Controller->RemoveBookmark(State->BookmarkIndex);
		Test->TestTrue(TEXT("state changed before loading"), C.Time() != State->SavedTimeS && C.Exploration->GetLog().Bookmarks.IsEmpty());

		Test->TestTrue(TEXT("load succeeded"), C.Controller->LoadFromSlot(ScenarioSlot));
		Test->TestTrue(TEXT("load: simulation time exact"), C.Time() == State->SavedTimeS);
		Test->TestTrue(TEXT("load: clock paused as saved"), C.Clock->GetClock().IsPaused());
		Test->TestEqual(TEXT("load: selection"), C.Controller->GetSelectedId().ToString(), FString(TEXT("mars")));
		Test->TestEqual(TEXT("load: camera focus"), C.Pawn->GetFocusId().ToString(), FString(TEXT("mars")));
		Test->TestTrue(TEXT("load: camera distance"), C.Pawn->GetOrbitDistanceM() == State->SavedDistanceM);
		Test->TestEqual(TEXT("load: bookmarks"), C.Exploration->GetLog().Bookmarks.Num(), 1);
		Test->TestEqual(TEXT("load: discoveries"), C.Exploration->GetLog().Discoveries.Num(), State->SavedDiscoveries);
		return true;
	}));

	// 5) A corrupt save is rejected and changes nothing.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FScenarioContext C = FScenarioContext::Get();
		FFileHelper::SaveStringToFile(TEXT("{ \"schema\": \"rue.exploration-state\", \"schemaVersion\": 1, \"clock\": "), *Rue::Save::SlotPath(CorruptSlot));
		Test->AddExpectedMessage(CorruptSlot, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0, false);
		Test->TestFalse(TEXT("corrupt save rejected"), C.Controller->LoadFromSlot(CorruptSlot));
		Test->TestTrue(TEXT("time unchanged after the rejected load"), C.Time() == State->SavedTimeS);
		Test->TestEqual(TEXT("selection unchanged after the rejected load"), C.Controller->GetSelectedId().ToString(), FString(TEXT("mars")));
		Test->TestTrue(TEXT("the UI shows a warning"), C.Exploration->IsMessageWarning());
		return true;
	}));

	// 6) Spacecraft: 300 m above the Moon's north pole, the landing autopilot touches down gently (RUE-016).
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FScenarioContext C = FScenarioContext::Get();
		FRueSavedView View;
		View.Mode = ERueSavedViewMode::Ship;
		View.AnchorId = ScenarioId(TEXT("moon"));
		View.OffsetFromAnchorM = FVector3d(0.0, 0.0, C.RadiusOf(TEXT("moon")) + 300.0);
		View.LookDirection = FVector3d(1.0, 0.0, 0.0);
		FString Error;
		const bool bPlaced = C.Pawn->ApplyView(View, &Error);
		Test->TestTrue(TEXT("ship placed: ") + Error, bPlaced);
		Test->TestTrue(TEXT("ship active"), C.Pawn->IsShipActive());
		Test->TestEqual(TEXT("ship reference body"), C.Pawn->GetShipReferenceId().ToString(), FString(TEXT("moon")));
		C.Controller->ToggleLanding();
		Test->TestTrue(TEXT("landing autopilot engaged"), C.Pawn->GetShipState().Phase == ERueShipPhase::Landing);
		State->LandingStartS = FPlatformTime::Seconds();
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FScenarioContext C = FScenarioContext::Get();
		const bool bLanded = C.Pawn->GetShipState().Phase == ERueShipPhase::Landed;
		const double Elapsed = FPlatformTime::Seconds() - State->LandingStartS;
		if (!bLanded && Elapsed < 60.0)
		{
			return false;
		}
		Test->TestTrue(FString::Printf(TEXT("landed on the Moon after %.1f s"), Elapsed), bLanded);
		double Ground = 0.0;
		FString Model;
		if (C.Pawn->GetShipGroundElevation(Ground, Model))
		{
			Test->AddInfo(FString::Printf(TEXT("Moon landing: ground %.0f m above the datum (%s)"), Ground, *Model));
		}
		Test->TestTrue(FString::Printf(TEXT("gentle touchdown (%.2f m/s)"), C.Pawn->GetShipState().LastTouchdownSpeedMPerS), C.Pawn->GetShipState().LastTouchdownSpeedMPerS <= 3.0);
		Test->TestTrue(FString::Printf(TEXT("resting on the gear (%.3f m)"), C.Pawn->GetShipAltitudeM()), FMath::Abs(C.Pawn->GetShipAltitudeM() - FRueFlightTuning().ClearanceM) < 0.01);
		const ARueGameMode* Mode = Cast<ARueGameMode>(C.World->GetAuthGameMode());
		Test->TestTrue(TEXT("ship mesh shown"), Mode && Mode->GetSpacecraftView() && Mode->GetSpacecraftView()->IsShipVisible());
		Test->TestTrue(TEXT("Moon added to the discovery log"), C.Exploration->GetLog().HasDiscovered(ScenarioId(TEXT("moon"))));
		State->LandedBodyFixedM = C.Pawn->GetShipState().LandedBodyFixedM;
		return true;
	}));

	// 7) Save while landed, take off, load: the ship is back on the surface at the same spot.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FScenarioContext C = FScenarioContext::Get();
		Test->TestTrue(TEXT("ship save written"), C.Controller->SaveToSlot(ShipSlot));
		C.Controller->ToggleLanding();
		Test->TestTrue(TEXT("lifted off"), C.Pawn->GetShipState().Phase == ERueShipPhase::Flying);
		Test->TestTrue(TEXT("ship save loaded"), C.Controller->LoadFromSlot(ShipSlot));
		Test->TestTrue(TEXT("landed again after loading"), C.Pawn->IsShipActive() && C.Pawn->GetShipState().Phase == ERueShipPhase::Landed);
		Test->TestTrue(TEXT("same landing spot (body-fixed)"), C.Pawn->GetShipState().LandedBodyFixedM == State->LandedBodyFixedM);
		return true;
	}));

	// Clean up for the following runtime tests.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([]()
	{
		const FScenarioContext C = FScenarioContext::Get();
		if (C.IsValid())
		{
			if (C.Pawn->IsShipActive())
			{
				C.Controller->ToggleShip();
			}
			C.Controller->SelectObject(ScenarioId(TEXT("earth")));
			C.Clock->ApplyControl(TEXT("ScenarioRestore"), [](FRueSimulationClock& Clock) { Clock.Resume(); return Clock.SetRate(1.0); });
		}
		for (const TCHAR* Slot : { ScenarioSlot, ShipSlot, CorruptSlot })
		{
			DeleteSlot(Slot);
		}
		return true;
	}));
	return true;
}

#endif
