// M13 runtime scenario: in a game session at Sol, the bodies with relief are shaded with their slope
// maps; the ship lands on the summit of Olympus Mons (21 km above the Martian datum) and in the crater
// Tycho (below the Moon's mean sphere), each time resting on the elevation grid's surface; the
// near-surface patch follows the terrain; the HUD's ground readout and the inspector name the elevation model.
// Run with Tools/test.ps1 -Runtime.

#include "Tests/RueTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Catalog/RueReliefMaps.h"
#include "Core/RueClockSubsystem.h"
#include "Core/RueGameMode.h"
#include "Core/RueUniverseSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Exploration/RueExplorerPawn.h"
#include "Exploration/RueFlightModel.h"
#include "Exploration/RuePlayerController.h"
#include "HAL/PlatformTime.h"
#include "Rendering/RueSpacecraftView.h"
#include "Rendering/RueSystemView.h"
#include "Save/RueExplorationState.h"
#include "Simulation/RueSimulationSubsystem.h"
#include "Tests/AutomationCommon.h"
#include "Tests/RueAuditScenarioHelpers.h"
#include "UI/RueInspectorModel.h"

namespace
{
	FRueObjectId ReliefId(const TCHAR* Text)
	{
		FRueObjectId Id;
		FRueObjectId::TryParse(Text, Id);
		return Id;
	}

	struct FReliefContext
	{
		UWorld* World = nullptr;
		ARuePlayerController* Controller = nullptr;
		ARueExplorerPawn* Pawn = nullptr;
		URueUniverseSubsystem* Universe = nullptr;
		URueSimulationSubsystem* Simulation = nullptr;
		URueClockSubsystem* Clock = nullptr;

		static FReliefContext Get()
		{
			FReliefContext C;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				if (Context.WorldType == EWorldType::Game && Context.World())
				{
					C.World = Context.World();
				}
			}
			if (C.World)
			{
				C.Controller = Cast<ARuePlayerController>(C.World->GetFirstPlayerController());
				C.Pawn = C.Controller ? C.Controller->GetExplorerPawn() : nullptr;
				C.Universe = C.World->GetGameInstance()->GetSubsystem<URueUniverseSubsystem>();
				C.Simulation = C.World->GetSubsystem<URueSimulationSubsystem>();
				C.Clock = C.World->GetSubsystem<URueClockSubsystem>();
			}
			return C;
		}

		bool IsValid() const { return Controller && Pawn && Universe && Simulation && Clock && Controller->GetSystemView(); }

		double RadiusOf(const FRueObjectId& Id) const
		{
			const int32 Index = Simulation->GetEphemeris().FindIndex(Id);
			return Index == INDEX_NONE ? 0.0 : Simulation->GetEphemeris().GetRecord(Index).MeanRadiusM.Get(0.0);
		}
	};

	struct FReliefState
	{
		double StartS = 0.0;
		double GroundM = 0.0;
	};

	/** Puts the ship HeightM above the terrain at a feature and engages the landing autopilot. */
	bool PlaceAndLand(FAutomationTestBase& Test, const FReliefContext& C, const TCHAR* Body, double LatDeg, double LonDeg, double HeightM, FReliefState& State)
	{
		const FRueObjectId Id = ReliefId(Body);
		const FRueReliefMap* Relief = C.Universe->FindReliefMap(Id);
		const FRueBodyState* BodyState = C.Simulation->FindState(Id);
		if (!Test.TestNotNull(FString(Body) + TEXT(" relief"), Relief) || !Test.TestNotNull(FString(Body) + TEXT(" state"), BodyState))
		{
			return false;
		}
		State.GroundM = Rue::Relief::SampleHeightAtM(*Relief, LatDeg, LonDeg);
		const FVector3d Up = BodyState->BodyToEcliptic.RotateVector(Rue::Relief::DirectionFromLatLon(LatDeg, LonDeg));
		FRueSavedView View;
		View.Mode = ERueSavedViewMode::Ship;
		View.AnchorId = Id;
		View.OffsetFromAnchorM = Up * (C.RadiusOf(Id) + State.GroundM + HeightM);
		View.LookDirection = Up.Cross(FVector3d(0.0, 0.0, 1.0)).GetSafeNormal();
		View.ShipOrientation = FRotationMatrix::MakeFromXZ(FVector(View.LookDirection), FVector(Up)).ToQuat();
		FString Error;
		if (!Test.TestTrue(FString(Body) + TEXT(": ship placed ") + Error, C.Pawn->ApplyView(View, &Error)))
		{
			return false;
		}
		Test.TestTrue(FString::Printf(TEXT("%s: %.0f m above the terrain before landing (%.1f m)"), Body, HeightM, C.Pawn->GetShipAltitudeM()),
			FMath::Abs(C.Pawn->GetShipAltitudeM() - HeightM) < 1.0);
		C.Controller->ToggleLanding();
		State.StartS = FPlatformTime::Seconds();
		return Test.TestTrue(FString(Body) + TEXT(": landing autopilot engaged"), C.Pawn->GetShipState().Phase == ERueShipPhase::Landing);
	}

	/** Latent step: waits for the touchdown, then checks the ship rests on the grid's surface. */
	bool CheckLanded(FAutomationTestBase& Test, const TCHAR* Body, const FReliefState& State, bool& bOutDone)
	{
		const FReliefContext C = FReliefContext::Get();
		const bool bLanded = C.Pawn->GetShipState().Phase == ERueShipPhase::Landed;
		const double Elapsed = FPlatformTime::Seconds() - State.StartS;
		bOutDone = bLanded || Elapsed > 90.0;
		if (!bOutDone)
		{
			return false;
		}
		const FRueObjectId Id = ReliefId(Body);
		const double Radius = C.RadiusOf(Id);
		const FRueFlightTuning Tuning;
		const double Centre = C.Pawn->GetShipState().PositionM.Size();
		Test.AddInfo(FString::Printf(TEXT("%s: landed after %.1f s at %.2f m from the mean sphere (ground %.2f m + clearance %.2f m), touchdown %.2f m/s"),
			Body, Elapsed, Centre - Radius, State.GroundM, Tuning.ClearanceM, C.Pawn->GetShipState().LastTouchdownSpeedMPerS));
		Test.TestTrue(FString::Printf(TEXT("%s: landed after %.1f s"), Body, Elapsed), bLanded);
		Test.TestTrue(FString::Printf(TEXT("%s: gentle touchdown (%.2f m/s)"), Body, C.Pawn->GetShipState().LastTouchdownSpeedMPerS), C.Pawn->GetShipState().LastTouchdownSpeedMPerS <= Tuning.MaxTouchdownSpeedMPerS);
		Test.TestTrue(FString::Printf(TEXT("%s: resting %.2f m from the mean sphere, expected the terrain %.2f m plus the clearance"), Body, Centre - Radius, State.GroundM),
			FMath::Abs(Centre - (Radius + State.GroundM + Tuning.ClearanceM)) < 0.05);
		Test.TestTrue(FString::Printf(TEXT("%s: HUD altitude is the clearance above the terrain (%.3f m)"), Body, C.Pawn->GetShipAltitudeM()),
			FMath::Abs(C.Pawn->GetShipAltitudeM() - Tuning.ClearanceM) < 0.05);
		double Ground = 0.0;
		FString Model;
		Test.TestTrue(FString::Printf(TEXT("%s: ground elevation %.0f m from %s"), Body, Ground, *Model),
			C.Pawn->GetShipGroundElevation(Ground, Model) && FMath::Abs(Ground - State.GroundM) < 0.5 && !Model.IsEmpty());
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRueReliefScenarioTest, "RUE.Runtime.ReliefScenario", EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FRueReliefScenarioTest::RunTest(const FString& Parameters)
{
	const FReliefContext Start = FReliefContext::Get();
	if (!TestTrue(TEXT("game world, controller, pawn, system view and subsystems"), Start.IsValid()))
	{
		return false;
	}
	if (!TestTrue(TEXT("scratch user settings (defaults), not the user's file"), Rue::Tests::BeginRuntimeScenario(TEXT("relief"))))
	{
		return false;
	}
	TestTrue(TEXT("at Sol"), Start.Controller->ReturnToSol());
	// Pause the clock so that the bodies do not move under the placement steps.
	Start.Clock->ApplyControl(TEXT("ReliefScenario"), [](FRueSimulationClock& Clock) { Clock.Pause(); return ERueClockResult::Ok; });
	FAutomationTestBase* Test = this;
	TSharedRef<FReliefState> State = MakeShared<FReliefState>();
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.5f)); // the system view rebuilds on its next tick

	// 1) The relief bodies are shaded with their slope maps; the inspector names the model and its datum.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test]()
	{
		const FReliefContext C = FReliefContext::Get();
		const TArray<FRueObjectId> Shaded = C.Controller->GetSystemView()->GetReliefBodyIds();
		Test->TestEqual(TEXT("every relief map is drawn"), Shaded.Num(), C.Universe->GetReliefMaps().Num());
		for (const TCHAR* Body : { TEXT("moon"), TEXT("mars"), TEXT("mercury") })
		{
			Test->TestTrue(FString(Body) + TEXT(" shaded with its relief"), Shaded.Contains(ReliefId(Body)));
		}
		Test->TestFalse(TEXT("Earth has no relief layer (its map has shaded relief)"), Shaded.Contains(ReliefId(TEXT("earth"))));
		const FRueEphemeris& Ephemeris = C.Simulation->GetEphemeris();
		const FRueObjectId Mars = ReliefId(TEXT("mars"));
		const FRueInspectorModel Model = Rue::Inspector::Build(Ephemeris, C.Simulation->GetStates(), Ephemeris.FindIndex(Mars), nullptr,
			C.Simulation->GetStatesTime(), C.Universe->FindSurfaceMap(Mars), C.Universe->FindReliefMap(Mars));
		const FString Notices = FString::Join(Model.Notices, TEXT(" | "));
		Test->TestTrue(TEXT("Mars inspector names the relief model and datum: ") + Notices, Notices.Contains(TEXT("Relief: MGS MOLA")) && Notices.Contains(TEXT("areoid")));
		return true;
	}));

	// 2) Olympus Mons: 2 km above the summit, the autopilot lands on the volcano, 21 km above the datum.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		PlaceAndLand(*Test, FReliefContext::Get(), TEXT("mars"), 18.65, -133.8, 2000.0, *State);
		Test->TestTrue(FString::Printf(TEXT("Olympus Mons summit cell is over 17 km high (%.0f m)"), State->GroundM), State->GroundM > 17000.0);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		bool bDone = false;
		CheckLanded(*Test, TEXT("mars"), *State, bDone);
		return bDone;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.3f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FReliefContext C = FReliefContext::Get();
		const ARueSystemView* View = C.Controller->GetSystemView();
		const FRueObjectId Mars = ReliefId(TEXT("mars"));
		Test->TestEqual(TEXT("near-surface patch on Mars"), View->GetSurfacePatchBodyIndex(), C.Simulation->GetEphemeris().FindIndex(Mars));
		const double PatchGround = View->GetSurfacePatchCentreRadiusM() - C.RadiusOf(Mars);
		Test->AddInfo(FString::Printf(TEXT("Mars: patch centre %.0f m above the mean sphere (ship's ground %.0f m)"), PatchGround, State->GroundM));
		Test->TestTrue(FString::Printf(TEXT("the patch is raised to the summit (%.0f m; the ship's ground %.0f m)"), PatchGround, State->GroundM),
			FMath::Abs(PatchGround - State->GroundM) < 300.0);
		double Ground = 0.0;
		FString Model;
		Test->TestTrue(TEXT("the HUD's ground readout names MGS MOLA: ") + Model, C.Pawn->GetShipGroundElevation(Ground, Model) && Model.Contains(TEXT("MGS MOLA")));
		// M14: the astronaut and the rover stand on the ground beside the landed ship.
		const ARueGameMode* Mode = Cast<ARueGameMode>(C.World->GetAuthGameMode());
		const ARueSpacecraftView* Craft = Mode ? Mode->GetSpacecraftView() : nullptr;
		if (Test->TestNotNull(TEXT("spacecraft view"), Craft))
		{
			Test->TestTrue(TEXT("astronaut and rover shown beside the landed ship"), Craft->IsSurfaceCrewVisible());
			const FRueBodyState* MarsState = C.Simulation->FindState(Mars);
			const FVector3d ShipM = C.Pawn->GetShipPositionM();
			for (const TPair<const TCHAR*, FVector3d>& Item : { TPair<const TCHAR*, FVector3d>(TEXT("astronaut"), Craft->GetAstronautGroundM()),
				TPair<const TCHAR*, FVector3d>(TEXT("rover"), Craft->GetRoverGroundM()) })
			{
				const double GroundRadius = (Item.Value - MarsState->PositionM).Size() - C.RadiusOf(Mars);
				const double Distance = (Item.Value - ShipM).Size();
				Test->AddInfo(FString::Printf(TEXT("Mars: %s on the ground at %.2f m (terrain %.2f m), %.1f m from the ship"), Item.Key, GroundRadius, State->GroundM, Distance));
				Test->TestTrue(FString::Printf(TEXT("%s stands on the terrain (%.2f m vs %.2f m)"), Item.Key, GroundRadius, State->GroundM), FMath::Abs(GroundRadius - State->GroundM) < 0.5);
				Test->TestTrue(FString::Printf(TEXT("%s beside the ship (%.1f m)"), Item.Key, Distance), Distance > 5.0 && Distance < 20.0);
			}
		}
		return true;
	}));

	// 3) Tycho: 1.5 km above the crater floor, below the Moon's mean sphere; the patch and the ship follow it down.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		PlaceAndLand(*Test, FReliefContext::Get(), TEXT("moon"), -43.31, -11.36, 1500.0, *State);
		Test->TestTrue(FString::Printf(TEXT("Tycho's floor lies below the mean sphere (%.0f m)"), State->GroundM), State->GroundM < -1500.0);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		bool bDone = false;
		CheckLanded(*Test, TEXT("moon"), *State, bDone);
		return bDone;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.3f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FReliefContext C = FReliefContext::Get();
		const ARueSystemView* View = C.Controller->GetSystemView();
		const FRueObjectId Moon = ReliefId(TEXT("moon"));
		Test->TestEqual(TEXT("near-surface patch on the Moon"), View->GetSurfacePatchBodyIndex(), C.Simulation->GetEphemeris().FindIndex(Moon));
		const double PatchGround = View->GetSurfacePatchCentreRadiusM() - C.RadiusOf(Moon);
		Test->AddInfo(FString::Printf(TEXT("Moon: patch centre %.0f m from the mean sphere (ship's ground %.0f m)"), PatchGround, State->GroundM));
		Test->TestTrue(FString::Printf(TEXT("the patch is lowered into the crater (%.0f m; the ship's ground %.0f m)"), PatchGround, State->GroundM),
			FMath::Abs(PatchGround - State->GroundM) < 300.0 && PatchGround < 0.0);
		return true;
	}));

	// 4) M15: stepping out (V) while time runs, the free camera starts where the chase camera was and stays beside the
	// parked ship (it travels and turns with the Moon). V comes with the camera placed in the previous frame, before the
	// clock's next step: at 3600x that was a 400 km jump before the anchor was kept in every mode.
	struct FParkedView
	{
		double DistanceM = 0.0;
		double CosAngle = 0.0;
		FVector3d MoonM = FVector3d::ZeroVector;
	};
	TSharedRef<FParkedView> Parked = MakeShared<FParkedView>();
	auto Measure = [](const FReliefContext& C, const FVector3d& ShipM, FParkedView& Out) -> bool
	{
		const FRueBodyState* Moon = C.Simulation->FindState(ReliefId(TEXT("moon")));
		if (!Moon)
		{
			return false;
		}
		const FVector3d ToShip = ShipM - C.Pawn->GetCameraPositionM();
		Out.DistanceM = ToShip.Size();
		Out.CosAngle = ToShip.GetSafeNormal().Dot(C.Pawn->GetViewDirectionDomain().GetSafeNormal());
		Out.MoonM = Moon->PositionM;
		return true;
	};
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, Parked, Measure]()
	{
		const FReliefContext C = FReliefContext::Get();
		Test->TestTrue(TEXT("chase view of the landed ship measured"), C.Pawn->IsShipActive() && Measure(C, C.Pawn->GetShipPositionM(), *Parked));
		Test->AddInfo(FString::Printf(TEXT("chase camera %.2f m from the landed ship (cos %.4f to the view)"), Parked->DistanceM, Parked->CosAngle));
		C.Clock->ApplyControl(TEXT("ReliefScenarioFreeWalk"), [](FRueSimulationClock& Clock) { Clock.Resume(); return Clock.SetRate(3600.0); });
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.3f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test]()
	{
		const FReliefContext C = FReliefContext::Get();
		// The clock steps before the actors tick, so the ship (placed by the pawn) and the Moon (drawn by the views) share
		// the frame's time. When the clock stepped between them, a landed ship sat one step of the Moon's motion off the
		// drawn terrain: 1.5 km at 1 s/s and 20 frames/s, hundreds of km at 3600x.
		const FRueBodyState* Moon = C.Simulation->FindState(ReliefId(TEXT("moon")));
		const FRueShipState& ShipState = C.Pawn->GetShipState();
		if (Test->TestNotNull(TEXT("Moon state"), Moon))
		{
			const FVector3d OnMoonM = Moon->PositionM + Moon->BodyToEcliptic.RotateVector(ShipState.LandedBodyFixedM);
			const double GapM = (C.Pawn->GetShipPositionM() - OnMoonM).Size();
			Test->AddInfo(FString::Printf(TEXT("landed ship %.3f m from its place on the Moon at the frame's time (3600x)"), GapM));
			Test->TestTrue(FString::Printf(TEXT("the landed ship is placed at the frame's time, with the Moon (%.3f m off)"), GapM),
				ShipState.Phase == ERueShipPhase::Landed && GapM < 1.0);
		}
		C.Controller->ToggleShip(); // V: step out with the free camera, time running
		Test->TestTrue(TEXT("stepped out into the free camera"), C.Pawn->GetCameraMode() == ERueCameraMode::Free);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([]()
	{
		FReliefContext::Get().Clock->ApplyControl(TEXT("ReliefScenarioFreeWalkEnd"), [](FRueSimulationClock& Clock) { Clock.Pause(); return ERueClockResult::Ok; });
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.2f)); // a few frames at the paused time
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, Parked, Measure]()
	{
		const FReliefContext C = FReliefContext::Get();
		FVector3d ShipM;
		FQuat4d Orientation;
		FParkedView After;
		if (!Test->TestTrue(TEXT("the ship is parked on the Moon after time ran"), C.Pawn->GetParkedShip(ShipM, Orientation) && Measure(C, ShipM, After)))
		{
			return true;
		}
		const double MoonMovedM = (After.MoonM - Parked->MoonM).Size();
		Test->AddInfo(FString::Printf(TEXT("the Moon moved %.0f km; the camera is %.2f m from the ship (was %.2f m), cos %.4f (was %.4f)"),
			MoonMovedM / 1000.0, After.DistanceM, Parked->DistanceM, After.CosAngle, Parked->CosAngle));
		Test->TestTrue(FString::Printf(TEXT("time ran: the Moon moved %.0f km"), MoonMovedM / 1000.0), MoonMovedM > 1.0e6);
		Test->TestTrue(FString::Printf(TEXT("the camera stays beside the parked ship (%.2f m, was %.2f m)"), After.DistanceM, Parked->DistanceM),
			FMath::Abs(After.DistanceM - Parked->DistanceM) < 1.0);
		Test->TestTrue(FString::Printf(TEXT("and keeps it in the same place in view (cos %.4f, was %.4f)"), After.CosAngle, Parked->CosAngle),
			FMath::Abs(After.CosAngle - Parked->CosAngle) < 0.01);
		return true;
	}));

	// 5) M15: holding Q (down) with Shift, the free camera stops at eye height above the Tycho floor, never below it.
	TSharedRef<double> DescentStartS = MakeShared<double>(0.0);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, DescentStartS]()
	{
		const FReliefContext C = FReliefContext::Get();
		if (*DescentStartS == 0.0)
		{
			*DescentStartS = FPlatformTime::Seconds();
			C.Pawn->SetBoost(true);
		}
		if (FPlatformTime::Seconds() - *DescentStartS < 1.5)
		{
			C.Pawn->AddMoveInput(FVector(0.0, 0.0, -1.0));
			return false;
		}
		C.Pawn->SetBoost(false);
		const FRueObjectId MoonId = ReliefId(TEXT("moon"));
		const FRueBodyState* Moon = C.Simulation->FindState(MoonId);
		const FRueReliefMap* Relief = C.Universe->FindReliefMap(MoonId);
		if (!Test->TestNotNull(TEXT("Moon state"), Moon) || !Test->TestNotNull(TEXT("Moon relief"), Relief))
		{
			return true;
		}
		const FVector3d Offset = C.Pawn->GetCameraPositionM() - Moon->PositionM;
		const double TerrainM = C.RadiusOf(MoonId) + Rue::Relief::SampleHeightM(*Relief, Moon->BodyToEcliptic.Inverse().RotateVector(Offset));
		const double HeightM = Offset.Size() - TerrainM;
		Test->AddInfo(FString::Printf(TEXT("after holding Q with Shift, the free camera is %.3f m above the terrain"), HeightM));
		Test->TestTrue(FString::Printf(TEXT("the free camera stops at eye height above the terrain (%.3f m)"), HeightM), HeightM > 1.69 && HeightM < 2.0);
		return true;
	}));

	// Clean up for the following runtime tests.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([]()
	{
		const FReliefContext C = FReliefContext::Get();
		if (C.IsValid())
		{
			if (C.Pawn->IsShipActive())
			{
				C.Controller->ToggleShip();
			}
			C.Controller->SelectObject(ReliefId(TEXT("earth")));
			C.Clock->ApplyControl(TEXT("ReliefScenarioRestore"), [](FRueSimulationClock& Clock) { Clock.Resume(); return Clock.SetRate(1.0); });
		}
		Rue::Tests::EndRuntimeScenario(TEXT("relief"));
		return true;
	}));
	return true;
}

#endif
