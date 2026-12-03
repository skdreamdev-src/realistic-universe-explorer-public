#include "Astronomy/RueOrbit.h"

namespace
{
	constexpr int32 MaxNewtonIterations = 50;
	constexpr int32 MaxBisectionIterations = 200;
	constexpr double KeplerTolerance = 1.0e-15;

	/** Reduces an angle to [-pi, pi]. */
	double WrapPi(double Angle)
	{
		return Angle - UE_DOUBLE_TWO_PI * FMath::RoundToDouble(Angle / UE_DOUBLE_TWO_PI);
	}

	/**
	 * Elapsed time (s) for the secular a, e and i rates: ElapsedS held at the edges of the elements' stated validity
	 * span, widened to contain the epoch so the elements at their own epoch stay exact. The rates are linear fits over
	 * that span (JPL Table 1: 1800-2050); extrapolated far beyond it they leave the bound-ellipse range (Saturn's e < 0
	 * from +10.6 kyr). Without a span the full elapsed time is used.
	 */
	double SecularElapsedS(const FRueOrbitalElements& Elements, double ElapsedS)
	{
		double Held = ElapsedS;
		if (Elements.ValidFromSecondsSinceJ2000.IsSet())
		{
			Held = FMath::Max(Held, FMath::Min(0.0, *Elements.ValidFromSecondsSinceJ2000 - Elements.EpochSecondsSinceJ2000));
		}
		if (Elements.ValidToSecondsSinceJ2000.IsSet())
		{
			Held = FMath::Min(Held, FMath::Max(0.0, *Elements.ValidToSecondsSinceJ2000 - Elements.EpochSecondsSinceJ2000));
		}
		return Held;
	}

	/** Columns of the perifocal-to-reference rotation (P: towards periapsis, Q: 90 deg ahead in the orbit plane). */
	void PerifocalBasis(double Inclination, double Node, double ArgPeriapsis, FVector3d& OutP, FVector3d& OutQ)
	{
		const double CosW = FMath::Cos(ArgPeriapsis), SinW = FMath::Sin(ArgPeriapsis);
		const double CosO = FMath::Cos(Node), SinO = FMath::Sin(Node);
		const double CosI = FMath::Cos(Inclination), SinI = FMath::Sin(Inclination);
		OutP = FVector3d(CosW * CosO - SinW * SinO * CosI, CosW * SinO + SinW * CosO * CosI, SinW * SinI);
		OutQ = FVector3d(-SinW * CosO - CosW * SinO * CosI, -SinW * SinO + CosW * CosO * CosI, CosW * SinI);
	}
}

FRueKeplerSolution Rue::Orbit::SolveKepler(double MeanAnomalyRad, double Eccentricity)
{
	FRueKeplerSolution Solution;
	if (!FMath::IsFinite(MeanAnomalyRad) || !FMath::IsFinite(Eccentricity) || Eccentricity < 0.0 || Eccentricity >= 1.0)
	{
		Solution.EccentricAnomalyRad = MeanAnomalyRad;
		return Solution;
	}

	const double M = WrapPi(MeanAnomalyRad);
	// Danby's starter converges for all bound eccentricities.
	double E = M + 0.85 * Eccentricity * (FMath::Sin(M) >= 0.0 ? 1.0 : -1.0);
	for (int32 Iteration = 1; Iteration <= MaxNewtonIterations; ++Iteration)
	{
		const double F = E - Eccentricity * FMath::Sin(E) - M;
		const double Derivative = 1.0 - Eccentricity * FMath::Cos(E);
		const double Delta = F / Derivative;
		E -= Delta;
		Solution.Iterations = Iteration;
		if (FMath::Abs(Delta) <= KeplerTolerance * FMath::Max(1.0, FMath::Abs(E)))
		{
			Solution.bConverged = FMath::IsFinite(E) && FMath::Abs(E) <= UE_DOUBLE_PI + 1.0e-9;
			break;
		}
	}

	if (!Solution.bConverged)
	{
		// f(E) = E - e sin E - M is strictly increasing on [-pi, pi], so bisection always converges.
		double Low = -UE_DOUBLE_PI, High = UE_DOUBLE_PI;
		for (int32 Iteration = 0; Iteration < MaxBisectionIterations && High - Low > KeplerTolerance; ++Iteration)
		{
			const double Mid = 0.5 * (Low + High);
			(Mid - Eccentricity * FMath::Sin(Mid) - M < 0.0 ? Low : High) = Mid;
			++Solution.Iterations;
		}
		E = 0.5 * (Low + High);
		Solution.bConverged = true;
	}
	Solution.EccentricAnomalyRad = E;
	return Solution;
}

bool Rue::Orbit::ValidateElements(const FRueOrbitalElements& Elements, FString* OutError)
{
	auto Fail = [OutError](const TCHAR* Reason)
	{
		if (OutError)
		{
			*OutError = Reason;
		}
		return false;
	};
	const double Values[] = {
		Elements.EpochSecondsSinceJ2000, Elements.SemiMajorAxisM, Elements.Eccentricity, Elements.InclinationRad,
		Elements.LongitudeOfAscendingNodeRad, Elements.ArgumentOfPeriapsisRad, Elements.MeanAnomalyAtEpochRad,
		Elements.SemiMajorAxisRateMPerS, Elements.EccentricityRatePerS, Elements.InclinationRateRadPerS,
		Elements.LongitudeOfAscendingNodeRateRadPerS, Elements.ArgumentOfPeriapsisRateRadPerS,
		Elements.ValidFromSecondsSinceJ2000.Get(0.0), Elements.ValidToSecondsSinceJ2000.Get(0.0) };
	for (const double Value : Values)
	{
		if (!FMath::IsFinite(Value))
		{
			return Fail(TEXT("orbital elements contain a non-finite value"));
		}
	}
	if (!(Elements.SemiMajorAxisM > 0.0))
	{
		return Fail(TEXT("semi-major axis must be > 0"));
	}
	if (Elements.Eccentricity < 0.0 || Elements.Eccentricity >= 1.0)
	{
		return Fail(TEXT("eccentricity must satisfy 0 <= e < 1"));
	}
	if (Elements.MeanMotionRadPerS.IsSet() && !(*Elements.MeanMotionRadPerS > 0.0 && FMath::IsFinite(*Elements.MeanMotionRadPerS)))
	{
		return Fail(TEXT("mean motion must be finite and > 0"));
	}
	return true;
}

double Rue::Orbit::ResolveMeanMotionRadPerS(const FRueOrbitalElements& Elements, double ParentGravitationalParameterM3S2)
{
	if (Elements.MeanMotionRadPerS.IsSet())
	{
		return *Elements.MeanMotionRadPerS;
	}
	if (ParentGravitationalParameterM3S2 > 0.0 && Elements.SemiMajorAxisM > 0.0)
	{
		const double A = Elements.SemiMajorAxisM;
		return FMath::Sqrt(ParentGravitationalParameterM3S2 / (A * A * A));
	}
	return 0.0;
}

bool Rue::Orbit::ElementsAt(const FRueOrbitalElements& Elements, double ParentGravitationalParameterM3S2,
	double TimeSecondsSinceJ2000, FRueInstantElements& Out)
{
	const double MeanMotion = ResolveMeanMotionRadPerS(Elements, ParentGravitationalParameterM3S2);
	if (!(MeanMotion > 0.0) || !FMath::IsFinite(TimeSecondsSinceJ2000))
	{
		return false;
	}
	const double Dt = TimeSecondsSinceJ2000 - Elements.EpochSecondsSinceJ2000;
	// a, e and i stop changing outside the validity span (the inspector's validity notice reports it); the angles keep running.
	const double SecularDt = SecularElapsedS(Elements, Dt);
	Out.SemiMajorAxisM = Elements.SemiMajorAxisM + Elements.SemiMajorAxisRateMPerS * SecularDt;
	Out.Eccentricity = Elements.Eccentricity + Elements.EccentricityRatePerS * SecularDt;
	Out.InclinationRad = Elements.InclinationRad + Elements.InclinationRateRadPerS * SecularDt;
	Out.LongitudeOfAscendingNodeRad = Elements.LongitudeOfAscendingNodeRad + Elements.LongitudeOfAscendingNodeRateRadPerS * Dt;
	Out.ArgumentOfPeriapsisRad = Elements.ArgumentOfPeriapsisRad + Elements.ArgumentOfPeriapsisRateRadPerS * Dt;
	// Reduce before adding to the (possibly huge) mean-motion term to keep precision.
	Out.MeanAnomalyRad = WrapPi(WrapPi(Elements.MeanAnomalyAtEpochRad) + FMath::Fmod(MeanMotion * Dt, UE_DOUBLE_TWO_PI));
	Out.MeanMotionRadPerS = MeanMotion;
	return Out.SemiMajorAxisM > 0.0 && Out.Eccentricity >= 0.0 && Out.Eccentricity < 1.0;
}

FRueStateVector Rue::Orbit::StateFromInstantElements(const FRueInstantElements& Instant)
{
	const double A = Instant.SemiMajorAxisM;
	const double Ecc = Instant.Eccentricity;
	const double E = SolveKepler(Instant.MeanAnomalyRad, Ecc).EccentricAnomalyRad;
	const double CosE = FMath::Cos(E), SinE = FMath::Sin(E);
	const double Root = FMath::Sqrt(1.0 - Ecc * Ecc);
	const double EDot = Instant.MeanMotionRadPerS / (1.0 - Ecc * CosE);

	FVector3d P, Q;
	PerifocalBasis(Instant.InclinationRad, Instant.LongitudeOfAscendingNodeRad, Instant.ArgumentOfPeriapsisRad, P, Q);
	FRueStateVector State;
	State.PositionM = P * (A * (CosE - Ecc)) + Q * (A * Root * SinE);
	State.VelocityMPerS = P * (-A * SinE * EDot) + Q * (A * Root * CosE * EDot);
	return State;
}

ERueOrbitStatus Rue::Orbit::Propagate(const FRueOrbitalElements& Elements, double ParentGravitationalParameterM3S2,
	double TimeSecondsSinceJ2000, FRueStateVector& OutState)
{
	if (!ValidateElements(Elements))
	{
		return ERueOrbitStatus::InvalidElements;
	}
	if (!(ResolveMeanMotionRadPerS(Elements, ParentGravitationalParameterM3S2) > 0.0))
	{
		return ERueOrbitStatus::NoMeanMotion;
	}
	FRueInstantElements Instant;
	if (!ElementsAt(Elements, ParentGravitationalParameterM3S2, TimeSecondsSinceJ2000, Instant))
	{
		return ERueOrbitStatus::InvalidElements;
	}
	OutState = StateFromInstantElements(Instant);
	return ERueOrbitStatus::Ok;
}

bool Rue::Orbit::IsWithinValidity(const FRueOrbitalElements& Elements, double TimeSecondsSinceJ2000)
{
	return (!Elements.ValidFromSecondsSinceJ2000.IsSet() || TimeSecondsSinceJ2000 >= *Elements.ValidFromSecondsSinceJ2000)
		&& (!Elements.ValidToSecondsSinceJ2000.IsSet() || TimeSecondsSinceJ2000 <= *Elements.ValidToSecondsSinceJ2000);
}

bool Rue::Orbit::SampleOrbitPath(const FRueOrbitalElements& Elements, double ParentGravitationalParameterM3S2,
	double TimeSecondsSinceJ2000, int32 NumPoints, TArray<FVector3d>& OutPointsM)
{
	OutPointsM.Reset();
	FRueInstantElements Instant;
	if (NumPoints < 8 || !ValidateElements(Elements) || !ElementsAt(Elements, ParentGravitationalParameterM3S2, TimeSecondsSinceJ2000, Instant))
	{
		return false;
	}
	FVector3d P, Q;
	PerifocalBasis(Instant.InclinationRad, Instant.LongitudeOfAscendingNodeRad, Instant.ArgumentOfPeriapsisRad, P, Q);
	const double A = Instant.SemiMajorAxisM;
	const double Root = FMath::Sqrt(1.0 - Instant.Eccentricity * Instant.Eccentricity);
	OutPointsM.Reserve(NumPoints + 1);
	for (int32 Index = 0; Index <= NumPoints; ++Index)
	{
		const double E = UE_DOUBLE_TWO_PI * static_cast<double>(Index) / static_cast<double>(NumPoints);
		OutPointsM.Add(P * (A * (FMath::Cos(E) - Instant.Eccentricity)) + Q * (A * Root * FMath::Sin(E)));
	}
	return true;
}

bool Rue::Orbit::SampleOrbitPathAroundBody(const FRueOrbitalElements& Elements, double ParentGravitationalParameterM3S2,
	double TimeSecondsSinceJ2000, int32 NumPoints, TArray<FVector3d>& OutPointsM, int32* OutBodyIndex)
{
	OutPointsM.Reset();
	FRueInstantElements Instant;
	if (NumPoints < 8 || !ValidateElements(Elements) || !ElementsAt(Elements, ParentGravitationalParameterM3S2, TimeSecondsSinceJ2000, Instant))
	{
		return false;
	}
	const FRueKeplerSolution Kepler = SolveKepler(Instant.MeanAnomalyRad, Instant.Eccentricity);
	if (!Kepler.bConverged)
	{
		return false;
	}

	// Fractions of a revolution relative to the body, in [-0.5, 0.5]: uniform samples plus a
	// geometric ladder (ratio 10^0.25) from 1e-7 up to about one uniform step on both sides.
	TArray<double> Fractions;
	Fractions.Reserve(NumPoints + 48);
	for (int32 Index = 0; Index <= NumPoints; ++Index)
	{
		Fractions.Add(-0.5 + static_cast<double>(Index) / static_cast<double>(NumPoints));
	}
	const double UniformStep = 1.0 / static_cast<double>(NumPoints);
	for (double Step = 1.0e-7; Step < UniformStep; Step *= 1.7782794100389228) // 10^0.25
	{
		Fractions.Add(Step);
		Fractions.Add(-Step);
	}
	Fractions.Add(0.0);
	Fractions.Sort();

	FVector3d P, Q;
	PerifocalBasis(Instant.InclinationRad, Instant.LongitudeOfAscendingNodeRad, Instant.ArgumentOfPeriapsisRad, P, Q);
	const double A = Instant.SemiMajorAxisM;
	const double Root = FMath::Sqrt(1.0 - Instant.Eccentricity * Instant.Eccentricity);
	OutPointsM.Reserve(Fractions.Num());
	double Previous = -1.0;
	for (const double Fraction : Fractions)
	{
		if (Fraction - Previous < 1.0e-12)
		{
			continue; // duplicate (e.g. 0 from both the uniform grid and the explicit body sample)
		}
		Previous = Fraction;
		if (Fraction == 0.0 && OutBodyIndex)
		{
			*OutBodyIndex = OutPointsM.Num();
		}
		const double E = Kepler.EccentricAnomalyRad + UE_DOUBLE_TWO_PI * Fraction;
		OutPointsM.Add(P * (A * (FMath::Cos(E) - Instant.Eccentricity)) + Q * (A * Root * FMath::Sin(E)));
	}
	return true;
}

FVector3d Rue::Orbit::OrbitNormal(double InclinationRad, double LongitudeOfAscendingNodeRad)
{
	const double SinI = FMath::Sin(InclinationRad);
	return FVector3d(SinI * FMath::Sin(LongitudeOfAscendingNodeRad), -SinI * FMath::Cos(LongitudeOfAscendingNodeRad), FMath::Cos(InclinationRad));
}
