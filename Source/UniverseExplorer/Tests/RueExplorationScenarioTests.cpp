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
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Rendering/RueSpacecraftView.h"
#include "Save/RueExplorationState.h"
#include "Simulation/RueSimulationSubsystem.h"
#include "Tests/AutomationCommon.h"
#include "Tests/RueAuditScenarioHelpers.h"
#include "UI/SRueMainOverlay.h"

namespace
{
	const TCHAR* ScenarioSlot = TEXT("rue_test_scenario");
	/** Saved while time runs: the load must start the clock again. */
	const TCHAR* RunningSlot = TEXT("rue_test_running");
	const TCHAR* ShipSlot = TEXT("rue_test_ship");
	const TCHAR* CorruptSlot = TEXT("rue_test_corrupt");

	/**
	 * A discovery dated up to this long (simulation s) after the launch view was recorded counts as made from the opening
	 * view: the discovery log is updated every 0.25 s of real time at the default 1 s/s. A later framing of the same body
	 * (the eclipse framings of 2027 in the scenarios that run before this one) cannot pass for it: first visits are kept.
	 */
	constexpr double LaunchVisitWindowS = 60.0;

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
		double SavedRate = 0.0;
		double SavedDistanceM = 0.0;
		int32 SavedDiscoveries = 0;
		double LandingStartS = 0.0;
		FVector3d LandedBodyFixedM = FVector3d::ZeroVector;
		uint32 InspectorHeaderBuilds = 0;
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
	// Scratch user settings, and the launch view recorded if this is the session's first runtime scenario.
	if (!TestTrue(TEXT("scratch user settings (defaults), not the user's file"), Rue::Tests::BeginRuntimeScenario(TEXT("exploration"))))
	{
		return false;
	}
	const ARueGameMode* GameMode = Cast<ARueGameMode>(Context.World->GetAuthGameMode());
	TestTrue(TEXT("spacecraft view spawned"), GameMode && GameMode->GetSpacecraftView() != nullptr);
	for (const TCHAR* Slot : { ScenarioSlot, RunningSlot, ShipSlot, CorruptSlot })
	{
		DeleteSlot(Slot);
	}
	// Paused time keeps every comparison exact; the scenario does not depend on time flowing.
	Context.Clock->ApplyControl(TEXT("ScenarioPause"), [](FRueSimulationClock& C) { C.Pause(); return ERueClockResult::Ok; });

	FAutomationTestBase* Test = this;
	const TSharedRef<FScenarioState> State = MakeShared<FScenarioState>();

	// 1) Launch: the session opened on Earth, selected and framed by the orbit camera within the discovery range, and the
	//    discovery log recorded Earth, not the Sun, from that view. The runtime scenarios share one session and run in
	//    name order, and the ones before this one frame Earth for eclipses: the launch is checked as the session's first
	//    runtime scenario recorded it (Rue::Tests::SessionLaunchView), not in the current scene. The wait lets the
	//    discovery log catch up when this scenario is the first.
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(0.6f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test]()
	{
		const FScenarioContext C = FScenarioContext::Get();
		const Rue::Tests::FRueLaunchView& Launch = Rue::Tests::SessionLaunchView();
		Test->AddInfo(FString::Printf(TEXT("launch view (recorded by the %s scenario): selected '%s', focus '%s', camera mode %d, %.0f km from the focus"),
			*Launch.RecordedBy, *Launch.SelectedId, *Launch.FocusId, static_cast<int32>(Launch.CameraMode), Launch.OrbitDistanceM / 1000.0));
		Test->TestTrue(TEXT("launch: the opening view was placed before the first runtime scenario"), Launch.bRecorded && Launch.bOpeningViewPlaced);
		Test->TestEqual(TEXT("launch: Earth selected"), Launch.SelectedId, FString(TEXT("earth")));
		Test->TestEqual(TEXT("launch: camera focused on Earth"), Launch.FocusId, FString(TEXT("earth")));
		const double EarthRadiusM = C.RadiusOf(TEXT("earth"));
		Test->TestTrue(FString::Printf(TEXT("launch: orbit camera outside Earth and within its discovery range (%.0f km from its centre)"), Launch.OrbitDistanceM / 1000.0),
			Launch.CameraMode == ERueCameraMode::Orbit && Launch.OrbitDistanceM > EarthRadiusM && Launch.OrbitDistanceM < C.Exploration->DiscoveryRadiusFactor * EarthRadiusM);
		const auto VisitedAtLaunch = [&C, &Launch](const TCHAR* Body)
		{
			const FRueObjectId Id = ScenarioId(Body);
			const FRueDiscovery* Visit = C.Exploration->GetLog().Discoveries.FindByPredicate([&Id](const FRueDiscovery& Discovery) { return Discovery.Id == Id; });
			return Visit && Visit->FirstVisitSecondsSinceJ2000 <= Launch.SimulationSecondsSinceJ2000 + LaunchVisitWindowS;
		};
		Test->TestTrue(TEXT("launch: Earth in the discovery log from the opening view"), VisitedAtLaunch(TEXT("earth")));
		// Regression: the placeholder camera position before the opening shot used to "visit" the Sun.
		Test->TestFalse(TEXT("launch: the Sun is not visited"), VisitedAtLaunch(TEXT("sol")));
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
		// Audit F71: through the OBJECTS list, as a user clicks it: one click selects Mars without flying; a second click on
		// the same row within the double-click time flies there (SRueMainOverlay::ClickListEntry is what a row does).
		const TSharedPtr<SRueMainOverlay> Overlay = C.Controller->GetOverlayWidget();
		if (!Test->TestTrue(TEXT("overlay"), Overlay.IsValid()))
		{
			C.Controller->SelectObject(Results[0].Id);
			C.Controller->FocusOn(Results[0].Id);
			return true;
		}
		const bool bFlyingBefore = C.Pawn->IsTransitioning();
		Overlay->ClickListEntry(Results[0].Id);
		Test->TestEqual(TEXT("a list click selects Mars"), C.Controller->GetSelectedId().ToString(), FString(TEXT("mars")));
		Test->TestTrue(TEXT("a list click alone does not fly"), bFlyingBefore || !C.Pawn->IsTransitioning());
		Overlay->ClickListEntry(Results[0].Id);
		Test->TestTrue(TEXT("a second click on the row flies there"), C.Pawn->IsTransitioning());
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
	// Audit F34: while the selection stays, the inspector's 0.25 s refresh rebuilds only its rows; the header (title,
	// subtitle, action buttons) is kept, so a click whose press and release straddle a refresh is not lost. Slate paints and
	// ticks widgets only in a session that can render (with -nullrhi it skips drawing), so this needs -Runtime -Rendered.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([State]()
	{
		const FScenarioContext C = FScenarioContext::Get();
		const TSharedPtr<SRueMainOverlay> Overlay = C.Controller->GetOverlayWidget();
		State->InspectorHeaderBuilds = Overlay.IsValid() ? Overlay->GetInspectorHeaderBuilds() : 0;
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(1.1f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FScenarioContext C = FScenarioContext::Get();
		const TSharedPtr<SRueMainOverlay> Overlay = C.Controller->GetOverlayWidget();
		if (!FApp::CanEverRender() || !Overlay.IsValid())
		{
			Test->AddInfo(TEXT("Inspector header check skipped: Slate does not tick widgets in a session that cannot render (-nullrhi)."));
			return true;
		}
		Test->TestEqual(TEXT("inspector header kept through four refreshes of its rows (selection unchanged)"),
			static_cast<int32>(Overlay->GetInspectorHeaderBuilds()), static_cast<int32>(State->InspectorHeaderBuilds));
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

	// 4) Save, change everything, load: time, clock rate and pause state, selection, view and log come back exactly. The
	//    clock runs at another rate before the load, so that "paused as saved" and "rate as saved" show the load set them;
	//    no frame passes before the load, so the time stays exact.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FScenarioContext C = FScenarioContext::Get();
		C.Clock->ApplyControl(TEXT("ScenarioRate"), [](FRueSimulationClock& Clock) { return Clock.SetRate(-600.0); }); // still paused
		State->SavedTimeS = C.Time();
		State->SavedRate = C.Clock->GetClock().GetRate();
		State->SavedDistanceM = C.Pawn->GetOrbitDistanceM();
		State->SavedDiscoveries = C.Exploration->GetLog().Discoveries.Num();
		Test->TestTrue(TEXT("save written"), C.Controller->SaveToSlot(ScenarioSlot) && FPaths::FileExists(Rue::Save::SlotPath(ScenarioSlot)));

		C.Clock->ApplyControl(TEXT("ScenarioStep"), [](FRueSimulationClock& Clock) { Clock.Resume(); Clock.SetRate(3600.0); return Clock.Step(10.0 * 86400.0); });
		C.Controller->SelectObject(ScenarioId(TEXT("venus")));
		C.Pawn->SnapToFocus(ScenarioId(TEXT("venus")), 3.0e7, 1.0, 0.1);
		C.Controller->RemoveBookmark(State->BookmarkIndex);
		Test->TestTrue(TEXT("state changed before loading (time, bookmarks, clock running at another rate)"), C.Time() != State->SavedTimeS
			&& C.Exploration->GetLog().Bookmarks.IsEmpty() && !C.Clock->GetClock().IsPaused() && C.Clock->GetClock().GetRate() != State->SavedRate);

		Test->TestTrue(TEXT("load succeeded"), C.Controller->LoadFromSlot(ScenarioSlot));
		Test->TestTrue(TEXT("load: simulation time exact"), C.Time() == State->SavedTimeS);
		Test->TestTrue(TEXT("load: clock paused as saved"), C.Clock->GetClock().IsPaused());
		Test->TestTrue(Rue::Tests::ValueMessage(TEXT("load: clock rate as saved (s/s)"), C.Clock->GetClock().GetRate(), State->SavedRate),
			C.Clock->GetClock().GetRate() == State->SavedRate);
		Test->TestEqual(TEXT("load: selection"), C.Controller->GetSelectedId().ToString(), FString(TEXT("mars")));
		Test->TestEqual(TEXT("load: camera focus"), C.Pawn->GetFocusId().ToString(), FString(TEXT("mars")));
		Test->TestTrue(TEXT("load: camera distance"), C.Pawn->GetOrbitDistanceM() == State->SavedDistanceM);
		Test->TestEqual(TEXT("load: bookmarks"), C.Exploration->GetLog().Bookmarks.Num(), 1);
		Test->TestEqual(TEXT("load: discoveries"), C.Exploration->GetLog().Discoveries.Num(), State->SavedDiscoveries);

		// The other way round: saved while time runs, loaded while paused, the clock runs again. Then paused again for
		// the exact comparisons of the next steps (still no frame in between: the time is unchanged).
		C.Clock->ApplyControl(TEXT("ScenarioRun"), [](FRueSimulationClock& Clock) { Clock.Resume(); return ERueClockResult::Ok; });
		Test->TestTrue(TEXT("save written while time runs"), C.Controller->SaveToSlot(RunningSlot));
		C.Clock->ApplyControl(TEXT("ScenarioPause"), [](FRueSimulationClock& Clock) { Clock.Pause(); return ERueClockResult::Ok; });
		Test->TestTrue(TEXT("running save loaded"), C.Controller->LoadFromSlot(RunningSlot));
		Test->TestFalse(TEXT("load: clock running as saved"), C.Clock->GetClock().IsPaused());
		C.Clock->ApplyControl(TEXT("ScenarioPause"), [](FRueSimulationClock& Clock) { Clock.Pause(); return ERueClockResult::Ok; });
		Test->TestTrue(TEXT("time unchanged by the running save's round trip"), C.Time() == State->SavedTimeS);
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
		for (const TCHAR* Slot : { ScenarioSlot, RunningSlot, ShipSlot, CorruptSlot })
		{
			DeleteSlot(Slot);
		}
		Rue::Tests::EndRuntimeScenario(TEXT("exploration"));
		return true;
	}));
	return true;
}

#endif
