// M7 gate (runtime part): the galaxy view and the scale transitions from a planet to the Local
// Group and back, with object identity, continuity and save/load across scales. Run with
// Tools/test.ps1 -Runtime.

#include "Tests/RueTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Astronomy/RueUnits.h"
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
#include "Rendering/RueGalaxyView.h"
#include "Save/RueExplorationState.h"
#include "Tests/AutomationCommon.h"
#include "Tests/RueAuditScenarioHelpers.h"
#include "UI/RueFormat.h"
#include "UI/SRueMainOverlay.h"

namespace
{
	const TCHAR* GalaxySlot = TEXT("rue_test_galaxy");

	struct FGalaxyContext
	{
		UWorld* World = nullptr;
		ARuePlayerController* Controller = nullptr;
		ARueExplorerPawn* Pawn = nullptr;
		URueUniverseSubsystem* Universe = nullptr;
		ARueGalaxyView* View = nullptr;

		static FGalaxyContext Get()
		{
			FGalaxyContext Context;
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
				Context.Universe = Context.World->GetGameInstance()->GetSubsystem<URueUniverseSubsystem>();
				Context.View = Context.Controller ? Context.Controller->GetGalaxyView() : nullptr;
			}
			return Context;
		}

		bool IsValid() const { return Controller && Pawn && Universe && View; }

		FVector3d CameraPc() const { return Universe->SystemToGalactocentricPc(Pawn->GetCameraPositionM()); }
	};

	FRueObjectId GalaxyId(const TCHAR* Text)
	{
		FRueObjectId Id;
		FRueObjectId::TryParse(Text, Id);
		return Id;
	}

	void DeleteGalaxySlot()
	{
		const FString Path = Rue::Save::SlotPath(GalaxySlot);
		IFileManager::Get().Delete(*Path, false, true, true);
		IFileManager::Get().Delete(*(Path + TEXT(".bak")), false, true, true);
	}

	struct FGalaxyState
	{
		double LastDistanceM = -1.0;
		double LargestIncreaseM = 0.0;
		int32 Samples = 0;
		bool bNonFinite = false;
		double ArrivalDistanceM = 0.0;
		FVector3d CameraPcBefore = FVector3d::ZeroVector;
		FRueObjectId VisitedStar;
		double WaitedS = 0.0;
		/** The view the scenario started from, put back after the galaxy-map round trips, and its camera mode. */
		FRueSavedView StartView;
		ERueCameraMode StartMode = ERueCameraMode::Orbit;
	};

	const TCHAR* CameraModeName(ERueCameraMode Mode)
	{
		return Mode == ERueCameraMode::Orbit ? TEXT("orbit") : (Mode == ERueCameraMode::Free ? TEXT("free") : TEXT("ship"));
	}

	/** What defines a camera view: mode, position and view direction; for the orbit camera also its focus and distance. */
	struct FCameraPose
	{
		ERueCameraMode Mode = ERueCameraMode::Orbit;
		FVector3d PositionM = FVector3d::ZeroVector;
		FVector3d LookDirection = FVector3d::ZeroVector;
		FString FocusId;
		double OrbitDistanceM = 0.0;

		static FCameraPose Of(const ARueExplorerPawn& Pawn)
		{
			FCameraPose Pose;
			Pose.Mode = Pawn.GetCameraMode();
			Pose.PositionM = Pawn.GetCameraPositionM();
			Pose.LookDirection = Pawn.GetViewDirectionDomain().GetSafeNormal();
			Pose.FocusId = Pawn.GetFocusId().ToString();
			Pose.OrbitDistanceM = Pawn.GetOrbitDistanceM();
			return Pose;
		}
	};

	/**
	 * Opens the galaxy map, checks it, closes it: the previous view must come back as the camera mode in effect defines
	 * it, the position and view direction, and for the orbit camera its focus and distance (the free camera uses
	 * neither). Both toggles run in one frame, so the bodies do not move in between: the position comes back to rounding.
	 */
	void GalaxyMapRoundTrip(FAutomationTestBase* Test, const FGalaxyContext& C)
	{
		const FCameraPose Before = FCameraPose::Of(*C.Pawn);
		const TCHAR* Mode = CameraModeName(Before.Mode);
		const FString SelectedBefore = C.Controller->GetSelectedId().ToString();
		C.Controller->ToggleGalaxyMap();
		Test->TestTrue(FString::Printf(TEXT("%s camera: galaxy map on"), Mode), C.Controller->IsGalaxyMap());
		const FVector3d Camera = C.CameraPc();
		Test->TestTrue(Rue::Tests::ValueMessage(*FString::Printf(TEXT("%s camera: 45 kpc from the Galactic centre (pc)"), Mode), Camera.Size(), 45000.0),
			Rue::Tests::NearlyEqualRelative(Camera.Size(), 45000.0, 1.0e-6));
		Test->TestTrue(FString::Printf(TEXT("%s camera: above the north pole"), Mode), Camera.Z > 0.99 * Camera.Size());
		Test->TestEqual(*FString::Printf(TEXT("%s camera: scale band on the map"), Mode), C.Controller->GetScaleBandName(), FString(TEXT("Galaxy")));
		Test->TestEqual(*FString::Printf(TEXT("%s camera: selection kept on the map"), Mode), C.Controller->GetSelectedId().ToString(), SelectedBefore);
		C.Controller->ToggleGalaxyMap();
		Test->TestFalse(FString::Printf(TEXT("%s camera: galaxy map off"), Mode), C.Controller->IsGalaxyMap());

		const FCameraPose After = FCameraPose::Of(*C.Pawn);
		Test->TestEqual(*FString::Printf(TEXT("%s camera: previous camera mode restored"), Mode), FString(CameraModeName(After.Mode)), FString(Mode));
		const double MovedM = (After.PositionM - Before.PositionM).Size();
		Test->TestTrue(FString::Printf(TEXT("%s camera: previous position restored (%.3g m off)"), Mode, MovedM), MovedM < 1.0);
		const double LookCos = After.LookDirection.Dot(Before.LookDirection);
		Test->TestTrue(FString::Printf(TEXT("%s camera: previous view direction restored (cos %.9f)"), Mode, LookCos), LookCos > 0.99999);
		if (Before.Mode == ERueCameraMode::Orbit)
		{
			Test->TestEqual(*FString::Printf(TEXT("%s camera: previous focus restored"), Mode), After.FocusId, Before.FocusId);
			Test->TestTrue(Rue::Tests::ValueMessage(*FString::Printf(TEXT("%s camera: previous orbit distance restored (m)"), Mode), After.OrbitDistanceM, Before.OrbitDistanceM),
				Rue::Tests::NearlyEqualRelative(After.OrbitDistanceM, Before.OrbitDistanceM, 1.0e-9));
		}
		Test->TestEqual(*FString::Printf(TEXT("%s camera: selection kept"), Mode), C.Controller->GetSelectedId().ToString(), SelectedBefore);
	}

	/** Samples the distance to a target each frame until the camera's transition ends. */
	bool TrackApproach(FAutomationTestBase* Test, const TSharedRef<FGalaxyState>& State, const FRueObjectId& Target, double MaxSeconds)
	{
		const FGalaxyContext C = FGalaxyContext::Get();
		FVector3d Position;
		double Radius = 0.0;
		const bool bPlaced = C.Universe->LocateGalaxyObject(Target, Position, Radius);
		if (bPlaced)
		{
			const double Distance = (Position - C.Pawn->GetCameraPositionM()).Size();
			State->bNonFinite |= !FMath::IsFinite(Distance);
			if (State->LastDistanceM >= 0.0)
			{
				State->LargestIncreaseM = FMath::Max(State->LargestIncreaseM, Distance - State->LastDistanceM);
			}
			State->LastDistanceM = Distance;
			++State->Samples;
		}
		State->WaitedS += C.World->GetDeltaSeconds();
		if (C.Pawn->IsTransitioning() && State->WaitedS < MaxSeconds)
		{
			return false;
		}
		Test->TestTrue(TEXT("transition finished in time"), !C.Pawn->IsTransitioning());
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRueGalaxyScenarioTest, "RUE.Runtime.GalaxyScenario",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FRueGalaxyScenarioTest::RunTest(const FString& Parameters)
{
	const FGalaxyContext Context = FGalaxyContext::Get();
	if (!TestTrue(TEXT("game world, controller, galaxy view and universe"), Context.IsValid()))
	{
		return false;
	}
	// Scratch user settings: High quality, whatever the user chose (the star counts below are High's; the bands rebuild
	// if the quality changes, and step 1 waits for them).
	if (!TestTrue(TEXT("scratch user settings (defaults), not the user's file"), Rue::Tests::BeginRuntimeScenario(TEXT("galaxy"))))
	{
		return false;
	}
	const ARueGameMode* GameMode = Cast<ARueGameMode>(Context.World->GetAuthGameMode());
	TestTrue(TEXT("galaxy view spawned by the game mode"), GameMode && GameMode->GetGalaxyView() == Context.View);
	TestNotNull(TEXT("galaxy model"), Context.Universe->GetGalaxyModel());
	DeleteGalaxySlot();
	FAutomationTestBase* Test = this;
	const TSharedRef<FGalaxyState> State = MakeShared<FGalaxyState>();

	// 1) The galaxy view builds its layers and the star bands around the camera (in the background).
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FGalaxyContext C = FGalaxyContext::Get();
		State->WaitedS += C.World->GetDeltaSeconds();
		if (!C.View->IsSettled() && State->WaitedS < 60.0)
		{
			return false;
		}
		Test->TestTrue(TEXT("galaxy view settled"), C.View->IsSettled());
		const FRueGalaxyViewStats& Stats = C.View->GetStats();
		Test->AddInfo(FString::Printf(TEXT("Galaxy view: %d layers, %d star instances, %d particle instances after %.1f s"),
			Stats.Layers, Stats.StarInstances, Stats.ParticleInstances, State->WaitedS));
		Test->TestTrue(TEXT("integrated light and deep-sky particles"), Stats.ParticleInstances > 100000);
		Test->TestTrue(TEXT("deep-sky LOD draws fewer instances than exist"), Stats.DrawnInstances > 0 && Stats.DrawnInstances < Stats.StarInstances + Stats.ParticleInstances);
		Test->TestTrue(TEXT("stars around the Sun"), Stats.StarInstances > 50000 && Stats.StarInstances <= 120000);
		Test->TestTrue(TEXT("deep-sky markers"), C.View->GetMarkers().Num() >= 15);
		Test->TestTrue(TEXT("nearest galaxy star beyond the 1 pc exclusion around the Sun"), C.View->GetNearestStarDistancePc() > 0.99);
		// The scenario starts where the previous one left the camera: in a full -Runtime run the free camera beside
		// ExplorationScenario's Moon lander, below the Moon's mean sphere (ADR-032: a basin counts as near the planet);
		// run alone, the opening orbit view of Earth.
		Test->AddInfo(FString::Printf(TEXT("start: %s camera, focus %s, %.0f m above its mean surface"), CameraModeName(C.Pawn->GetCameraMode()),
			*C.Pawn->GetFocusId().ToString(), C.Pawn->GetAltitudeAboveFocusM()));
		Test->TestEqual(TEXT("scale band at the starting body"), C.Controller->GetScaleBandName(), FString(TEXT("Planet approach")));
		State->WaitedS = 0.0;
		return true;
	}));

	// 2) Galaxy map and back from both cameras: the previous view and the selection are restored. First from the camera
	//    the scenario starts with, then from the other one (orbit and free), whatever the previous scenario left; then the
	//    starting view is put back for the following steps.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FGalaxyContext C = FGalaxyContext::Get();
		State->StartView = C.Pawn->CaptureView();
		State->StartMode = C.Pawn->GetCameraMode();
		GalaxyMapRoundTrip(Test, C);
		C.Pawn->SetCameraMode(State->StartMode == ERueCameraMode::Orbit ? ERueCameraMode::Free : ERueCameraMode::Orbit);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.2f)); // the pawn places the orbit camera on its next tick
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FGalaxyContext C = FGalaxyContext::Get();
		Test->TestTrue(FString::Printf(TEXT("second round trip from the %s camera, the first from the %s camera"), CameraModeName(C.Pawn->GetCameraMode()),
			CameraModeName(State->StartMode)), C.Pawn->GetCameraMode() != State->StartMode);
		GalaxyMapRoundTrip(Test, C);
		FString Error;
		const bool bStartViewBack = C.Pawn->ApplyView(State->StartView, &Error);
		Test->TestTrue(TEXT("starting view put back ") + Error, bStartViewBack);
		return true;
	}));

	// 3) Search Andromeda and fly there from Earth: 2.4e22 m with a log-speed approach, never a jump backwards.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FGalaxyContext C = FGalaxyContext::Get();
		const FRueCatalog* Catalogs[] = { &C.Universe->GetCatalog(), &C.Universe->GetGalaxyCatalog() };
		const TArray<FRueSearchResult> Results = Rue::Search::Run(MakeArrayView(Catalogs), TEXT("Andromeda"), 3);
		if (!Test->TestTrue(TEXT("search finds Andromeda"), !Results.IsEmpty() && Results[0].Id.ToString() == TEXT("m31")))
		{
			return true;
		}
		Test->TestTrue(TEXT("Andromeda selectable"), C.Controller->SelectObject(Results[0].Id));
		C.Controller->FocusOn(Results[0].Id);
		Test->TestTrue(TEXT("transition started"), C.Pawn->IsTransitioning());
		State->LastDistanceM = -1.0;
		State->WaitedS = 0.0;
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		return TrackApproach(Test, State, GalaxyId(TEXT("m31")), 30.0);
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FGalaxyContext C = FGalaxyContext::Get();
		Test->TestFalse(TEXT("finite distances throughout"), State->bNonFinite);
		// At 2.4e22 m the camera position resolves ~4e6 m (double precision): allow 1e-12 of the start distance.
		Test->TestTrue(FString::Printf(TEXT("distance never increased (largest step %.3g m over %d frames)"), State->LargestIncreaseM, State->Samples),
			State->LargestIncreaseM <= 2.5e10 && State->Samples > 10);
		Test->TestEqual(TEXT("focus"), C.Pawn->GetFocusId().ToString(), FString(TEXT("m31")));
		Test->TestEqual(TEXT("selection kept through the scale change"), C.Controller->GetSelectedId().ToString(), FString(TEXT("m31")));
		Test->TestTrue(TEXT("outside the galaxy's visual extent"), C.Pawn->GetAltitudeAboveFocusM() > 0.0);
		Test->TestEqual(TEXT("scale band"), C.Controller->GetScaleBandName(), FString(TEXT("Local Group")));
		State->ArrivalDistanceM = C.Pawn->GetOrbitDistanceM();

		// 4) Save at Andromeda, go home, load: the view is anchored to the deep-sky object.
		Test->TestTrue(TEXT("saved at Andromeda"), C.Controller->SaveToSlot(GalaxySlot));
		Test->TestTrue(TEXT("home"), C.Controller->ReturnToSol());
		Test->TestTrue(TEXT("loaded"), C.Controller->LoadFromSlot(GalaxySlot));
		Test->TestEqual(TEXT("focus restored"), C.Pawn->GetFocusId().ToString(), FString(TEXT("m31")));
		Test->TestTrue(TEXT("distance restored"), Rue::Tests::NearlyEqualRelative(C.Pawn->GetOrbitDistanceM(), State->ArrivalDistanceM, 1.0e-9));
		Test->TestEqual(TEXT("selection restored"), C.Controller->GetSelectedId().ToString(), FString(TEXT("m31")));
		C.Controller->ReturnToSol();
		return true;
	}));

	// 4b) Audit F36: the top bar's distance to a deep-sky focus is measured from the camera. Tab during a fly-to ends the
	//     flight where it is, with the target as the focus while the orbit distance is still that of the body left: the old
	//     top bar printed that orbit distance.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test]()
	{
		const FGalaxyContext C = FGalaxyContext::Get();
		const TSharedPtr<SRueMainOverlay> Overlay = C.Controller->GetOverlayWidget();
		if (!Test->TestTrue(TEXT("overlay"), Overlay.IsValid()))
		{
			return true;
		}
		const FRueObjectId Andromeda = GalaxyId(TEXT("m31"));
		C.Controller->FocusOn(Andromeda);
		C.Pawn->SetCameraMode(ERueCameraMode::Free);
		FVector3d CentreM;
		double RadiusM = 0.0;
		const bool bPlaced = C.Universe->LocateGalaxyObject(Andromeda, CentreM, RadiusM);
		const FString TopBar = Overlay->GetSelectionText().ToString();
		Test->AddInfo(TEXT("top bar after Tab during the flight to Andromeda: ") + TopBar);
		Test->TestEqual(TEXT("Tab during the flight: Andromeda is the focus"), C.Pawn->GetFocusId().ToString(), FString(TEXT("m31")));
		Test->TestTrue(TEXT("top-bar distance measured from the camera"),
			bPlaced && TopBar.EndsWith(TEXT("distance ") + Rue::Format::Distance((CentreM - C.Pawn->GetCameraPositionM()).Size())));
		Test->TestFalse(TEXT("not the orbit distance of the body left"), TopBar.EndsWith(TEXT("distance ") + Rue::Format::Distance(C.Pawn->GetOrbitDistanceM())));
		C.Controller->ReturnToSol();
		return true;
	}));

	// 5) Visit the galaxy star nearest the Sun: same place in the galaxy, new frame; then fly to the star.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FGalaxyContext C = FGalaxyContext::Get();
		TArray<FRueGalaxyStar> Near;
		C.Universe->GetGalaxyModel()->StarsNear(C.Universe->GetGalacticFrame().GetSunPositionPc(), 8.0, Near);
		// The nearest main-sequence star (M11: white dwarfs are Earth-sized; RUE.Runtime.PopulationScenario visits them).
		Near.RemoveAll([](const FRueGalaxyStar& Star) { return Star.Star.IsEvolved(); });
		if (!Test->TestTrue(TEXT("a main-sequence galaxy star within 8 pc of the Sun"), !Near.IsEmpty()))
		{
			return true;
		}
		State->VisitedStar = Near[0].Id;
		State->CameraPcBefore = C.CameraPc();
		Test->TestTrue(TEXT("galaxy star selectable"), C.Controller->SelectObject(State->VisitedStar));
		Test->TestTrue(TEXT("visit"), C.Controller->VisitGalaxyStar(State->VisitedStar, true));
		const double Jump = (C.CameraPc() - State->CameraPcBefore).Size() * Rue::Units::MetersPerParsec;
		Test->TestTrue(FString::Printf(TEXT("camera did not jump across the system switch (%.3g m)"), Jump), Jump < 1.0e6);
		Test->TestTrue(TEXT("galaxy star system active"), C.Universe->GetActiveGalaxyStar().IsSet() && C.Universe->GetActiveGalaxyStar()->Id == State->VisitedStar);
		Test->TestTrue(TEXT("system origin at the star"), (C.Universe->GetActiveSystemOriginPc() - Near[0].PositionPc).Size() < 1.0e-9);
		Test->TestEqual(TEXT("selection moved to the system's star body"), C.Controller->GetSelectedId().ToString(), State->VisitedStar.ToString() + TEXT(".star"));
		Test->TestTrue(TEXT("system catalog holds the generated system"), C.Universe->GetCatalog().NumObjects() >= 1);
		State->LastDistanceM = -1.0;
		State->WaitedS = 0.0;
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FGalaxyContext C = FGalaxyContext::Get();
		State->WaitedS += C.World->GetDeltaSeconds();
		if ((C.Pawn->IsTransitioning() || !C.View->IsSettled()) && State->WaitedS < 60.0)
		{
			return false;
		}
		Test->TestEqual(TEXT("arrived at the visited star"), C.Pawn->GetFocusId().ToString(), State->VisitedStar.ToString() + TEXT(".star"));
		Test->TestEqual(TEXT("scale band"), C.Controller->GetScaleBandName(), FString(TEXT("Stellar system")));
		// The visited star is drawn by the star-system view only: the galaxy bands no longer contain it.
		Test->TestTrue(TEXT("visited star left the galaxy population"), C.View->GetNearestStarId() != State->VisitedStar);

		// 6) Fly home to the Sun: within ~2,000 au the solar system becomes active again on its own.
		Test->TestTrue(TEXT("the Sun is locatable from here"), C.Pawn->CanLocate(C.Universe->GetHomeStarId()));
		C.Controller->FocusOn(C.Universe->GetHomeStarId());
		State->WaitedS = 0.0;
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FGalaxyContext C = FGalaxyContext::Get();
		State->WaitedS += C.World->GetDeltaSeconds();
		if ((C.Pawn->IsTransitioning() || C.Universe->GetActiveProceduralSeed().IsSet()) && State->WaitedS < 30.0)
		{
			return false;
		}
		Test->TestFalse(TEXT("solar system re-entered seamlessly"), C.Universe->GetActiveProceduralSeed().IsSet());
		Test->TestEqual(TEXT("focus on the Sun"), C.Pawn->GetFocusId().ToString(), C.Universe->GetHomeStarId().ToString());
		Test->TestTrue(TEXT("the Sun is a system body again"), C.Universe->GetCatalog().FindById(C.Universe->GetHomeStarId()) != nullptr);
		return true;
	}));

	// 7) "New system" (G, no seed) from the Sun: a random galaxy star within 50 pc, another one the second time, without the
	//    stall of listing every star of the 50 pc sphere (6-9 s before audit F8).
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test]()
	{
		const FGalaxyContext C = FGalaxyContext::Get();
		if (!Test->TestTrue(TEXT("New system: back at the Sun"), C.IsValid() && C.Controller->ReturnToSol()))
		{
			return true;
		}
		const FVector3d FromPc = C.CameraPc();
		double Start = FPlatformTime::Seconds();
		const bool bFirst = C.Controller->GenerateSystem();
		double Seconds = FPlatformTime::Seconds() - Start;
		Test->TestTrue(TEXT("New system without a seed"), bFirst);
		Test->TestTrue(FString::Printf(TEXT("New system took %.3f s (under 2 s)"), Seconds), Seconds < 2.0);
		if (!Test->TestTrue(TEXT("a galaxy star system is active"), C.Universe->GetActiveGalaxyStar().IsSet()))
		{
			return true;
		}
		const FRueGalaxyStar First = C.Universe->GetActiveGalaxyStar().GetValue();
		const double DistancePc = (First.PositionPc - FromPc).Size();
		Test->TestTrue(FString::Printf(TEXT("%s lies within 50 pc of the camera (%.2f pc)"), *First.Id.ToString(), DistancePc), DistancePc <= 50.0);
		Start = FPlatformTime::Seconds();
		const bool bSecond = C.Controller->GenerateSystem();
		Seconds = FPlatformTime::Seconds() - Start;
		Test->TestTrue(TEXT("New system again"), bSecond);
		Test->TestTrue(FString::Printf(TEXT("the second New system took %.3f s (under 2 s)"), Seconds), Seconds < 2.0);
		Test->TestTrue(TEXT("the second pick is another star"), C.Universe->GetActiveGalaxyStar().IsSet() && C.Universe->GetActiveGalaxyStar()->Id != First.Id);
		return true;
	}));

	// Clean up for the following runtime tests.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test]()
	{
		const FGalaxyContext C = FGalaxyContext::Get();
		Test->TestTrue(TEXT("back to Sol"), C.IsValid() && C.Controller->ReturnToSol());
		C.Controller->ClearSelection();
		DeleteGalaxySlot();
		Rue::Tests::EndRuntimeScenario(TEXT("galaxy"));
		return true;
	}));
	return true;
}

#endif
