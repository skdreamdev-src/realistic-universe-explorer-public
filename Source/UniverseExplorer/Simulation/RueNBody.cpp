#include "Simulation/RueNBody.h"

#include "Astronomy/RueUnits.h"
#include "Simulation/RueEphemeris.h"

namespace Rue::NBody
{
	void ComputeAccelerations(TConstArrayView<double> GmM3S2, const FSystemState& State, bool bRelativity, double KickS,
		TArrayView<FVector3d> OutAccelerationMPerS2)
	{
		const int32 Count = GmM3S2.Num();
		check(OutAccelerationMPerS2.Num() == Count);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			OutAccelerationMPerS2[Index] = FVector3d::ZeroVector;
		}
		for (int32 I = 0; I < Count; ++I)
		{
			for (int32 J = I + 1; J < Count; ++J)
			{
				const FVector3d Delta = State.PositionM[J] - State.PositionM[I];
				const double DistanceSquared = Delta.SizeSquared();
				const double InverseCube = 1.0 / (DistanceSquared * FMath::Sqrt(DistanceSquared));
				OutAccelerationMPerS2[I] += Delta * (GmM3S2[J] * InverseCube);
				OutAccelerationMPerS2[J] -= Delta * (GmM3S2[I] * InverseCube);
			}
		}
		if (bRelativity && Count > 1)
		{
			constexpr double CSquared = Rue::Units::SpeedOfLightMetersPerSecond * Rue::Units::SpeedOfLightMetersPerSecond;
			const double Mu = GmM3S2[0];
			const double HalfKick = 0.5 * KickS;
			const FVector3d StarVelocity = State.VelocityMPerS[0] + OutAccelerationMPerS2[0] * HalfKick;
			for (int32 Index = 1; Index < Count; ++Index)
			{
				const FVector3d R = State.PositionM[Index] - State.PositionM[0];
				const FVector3d V = State.VelocityMPerS[Index] + OutAccelerationMPerS2[Index] * HalfKick - StarVelocity;
				const double Distance = R.Size();
				const double Factor = Mu / (CSquared * Distance * Distance * Distance);
				OutAccelerationMPerS2[Index] += (R * (4.0 * Mu / Distance - V.SizeSquared()) + V * (4.0 * FVector3d::DotProduct(R, V))) * Factor;
			}
		}
	}

	void StepYoshida4(TConstArrayView<double> GmM3S2, FSystemState& State, double DtS, bool bRelativity)
	{
		// Yoshida (1990), Phys. Lett. A 150, 262: symmetric composition of three leapfrog steps.
		static const double Cbrt2 = FMath::Pow(2.0, 1.0 / 3.0);
		static const double W1 = 1.0 / (2.0 - Cbrt2);
		static const double W0 = -Cbrt2 * W1;
		static const double C[4] = { 0.5 * W1, 0.5 * (W0 + W1), 0.5 * (W0 + W1), 0.5 * W1 };
		static const double D[3] = { W1, W0, W1 };

		const int32 Count = GmM3S2.Num();
		TArray<FVector3d, TInlineAllocator<16>> Acceleration;
		Acceleration.SetNumUninitialized(Count);
		for (int32 Stage = 0; Stage < 4; ++Stage)
		{
			const double Drift = C[Stage] * DtS;
			for (int32 Index = 0; Index < Count; ++Index)
			{
				State.PositionM[Index] += State.VelocityMPerS[Index] * Drift;
			}
			if (Stage < 3)
			{
				const double Kick = D[Stage] * DtS;
				ComputeAccelerations(GmM3S2, State, bRelativity, Kick, Acceleration);
				for (int32 Index = 0; Index < Count; ++Index)
				{
					State.VelocityMPerS[Index] += Acceleration[Index] * Kick;
				}
			}
		}
	}

	double EnergyTimesG(TConstArrayView<double> GmM3S2, const FSystemState& State)
	{
		double Energy = 0.0;
		for (int32 I = 0; I < GmM3S2.Num(); ++I)
		{
			Energy += 0.5 * GmM3S2[I] * State.VelocityMPerS[I].SizeSquared();
			for (int32 J = I + 1; J < GmM3S2.Num(); ++J)
			{
				Energy -= GmM3S2[I] * GmM3S2[J] / FVector3d::Distance(State.PositionM[I], State.PositionM[J]);
			}
		}
		return Energy;
	}

	FVector3d AngularMomentumTimesG(TConstArrayView<double> GmM3S2, const FSystemState& State)
	{
		FVector3d Momentum = FVector3d::ZeroVector;
		for (int32 Index = 0; Index < GmM3S2.Num(); ++Index)
		{
			Momentum += FVector3d::CrossProduct(State.PositionM[Index], State.VelocityMPerS[Index]) * GmM3S2[Index];
		}
		return Momentum;
	}
}

bool FRueNBodyEphemeris::Build(const FRueEphemeris& Ephemeris, const FRueNBodyConfig& InConfig, FString* OutError)
{
	auto Fail = [this, OutError](const FString& Message)
	{
		*this = FRueNBodyEphemeris();
		if (OutError)
		{
			*OutError = Message;
		}
		return false;
	};
	*this = FRueNBodyEphemeris();
	if (!(InConfig.StepS > 0.0) || InConfig.StepsPerCheckpoint < 1 || !(InConfig.MaxRangeS > 0.0))
	{
		return Fail(TEXT("invalid configuration"));
	}
	Config = InConfig;

	const int32 StarIndex = Ephemeris.GetPrimaryStarIndex();
	if (StarIndex == INDEX_NONE)
	{
		return Fail(TEXT("no root star"));
	}
	const FRueCelestialBodyRecord& Star = Ephemeris.GetRecord(StarIndex);
	const double StarGm = Star.GravitationalParameterM3S2.Get(0.0);
	if (!(StarGm > 0.0))
	{
		return Fail(FString::Printf(TEXT("'%s' has no gravitational parameter"), *Star.Id.ToString()));
	}
	EphemerisIndices.Add(StarIndex);
	ParentBodies.Add(INDEX_NONE);
	Gm.Add(StarGm);
	// Parent-relative source states (planets: their system barycentre relative to the star).
	TArray<FVector3d> Relative = { FVector3d::ZeroVector };
	TArray<FVector3d> RelativeVelocity = { FVector3d::ZeroVector };

	bool bHaveEpoch = false;
	auto Accept = [&](int32 Index, int32 ParentBody) -> bool
	{
		const FRueSourcedStateVector& State = Ephemeris.GetRecord(Index).StateVector->Value;
		if (!bHaveEpoch)
		{
			EpochS = State.EpochSecondsSinceJ2000;
			bHaveEpoch = true;
		}
		else if (State.EpochSecondsSinceJ2000 != EpochS)
		{
			return false;
		}
		EphemerisIndices.Add(Index);
		ParentBodies.Add(ParentBody);
		Gm.Add(State.SystemGravitationalParameterM3S2);
		Relative.Add(State.PositionM);
		RelativeVelocity.Add(State.VelocityMPerS);
		return true;
	};
	for (int32 Index = 0; Index < Ephemeris.Num(); ++Index)
	{
		if (Ephemeris.GetParentIndex(Index) == StarIndex && Ephemeris.GetRecord(Index).StateVector.IsSet() && !Accept(Index, 0))
		{
			return Fail(FString::Printf(TEXT("'%s': state-vector epoch differs from the other bodies"), *Ephemeris.GetRecord(Index).Id.ToString()));
		}
	}
	const int32 PlanetCount = Gm.Num();
	if (PlanetCount < 2)
	{
		return Fail(TEXT("no planet with a state vector"));
	}
	for (int32 Index = 0; Index < Ephemeris.Num(); ++Index)
	{
		const int32 ParentBody = EphemerisIndices.Find(Ephemeris.GetParentIndex(Index));
		if (ParentBody >= 1 && ParentBody < PlanetCount && Ephemeris.GetRecord(Index).StateVector.IsSet() && !Accept(Index, ParentBody))
		{
			return Fail(FString::Printf(TEXT("'%s': state-vector epoch differs from the other bodies"), *Ephemeris.GetRecord(Index).Id.ToString()));
		}
	}

	// Planet positions: a planet's state is its system barycentre B; with integrated satellites at r_c
	// (relative to the planet), the planet itself sits at B - sum(mu_c r_c) / mu_system and keeps
	// mu_system - sum(mu_c).
	TArray<FVector3d> Heliocentric = Relative;
	TArray<FVector3d> HeliocentricVelocity = RelativeVelocity;
	for (int32 Planet = 1; Planet < PlanetCount; ++Planet)
	{
		const double SystemGm = Gm[Planet];
		for (int32 Body = PlanetCount; Body < Gm.Num(); ++Body)
		{
			if (ParentBodies[Body] == Planet)
			{
				Heliocentric[Planet] -= Relative[Body] * (Gm[Body] / SystemGm);
				HeliocentricVelocity[Planet] -= RelativeVelocity[Body] * (Gm[Body] / SystemGm);
				Gm[Planet] -= Gm[Body];
			}
		}
		if (!(Gm[Planet] > 0.0))
		{
			return Fail(FString::Printf(TEXT("'%s': satellites' GM exceeds the system GM"), *Ephemeris.GetRecord(EphemerisIndices[Planet]).Id.ToString()));
		}
	}
	for (int32 Body = PlanetCount; Body < Gm.Num(); ++Body)
	{
		Heliocentric[Body] = Heliocentric[ParentBodies[Body]] + Relative[Body];
		HeliocentricVelocity[Body] = HeliocentricVelocity[ParentBodies[Body]] + RelativeVelocity[Body];
	}

	// Heliocentric -> barycentric: the barycentre of the integrated bodies is at rest at the origin.
	double TotalGm = 0.0;
	FVector3d WeightedPosition = FVector3d::ZeroVector;
	FVector3d WeightedVelocity = FVector3d::ZeroVector;
	for (int32 Index = 0; Index < Gm.Num(); ++Index)
	{
		TotalGm += Gm[Index];
		WeightedPosition += Heliocentric[Index] * Gm[Index];
		WeightedVelocity += HeliocentricVelocity[Index] * Gm[Index];
	}
	const FVector3d StarPosition = -WeightedPosition / TotalGm;
	const FVector3d StarVelocity = -WeightedVelocity / TotalGm;
	Initial.PositionM.Reset();
	Initial.VelocityMPerS.Reset();
	for (int32 Index = 0; Index < Gm.Num(); ++Index)
	{
		Initial.PositionM.Add(Heliocentric[Index] + StarPosition);
		Initial.VelocityMPerS.Add(HeliocentricVelocity[Index] + StarVelocity);
	}
	return true;
}

bool FRueNBodyEphemeris::IsInRange(double TimeSecondsSinceJ2000) const
{
	return IsValid() && FMath::IsFinite(TimeSecondsSinceJ2000) && FMath::Abs(TimeSecondsSinceJ2000 - EpochS) <= Config.MaxRangeS;
}

bool FRueNBodyEphemeris::AdvanceTo(int32 Direction, int64 TargetStep, int64 MaxNewSteps, Rue::NBody::FSystemState& OutState) const
{
	const double Step = Direction == 0 ? Config.StepS : -Config.StepS;
	const int64 PerCheckpoint = Config.StepsPerCheckpoint;
	TArray<Rue::NBody::FSystemState>& List = Checkpoints[Direction];
	if (List.IsEmpty())
	{
		List.Add(Initial);
	}
	const int64 CheckpointIndex = TargetStep / PerCheckpoint;
	const int64 CheckpointStep = CheckpointIndex * PerCheckpoint;
	const bool bCursorUsable = CursorStep[Direction] >= CheckpointStep && CursorStep[Direction] <= TargetStep;
	const int64 MissingCheckpoints = FMath::Max<int64>(0, CheckpointIndex - (List.Num() - 1));
	const int64 Needed = MissingCheckpoints * PerCheckpoint + (TargetStep - (bCursorUsable ? CursorStep[Direction] : CheckpointStep));

	// Over budget (only when checkpoints are missing; the last block is at most PerCheckpoint steps):
	// extend the checkpoints by whole blocks, at least one, and report "not yet".
	const bool bOverBudget = Needed > MaxNewSteps && MissingCheckpoints > 0;
	const int64 Blocks = bOverBudget ? FMath::Clamp<int64>(MaxNewSteps / PerCheckpoint, 1, MissingCheckpoints) : MissingCheckpoints;
	for (int64 Block = 0; Block < Blocks; ++Block)
	{
		Rue::NBody::FSystemState Next = List.Last();
		for (int64 Count = 0; Count < PerCheckpoint; ++Count)
		{
			Rue::NBody::StepYoshida4(Gm, Next, Step, Config.bRelativity);
		}
		StepsIntegrated += PerCheckpoint;
		List.Add(MoveTemp(Next));
	}
	if (bOverBudget)
	{
		return false;
	}

	int64 At = CheckpointStep;
	if (bCursorUsable)
	{
		OutState = Cursor[Direction];
		At = CursorStep[Direction];
	}
	else
	{
		OutState = List[CheckpointIndex];
	}
	for (; At < TargetStep; ++At)
	{
		Rue::NBody::StepYoshida4(Gm, OutState, Step, Config.bRelativity);
		++StepsIntegrated;
	}
	Cursor[Direction] = OutState;
	CursorStep[Direction] = TargetStep;
	return true;
}

bool FRueNBodyEphemeris::EvaluateBarycentric(double TimeSecondsSinceJ2000, Rue::NBody::FSystemState& OutState, int64 MaxNewSteps) const
{
	if (!IsInRange(TimeSecondsSinceJ2000))
	{
		return false;
	}
	const double Offset = TimeSecondsSinceJ2000 - EpochS;
	const int32 Direction = Offset >= 0.0 ? 0 : 1;
	const double Magnitude = FMath::Abs(Offset);
	int64 FullSteps = static_cast<int64>(FMath::FloorToDouble(Magnitude / Config.StepS));
	double Remainder = Magnitude - static_cast<double>(FullSteps) * Config.StepS;
	if (Remainder < 0.0 && FullSteps > 0)
	{
		--FullSteps;
		Remainder = Magnitude - static_cast<double>(FullSteps) * Config.StepS;
	}
	if (!AdvanceTo(Direction, FullSteps, MaxNewSteps, OutState))
	{
		return false;
	}
	if (Remainder > 0.0)
	{
		Rue::NBody::StepYoshida4(Gm, OutState, Direction == 0 ? Remainder : -Remainder, Config.bRelativity);
	}
	return true;
}

bool FRueNBodyEphemeris::Evaluate(double TimeSecondsSinceJ2000, TArray<FVector3d>& OutRelativePositionM, TArray<FVector3d>& OutRelativeVelocityMPerS,
	int64 MaxNewSteps) const
{
	Rue::NBody::FSystemState State;
	if (!EvaluateBarycentric(TimeSecondsSinceJ2000, State, MaxNewSteps))
	{
		return false;
	}
	OutRelativePositionM.SetNum(Gm.Num());
	OutRelativeVelocityMPerS.SetNum(Gm.Num());
	for (int32 Index = 0; Index < Gm.Num(); ++Index)
	{
		const int32 Parent = ParentBodies[Index];
		OutRelativePositionM[Index] = Parent == INDEX_NONE ? FVector3d::ZeroVector : State.PositionM[Index] - State.PositionM[Parent];
		OutRelativeVelocityMPerS[Index] = Parent == INDEX_NONE ? FVector3d::ZeroVector : State.VelocityMPerS[Index] - State.VelocityMPerS[Parent];
	}
	return true;
}
