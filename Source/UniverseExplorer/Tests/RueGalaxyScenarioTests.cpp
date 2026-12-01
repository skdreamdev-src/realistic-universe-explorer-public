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
#include "Rendering/RueGalaxyView.h"
#include "Save/RueExplorationState.h"
#include "Tests/AutomationCommon.h"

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
	};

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
		Test->TestEqual(TEXT("scale band at Earth"), C.Controller->GetScaleBandName(), FString(TEXT("Planet approach")));
		State->WaitedS = 0.0;
		return true;
	}));

	// 2) Galaxy map and back: the view and the selection are restored.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test]()
	{
		const FGalaxyContext C = FGalaxyContext::Get();
		const FRueObjectId Before = C.Controller->GetSelectedId();
		const double DistanceBefore = C.Pawn->GetOrbitDistanceM();
		C.Controller->ToggleGalaxyMap();
		Test->TestTrue(TEXT("galaxy map on"), C.Controller->IsGalaxyMap());
		const FVector3d Camera = C.CameraPc();
		Test->TestTrue(Rue::Tests::ValueMessage(TEXT("45 kpc from the Galactic centre (pc)"), Camera.Size(), 45000.0), Rue::Tests::NearlyEqualRelative(Camera.Size(), 45000.0, 1.0e-6));
		Test->TestTrue(TEXT("above the north pole"), Camera.Z > 0.99 * Camera.Size());
		Test->TestEqual(TEXT("scale band"), C.Controller->GetScaleBandName(), FString(TEXT("Galaxy")));
		Test->TestEqual(TEXT("selection kept"), C.Controller->GetSelectedId().ToString(), Before.ToString());
		C.Controller->ToggleGalaxyMap();
		Test->TestFalse(TEXT("galaxy map off"), C.Controller->IsGalaxyMap());
		Test->TestTrue(TEXT("previous view restored"), Rue::Tests::NearlyEqualRelative(C.Pawn->GetOrbitDistanceM(), DistanceBefore, 1.0e-9));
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

	// Clean up for the following runtime tests.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test]()
	{
		const FGalaxyContext C = FGalaxyContext::Get();
		Test->TestTrue(TEXT("back to Sol"), C.IsValid() && C.Controller->ReturnToSol());
		C.Controller->ClearSelection();
		DeleteGalaxySlot();
		return true;
	}));
	return true;
}

#endif
