#include "Tests/RueTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Exploration/RueFlightModel.h"

using Rue::Tests::ValueMessage;

namespace
{
	constexpr double EarthRadiusM = 6.371e6;
	constexpr double MoonRadiusM = 1.7374e6;
	constexpr double StepS = 1.0 / 60.0;

	FRueFlightBody MakeBody(double RadiusM, double SpeedReferenceM = -1.0)
	{
		FRueFlightBody Body;
		Body.RadiusM = RadiusM;
		Body.SpeedReferenceDistanceM = SpeedReferenceM;
		return Body;
	}

	/** Steps until Phase == Landed or MaxSeconds pass; returns the elapsed time. Checks the surface is never penetrated. */
	double RunUntilLanded(FAutomationTestBase& Test, FRueShipState& Ship, const FRueFlightBody& Body, const FRueShipInput& Input, double MaxSeconds)
	{
		const FRueFlightTuning Tuning;
		double Elapsed = 0.0;
		while (Ship.Phase != ERueShipPhase::Landed && Elapsed < MaxSeconds)
		{
			Rue::Flight::Step(Ship, Input, Body, StepS, Tuning);
			Elapsed += StepS;
			if (Ship.PositionM.Size() < Body.RadiusM + Tuning.ClearanceM - 1.0e-6)
			{
				Test.AddError(FString::Printf(TEXT("penetrated the surface at t = %.2f s"), Elapsed));
				break;
			}
		}
		return Elapsed;
	}
}

BEGIN_DEFINE_SPEC(FRueFlightSpec, "RUE.Exploration.Flight", RUE_UNIT_TEST_FLAGS)
END_DEFINE_SPEC(FRueFlightSpec)

void FRueFlightSpec::Define()
{
	It(TEXT("accelerates to the assisted cruise speed and stops when the input is released"), [this]()
	{
		FRueShipState Ship;
		Ship.PositionM = FVector3d(0.0, 0.0, EarthRadiusM + 2000.0);
		const FRueFlightBody Body = MakeBody(EarthRadiusM, 1000.0); // reference distance 1 km -> 600 m/s
		FRueShipInput Forward;
		Forward.Translation = FVector3d(1.0, 0.0, 0.0);
		for (int32 Step = 0; Step < 300; ++Step)
		{
			Rue::Flight::Step(Ship, Forward, Body, StepS);
		}
		const double Expected = 600.0 * (1.0 - FMath::Exp(-5.0 / 0.6));
		TestTrue(ValueMessage(TEXT("speed after 5 s"), Ship.VelocityMPerS.Size(), Expected), FMath::Abs(Ship.VelocityMPerS.Size() - Expected) < 1.0);
		TestTrue(TEXT("moves along the ship's forward axis (+X)"), Ship.VelocityMPerS.GetSafeNormal().X > 0.9999);

		const FRueShipInput Idle;
		for (int32 Step = 0; Step < 300; ++Step)
		{
			Rue::Flight::Step(Ship, Idle, Body, StepS);
		}
		TestTrue(ValueMessage(TEXT("speed after release"), Ship.VelocityMPerS.Size(), 0.0), Ship.VelocityMPerS.Size() < 1.0);
		TestTrue(TEXT("boost multiplies the cruise speed"),
			Rue::Flight::CruiseSpeedMPerS(1000.0, FRueShipInput{ FVector3d::ZeroVector, FVector3d::ZeroVector, true, 1.0 }, FRueFlightTuning()) == 6000.0);
	});

	It(TEXT("maps input axes: right strafes right, pitch up raises the nose, yaw right turns right"), [this]()
	{
		const FRueFlightBody Body = MakeBody(EarthRadiusM, 1000.0);
		FRueShipState Ship;
		Ship.PositionM = FVector3d(0.0, 0.0, EarthRadiusM + 5000.0);
		FRueShipInput Right;
		Right.Translation = FVector3d(0.0, 1.0, 0.0);
		Rue::Flight::Step(Ship, Right, Body, 0.1);
		TestTrue(TEXT("right input moves towards -Y (ship Y is left)"), Ship.VelocityMPerS.Y < 0.0);

		FRueShipState Pitch;
		FRueShipInput PitchUp;
		PitchUp.Rotation = FVector3d(0.0, 1.0, 0.0);
		Pitch.PositionM = Ship.PositionM;
		Rue::Flight::Step(Pitch, PitchUp, Body, 0.1);
		TestTrue(TEXT("pitch up tilts the nose towards +Z"), Pitch.Orientation.GetAxisX().Z > 0.0);

		FRueShipState Yaw;
		FRueShipInput YawRight;
		YawRight.Rotation = FVector3d(0.0, 0.0, 1.0);
		Yaw.PositionM = Ship.PositionM;
		Rue::Flight::Step(Yaw, YawRight, Body, 0.1);
		TestTrue(TEXT("yaw right turns the nose towards -Y"), Yaw.Orientation.GetAxisX().Y < 0.0);
	});

	It(TEXT("never penetrates the surface: fast contact slides, slow contact touches down"), [this]()
	{
		const FRueFlightTuning Tuning;
		const FRueFlightBody Body = MakeBody(EarthRadiusM);
		// Assisted flight brakes before the ground whatever the speed setting (boost included), so a fast contact needs a ship
		// arriving faster than it can stop: 2 km/s towards the surface from 50 m up, no input.
		FRueShipState Fast;
		Fast.PositionM = FVector3d(EarthRadiusM + 50.0, 0.0, 0.0);
		Fast.VelocityMPerS = FVector3d(-2000.0, 0.0, 0.0);
		Fast.Orientation = FQuat4d(FVector3d(0.0, 0.0, 1.0), UE_DOUBLE_PI); // nose towards the body centre
		ERueFlightEvent FirstEvent = ERueFlightEvent::None;
		for (int32 Step = 0; Step < 600; ++Step)
		{
			const ERueFlightEvent Event = Rue::Flight::Step(Fast, FRueShipInput(), Body, StepS);
			FirstEvent = FirstEvent == ERueFlightEvent::None ? Event : FirstEvent;
			if (Fast.PositionM.Size() < EarthRadiusM + Tuning.ClearanceM - 1.0e-6)
			{
				AddError(TEXT("penetrated the surface"));
				break;
			}
		}
		// The first (fast) contact slides; at rest on the surface afterwards the ship may then settle.
		TestTrue(TEXT("fast arrival: first contact is not a touchdown"), FirstEvent == ERueFlightEvent::SurfaceContact);

		FRueShipState Slow;
		Slow.PositionM = FVector3d(0.0, 0.0, EarthRadiusM + 10.0); // ship up axis == local vertical
		FRueShipInput Down;
		Down.Translation = FVector3d(0.0, 0.0, -1.0);
		RunUntilLanded(*this, Slow, Body, Down, 30.0);
		TestTrue(TEXT("manual slow descent touches down"), Slow.Phase == ERueShipPhase::Landed);
		TestTrue(ValueMessage(TEXT("touchdown speed"), Slow.LastTouchdownSpeedMPerS, Tuning.MaxTouchdownSpeedMPerS), Slow.LastTouchdownSpeedMPerS <= Tuning.MaxTouchdownSpeedMPerS);
	});

	It(TEXT("flying straight at a surface slows down and touches down gently (no overshoot into the ground)"), [this]()
	{
		const FRueFlightTuning Tuning;
		const FRueFlightBody Body = MakeBody(EarthRadiusM);
		FRueShipState Ship;
		Ship.PositionM = FVector3d(EarthRadiusM + 5.0e6, 0.0, 0.0);
		Ship.Orientation = FQuat4d(FVector3d(0.0, 0.0, 1.0), UE_DOUBLE_PI); // nose towards the body centre
		FRueShipInput Forward;
		Forward.Translation = FVector3d(1.0, 0.0, 0.0);
		ERueFlightEvent Contact = ERueFlightEvent::None;
		double FastestNearGround = 0.0;
		for (int32 Step = 0; Step < 60 * 120 && Contact == ERueFlightEvent::None; ++Step)
		{
			Contact = Rue::Flight::Step(Ship, Forward, Body, StepS, Tuning);
			if (Rue::Flight::AltitudeM(Ship, Body) < 1000.0)
			{
				FastestNearGround = FMath::Max(FastestNearGround, Ship.VelocityMPerS.Size());
			}
		}
		TestTrue(TEXT("reaches the ground as a touchdown, not a hard contact"), Contact == ERueFlightEvent::Touchdown);
		TestTrue(ValueMessage(TEXT("touchdown speed"), Ship.LastTouchdownSpeedMPerS, Tuning.MaxTouchdownSpeedMPerS), Ship.LastTouchdownSpeedMPerS <= Tuning.MaxTouchdownSpeedMPerS);
		TestTrue(ValueMessage(TEXT("fastest speed below 1 km (m/s)"), FastestNearGround, 1000.0), FastestNearGround < 1000.0);
		// It arrived nose down; landed, it stands on its gear like an autopilot landing (the hull is not buried nose first).
		TestTrue(ValueMessage(TEXT("upright on the gear: ship +Z . local vertical"), Ship.Orientation.GetAxisZ().Dot(Ship.PositionM.GetSafeNormal()), 1.0),
			Ship.Phase == ERueShipPhase::Landed && Ship.Orientation.GetAxisZ().Dot(Ship.PositionM.GetSafeNormal()) > 0.999);
	});

	It(TEXT("lands under the autopilot from 10 km on the Moon with a gentle touchdown (RUE-016)"), [this]()
	{
		const FRueFlightTuning Tuning;
		const FRueFlightBody Moon = MakeBody(MoonRadiusM);
		FRueShipState Ship;
		const FVector3d Up = FVector3d(0.3, -0.5, 0.8).GetSafeNormal();
		Ship.PositionM = Up * (MoonRadiusM + 10000.0);
		Ship.VelocityMPerS = Up.Cross(FVector3d(0.0, 0.0, 1.0)).GetSafeNormal() * 50.0; // drifting sideways
		Ship.Orientation = FQuat4d(FVector3d(1.0, 0.0, 0.0), 0.7);                       // arbitrary attitude
		FString Reason;
		TestTrue(TEXT("autopilot engages"), Rue::Flight::BeginLanding(Ship, Moon, &Reason));
		const FVector3d Start = Ship.PositionM;
		const double Elapsed = RunUntilLanded(*this, Ship, Moon, FRueShipInput(), 120.0);
		TestTrue(TEXT("landed"), Ship.Phase == ERueShipPhase::Landed);
		TestTrue(ValueMessage(TEXT("landing time (s)"), Elapsed, 60.0), Elapsed < 60.0);
		TestTrue(ValueMessage(TEXT("touchdown speed (m/s)"), Ship.LastTouchdownSpeedMPerS, Tuning.MaxTouchdownSpeedMPerS), Ship.LastTouchdownSpeedMPerS <= Tuning.MaxTouchdownSpeedMPerS);
		TestTrue(ValueMessage(TEXT("rests on the gear"), Rue::Flight::AltitudeM(Ship, Moon), Tuning.ClearanceM),
			FMath::Abs(Rue::Flight::AltitudeM(Ship, Moon) - Tuning.ClearanceM) < 1.0e-6);
		TestTrue(TEXT("upright: ship +Z along the local vertical"), Ship.Orientation.GetAxisZ().Dot(Ship.PositionM.GetSafeNormal()) > 0.999);
		const double Drift = (Ship.PositionM.GetSafeNormal() - Start.GetSafeNormal()).Size() * MoonRadiusM;
		TestTrue(ValueMessage(TEXT("horizontal drift (m)"), Drift, 100.0), Drift < 100.0);
	});

	It(TEXT("refuses the autopilot when too high or already landed"), [this]()
	{
		const FRueFlightBody Moon = MakeBody(MoonRadiusM);
		FRueShipState High;
		High.PositionM = FVector3d(MoonRadiusM + 5.0e5, 0.0, 0.0);
		FString Reason;
		TestFalse(TEXT("500 km is too high"), Rue::Flight::BeginLanding(High, Moon, &Reason));
		TestTrue(TEXT("reason explains"), Reason.Contains(TEXT("Too high")));
		TestTrue(TEXT("still flying"), High.Phase == ERueShipPhase::Flying);
		FRueShipState Landed;
		Landed.Phase = ERueShipPhase::Landed;
		TestFalse(TEXT("already landed"), Rue::Flight::BeginLanding(Landed, Moon, &Reason));
	});

	It(TEXT("keeps a landed ship attached to the rotating body, and takes off on an up request"), [this]()
	{
		FRueFlightBody Body = MakeBody(MoonRadiusM);
		FRueShipState Ship;
		Ship.PositionM = FVector3d(MoonRadiusM + 20.0, 0.0, 0.0);
		Ship.Orientation = FQuat4d(FVector3d(0.0, 1.0, 0.0), UE_DOUBLE_HALF_PI); // up axis along +X (local vertical)
		Rue::Flight::BeginLanding(Ship, Body);
		RunUntilLanded(*this, Ship, Body, FRueShipInput(), 60.0);
		TestTrue(TEXT("landed"), Ship.Phase == ERueShipPhase::Landed);

		Body.BodyToEcliptic = FQuat4d(FVector3d(0.0, 0.0, 1.0), UE_DOUBLE_HALF_PI); // body turned 90 degrees
		Rue::Flight::Step(Ship, FRueShipInput(), Body, StepS);
		TestTrue(ValueMessage(TEXT("co-rotated position"), Ship.PositionM, FVector3d(0.0, MoonRadiusM + FRueFlightTuning().ClearanceM, 0.0)),
			Rue::Tests::VectorNearlyEqual(Ship.PositionM, FVector3d(0.0, MoonRadiusM + FRueFlightTuning().ClearanceM, 0.0), 1.0e-6));

		FRueShipInput Up;
		Up.Translation = FVector3d(0.0, 0.0, 1.0);
		TestTrue(TEXT("up request takes off"), Rue::Flight::Step(Ship, Up, Body, StepS) == ERueFlightEvent::TookOff);
		TestTrue(TEXT("flying again"), Ship.Phase == ERueShipPhase::Flying);
		TestTrue(TEXT("climbing"), Ship.VelocityMPerS.Dot(Ship.PositionM.GetSafeNormal()) > 0.0);
	});

	It(TEXT("cancels the landing autopilot on manual input"), [this]()
	{
		const FRueFlightBody Moon = MakeBody(MoonRadiusM);
		FRueShipState Ship;
		Ship.PositionM = FVector3d(MoonRadiusM + 1000.0, 0.0, 0.0);
		Rue::Flight::BeginLanding(Ship, Moon);
		FRueShipInput Forward;
		Forward.Translation = FVector3d(1.0, 0.0, 0.0);
		Rue::Flight::Step(Ship, Forward, Moon, StepS);
		TestTrue(TEXT("manual control"), Ship.Phase == ERueShipPhase::Flying);
	});

	It(TEXT("rebases between reference bodies keeping the absolute position and velocity"), [this]()
	{
		FRueShipState Ship;
		Ship.PositionM = FVector3d(1.0e7, 2.0e6, -3.0e5);
		Ship.VelocityMPerS = FVector3d(10.0, -20.0, 5.0);
		const FVector3d EarthPosition(1.496e11, 1.0e9, 0.0), EarthVelocity(-2.0e3, 2.98e4, 0.0);
		const FVector3d AbsolutePosition = EarthPosition + Ship.PositionM;
		const FVector3d AbsoluteVelocity = EarthVelocity + Ship.VelocityMPerS;
		Rue::Flight::Rebase(Ship, EarthPosition, EarthVelocity, FVector3d::ZeroVector, FVector3d::ZeroVector);
		TestTrue(TEXT("absolute position kept"), Ship.PositionM.Equals(AbsolutePosition, 1.0e-3));
		TestTrue(TEXT("absolute velocity kept"), Ship.VelocityMPerS.Equals(AbsoluteVelocity, 1.0e-9));
	});

	It(TEXT("selects the dominant body by GM / d^2 with hysteresis"), [this]()
	{
		const TArray<FVector3d> Positions = { FVector3d::ZeroVector, FVector3d(1.496e11, 0.0, 0.0), FVector3d(1.496e11 + 3.844e8, 0.0, 0.0) };
		const TArray<double> Gm = { 1.32712440041e20, 3.986004418e14, 0.0 }; // the third body has no GM: never selected
		const FVector3d Earth = Positions[1];
		TestEqual(TEXT("near Earth"), Rue::Flight::SelectDominantBody(Earth + FVector3d(0.0, 1.0e7, 0.0), Positions, Gm, INDEX_NONE), 1);
		TestEqual(TEXT("far from Earth"), Rue::Flight::SelectDominantBody(Earth + FVector3d(0.0, 1.0e9, 0.0), Positions, Gm, 1), 0);
		const double Boundary = 1.496e11 * FMath::Sqrt(Gm[1] / Gm[0]); // equal accelerations (ignoring Earth's offset)
		const FVector3d JustOutside = Earth + FVector3d(0.0, Boundary * 1.02, 0.0);
		TestEqual(TEXT("hysteresis keeps Earth just outside the boundary"), Rue::Flight::SelectDominantBody(JustOutside, Positions, Gm, 1), 1);
		TestEqual(TEXT("without a current body the Sun wins there"), Rue::Flight::SelectDominantBody(JustOutside, Positions, Gm, INDEX_NONE), 0);
		TestEqual(TEXT("no GM data at all"), Rue::Flight::SelectDominantBody(Earth, Positions, TArray<double>{ 0.0, 0.0, 0.0 }, INDEX_NONE), static_cast<int32>(INDEX_NONE));
	});

	It(TEXT("detects the umbral shadow of a body"), [this]()
	{
		const FVector3d ToSun(1.0, 0.0, 0.0);
		TestTrue(TEXT("behind the body"), Rue::Flight::IsInShadow(FVector3d(-2.0e7, 1.0e6, 0.0), FVector3d::ZeroVector, EarthRadiusM, ToSun));
		TestFalse(TEXT("sunward side"), Rue::Flight::IsInShadow(FVector3d(2.0e7, 0.0, 0.0), FVector3d::ZeroVector, EarthRadiusM, ToSun));
		TestFalse(TEXT("behind but outside the radius"), Rue::Flight::IsInShadow(FVector3d(-2.0e7, 7.0e6, 0.0), FVector3d::ZeroVector, EarthRadiusM, ToSun));
	});

	It(TEXT("is deterministic and ignores non-finite input"), [this]()
	{
		const FRueFlightBody Body = MakeBody(EarthRadiusM);
		auto Run = [&Body](FRueShipState& Ship)
		{
			Ship.PositionM = FVector3d(EarthRadiusM + 3.0e4, 1.0e3, -2.0e3);
			for (int32 Step = 0; Step < 240; ++Step)
			{
				FRueShipInput Input;
				Input.Translation = FVector3d(FMath::Sin(Step * 0.1), 0.3, -0.2);
				Input.Rotation = FVector3d(0.1, FMath::Cos(Step * 0.05), 0.2);
				Rue::Flight::Step(Ship, Input, Body, StepS);
			}
		};
		FRueShipState A, B;
		Run(A);
		Run(B);
		TestTrue(TEXT("identical positions"), A.PositionM == B.PositionM);
		TestTrue(TEXT("identical velocities"), A.VelocityMPerS == B.VelocityMPerS);
		TestTrue(TEXT("identical attitudes"), A.Orientation == B.Orientation);

		FRueShipInput Bad;
		Bad.Translation = FVector3d(Rue::Tests::NaN(), 1.0, 0.0);
		Bad.Rotation = FVector3d(Rue::Tests::Infinity(), 0.0, 0.0);
		Bad.SpeedMultiplier = Rue::Tests::NaN();
		Rue::Flight::Step(A, Bad, Body, StepS);
		Rue::Flight::Step(A, FRueShipInput(), Body, Rue::Tests::NaN());
		TestTrue(TEXT("state stays finite"), !A.PositionM.ContainsNaN() && !A.VelocityMPerS.ContainsNaN() && !A.Orientation.ContainsNaN());
	});
}

#endif
