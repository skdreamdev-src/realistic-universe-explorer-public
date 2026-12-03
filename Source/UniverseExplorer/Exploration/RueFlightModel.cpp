#include "Exploration/RueFlightModel.h"

#include "Catalog/RueReliefMaps.h"

namespace
{
	bool IsFiniteVector(const FVector3d& V)
	{
		return FMath::IsFinite(V.X) && FMath::IsFinite(V.Y) && FMath::IsFinite(V.Z);
	}

	/** Non-finite requests become zero; components are clamped to [-1, 1]. */
	FVector3d SanitizeRequest(const FVector3d& V)
	{
		if (!IsFiniteVector(V))
		{
			return FVector3d::ZeroVector;
		}
		return FVector3d(FMath::Clamp(V.X, -1.0, 1.0), FMath::Clamp(V.Y, -1.0, 1.0), FMath::Clamp(V.Z, -1.0, 1.0));
	}

	/** Fraction of the remaining difference closed in DeltaS by a first-order response. */
	double Blend(double DeltaS, double TimeConstantS)
	{
		return 1.0 - FMath::Exp(-DeltaS / FMath::Max(TimeConstantS, 1.0e-6));
	}

	FVector3d LocalUp(const FVector3d& PositionM)
	{
		return PositionM.GetSafeNormal(UE_DOUBLE_SMALL_NUMBER, FVector3d(0.0, 0.0, 1.0));
	}

	/** Rotates Orientation so that its up axis moves towards Up by the fraction Alpha. */
	FQuat4d AlignUp(const FQuat4d& Orientation, const FVector3d& Up, double Alpha)
	{
		const FQuat4d Full = FQuat4d::FindBetweenNormals(Orientation.GetAxisZ(), Up);
		return (FQuat4d::Slerp(FQuat4d::Identity, Full, Alpha) * Orientation).GetNormalized();
	}

	/** Assisted speed per metre of reference distance (1/s): the user multiplier (clamped to [0.01, 100], 1 when not finite) and boost included. */
	double SpeedGainPerS(const FRueShipInput& Input, const FRueFlightTuning& Tuning)
	{
		const double Multiplier = FMath::IsFinite(Input.SpeedMultiplier) ? FMath::Clamp(Input.SpeedMultiplier, 0.01, 100.0) : 1.0;
		return Tuning.SpeedPerDistancePerS * Multiplier * (Input.bBoost ? Tuning.BoostFactor : 1.0);
	}

	void SettleOnSurface(FRueShipState& State, const FRueFlightBody& Body, const FRueFlightTuning& Tuning)
	{
		const FVector3d Up = LocalUp(State.PositionM);
		State.LastTouchdownSpeedMPerS = State.VelocityMPerS.Size();
		State.PositionM = Up * (Rue::Flight::SurfaceRadiusM(Body, State.PositionM) + Tuning.ClearanceM);
		State.VelocityMPerS = FVector3d::ZeroVector;
		// The ship rests upright on its gear (ClearanceM is the pad-sole depth of an upright ship), as the autopilot leaves it: a manual
		// touchdown can come at any attitude, e.g. nose down after a head-on approach. The smallest turn that levels it keeps the heading.
		State.Orientation = AlignUp(State.Orientation, Up, 1.0);
		const FQuat4d ToBodyFixed = Body.BodyToEcliptic.Inverse();
		State.LandedBodyFixedM = ToBodyFixed.RotateVector(State.PositionM);
		State.LandedBodyFixedOrientation = (ToBodyFixed * State.Orientation).GetNormalized();
		State.Phase = ERueShipPhase::Landed;
	}
}

double Rue::Flight::AltitudeM(const FRueShipState& State, const FRueFlightBody& Body)
{
	return State.PositionM.Size() - SurfaceRadiusM(Body, State.PositionM);
}

double Rue::Flight::SurfaceRadiusBodyFixedM(const FRueFlightBody& Body, const FVector3d& BodyFixedDirection)
{
	if (!Body.Relief || !Body.Relief->HasHeights())
	{
		return Body.RadiusM;
	}
	const double Height = Rue::Relief::SampleHeightM(*Body.Relief, BodyFixedDirection);
	return FMath::IsFinite(Height) ? Body.RadiusM + Height : Body.RadiusM;
}

double Rue::Flight::SurfaceRadiusM(const FRueFlightBody& Body, const FVector3d& PositionM)
{
	if (!Body.Relief)
	{
		return Body.RadiusM;
	}
	return SurfaceRadiusBodyFixedM(Body, Body.BodyToEcliptic.Inverse().RotateVector(PositionM));
}

double Rue::Flight::CruiseSpeedMPerS(double ReferenceDistanceM, const FRueShipInput& Input, const FRueFlightTuning& Tuning)
{
	const double Distance = FMath::IsFinite(ReferenceDistanceM) ? FMath::Max(ReferenceDistanceM, 0.0) : 0.0;
	return FMath::Clamp(Distance * SpeedGainPerS(Input, Tuning), Tuning.MinCruiseSpeedMPerS, Tuning.MaxCruiseSpeedMPerS);
}

ERueFlightEvent Rue::Flight::Step(FRueShipState& State, const FRueShipInput& Input, const FRueFlightBody& Body, double DeltaS, const FRueFlightTuning& Tuning)
{
	if (!(DeltaS > 0.0) || !FMath::IsFinite(DeltaS) || !(Body.RadiusM > 0.0) || !FMath::IsFinite(Body.RadiusM))
	{
		return ERueFlightEvent::None;
	}
	// A long hitch must not teleport the ship through a surface: integrate at most 0.25 s per call.
	DeltaS = FMath::Min(DeltaS, 0.25);
	const FVector3d Translation = SanitizeRequest(Input.Translation);
	const FVector3d Rotation = SanitizeRequest(Input.Rotation);

	if (State.Phase == ERueShipPhase::Landed)
	{
		// Keep the landed pose on the surface (a save made before the body had relief, or a different grid).
		const double LandedRadius = State.LandedBodyFixedM.Size();
		const double ExpectedRadius = SurfaceRadiusBodyFixedM(Body, State.LandedBodyFixedM) + Tuning.ClearanceM;
		if (LandedRadius > 0.0 && FMath::Abs(LandedRadius - ExpectedRadius) > 0.01)
		{
			State.LandedBodyFixedM *= ExpectedRadius / LandedRadius;
		}
		// Attached to the surface: follow the body's rotation.
		State.PositionM = Body.BodyToEcliptic.RotateVector(State.LandedBodyFixedM);
		State.Orientation = (Body.BodyToEcliptic * State.LandedBodyFixedOrientation).GetNormalized();
		State.VelocityMPerS = FVector3d::ZeroVector;
		if (Translation.Z > 0.5)
		{
			TakeOff(State, Body, Tuning);
			return ERueFlightEvent::TookOff;
		}
		return ERueFlightEvent::None;
	}

	// Any manual translation request overrides the landing autopilot.
	if (State.Phase == ERueShipPhase::Landing && Translation.SizeSquared() > 0.25)
	{
		State.Phase = ERueShipPhase::Flying;
	}

	const double Altitude = AltitudeM(State, Body);
	// Height of the pad soles above the surface (m).
	const double GearHeightM = FMath::Max(Altitude - Tuning.ClearanceM, 0.0);
	FVector3d TargetVelocity;
	double BrakeTimeConstantS = Tuning.BrakeTimeS;
	if (State.Phase == ERueShipPhase::Landing)
	{
		const FVector3d Up = LocalUp(State.PositionM);
		const double Descent = FMath::Clamp(GearHeightM / Tuning.DescentTimeConstantS, Tuning.MinDescentSpeedMPerS, Tuning.MaxDescentSpeedMPerS);
		TargetVelocity = -Up * Descent; // horizontal velocity is nulled
		State.Orientation = AlignUp(State.Orientation, Up, Blend(DeltaS, 1.0));
	}
	else
	{
		const double Turn = Tuning.TurnRateRadPerS * DeltaS;
		// Ship axes X forward, Y left, Z up: +angle about Y pitches the nose down, +angle about Z yaws it left.
		const FQuat4d Roll(FVector3d(1.0, 0.0, 0.0), Rotation.X * Turn);
		const FQuat4d Pitch(FVector3d(0.0, 1.0, 0.0), -Rotation.Y * Turn);
		const FQuat4d Yaw(FVector3d(0.0, 0.0, 1.0), -Rotation.Z * Turn);
		State.Orientation = (State.Orientation * Yaw * Pitch * Roll).GetNormalized();

		FVector3d Request(Translation.X, -Translation.Y, Translation.Z); // input right -> ship left axis
		if (Request.SizeSquared() > 1.0)
		{
			Request.Normalize();
		}
		// Measured to the gear, so the requested speed falls to its minimum (MinCruiseSpeedMPerS) at touchdown height.
		const double ReferenceDistance = Body.SpeedReferenceDistanceM > 0.0 ? FMath::Min(Body.SpeedReferenceDistanceM, GearHeightM) : GearHeightM;
		TargetVelocity = State.Orientation.RotateVector(Request) * CruiseSpeedMPerS(ReferenceDistance, Input, Tuning);
		// Flying at a surface, the target speed falls by k (SpeedGainPerS) per metre of height and the velocity follows it with the
		// brake time constant tau: tau h'' + h' + k h = 0, which overshoots into the ground unless 4 k tau <= 1. Braking is kept at
		// least critically damped for every speed multiplier and with boost; this applies to every slowdown in assisted flight, so a
		// released control also stops short of the surface (FRueFlightTuning::BrakeTimeS).
		BrakeTimeConstantS = FMath::Min(Tuning.BrakeTimeS, 1.0 / FMath::Max(4.0 * SpeedGainPerS(Input, Tuning), UE_DOUBLE_SMALL_NUMBER));
	}
	// Brake faster than accelerating: approaching a surface head-on then never overshoots into it.
	const double TimeConstant = TargetVelocity.SizeSquared() < State.VelocityMPerS.SizeSquared() ? BrakeTimeConstantS : Tuning.ResponseTimeS;
	State.VelocityMPerS += (TargetVelocity - State.VelocityMPerS) * Blend(DeltaS, TimeConstant);
	if (State.Phase == ERueShipPhase::Flying)
	{
		// With a large gain or a long step (k x DeltaS near 1: high multipliers, boost, a low frame rate) one step would still
		// overshoot the braking law. While the request closes on the surface, a step closes at most half the height above the gear.
		const FVector3d Up = LocalUp(State.PositionM);
		const double ClosingMPerS = -State.VelocityMPerS.Dot(Up);
		const double MaxClosingMPerS = FMath::Max(0.5 * GearHeightM / DeltaS, Tuning.MinCruiseSpeedMPerS);
		if (TargetVelocity.Dot(Up) < 0.0 && ClosingMPerS > MaxClosingMPerS)
		{
			State.VelocityMPerS += Up * (ClosingMPerS - MaxClosingMPerS);
		}
	}
	State.PositionM += State.VelocityMPerS * DeltaS;

	const double Floor = SurfaceRadiusM(Body, State.PositionM) + Tuning.ClearanceM;
	if (State.PositionM.Size() <= Floor)
	{
		if (State.Phase == ERueShipPhase::Landing || State.VelocityMPerS.Size() <= Tuning.MaxTouchdownSpeedMPerS)
		{
			SettleOnSurface(State, Body, Tuning);
			return ERueFlightEvent::Touchdown;
		}
		// Too fast for a touchdown: stay on the surface and remove the inward velocity (no damage model).
		const FVector3d Up = LocalUp(State.PositionM);
		State.PositionM = Up * Floor;
		const double Inward = State.VelocityMPerS.Dot(Up);
		if (Inward < 0.0)
		{
			State.VelocityMPerS -= Up * Inward;
		}
		return ERueFlightEvent::SurfaceContact;
	}
	return ERueFlightEvent::None;
}

bool Rue::Flight::BeginLanding(FRueShipState& State, const FRueFlightBody& Body, FString* OutReason, const FRueFlightTuning& Tuning)
{
	if (State.Phase == ERueShipPhase::Landed)
	{
		if (OutReason)
		{
			*OutReason = TEXT("Already landed.");
		}
		return false;
	}
	const double Height = AltitudeM(State, Body) - Tuning.ClearanceM;
	const double MaxStart = FMath::Min(Tuning.MaxLandingStartHeightM, 0.5 * Body.RadiusM);
	if (!(Height <= MaxStart))
	{
		if (OutReason)
		{
			*OutReason = FString::Printf(TEXT("Too high to land: %.0f km above the surface; the autopilot engages below %.0f km."),
				Height / 1000.0, MaxStart / 1000.0);
		}
		return false;
	}
	State.Phase = ERueShipPhase::Landing;
	return true;
}

void Rue::Flight::TakeOff(FRueShipState& State, const FRueFlightBody& Body, const FRueFlightTuning& Tuning)
{
	if (State.Phase == ERueShipPhase::Landing)
	{
		State.Phase = ERueShipPhase::Flying;
		return;
	}
	if (State.Phase == ERueShipPhase::Landed)
	{
		State.PositionM = Body.BodyToEcliptic.RotateVector(State.LandedBodyFixedM);
		State.Orientation = (Body.BodyToEcliptic * State.LandedBodyFixedOrientation).GetNormalized();
		const FVector3d Up = LocalUp(State.PositionM);
		State.PositionM += Up * 0.01; // leave the floor so the next step is not a contact
		State.VelocityMPerS = Up * Tuning.TakeOffSpeedMPerS;
		State.Phase = ERueShipPhase::Flying;
	}
}

void Rue::Flight::Rebase(FRueShipState& State, const FVector3d& OldBodyPositionM, const FVector3d& OldBodyVelocityMPerS,
	const FVector3d& NewBodyPositionM, const FVector3d& NewBodyVelocityMPerS)
{
	if (State.Phase == ERueShipPhase::Landed)
	{
		return;
	}
	State.PositionM += OldBodyPositionM - NewBodyPositionM;
	State.VelocityMPerS += OldBodyVelocityMPerS - NewBodyVelocityMPerS;
}

int32 Rue::Flight::SelectDominantBody(const FVector3d& PositionM, TConstArrayView<FVector3d> BodyPositionsM,
	TConstArrayView<double> GravitationalParametersM3S2, int32 CurrentIndex, double HysteresisFactor)
{
	auto Acceleration = [&](int32 Index)
	{
		const double Gm = GravitationalParametersM3S2[Index];
		if (!(Gm > 0.0) || !FMath::IsFinite(Gm))
		{
			return -1.0;
		}
		return Gm / FMath::Max((BodyPositionsM[Index] - PositionM).SizeSquared(), 1.0);
	};
	const int32 Count = FMath::Min(BodyPositionsM.Num(), GravitationalParametersM3S2.Num());
	int32 Best = INDEX_NONE;
	double BestAcceleration = -1.0;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const double A = Acceleration(Index);
		if (A > BestAcceleration)
		{
			BestAcceleration = A;
			Best = Index;
		}
	}
	if (CurrentIndex >= 0 && CurrentIndex < Count && Best != CurrentIndex)
	{
		const double Current = Acceleration(CurrentIndex);
		if (Current > 0.0 && BestAcceleration < Current * HysteresisFactor)
		{
			return CurrentIndex;
		}
	}
	return Best;
}

bool Rue::Flight::IsInShadow(const FVector3d& PointM, const FVector3d& BodyCentreM, double BodyRadiusM, const FVector3d& DirectionToSun)
{
	const FVector3d Relative = PointM - BodyCentreM;
	const double Along = Relative.Dot(DirectionToSun);
	if (Along >= 0.0)
	{
		return false;
	}
	return Relative.SizeSquared() - Along * Along < BodyRadiusM * BodyRadiusM;
}
