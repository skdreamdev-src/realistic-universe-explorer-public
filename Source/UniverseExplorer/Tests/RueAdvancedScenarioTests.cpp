// M8 gate (runtime part): the advanced-simulation features in a real game session: the gravity
// mode switch (and catching up after a long jump), eclipses (Go, framing and the renderer's shadow
// occluder), the fictional station and the real night sky. Run with Tools/test.ps1 -Runtime.

#include "Tests/RueTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Core/RueClockSubsystem.h"
#include "Core/RueUniverseSubsystem.h"
#include "Core/RueUserSettings.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Exploration/RueExplorerPawn.h"
#include "Exploration/RuePlayerController.h"
#include "Misc/FileHelper.h"
#include "Rendering/RueGalaxyView.h"
#include "Rendering/RueSystemView.h"
#include "Simulation/RueEclipses.h"
#include "Simulation/RueSimulationSubsystem.h"
#include "Tests/AutomationCommon.h"
#include "Tests/RueAuditScenarioHelpers.h"

namespace
{
	struct FAdvancedContext
	{
		UWorld* World = nullptr;
		ARuePlayerController* Controller = nullptr;
		ARueExplorerPawn* Pawn = nullptr;
		URueUniverseSubsystem* Universe = nullptr;
		URueSimulationSubsystem* Simulation = nullptr;
		URueClockSubsystem* Clock = nullptr;
		ARueSystemView* SystemView = nullptr;
		ARueGalaxyView* GalaxyView = nullptr;

		static FAdvancedContext Get()
		{
			FAdvancedContext Context;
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
				Context.Simulation = Context.World->GetSubsystem<URueSimulationSubsystem>();
				Context.Clock = Context.World->GetSubsystem<URueClockSubsystem>();
				Context.SystemView = Context.Controller ? Context.Controller->GetSystemView() : nullptr;
				Context.GalaxyView = Context.Controller ? Context.Controller->GetGalaxyView() : nullptr;
			}
			return Context;
		}

		bool IsValid() const { return Controller && Pawn && Universe && Simulation && Clock && SystemView && GalaxyView; }

		const FRueBodyPlacement* Placement(const TCHAR* Id) const
		{
			return SystemView->GetPlacements().FindByPredicate([Id](const FRueBodyPlacement& P) { return P.Id.ToString() == Id; });
		}
	};

	FRueObjectId Oid(const TCHAR* Text)
	{
		FRueObjectId Id;
		FRueObjectId::TryParse(Text, Id);
		return Id;
	}

	struct FAdvancedState
	{
		double WaitedS = 0.0;
		int32 Frames = 0;
		double StartTimeS = 0.0;
		FVector3d KeplerEarthM = FVector3d::ZeroVector;
		FRueEclipse Solar;
		FRueEclipse Lunar;
		/** Clock time right after Go on the solar eclipse. */
		double GoTimeS = 0.0;
	};

	/** Pauses the clock at a time (the steps compare states at exact times). */
	void SetTime(const FAdvancedContext& C, double Seconds)
	{
		C.Clock->ApplyControl(TEXT("TestTime"), [Seconds](FRueSimulationClock& Clock) { Clock.Pause(); return Clock.SetSecondsSinceJ2000(Seconds); });
	}

	/**
	 * Lets time run before Go: every step before an eclipse ends paused (SetTime), which would satisfy "Go pauses"
	 * whatever Go did.
	 */
	void RunClock(const FAdvancedContext& C, double Rate)
	{
		C.Clock->ApplyControl(TEXT("TestRun"), [Rate](FRueSimulationClock& Clock) { Clock.Resume(); return Clock.SetRate(Rate); });
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRueAdvancedScenarioTest, "RUE.Runtime.AdvancedScenario",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FRueAdvancedScenarioTest::RunTest(const FString& Parameters)
{
	const FAdvancedContext Context = FAdvancedContext::Get();
	if (!TestTrue(TEXT("game world, controller, views and subsystems"), Context.IsValid()))
	{
		return false;
	}
	// Scratch user settings (Kepler gravity by default; the gravity toggles below are saved there, not in the user's file).
	if (!TestTrue(TEXT("scratch user settings (defaults), not the user's file"), Rue::Tests::BeginRuntimeScenario(TEXT("advanced"))))
	{
		return false;
	}
	FAutomationTestBase* Test = this;
	const TSharedRef<FAdvancedState> State = MakeShared<FAdvancedState>();
	State->StartTimeS = Context.Clock->GetClock().GetSecondsSinceJ2000();
	TestTrue(TEXT("leap-second table loaded (UTC display)"), Context.Universe->GetLeapSeconds().IsValid());
	TestTrue(TEXT("Moon table bound for eclipses"), Context.Simulation->GetEclipseSource().IsValid());
	TestTrue(TEXT("N-body available for the solar system"), Context.Simulation->IsNBodyAvailable());

	// 1) Gravity mode: N-body states replace the planets' Kepler orbits (Earth moves by thousands of km:
	//    the true Earth instead of the Earth-Moon barycentre, plus the Kepler model's own error).
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FAdvancedContext C = FAdvancedContext::Get();
		SetTime(C, State->StartTimeS);
		State->KeplerEarthM = C.Simulation->FindState(Oid(TEXT("earth")))->PositionM;
		Test->TestEqual(TEXT("Kepler by default"), static_cast<int32>(C.Simulation->GetGravityMode()), static_cast<int32>(ERueGravityMode::Kepler));
		C.Controller->ToggleGravityMode();
		Test->TestEqual(TEXT("N-body selected"), static_cast<int32>(C.Simulation->GetGravityMode()), static_cast<int32>(ERueGravityMode::NBody));
		// The gravity mode is a user setting: the toggle is saved, to the scenario's scratch file and never the user's.
		const URueUserSettingsSubsystem* Settings = C.World->GetGameInstance()->GetSubsystem<URueUserSettingsSubsystem>();
		const FString ScratchPath = Rue::Tests::ScratchUserSettingsPath(TEXT("advanced"));
		Test->TestEqual(TEXT("the gravity toggle is saved to the scenario's scratch settings file"), Settings ? Settings->GetFilePath() : FString(), ScratchPath);
		FString ScratchText;
		FRueUserSettings Saved;
		TArray<FString> Warnings;
		Test->TestTrue(TEXT("the scratch settings file holds N-body gravity"), FFileHelper::LoadFileToString(ScratchText, *ScratchPath)
			&& FRueUserSettings::ParseJson(ScratchText, Saved, Warnings) && Saved.bNBodyGravity);
		State->WaitedS = 0.0;
		State->Frames = 0;
		return true;
	}));
	// The first evaluation integrates ~27 years from J2000 within the per-frame budget.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FAdvancedContext C = FAdvancedContext::Get();
		C.Simulation->GetStates();
		State->WaitedS += C.World->GetDeltaSeconds();
		++State->Frames;
		if (!C.Simulation->AreStatesFromNBody() && State->WaitedS < 60.0)
		{
			return false;
		}
		Test->AddInfo(FString::Printf(TEXT("first N-body evaluation (J2000 -> scenario date) over %d frames"), State->Frames));
		const FRueBodyState* Earth = C.Simulation->FindState(Oid(TEXT("earth")));
		Test->TestTrue(TEXT("states come from the N-body model"), C.Simulation->AreStatesFromNBody());
		Test->TestEqual(TEXT("Earth's state source"), static_cast<int32>(Earth->StateSource), static_cast<int32>(ERueStateSource::NBody));
		const double ShiftKm = FVector3d::Distance(Earth->PositionM, State->KeplerEarthM) / 1000.0;
		Test->AddInfo(FString::Printf(TEXT("Earth: N-body vs Kepler on the scenario date %.0f km"), ShiftKm));
		Test->TestTrue(TEXT("N-body Earth within 50,000 km of the Kepler Earth"), ShiftKm > 1000.0 && ShiftKm < 50000.0);
		Test->TestEqual(TEXT("the Moon stays on its Horizons table"), static_cast<int32>(C.Simulation->FindState(Oid(TEXT("moon")))->StateSource),
			static_cast<int32>(ERueStateSource::Table));
		// A 40-year jump needs ~117,000 steps: shown as Kepler while the integrator catches up within its per-frame budget.
		SetTime(C, State->StartTimeS + 40.0 * 365.25 * 86400.0);
		C.Simulation->GetStates();
		Test->TestTrue(TEXT("catching up after a long jump"), C.Simulation->IsNBodyCatchingUp());
		State->WaitedS = 0.0;
		State->Frames = 0;
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FAdvancedContext C = FAdvancedContext::Get();
		C.Simulation->GetStates();
		State->WaitedS += C.World->GetDeltaSeconds();
		++State->Frames;
		if (C.Simulation->IsNBodyCatchingUp() && State->WaitedS < 60.0)
		{
			return false;
		}
		Test->AddInfo(FString::Printf(TEXT("caught up over %d frames (%.1f s)"), State->Frames, State->WaitedS));
		Test->TestTrue(TEXT("N-body again after catching up"), C.Simulation->AreStatesFromNBody());
		Test->TestTrue(TEXT("caught up over many frames (one step budget per frame)"), State->Frames >= 30);
		C.Controller->ToggleGravityMode();
		Test->TestEqual(TEXT("back to Kepler"), static_cast<int32>(C.Simulation->GetGravityMode()), static_cast<int32>(ERueGravityMode::Kepler));
		SetTime(C, State->StartTimeS);
		return true;
	}));

	// 2) Eclipses: the next solar eclipse after the scenario date; Go, pressed while time runs, pauses it at the greatest
	//    eclipse and frames Earth from the Sun's side.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FAdvancedContext C = FAdvancedContext::Get();
		const TArray<FRueEclipse> Eclipses = C.Simulation->GetEclipseSource().Find(State->StartTimeS, State->StartTimeS + 3.0 * 365.25 * 86400.0);
		const FRueEclipse* Solar = Eclipses.FindByPredicate([](const FRueEclipse& E) { return E.Kind == ERueEclipseKind::Solar && E.Type != ERueEclipseType::Partial; });
		const FRueEclipse* Lunar = Eclipses.FindByPredicate([](const FRueEclipse& E) { return E.Kind == ERueEclipseKind::Lunar && E.Type == ERueEclipseType::Total; });
		if (!Test->TestNotNull(TEXT("a central solar eclipse within three years"), Solar) || !Test->TestNotNull(TEXT("a total lunar eclipse within three years (2028-12-31)"), Lunar))
		{
			return true;
		}
		State->Solar = *Solar;
		State->Lunar = *Lunar;
		Test->AddInfo(FString::Printf(TEXT("next: %s solar at %s, total lunar at %s"), LexToString(Solar->Type),
			*FRueSimulationClock::FormatTdbCalendar(Solar->GreatestSecondsSinceJ2000), *FRueSimulationClock::FormatTdbCalendar(Lunar->GreatestSecondsSinceJ2000)));
		RunClock(C, 3600.0);
		Test->TestFalse(TEXT("time running at 3600x before Go"), C.Clock->GetClock().IsPaused());
		C.Controller->GoToEclipse(*Solar);
		State->GoTimeS = C.Clock->GetClock().GetSecondsSinceJ2000();
		Test->TestTrue(TEXT("clock at the greatest eclipse"), FMath::Abs(State->GoTimeS - Solar->GreatestSecondsSinceJ2000) < 1.0e-3);
		Test->TestTrue(TEXT("time paused by Go"), C.Clock->GetClock().IsPaused());
		Test->TestEqual(TEXT("Earth selected"), C.Controller->GetSelectedId().ToString(), FString(TEXT("earth")));
		// Go keeps the rate; the default comes back for the following steps and scenarios (the clock stays paused).
		C.Clock->ApplyControl(TEXT("TestRate"), [](FRueSimulationClock& Clock) { return Clock.SetRate(1.0); });
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FAdvancedContext C = FAdvancedContext::Get();
		Test->TestTrue(TEXT("time held at the greatest eclipse over the frames since Go"), C.Clock->GetClock().GetSecondsSinceJ2000() == State->GoTimeS);
		const FRueBodyPlacement* Earth = C.Placement(TEXT("earth"));
		Test->TestTrue(TEXT("Earth drawn"), Earth && Earth->bMeshVisible);
		Test->TestTrue(TEXT("the Moon's shadow is drawn on Earth"), Earth && Earth->ShadowOccluderId == Oid(TEXT("moon")));
		// The camera is on the day side: the angle camera-Earth-Sun is small.
		const FRueBodyState* EarthState = C.Simulation->FindState(Oid(TEXT("earth")));
		const FVector3d ToCamera = (C.Pawn->GetCameraPositionM() - EarthState->PositionM).GetSafeNormal();
		const FVector3d ToSun = (-EarthState->PositionM).GetSafeNormal();
		Test->TestTrue(TEXT("framed from the Sun's side"), FVector3d::DotProduct(ToCamera, ToSun) > 0.7);

		RunClock(C, 1.0);
		C.Controller->GoToEclipse(State->Lunar);
		Test->TestTrue(TEXT("time paused by Go (lunar eclipse)"), C.Clock->GetClock().IsPaused());
		Test->TestEqual(TEXT("Moon selected for the lunar eclipse"), C.Controller->GetSelectedId().ToString(), FString(TEXT("moon")));
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FAdvancedContext C = FAdvancedContext::Get();
		const FRueBodyPlacement* Moon = C.Placement(TEXT("moon"));
		Test->TestTrue(TEXT("Moon drawn"), Moon && Moon->bMeshVisible);
		Test->TestTrue(TEXT("Earth's shadow is drawn on the Moon"), Moon && Moon->ShadowOccluderId == Oid(TEXT("earth")));
		// Away from eclipses no shadow is applied to Earth (scenario date, a few days from new moon).
		SetTime(C, State->StartTimeS);
		return true;
	}));

	// 3) The fictional station: listed, searchable, and drawn as a mesh when the camera is close.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FAdvancedContext C = FAdvancedContext::Get();
		const FRueObjectId Station = Oid(TEXT("fictional.tessera-station"));
		Test->TestTrue(TEXT("station in the loaded catalog"), C.Universe->GetCatalog().FindById(Station) != nullptr);
		Test->TestTrue(TEXT("station selectable"), C.Controller->SelectObject(Station));
		C.Controller->FocusOn(Station);
		State->WaitedS = 0.0;
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FAdvancedContext C = FAdvancedContext::Get();
		State->WaitedS += C.World->GetDeltaSeconds();
		if (C.Pawn->IsTransitioning() && State->WaitedS < 30.0)
		{
			return false;
		}
		const FRueBodyPlacement* Station = C.Placement(TEXT("fictional.tessera-station"));
		Test->TestTrue(TEXT("arrived at the station"), C.Pawn->GetFocusId().ToString() == TEXT("fictional.tessera-station"));
		Test->TestTrue(TEXT("station mesh drawn up close"), Station && Station->bMeshVisible);
		if (Station)
		{
			Test->AddInfo(FString::Printf(TEXT("station at %.0f m, angular radius %.3f deg"), Station->DistanceM, FMath::RadiansToDegrees(Station->AngularRadiusRad)));
		}
		// 4) The real night sky is one instanced layer of the galaxy view, drawn with one sprite per catalogue star. (The
		//    view's star-instance count also holds the procedural bands, about 99,000 here: it would pass without the layer;
		//    F92: the layer's own count is 0 when it is missing, empty or hidden.)
		const int32 CatalogStars = C.Universe->GetStarCatalog().GetStars().Num();
		Test->TestEqual(TEXT("Hipparcos stars drawn: the real-sky layer shows one sprite per catalogue star"), C.GalaxyView->GetStats().CatalogStarInstances, CatalogStars);
		Test->TestEqual(TEXT("8785 catalogue stars"), CatalogStars, 8785);
		C.Controller->ReturnToSol();
		Rue::Tests::EndRuntimeScenario(TEXT("advanced"));
		return true;
	}));
	return true;
}

#endif
