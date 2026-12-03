// Regression tests from the deep audit, camera and flight group.
// - RUE.Audit.Flight, RUE.Audit.FreeCamera, RUE.Audit.SavedView (unit specs, no game session): the assisted-flight braking
//   and touchdown attitude (F12, F13), the free camera's look steps and azimuth wrapping (F10, F79), and the saved-view format
//   (F14, F79, F80).
// - RUE.Runtime.AuditPawnScenario (Tools/test.ps1 -Runtime): the camera pawn in a game session. Keys pressed as the keyboard
//   does (B, M, V) are handled in the player controller's tick, after the clock's step: beside a ship parked on the Moon, with
//   time running at a day per second, they see the camera at the frame's time (F96), and the system map comes back to the same
//   place on the ground (F14). Tab ends a fly-to where it is (F16), orbits a body of the new star system after a free-flight
//   entry (F70), and does not pull a camera beyond the free-flight range in; views out to the camera's range can be
//   bookmarked (F80). Nothing is saved to a file.

#include "Tests/RueTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Core/RueClockSubsystem.h"
#include "Core/RueSimulationClock.h"
#include "Core/RueUniverseSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Exploration/RueExplorationSubsystem.h"
#include "Exploration/RueExplorerPawn.h"
#include "Exploration/RueFlightModel.h"
#include "Exploration/RuePlayerController.h"
#include "InputCoreTypes.h"
#include "InputKeyEventArgs.h"
#include "Procedural/RueGalaxyModel.h"
#include "Save/RueExplorationState.h"
#include "Simulation/RueSimulationSubsystem.h"
#include "Tests/AutomationCommon.h"
#include "Tests/RueAuditScenarioHelpers.h"

using Rue::Tests::ValueMessage;

namespace
{
	constexpr double AuditMoonRadiusM = 1.7374e6;
	constexpr double AuditEarthRadiusM = 6.371e6;
	/** The default LookSensitivity (rad per pixel); the gamepad sends 6 pixels a frame. */
	constexpr double AuditLookRadPerPixel = 0.0035;

	FRueObjectId AuditId(const TCHAR* Text)
	{
		FRueObjectId Id;
		FRueObjectId::TryParse(Text, Id);
		return Id;
	}

	const TCHAR* EventName(ERueFlightEvent Event)
	{
		switch (Event)
		{
		case ERueFlightEvent::Touchdown: return TEXT("touchdown");
		case ERueFlightEvent::SurfaceContact: return TEXT("surface contact");
		case ERueFlightEvent::TookOff: return TEXT("take-off");
		default: return TEXT("none");
		}
	}

	struct FApproachResult
	{
		ERueFlightEvent FirstEvent = ERueFlightEvent::None;
		double ElapsedS = 0.0;
		bool bPenetrated = false;
	};

	/** Steps with a constant input until the first flight event or MaxSeconds; notes whether the ship ever went below its gear. */
	FApproachResult FlyUntilContact(FRueShipState& Ship, const FRueFlightBody& Body, const FRueShipInput& Input, double StepS, double MaxSeconds)
	{
		const FRueFlightTuning Tuning;
		FApproachResult Result;
		while (Result.FirstEvent == ERueFlightEvent::None && Result.ElapsedS < MaxSeconds)
		{
			Result.FirstEvent = Rue::Flight::Step(Ship, Input, Body, StepS, Tuning);
			Result.ElapsedS += StepS;
			Result.bPenetrated |= Ship.PositionM.Size() < Body.RadiusM + Tuning.ClearanceM - 1.0e-6;
		}
		return Result;
	}

	/** Angle of Look above the plane normal to Up (rad). */
	double ElevationRad(const FVector3d& Look, const FVector3d& Up)
	{
		return FMath::Asin(FMath::Clamp(Look.GetSafeNormal().Dot(Up.GetSafeNormal()), -1.0, 1.0));
	}

	bool AuditIsFinite(const FVector3d& V)
	{
		return FMath::IsFinite(V.X) && FMath::IsFinite(V.Y) && FMath::IsFinite(V.Z);
	}

	/** A free view on the Moon stored in body-fixed axes (F14), as the main view and as a bookmark. */
	FRueExplorationState MakeBodyFixedState()
	{
		FRueExplorationState State;
		State.SavedAtUtc = TEXT("2026-12-02T10:00:00Z");
		State.DatasetIds = { AuditId(TEXT("rue.solar-system.jpl")) };
		State.SimulationSecondsSinceJ2000 = 849268800.5;
		State.ClockRate = 60.0;
		State.View.Mode = ERueSavedViewMode::Free;
		State.View.AnchorId = AuditId(TEXT("moon"));
		State.View.OffsetFromAnchorM = FVector3d(1200000.5, -1000000.25, 600000.125);
		State.View.LookDirection = FVector3d(0.0, 0.6, -0.8);
		State.View.bBodyFixed = true;
		State.View.OrbitDistanceM = 6.0e6;
		State.View.OrbitAzimuthRad = -2.5;
		State.View.OrbitElevationRad = 0.25;
		State.SelectedId = AuditId(TEXT("moon"));
		FRueBookmark Bookmark;
		Bookmark.Name = TEXT("Moon landing site");
		Bookmark.View = State.View;
		Bookmark.CreatedAtSecondsSinceJ2000 = 849268000.0;
		State.Log.Bookmarks.Add(Bookmark);
		return State;
	}

	/** Serializes State, applies a textual edit and loads it: the joined load errors, empty when it loaded. */
	FString LoadErrorsAfterEdit(FAutomationTestBase& Test, const FRueExplorationState& State, const TCHAR* From, const TCHAR* To)
	{
		FString Json = Rue::Save::ToJson(State);
		if (!Json.Contains(From))
		{
			Test.AddError(FString::Printf(TEXT("test setup: '%s' not found in the JSON"), From));
			return FString();
		}
		Json.ReplaceInline(From, To);
		FRueExplorationState Out;
		TArray<FString> Errors;
		return Rue::Save::FromJson(Json, Out, Errors) ? FString() : FString::Join(Errors, TEXT(" | "));
	}
}

BEGIN_DEFINE_SPEC(FRueAuditPawnFlightSpec, "RUE.Audit.Flight", RUE_UNIT_TEST_FLAGS)
END_DEFINE_SPEC(FRueAuditPawnFlightSpec)

void FRueAuditPawnFlightSpec::Define()
{
	It(TEXT("touches down gently from a head-on approach at every speed multiplier, with boost, at 10 to 60 frames per second (F12)"), [this]()
	{
		// The settings' movement speed (0.25-4x) and the mouse wheel (0.01-100x) scale the assisted speed; before the fix a
		// multiplier above about 1.2 hit the ground at metres to tens of km per second.
		struct FStart
		{
			const TCHAR* Name;
			double RadiusM;
			double HeightM;
		};
		const FStart Starts[] = { { TEXT("Moon from 95 km"), AuditMoonRadiusM, 95000.0 }, { TEXT("Earth from 5000 km"), AuditEarthRadiusM, 5.0e6 },
			{ TEXT("Earth from 500 m"), AuditEarthRadiusM, 500.0 } };
		const double Multipliers[] = { 0.01, 0.25, 1.0, 1.5, 2.0, 4.0, 10.0, 100.0 };
		const double FramesPerSecond[] = { 10.0, 20.0, 30.0, 60.0 };
		const FRueFlightTuning Tuning;
		int32 Runs = 0;
		int32 Gentle = 0;
		double WorstTouchdownMPerS = 0.0;
		for (const FStart& Start : Starts)
		{
			FRueFlightBody Body;
			Body.RadiusM = Start.RadiusM;
			for (const double Multiplier : Multipliers)
			{
				for (const bool bBoost : { false, true })
				{
					for (const double Fps : FramesPerSecond)
					{
						FRueShipState Ship;
						Ship.PositionM = FVector3d(Start.RadiusM + Start.HeightM, 0.0, 0.0);
						Ship.Orientation = FQuat4d(FVector3d(0.0, 0.0, 1.0), UE_DOUBLE_PI); // nose towards the body centre
						FRueShipInput Forward;
						Forward.Translation = FVector3d(1.0, 0.0, 0.0);
						Forward.SpeedMultiplier = Multiplier;
						Forward.bBoost = bBoost;
						const FApproachResult Result = FlyUntilContact(Ship, Body, Forward, 1.0 / Fps, 3000.0);
						++Runs;
						if (Result.FirstEvent == ERueFlightEvent::Touchdown && !Result.bPenetrated && Ship.LastTouchdownSpeedMPerS <= Tuning.MaxTouchdownSpeedMPerS)
						{
							++Gentle;
							WorstTouchdownMPerS = FMath::Max(WorstTouchdownMPerS, Ship.LastTouchdownSpeedMPerS);
						}
						else
						{
							AddError(FString::Printf(TEXT("%s, multiplier %g%s, %g fps: first event %s after %.1f s (touchdown speed %.2f m/s)%s"), Start.Name, Multiplier,
								bBoost ? TEXT(" with boost") : TEXT(""), Fps, EventName(Result.FirstEvent), Result.ElapsedS, Ship.LastTouchdownSpeedMPerS,
								Result.bPenetrated ? TEXT(", went below the gear") : TEXT("")));
						}
					}
				}
			}
		}
		AddInfo(FString::Printf(TEXT("%d of %d head-on approaches touched down gently; fastest touchdown %.3f m/s"), Gentle, Runs, WorstTouchdownMPerS));
		TestEqual(TEXT("every head-on approach is a gentle touchdown"), Gentle, Runs);
	});

	It(TEXT("still slides on a contact too fast to stop for: arriving at 2 km/s from 50 m with no input"), [this]()
	{
		FRueFlightBody Earth;
		Earth.RadiusM = AuditEarthRadiusM;
		FRueShipState Ship;
		Ship.PositionM = FVector3d(AuditEarthRadiusM + 50.0, 0.0, 0.0);
		Ship.VelocityMPerS = FVector3d(-2000.0, 0.0, 0.0);
		const FApproachResult Result = FlyUntilContact(Ship, Earth, FRueShipInput(), 1.0 / 60.0, 10.0);
		TestEqual(TEXT("first event"), FString(EventName(Result.FirstEvent)), FString(TEXT("surface contact")));
		TestFalse(TEXT("never below the gear"), Result.bPenetrated);
	});

	It(TEXT("leaves a manual touchdown upright on its gear and keeps the heading (F13)"), [this]()
	{
		const FRueFlightTuning Tuning;
		FRueFlightBody Moon;
		Moon.RadiusM = AuditMoonRadiusM;
		FRueShipInput Forward;
		Forward.Translation = FVector3d(1.0, 0.0, 0.0);

		// Head-on: the ship arrives nose down. Before the fix it stayed so, the nose about 14 m into the ground.
		FRueShipState HeadOn;
		HeadOn.PositionM = FVector3d(AuditMoonRadiusM + 2000.0, 0.0, 0.0);
		HeadOn.Orientation = FQuat4d(FVector3d(0.0, 0.0, 1.0), UE_DOUBLE_PI); // nose towards the body centre, ship +Z along ecliptic north
		const FApproachResult Down = FlyUntilContact(HeadOn, Moon, Forward, 1.0 / 60.0, 600.0);
		const FVector3d DownUp = HeadOn.PositionM.GetSafeNormal();
		TestTrue(TEXT("head-on: touched down"), Down.FirstEvent == ERueFlightEvent::Touchdown && HeadOn.Phase == ERueShipPhase::Landed);
		TestTrue(ValueMessage(TEXT("head-on: ship +Z . local vertical"), HeadOn.Orientation.GetAxisZ().Dot(DownUp), 1.0), HeadOn.Orientation.GetAxisZ().Dot(DownUp) > 0.999);
		TestTrue(ValueMessage(TEXT("head-on: nose level, along the old dorsal axis (ecliptic north)"), HeadOn.Orientation.GetAxisX().Z, 1.0), HeadOn.Orientation.GetAxisX().Z > 0.999);
		TestTrue(ValueMessage(TEXT("head-on: the stored landed pose is upright too"), HeadOn.LandedBodyFixedOrientation.GetAxisZ().Dot(HeadOn.LandedBodyFixedM.GetSafeNormal()), 1.0),
			HeadOn.LandedBodyFixedOrientation.GetAxisZ().Dot(HeadOn.LandedBodyFixedM.GetSafeNormal()) > 0.999);
		Rue::Flight::Step(HeadOn, FRueShipInput(), Moon, 1.0 / 60.0, Tuning);
		TestTrue(TEXT("head-on: still upright when held on the surface"), HeadOn.Orientation.GetAxisZ().Dot(HeadOn.PositionM.GetSafeNormal()) > 0.999);

		// 45 degrees nose down towards +X from above the north pole: it lands level, still facing +X.
		for (const double Fps : { 20.0, 60.0 })
		{
			FRueShipState Slant;
			Slant.PositionM = FVector3d(0.0, 0.0, AuditMoonRadiusM + 500.0);
			Slant.Orientation = FQuat4d(FVector3d(0.0, 1.0, 0.0), FMath::DegreesToRadians(45.0)); // nose (cos 45, 0, -sin 45)
			const FApproachResult Result = FlyUntilContact(Slant, Moon, Forward, 1.0 / Fps, 600.0);
			const FVector3d Up = Slant.PositionM.GetSafeNormal();
			const FVector3d Heading = (FVector3d(1.0, 0.0, 0.0) - Up * Up.X).GetSafeNormal();
			const FString Case = FString::Printf(TEXT("45 degrees at %g fps"), Fps);
			TestTrue(Case + TEXT(": touched down"), Result.FirstEvent == ERueFlightEvent::Touchdown && Slant.LastTouchdownSpeedMPerS <= Tuning.MaxTouchdownSpeedMPerS);
			TestTrue(ValueMessage(*(Case + TEXT(": ship +Z . local vertical")), Slant.Orientation.GetAxisZ().Dot(Up), 1.0), Slant.Orientation.GetAxisZ().Dot(Up) > 0.999);
			TestTrue(ValueMessage(*(Case + TEXT(": heading kept (nose . +X along the horizon)")), Slant.Orientation.GetAxisX().Dot(Heading), 1.0),
				Slant.Orientation.GetAxisX().Dot(Heading) > 0.999);
		}
	});
}

BEGIN_DEFINE_SPEC(FRueAuditPawnFreeCameraSpec, "RUE.Audit.FreeCamera", RUE_UNIT_TEST_FLAGS)
END_DEFINE_SPEC(FRueAuditPawnFreeCameraSpec)

void FRueAuditPawnFreeCameraSpec::Define()
{
	It(TEXT("tilts a view that looks straight down towards the top of the screen with small steps (F10)"), [this]()
	{
		// Tab from an orbit within 1.2 radii: the view looks exactly at the body's centre, along minus the local vertical. Every
		// pitch step was rejected there (the pitch axis Look x Up is zero), so the view stayed locked on the ground.
		const FVector3d Up = FVector3d(0.6, 0.0, 0.8);
		const FVector3d ScreenUp(0.0, 1.0, 0.0);
		FVector3d Look = -Up;
		for (int32 Step = 0; Step < 3; ++Step)
		{
			Look = Rue::Camera::StepFreeLook(Look, Up, ScreenUp, 0.0, 2.0 * AuditLookRadPerPixel); // a slow drag: 2 pixels a frame upwards
		}
		const double FromDownRad = FMath::Acos(FMath::Clamp(Look.Dot(-Up), -1.0, 1.0));
		TestTrue(ValueMessage(TEXT("tilted away from straight down (rad)"), FromDownRad, 6.0 * AuditLookRadPerPixel), FMath::IsNearlyEqual(FromDownRad, 6.0 * AuditLookRadPerPixel, 1.0e-9));
		TestTrue(TEXT("towards the top of the screen"), Look.Dot(ScreenUp) > 0.0);
		TestTrue(TEXT("unit vector"), FMath::IsNearlyEqual(Look.Size(), 1.0, 1.0e-12));

		// A further downward drag keeps it straight down: it never flips over the vertical.
		const FVector3d StillDown = Rue::Camera::StepFreeLook(-Up, Up, ScreenUp, 0.0, -10.0 * AuditLookRadPerPixel);
		TestTrue(TEXT("no flip past straight down"), StillDown.Dot(-Up) > 1.0 - 1.0e-12);

		// Looking straight up, mouse-down tilts towards the bottom of the screen.
		const FVector3d FromUp = Rue::Camera::StepFreeLook(Up, Up, ScreenUp, 0.0, -2.0 * AuditLookRadPerPixel);
		TestTrue(TEXT("from straight up, towards the bottom of the screen"), FromUp.Dot(ScreenUp) < 0.0 && FromUp.Dot(Up) < 1.0 - 1.0e-6);
	});

	It(TEXT("raises the system map's view with a gamepad-sized step (F10)"), [this]()
	{
		// The system map looks down from an elevation of 1.5 rad (4.06 degrees from the vertical), ecliptic north up. A step
		// ending within 5.73 degrees of the vertical was rejected, so the gamepad (6 pixels a frame) could never tilt it.
		const FVector3d North(0.0, 0.0, 1.0);
		const double MapElevationRad = -1.5;
		const double AzimuthRad = 0.3;
		const FVector3d MapLook(FMath::Cos(MapElevationRad) * FMath::Cos(AzimuthRad), FMath::Cos(MapElevationRad) * FMath::Sin(AzimuthRad), FMath::Sin(MapElevationRad));
		const FVector3d MapScreenUp = (North - MapLook * MapLook.Dot(North)).GetSafeNormal(); // the rendered view's up
		const FVector3d Raised = Rue::Camera::StepFreeLook(MapLook, North, MapScreenUp, 0.0, 6.0 * AuditLookRadPerPixel);
		TestTrue(ValueMessage(TEXT("elevation after one gamepad step (rad)"), ElevationRad(Raised, North), MapElevationRad + 6.0 * AuditLookRadPerPixel),
			FMath::IsNearlyEqual(ElevationRad(Raised, North), MapElevationRad + 6.0 * AuditLookRadPerPixel, 1.0e-9));
		const FVector3d Horizontal = FVector3d(Raised.X, Raised.Y, 0.0).GetSafeNormal();
		TestTrue(TEXT("same heading"), Horizontal.Dot(FVector3d(FMath::Cos(AzimuthRad), FMath::Sin(AzimuthRad), 0.0)) > 1.0 - 1.0e-12);
	});

	It(TEXT("clamps the elevation at 84.27 degrees and turns about the local vertical"), [this]()
	{
		const FVector3d Up = FVector3d(0.0, 0.6, 0.8);
		const FVector3d East = FVector3d(1.0, 0.0, 0.0); // horizontal for this Up
		FVector3d Look = East;
		for (int32 Step = 0; Step < 30; ++Step)
		{
			Look = Rue::Camera::StepFreeLook(Look, Up, Up, 0.0, 0.1);
		}
		TestTrue(ValueMessage(TEXT("upward drag stops at the limit (rad)"), ElevationRad(Look, Up), Rue::Camera::MaxFreeLookElevationRad),
			FMath::IsNearlyEqual(ElevationRad(Look, Up), Rue::Camera::MaxFreeLookElevationRad, 1.0e-9) && Look.Dot(East) > 0.0);
		for (int32 Step = 0; Step < 60; ++Step)
		{
			Look = Rue::Camera::StepFreeLook(Look, Up, Up, 0.0, -0.1);
		}
		TestTrue(ValueMessage(TEXT("downward drag stops at the limit (rad)"), ElevationRad(Look, Up), -Rue::Camera::MaxFreeLookElevationRad),
			FMath::IsNearlyEqual(ElevationRad(Look, Up), -Rue::Camera::MaxFreeLookElevationRad, 1.0e-9) && Look.Dot(East) > 0.0);

		// Yaw: positive turns left about Up (mouse right sends a negative yaw), the elevation is unchanged.
		const FVector3d Level = Rue::Camera::StepFreeLook(East, Up, Up, 0.1, 0.0);
		const FVector3d Expected = FQuat4d(Up, 0.1).RotateVector(East);
		TestTrue(ValueMessage(TEXT("yaw about the local vertical"), Level, Expected), Rue::Tests::VectorNearlyEqual(Level, Expected, 1.0e-12));
		TestTrue(TEXT("degenerate input leaves the look unchanged"), Rue::Camera::StepFreeLook(East, FVector3d::ZeroVector, Up, 0.1, 0.1) == East
			&& Rue::Camera::StepFreeLook(East, Up, Up, Rue::Tests::NaN(), 0.1) == East);
		const FVector3d NotFinite(Rue::Tests::NaN(), 0.0, 0.0);
		TestTrue(TEXT("a non-finite up axis leaves the look unchanged"), Rue::Camera::StepFreeLook(East, NotFinite, Up, 0.1, 0.1) == East);
		// Straight down with a screen axis that is not finite (a broken camera rotation): it still tilts, towards some horizontal
		// heading, instead of returning NaN into the camera's view.
		const FVector3d Tilted = Rue::Camera::StepFreeLook(-Up, Up, NotFinite, 0.0, 0.01);
		TestTrue(ValueMessage(TEXT("a non-finite screen axis still tilts a vertical view (elevation, rad)"), ElevationRad(Tilted, Up), -UE_DOUBLE_HALF_PI + 0.01),
			AuditIsFinite(Tilted) && FMath::IsNearlyEqual(ElevationRad(Tilted, Up), -UE_DOUBLE_HALF_PI + 0.01, 1.0e-9));
	});

	It(TEXT("wraps any finite azimuth to between -pi and pi in constant time (F79)"), [this]()
	{
		// A saved azimuth of 1e17 rad made the unwinding loop in CaptureView spin forever (1e17 - 2 pi == 1e17).
		for (const double Angle : { 1.0e17, -1.0e17, 1.0e300, -3.0e200, 1000.0, -2.5, 3.5 * UE_DOUBLE_PI, -3.5 * UE_DOUBLE_PI, UE_DOUBLE_PI, -UE_DOUBLE_PI, 0.0 })
		{
			const double Wrapped = Rue::Camera::WrapAngleRad(Angle);
			TestTrue(FString::Printf(TEXT("%g wraps into [-pi, pi]: %.17g"), Angle, Wrapped), FMath::IsFinite(Wrapped) && FMath::Abs(Wrapped) <= UE_DOUBLE_PI);
		}
		TestTrue(TEXT("an angle in range is unchanged"), Rue::Camera::WrapAngleRad(-2.5) == -2.5 && Rue::Camera::WrapAngleRad(UE_DOUBLE_PI) == UE_DOUBLE_PI);
		TestTrue(ValueMessage(TEXT("1000 rad keeps its direction"), Rue::Camera::WrapAngleRad(1000.0), FMath::Atan2(FMath::Sin(1000.0), FMath::Cos(1000.0))),
			FMath::IsNearlyEqual(Rue::Camera::WrapAngleRad(1000.0), FMath::Atan2(FMath::Sin(1000.0), FMath::Cos(1000.0)), 1.0e-9));
		TestTrue(TEXT("3.5 pi is -0.5 pi"), FMath::IsNearlyEqual(Rue::Camera::WrapAngleRad(3.5 * UE_DOUBLE_PI), -0.5 * UE_DOUBLE_PI, 1.0e-12));
		TestTrue(TEXT("not finite becomes 0"), Rue::Camera::WrapAngleRad(Rue::Tests::NaN()) == 0.0 && Rue::Camera::WrapAngleRad(Rue::Tests::Infinity()) == 0.0);
	});
}

BEGIN_DEFINE_SPEC(FRueAuditPawnSavedViewSpec, "RUE.Audit.SavedView", RUE_UNIT_TEST_FLAGS)
END_DEFINE_SPEC(FRueAuditPawnSavedViewSpec)

void FRueAuditPawnSavedViewSpec::Define()
{
	It(TEXT("round-trips a body-fixed free view, written with the key only when set (F14)"), [this]()
	{
		const FRueExplorationState State = MakeBodyFixedState();
		TArray<FString> Errors;
		TestTrue(TEXT("valid: ") + FString::Join(Errors, TEXT(" | ")), Rue::Save::Validate(State, Errors));
		const FString Json = Rue::Save::ToJson(State);
		TestTrue(TEXT("marked in the JSON"), Json.Contains(TEXT("\"bodyFixed\": true")));
		FRueExplorationState Loaded;
		TArray<FString> Warnings;
		if (!TestTrue(TEXT("loads: ") + FString::Join(Errors, TEXT(" | ")), Rue::Save::FromJson(Json, Loaded, Errors, &Warnings)))
		{
			return;
		}
		TestEqual(TEXT("no warnings"), Warnings.Num(), 0);
		TestTrue(TEXT("the view stays body-fixed, vectors exact"), Loaded.View.bBodyFixed && Loaded.View.OffsetFromAnchorM == State.View.OffsetFromAnchorM
			&& Loaded.View.LookDirection == State.View.LookDirection);
		TestTrue(TEXT("the bookmark stays body-fixed"), Loaded.Log.Bookmarks.Num() == 1 && Loaded.Log.Bookmarks[0].View.bBodyFixed);
		TestEqual(TEXT("re-serialization is stable"), Rue::Save::ToJson(Loaded), Json);

		FRueExplorationState Ecliptic = State;
		Ecliptic.View.bBodyFixed = false;
		Ecliptic.Log.Bookmarks.Reset();
		TestFalse(TEXT("an ecliptic view is written exactly as before, without the key"), Rue::Save::ToJson(Ecliptic).Contains(TEXT("bodyFixed")));
	});

	It(TEXT("loads saves and bookmarks written before the key existed with their ecliptic meaning (F14)"), [this]()
	{
		// A 1.3.1 quick save: free views without "bodyFixed".
		const FString OldSave = TEXT(R"json({
	"schema": "rue.exploration-state",
	"schemaVersion": 1,
	"savedAtUtc": "2026-12-01T12:00:00Z",
	"datasets": [ "rue.solar-system.jpl" ],
	"clock": { "secondsSinceJ2000": 849268800, "rate": 1, "paused": false },
	"selectedId": "moon",
	"view": { "mode": "free", "anchorId": "moon", "offsetFromAnchorM": [ 1737406, 0, 0 ], "lookDirection": [ -1, 0, 0 ],
		"orbit": { "distanceM": 6949600, "azimuthRad": 0.5, "elevationRad": 0.2 }, "speedMultiplier": 1 },
	"bookmarks": [ { "name": "Beside the ship", "createdAtSecondsSinceJ2000": 849268700,
		"view": { "mode": "free", "anchorId": "moon", "offsetFromAnchorM": [ 0, 1737406, 0 ], "lookDirection": [ 0, -1, 0 ],
			"orbit": { "distanceM": 6949600, "azimuthRad": 0.5, "elevationRad": 0.2 }, "speedMultiplier": 1 } } ],
	"discoveries": []
})json");
		FRueExplorationState Loaded;
		TArray<FString> Errors, Warnings;
		if (!TestTrue(TEXT("loads: ") + FString::Join(Errors, TEXT(" | ")), Rue::Save::FromJson(OldSave, Loaded, Errors, &Warnings)))
		{
			return;
		}
		TestEqual(TEXT("no warnings"), Warnings.Num(), 0);
		TestFalse(TEXT("the view is ecliptic"), Loaded.View.bBodyFixed);
		TestTrue(TEXT("its offset is unchanged"), Loaded.View.OffsetFromAnchorM == FVector3d(1737406.0, 0.0, 0.0));
		TestTrue(TEXT("the bookmark is ecliptic"), Loaded.Log.Bookmarks.Num() == 1 && !Loaded.Log.Bookmarks[0].View.bBodyFixed);
	});

	It(TEXT("rejects bodyFixed on a view that is not free, and a bodyFixed that is not a boolean (F14)"), [this]()
	{
		FRueExplorationState State = MakeBodyFixedState();
		State.View.Mode = ERueSavedViewMode::Orbit;
		TArray<FString> Errors;
		TestFalse(TEXT("an orbit view cannot be body-fixed"), Rue::Save::Validate(State, Errors));
		TestTrue(TEXT("named: ") + FString::Join(Errors, TEXT(" | ")), FString::Join(Errors, TEXT(" | ")).Contains(TEXT("view.bodyFixed")));
		const FString TypeErrors = LoadErrorsAfterEdit(*this, MakeBodyFixedState(), TEXT("\"bodyFixed\": true"), TEXT("\"bodyFixed\": \"yes\""));
		TestTrue(TEXT("a string is not a boolean: ") + TypeErrors, TypeErrors.Contains(TEXT("bodyFixed: wrong type")));
	});

	It(TEXT("rejects a saved orbit azimuth beyond 2 pi, which no build writes (F79)"), [this]()
	{
		// Loaded, it was kept as is; the next F5, B, M or N then unwound it in a loop that never ended.
		const FString LoadErrors = LoadErrorsAfterEdit(*this, MakeBodyFixedState(), TEXT("\"azimuthRad\": -2.5"), TEXT("\"azimuthRad\": 1e17"));
		TestTrue(TEXT("a huge azimuth fails the load: ") + LoadErrors, LoadErrors.Contains(TEXT("view.orbit.azimuthRad")) && LoadErrors.Contains(TEXT("bookmarks[0].view.orbit.azimuthRad")));
		FRueExplorationState State = MakeBodyFixedState();
		State.View.OrbitAzimuthRad = 3.1415927410125732; // unwound with the float pi by earlier builds
		TArray<FString> Errors;
		TestTrue(TEXT("azimuths written by earlier builds stay valid"), Rue::Save::Validate(State, Errors));
		State.Log.Bookmarks[0].View.OrbitAzimuthRad = -7.0;
		TestFalse(TEXT("a bookmark's azimuth beyond 2 pi is rejected"), Rue::Save::Validate(State, Errors));
	});

	It(TEXT("holds views out to the camera's range, the Local Group and the Virgo cluster (F80)"), [this]()
	{
		// The camera zooms out to 1e24 m, but saves stopped at 1e22 m: the galaxy map zoomed out to the Local Group, or a free
		// flight towards M87, could be neither saved nor bookmarked.
		FRueExplorationState State = MakeBodyFixedState();
		State.View.Mode = ERueSavedViewMode::Orbit;
		State.View.bBodyFixed = false;
		State.View.AnchorId = AuditId(TEXT("milky-way"));
		State.View.OffsetFromAnchorM = FVector3d(0.0, 0.0, 1.0e24);
		State.View.OrbitDistanceM = 1.0e24;
		FRueBookmark Far;
		Far.Name = TEXT("Halfway to M87");
		Far.View.Mode = ERueSavedViewMode::Free;
		Far.View.AnchorId = AuditId(TEXT("m31"));
		Far.View.OffsetFromAnchorM = FVector3d(-2.0e23, 4.0e23, 2.0e23);
		Far.View.OrbitDistanceM = 1.0e24; // the last orbit zoom, carried by a free view
		State.Log.Bookmarks.Reset();
		State.Log.Bookmarks.Add(Far);
		TArray<FString> Errors;
		TestTrue(TEXT("valid: ") + FString::Join(Errors, TEXT(" | ")), Rue::Save::Validate(State, Errors));
		FRueExplorationState Loaded;
		if (TestTrue(TEXT("loads: ") + FString::Join(Errors, TEXT(" | ")), Rue::Save::FromJson(Rue::Save::ToJson(State), Loaded, Errors)))
		{
			TestTrue(TEXT("orbit distance and offsets exact"), Loaded.View.OrbitDistanceM == 1.0e24 && Loaded.View.OffsetFromAnchorM == State.View.OffsetFromAnchorM
				&& Loaded.Log.Bookmarks.Num() == 1 && Loaded.Log.Bookmarks[0].View.OffsetFromAnchorM == Far.View.OffsetFromAnchorM);
		}
		TestTrue(TEXT("saved views reach twice the camera's 1e24 m range"), Rue::Save::MaxViewDistanceM >= 2.0e24);

		State.View.OffsetFromAnchorM = FVector3d(0.0, 0.0, 2.0e25);
		Errors.Reset();
		TestFalse(TEXT("beyond the limit is still rejected"), Rue::Save::Validate(State, Errors));
		TestTrue(TEXT("named: ") + FString::Join(Errors, TEXT(" | ")), FString::Join(Errors, TEXT(" | ")).Contains(TEXT("view.offsetFromAnchorM")));
		State.View.OffsetFromAnchorM = FVector3d(0.0, 0.0, 1.0e24);
		State.View.OrbitDistanceM = Rue::Tests::NaN();
		Errors.Reset();
		TestFalse(TEXT("a non-finite orbit distance is still rejected"), Rue::Save::Validate(State, Errors));
	});
}

// --- RUE.Runtime.AuditPawnScenario -----------------------------------------------------------------------------------

namespace
{
	/**
	 * Clock rate of the parked-ship steps: a day per second. The Moon (about 30 km/s around the Sun) then moves about 2.6
	 * million km per second of wall time, 13,000 km per frame at 200 frames/s: a camera one clock step old is far outside every
	 * tolerance below, and beyond the 100 km within which V gets back into a parked ship.
	 */
	constexpr double PawnAuditRate = 86400.0;
	/** Frames a key's effect is waited for: the controller handles a key in its next tick. */
	constexpr int32 PawnAuditMaxKeyFrames = 30;

	struct FPawnAuditContext
	{
		UWorld* World = nullptr;
		ARuePlayerController* Controller = nullptr;
		ARueExplorerPawn* Pawn = nullptr;
		URueUniverseSubsystem* Universe = nullptr;
		URueSimulationSubsystem* Simulation = nullptr;
		URueExplorationSubsystem* Exploration = nullptr;
		URueClockSubsystem* Clock = nullptr;

		static FPawnAuditContext Get()
		{
			FPawnAuditContext Context;
			Context.World = Rue::Tests::RuntimeScenarioWorld();
			if (Context.World)
			{
				Context.Controller = Cast<ARuePlayerController>(Context.World->GetFirstPlayerController());
				Context.Pawn = Context.Controller ? Context.Controller->GetExplorerPawn() : nullptr;
				UGameInstance* GameInstance = Context.World->GetGameInstance();
				Context.Universe = GameInstance ? GameInstance->GetSubsystem<URueUniverseSubsystem>() : nullptr;
				Context.Simulation = Context.World->GetSubsystem<URueSimulationSubsystem>();
				Context.Exploration = Context.World->GetSubsystem<URueExplorationSubsystem>();
				Context.Clock = Context.World->GetSubsystem<URueClockSubsystem>();
			}
			return Context;
		}

		bool IsValid() const { return Controller && Pawn && Universe && Simulation && Exploration && Clock; }
	};

	struct FPawnAuditState
	{
		/** Step of the latent command running now; a command that returns false lets exactly one frame run. */
		int32 Step = 0;
		int32 Frames = 0;
		double WaitedS = 0.0;
		/** The clock, the movement speed and the bookmarks as the scenario found them; put back at its end. */
		double StartTimeS = 0.0;
		double StartRate = 1.0;
		bool bStartPaused = false;
		float StartMoveSpeed = 1.0f;
		int32 StartBookmarks = 0;
		int32 BookmarksBefore = 0;
		/** Distance (m) and view cosine from the camera to the parked ship, before the system map. */
		double ShipDistanceM = 0.0;
		double ShipCos = 0.0;
		FVector3d MoonBeforeM = FVector3d::ZeroVector;
		FVector3d LandedDirection = FVector3d::ZeroVector;
		FVector3d CameraBeforeM = FVector3d::ZeroVector;
	};

	/** Presses or releases a key as the keyboard does: the player controller handles it in its next tick, after the clock's step. */
	void SendAuditKey(ARuePlayerController& Controller, const FKey& Key, EInputEvent KeyEvent)
	{
		Controller.InputKey(FInputKeyEventArgs::CreateSimulated(Key, KeyEvent, KeyEvent == IE_Released ? 0.0f : 1.0f));
	}

	/** Distance from the camera to the parked ship (m) and the cosine of the angle between the view and the ship. */
	bool MeasureParkedShip(const FPawnAuditContext& C, double& OutDistanceM, double& OutCos)
	{
		FVector3d ShipM;
		FQuat4d ShipOrientation;
		if (!C.Pawn->GetParkedShip(ShipM, ShipOrientation))
		{
			return false;
		}
		const FVector3d ToShip = ShipM - C.Pawn->GetCameraPositionM();
		OutDistanceM = ToShip.Size();
		OutCos = ToShip.GetSafeNormal().Dot(C.Pawn->GetViewDirectionDomain().GetSafeNormal());
		return true;
	}

	/** Removes the bookmarks after the first Count (the scenario's own), newest first. */
	void RemoveBookmarksAfter(const FPawnAuditContext& C, int32 Count)
	{
		for (int32 Index = C.Exploration->GetLog().Bookmarks.Num() - 1; Index >= FMath::Max(Count, 0); --Index)
		{
			C.Controller->RemoveBookmark(Index);
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRueAuditPawnScenarioTest, "RUE.Runtime.AuditPawnScenario",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FRueAuditPawnScenarioTest::RunTest(const FString& Parameters)
{
	const FPawnAuditContext Start = FPawnAuditContext::Get();
	if (!TestTrue(TEXT("game world, controller, pawn and subsystems"), Start.IsValid()))
	{
		return false;
	}
	if (!TestTrue(TEXT("scratch user settings (defaults), not the user's file"), Rue::Tests::BeginRuntimeScenario(TEXT("auditpawn"))))
	{
		return false;
	}
	FAutomationTestBase* Test = this;
	const TSharedRef<FPawnAuditState> State = MakeShared<FPawnAuditState>();
	State->StartTimeS = Start.Clock->GetClock().GetSecondsSinceJ2000();
	State->StartRate = Start.Clock->GetClock().GetRate();
	State->bStartPaused = Start.Clock->GetClock().IsPaused();
	State->StartMoveSpeed = Start.Pawn->MoveSpeedMultiplier;
	State->StartBookmarks = Start.Exploration->GetLog().Bookmarks.Num();

	// 0) The solar system, time paused, the ship landed at 0 N 0 E on the Moon (nose north); the flight model settles it on
	//    the terrain in the next frames.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FPawnAuditContext C = FPawnAuditContext::Get();
		if (!Test->TestTrue(TEXT("game session"), C.IsValid()))
		{
			return true;
		}
		State->WaitedS += C.World->GetDeltaSeconds();
		if (!C.Controller->HasInitialView() && State->WaitedS < 30.0)
		{
			return false;
		}
		Test->TestTrue(TEXT("start in the solar system"), C.Controller->ReturnToSol());
		C.Clock->ApplyControl(TEXT("AuditPawnSetUp"), [](FRueSimulationClock& Clock) { Clock.Pause(); return ERueClockResult::Ok; });
		const FRueObjectId MoonId = AuditId(TEXT("moon"));
		const int32 MoonIndex = C.Simulation->GetEphemeris().FindIndex(MoonId);
		const FRueBodyState* MoonState = C.Simulation->FindState(MoonId);
		if (!Test->TestTrue(TEXT("the Moon is loaded"), MoonState != nullptr && MoonIndex != INDEX_NONE))
		{
			return true;
		}
		const FQuat4d MoonToEcliptic = MoonState->BodyToEcliptic;
		const double MoonRadiusM = C.Simulation->GetEphemeris().GetRecord(MoonIndex).MeanRadiusM.Get(AuditMoonRadiusM);
		const FVector3d UpBodyFixed(1.0, 0.0, 0.0);
		const FVector3d NorthBodyFixed(0.0, 0.0, 1.0);
		FRueSavedView Landed;
		Landed.Mode = ERueSavedViewMode::Ship;
		Landed.AnchorId = MoonId;
		Landed.ShipPhase = ERueSavedShipPhase::Landed;
		Landed.ShipLandedBodyFixedM = UpBodyFixed * (MoonRadiusM + FRueFlightTuning().ClearanceM);
		Landed.ShipLandedBodyFixedOrientation = FRotationMatrix::MakeFromXZ(NorthBodyFixed, UpBodyFixed).ToQuat();
		Landed.OffsetFromAnchorM = MoonToEcliptic.RotateVector(Landed.ShipLandedBodyFixedM);
		Landed.ShipOrientation = (MoonToEcliptic * Landed.ShipLandedBodyFixedOrientation).GetNormalized();
		Landed.LookDirection = MoonToEcliptic.RotateVector(NorthBodyFixed);
		FString Error;
		const bool bPlaced = C.Pawn->ApplyView(Landed, &Error);
		Test->TestTrue(TEXT("the ship stands on the Moon ") + Error, bPlaced && C.Pawn->IsShipActive());
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.2f));
	// Step out (V, time still paused) into the free camera beside the parked ship, then let time run at a day per second: the
	// free camera travels and turns with the Moon.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test]()
	{
		const FPawnAuditContext C = FPawnAuditContext::Get();
		if (!C.IsValid())
		{
			return true;
		}
		Test->TestTrue(TEXT("landed"), C.Pawn->IsShipActive() && C.Pawn->GetShipState().Phase == ERueShipPhase::Landed);
		C.Controller->ToggleShip();
		FVector3d ShipM;
		FQuat4d ShipOrientation;
		Test->TestTrue(TEXT("stepped out beside the parked ship"), C.Pawn->GetCameraMode() == ERueCameraMode::Free
			&& C.Pawn->GetParkedShip(ShipM, ShipOrientation) && (ShipM - C.Pawn->GetCameraPositionM()).Size() < 100.0);
		C.Clock->ApplyControl(TEXT("AuditPawnRun"), [](FRueSimulationClock& Clock) { Clock.Resume(); return Clock.SetRate(PawnAuditRate); });
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.3f));

	// 1) F96: B. The controller's tick adds the bookmark after the clock's step and before the pawn's tick; it must hold the
	//    camera's place at the frame's time, as the pawn leaves it at the end of that frame (before the fix it was one clock
	//    step of the Moon's motion off, thousands of km here).
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FPawnAuditContext C = FPawnAuditContext::Get();
		if (!C.IsValid())
		{
			return true;
		}
		if (State->Step == 0)
		{
			Test->TestTrue(TEXT("F96: B is the bookmark key"), C.Controller->IsKeyMapped(TEXT("Bookmark"), EKeys::B));
			State->BookmarksBefore = C.Exploration->GetLog().Bookmarks.Num();
			SendAuditKey(*C.Controller, EKeys::B, IE_Pressed);
			State->Step = 1;
			State->Frames = 0;
			return false;
		}
		const TArray<FRueBookmark>& Bookmarks = C.Exploration->GetLog().Bookmarks;
		if (Bookmarks.Num() == State->BookmarksBefore && ++State->Frames < PawnAuditMaxKeyFrames)
		{
			return false;
		}
		SendAuditKey(*C.Controller, EKeys::B, IE_Released);
		State->Step = 0;
		if (!Test->TestEqual(TEXT("F96: B made one bookmark"), Bookmarks.Num(), State->BookmarksBefore + 1))
		{
			RemoveBookmarksAfter(C, State->BookmarksBefore);
			return true;
		}
		const FRueSavedView Marked = Bookmarks.Last().View;
		RemoveBookmarksAfter(C, State->BookmarksBefore);
		const FRueSavedView Now = C.Pawn->CaptureView();
		Test->TestTrue(TEXT("F96: B made a free view of the Moon in its body-fixed axes (F14)"), Marked.Mode == ERueSavedViewMode::Free
			&& Marked.AnchorId == AuditId(TEXT("moon")) && Now.AnchorId == Marked.AnchorId && Marked.bBodyFixed && Now.bBodyFixed);
		const double OffsetErrorM = (Marked.OffsetFromAnchorM - Now.OffsetFromAnchorM).Size();
		Test->AddInfo(FString::Printf(TEXT("F96: the bookmark made by B is %.6f m from the camera at the end of its frame"), OffsetErrorM));
		Test->TestTrue(FString::Printf(TEXT("F96: B holds the camera's place at the frame's time (%.3f m off)"), OffsetErrorM), OffsetErrorM < 1.0);
		Test->TestTrue(TEXT("F96: ... and its view"), Marked.LookDirection.Dot(Now.LookDirection) > 1.0 - 1.0e-9);
		return true;
	}));

	// 2) F96 and F14: M, time running in the system map, then M again. The view is captured in the controller's tick at the
	//    frame's time, in the Moon's body-fixed axes: the camera comes back beside the parked ship, which turned with the Moon.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FPawnAuditContext C = FPawnAuditContext::Get();
		if (!C.IsValid())
		{
			return true;
		}
		const FRueBodyState* MoonState = C.Simulation->FindState(AuditId(TEXT("moon")));
		const bool bMoon = MoonState != nullptr;
		const FVector3d MoonM = bMoon ? MoonState->PositionM : FVector3d::ZeroVector;
		if (State->Step == 0)
		{
			Test->TestTrue(TEXT("F14: M is the system map key"), C.Controller->IsKeyMapped(TEXT("Map"), EKeys::M));
			if (!Test->TestTrue(TEXT("F14: beside the parked ship before the map"), bMoon && MeasureParkedShip(C, State->ShipDistanceM, State->ShipCos)))
			{
				return true;
			}
			State->MoonBeforeM = MoonM;
			SendAuditKey(*C.Controller, EKeys::M, IE_Pressed);
			State->Step = 1;
			State->Frames = 0;
			return false;
		}
		if (State->Step == 1)
		{
			if (!C.Controller->IsMapView() && ++State->Frames < PawnAuditMaxKeyFrames)
			{
				return false;
			}
			SendAuditKey(*C.Controller, EKeys::M, IE_Released);
			if (!Test->TestTrue(TEXT("F14: M opened the system map"), C.Controller->IsMapView()))
			{
				State->Step = 0;
				return true;
			}
			State->Step = 2;
			State->WaitedS = 0.0;
			return false;
		}
		if (State->Step == 2)
		{
			State->WaitedS += C.World->GetDeltaSeconds();
			if (State->WaitedS < 0.3)
			{
				return false;
			}
			SendAuditKey(*C.Controller, EKeys::M, IE_Pressed);
			State->Step = 3;
			State->Frames = 0;
			return false;
		}
		if (C.Controller->IsMapView() && ++State->Frames < PawnAuditMaxKeyFrames)
		{
			return false;
		}
		SendAuditKey(*C.Controller, EKeys::M, IE_Released);
		State->Step = 0;
		Test->TestTrue(TEXT("F14: the second M returned to the free camera"), !C.Controller->IsMapView() && C.Pawn->GetCameraMode() == ERueCameraMode::Free);
		double DistanceM = 0.0;
		double Cos = 0.0;
		if (!Test->TestTrue(TEXT("F14: the ship is still parked"), bMoon && MeasureParkedShip(C, DistanceM, Cos)))
		{
			return true;
		}
		const double MoonMovedM = (MoonM - State->MoonBeforeM).Size();
		Test->AddInfo(FString::Printf(TEXT("F14: the Moon moved %.0f km during the map; the camera is %.4f m from the ship (was %.4f m), cos %.6f (was %.6f)"),
			MoonMovedM / 1000.0, DistanceM, State->ShipDistanceM, Cos, State->ShipCos));
		Test->TestTrue(FString::Printf(TEXT("F14: time ran in the map (the Moon moved %.0f km)"), MoonMovedM / 1000.0), MoonMovedM > 1.0e7);
		Test->TestTrue(FString::Printf(TEXT("F14: the second M comes back beside the parked ship (%.3f m, was %.3f m)"), DistanceM, State->ShipDistanceM),
			FMath::Abs(DistanceM - State->ShipDistanceM) < 1.0);
		Test->TestTrue(FString::Printf(TEXT("F14: ... with the ship in the same place in view (cos %.6f, was %.6f)"), Cos, State->ShipCos),
			FMath::Abs(Cos - State->ShipCos) < 1.0e-4);
		return true;
	}));

	// 3) F96: V beside the parked ship gets back into it at a day per second. Before the fix the controller compared the ship,
	//    placed at the frame's time, with a camera one clock step old, thousands of km away here, and launched a new ship.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FPawnAuditContext C = FPawnAuditContext::Get();
		if (!C.IsValid())
		{
			return true;
		}
		if (State->Step == 0)
		{
			FVector3d ShipM;
			FQuat4d ShipOrientation;
			Test->TestTrue(TEXT("F96: V is the ship key"), C.Controller->IsKeyMapped(TEXT("ToggleShip"), EKeys::V));
			if (!Test->TestTrue(TEXT("F96: the free camera stands beside the parked ship"), C.Pawn->GetCameraMode() == ERueCameraMode::Free
				&& C.Pawn->GetParkedShip(ShipM, ShipOrientation)))
			{
				return true;
			}
			State->LandedDirection = C.Pawn->GetShipState().LandedBodyFixedM.GetSafeNormal();
			SendAuditKey(*C.Controller, EKeys::V, IE_Pressed);
			State->Step = 1;
			State->Frames = 0;
			return false;
		}
		if (!C.Pawn->IsShipActive() && ++State->Frames < PawnAuditMaxKeyFrames)
		{
			return false;
		}
		SendAuditKey(*C.Controller, EKeys::V, IE_Released);
		State->Step = 0;
		// A new ship would be flying ("Ship launched near Moon"); the parked one is still landed where it stood.
		const FRueShipState& ShipState = C.Pawn->GetShipState();
		Test->TestTrue(FString::Printf(TEXT("F96: V gets back into the parked ship at a day per second (\"%s\")"), *C.Exploration->GetMessage()),
			C.Pawn->IsShipActive() && ShipState.Phase == ERueShipPhase::Landed
			&& ShipState.LandedBodyFixedM.GetSafeNormal().Dot(State->LandedDirection) > 1.0 - 1.0e-12);
		// Lift off (J) and leave (V): the ship flies on and is no longer parked on the Moon.
		if (C.Pawn->IsShipActive())
		{
			C.Controller->ToggleLanding();
			C.Controller->ToggleShip();
		}
		return true;
	}));

	// 4) F16: Tab during a fly-to ends the flight where it is (time paused: nothing else moves the camera). W held during the
	//    flight is dropped, not applied in one frame on arrival, and a second Tab orbits the body the flight was going to.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FPawnAuditContext C = FPawnAuditContext::Get();
		if (!C.IsValid())
		{
			return true;
		}
		const FRueObjectId MoonId = AuditId(TEXT("moon"));
		if (State->Step == 0)
		{
			Test->TestTrue(TEXT("F16: at the opening view of Earth"), C.Controller->ReturnToSol());
			C.Clock->ApplyControl(TEXT("AuditPawnFlight"), [](FRueSimulationClock& Clock) { Clock.Pause(); return ERueClockResult::Ok; });
			C.Controller->FocusOn(MoonId);
			if (!Test->TestTrue(TEXT("F16: flying to the Moon"), C.Pawn->IsTransitioning()))
			{
				return true;
			}
			State->Step = 1;
			State->Frames = 0;
			return false;
		}
		if (State->Step == 1)
		{
			// W held for five frames of the flight.
			C.Pawn->AddMoveInput(FVector(1.0, 0.0, 0.0));
			if (++State->Frames >= 5)
			{
				State->Step = 2;
			}
			return false;
		}
		if (State->Step == 2)
		{
			if (!Test->TestTrue(TEXT("F16: still flying when Tab is pressed"), C.Pawn->IsTransitioning()))
			{
				State->Step = 0;
				return true;
			}
			State->CameraBeforeM = C.Pawn->GetCameraPositionM();
			C.Controller->ToggleCameraMode();
			Test->TestFalse(TEXT("F16: Tab ends the flight at once"), C.Pawn->IsTransitioning());
			Test->TestTrue(TEXT("F16: ... in the free camera, with the Moon as the focus"), C.Pawn->GetCameraMode() == ERueCameraMode::Free
				&& C.Pawn->GetFocusId() == MoonId);
			State->Step = 3;
			return false;
		}
		State->Step = 0;
		const double MovedM = (C.Pawn->GetCameraPositionM() - State->CameraBeforeM).Size();
		Test->TestTrue(FString::Printf(TEXT("F16: the camera stays where the flight stopped, without the W held during the flight (moved %.3f m)"), MovedM),
			MovedM < 1.0);
		C.Controller->ToggleCameraMode();
		Test->TestTrue(TEXT("F16: a second Tab orbits the Moon"), C.Pawn->GetCameraMode() == ERueCameraMode::Orbit && C.Pawn->GetFocusId() == MoonId);
		return true;
	}));

	// 5) F70: a star-system entry in free flight leaves the camera's focus in the system left. Tab then orbits the nearest body
	//    the camera can place, instead of an orbit camera that cannot move, look or zoom. One frame: the camera stays near the
	//    Sun, so the seamless entry would switch back to the solar system on a later frame.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test]()
	{
		const FPawnAuditContext C = FPawnAuditContext::Get();
		if (!Test->TestTrue(TEXT("game session"), C.IsValid()) || !Test->TestNotNull(TEXT("galaxy model"), C.Universe->GetGalaxyModel()))
		{
			return true;
		}
		TArray<FRueGalaxyStar> Near;
		C.Universe->GetGalaxyModel()->StarsNear(C.Universe->GetGalacticFrame().GetSunPositionPc(), 8.0, Near);
		Near.RemoveAll([](const FRueGalaxyStar& Candidate) { return Candidate.Star.IsEvolved(); });
		if (!Test->TestTrue(TEXT("F70: a main-sequence galaxy star within 8 pc of the Sun"), Near.Num() > 0))
		{
			return true;
		}
		if (C.Pawn->GetCameraMode() != ERueCameraMode::Free)
		{
			C.Controller->ToggleCameraMode();
		}
		const FRueObjectId OldFocus = C.Pawn->GetFocusId();
		Test->TestTrue(TEXT("F70: entered a galaxy star's system in free flight"), C.Controller->VisitGalaxyStar(Near[0].Id, false)
			&& C.Pawn->GetCameraMode() == ERueCameraMode::Free);
		Test->TestFalse(FString::Printf(TEXT("F70: the focus (%s) belongs to the system left"), *OldFocus.ToString()), C.Pawn->CanLocate(OldFocus));
		C.Controller->ToggleCameraMode();
		Test->TestTrue(FString::Printf(TEXT("F70: Tab orbits a body the camera can place (%s)"), *C.Pawn->GetFocusId().ToString()),
			C.Pawn->GetCameraMode() == ERueCameraMode::Orbit && C.Pawn->CanLocate(C.Pawn->GetFocusId()));
		const double OrbitBeforeM = C.Pawn->GetOrbitDistanceM();
		C.Pawn->AddZoomInput(1.0f);
		Test->TestTrue(TEXT("F70: ... and the wheel zooms"), C.Pawn->GetOrbitDistanceM() < OrbitBeforeM);
		Test->TestTrue(TEXT("back to Sol"), C.Controller->ReturnToSol());
		return true;
	}));

	// 6) F80: the orbit camera zoomed out to its limit (1e24 m, past the Virgo cluster) and free flight out there can be
	//    bookmarked (views stopped at 1e22 m). Tab from an orbit on the far side of M87, 1.5e24 m from the origin, beyond the
	//    free-flight range, does not pull the camera in.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FPawnAuditContext C = FPawnAuditContext::Get();
		if (!C.IsValid())
		{
			return true;
		}
		if (State->Step == 0)
		{
			C.Pawn->AddZoomInput(-250.0f); // the opening view of Earth, zoomed out as far as the wheel goes
			State->Step = 1;
			return false;
		}
		if (State->Step == 1)
		{
			Test->TestTrue(Rue::Tests::ValueMessage(TEXT("F80: the orbit camera at its limit (m)"), C.Pawn->GetOrbitDistanceM(), 1.0e24),
				Rue::Tests::NearlyEqualRelative(C.Pawn->GetOrbitDistanceM(), 1.0e24, 1.0e-9));
			const int32 FarOrbit = C.Controller->AddBookmark(TEXT("Audit pawn far orbit"));
			Test->TestTrue(TEXT("F80: an orbit view 1e24 m out can be bookmarked: ") + C.Exploration->GetMessage(), FarOrbit != INDEX_NONE);
			RemoveBookmarksAfter(C, State->StartBookmarks);
			const FRueObjectId M87 = AuditId(TEXT("m87"));
			FVector3d M87PositionM;
			double M87RadiusM = 0.0;
			if (!Test->TestTrue(TEXT("F80: M87 is placed"), C.Universe->LocateGalaxyObject(M87, M87PositionM, M87RadiusM)))
			{
				State->Step = 0;
				return true;
			}
			const FVector3d Away = M87PositionM.GetSafeNormal();
			C.Pawn->SnapToFocus(M87, 1.0e24, FMath::Atan2(Away.Y, Away.X), FMath::Asin(FMath::Clamp(Away.Z, -1.0, 1.0)));
			State->CameraBeforeM = C.Pawn->GetCameraPositionM();
			Test->TestTrue(Rue::Tests::ValueMessage(TEXT("F80: orbiting M87 beyond the free-flight range (m from the origin)"), State->CameraBeforeM.Size(), 1.5e24),
				State->CameraBeforeM.Size() > 1.4e24);
			C.Controller->ToggleCameraMode();
			State->Step = 2;
			return false;
		}
		State->Step = 0;
		const double JumpM = (C.Pawn->GetCameraPositionM() - State->CameraBeforeM).Size();
		Test->TestTrue(FString::Printf(TEXT("F80: Tab out there keeps the camera where the orbit left it (moved %.3g m)"), JumpM),
			C.Pawn->GetCameraMode() == ERueCameraMode::Free && JumpM < 1.0e10);
		const int32 Beyond = C.Controller->AddBookmark(TEXT("Audit pawn beyond M87"));
		Test->TestTrue(TEXT("F80: free flight out there can be bookmarked: ") + C.Exploration->GetMessage(), Beyond != INDEX_NONE);
		RemoveBookmarksAfter(C, State->StartBookmarks);
		return true;
	}));

	// Clean up for the following runtime scenarios: no key held, no test bookmark, no ship parked on the Moon, the solar system,
	// and the clock and the movement speed as this scenario found them.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FPawnAuditContext C = FPawnAuditContext::Get();
		if (C.IsValid())
		{
			for (const FKey& Released : { EKeys::B, EKeys::M, EKeys::V })
			{
				SendAuditKey(*C.Controller, Released, IE_Released);
			}
			RemoveBookmarksAfter(C, State->StartBookmarks);
			Test->TestTrue(TEXT("back to Sol"), C.Controller->ReturnToSol());
			if (C.Pawn->GetShipState().Phase == ERueShipPhase::Landed)
			{
				// Still parked on the Moon (a step above stopped early): put the ship in flight far from it and leave it.
				FRueSavedView Flying;
				Flying.Mode = ERueSavedViewMode::Ship;
				Flying.AnchorId = AuditId(TEXT("earth"));
				Flying.OffsetFromAnchorM = FVector3d(1.0e8, 0.0, 0.0);
				Flying.ShipPhase = ERueSavedShipPhase::Flying;
				C.Pawn->ApplyView(Flying);
				C.Controller->ReturnToSol();
			}
			const double RestoreTimeS = State->StartTimeS;
			const double RestoreRate = State->StartRate;
			const bool bRestorePaused = State->bStartPaused;
			C.Clock->ApplyControl(TEXT("AuditPawnRestoreClock"), [RestoreTimeS, RestoreRate, bRestorePaused](FRueSimulationClock& Clock)
			{
				bRestorePaused ? Clock.Pause() : Clock.Resume();
				const ERueClockResult RateResult = Clock.SetRate(RestoreRate);
				const ERueClockResult TimeResult = Clock.SetSecondsSinceJ2000(RestoreTimeS);
				return RateResult != ERueClockResult::Ok ? RateResult : TimeResult;
			});
			C.Pawn->MoveSpeedMultiplier = State->StartMoveSpeed;
		}
		Rue::Tests::EndRuntimeScenario(TEXT("auditpawn"));
		return true;
	}));
	return true;
}

#endif
