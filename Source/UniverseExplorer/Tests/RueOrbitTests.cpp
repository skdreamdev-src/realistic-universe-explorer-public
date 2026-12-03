#include "Tests/RueTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Astronomy/RueOrbit.h"
#include "Astronomy/RueUnits.h"

using Rue::Tests::NearlyEqualRelative;
using Rue::Tests::ValueMessage;

namespace
{
	constexpr double SunGM = 1.32712440041279419e20; // m^3/s^2 (DE440)

	FRueOrbitalElements MakeElements(double A, double E, double I = 0.0, double Node = 0.0, double ArgP = 0.0, double M0 = 0.0)
	{
		FRueOrbitalElements Elements;
		Elements.Model = TEXT("keplerian");
		Elements.ReferenceFrame = TEXT("ecliptic-j2000");
		Elements.SemiMajorAxisM = A;
		Elements.Eccentricity = E;
		Elements.InclinationRad = I;
		Elements.LongitudeOfAscendingNodeRad = Node;
		Elements.ArgumentOfPeriapsisRad = ArgP;
		Elements.MeanAnomalyAtEpochRad = M0;
		return Elements;
	}
}

BEGIN_DEFINE_SPEC(FRueOrbitSpec, "RUE.Astronomy.Orbit", RUE_UNIT_TEST_FLAGS)
END_DEFINE_SPEC(FRueOrbitSpec)

void FRueOrbitSpec::Define()
{
	Describe(TEXT("Kepler solver"), [this]()
	{
		It(TEXT("solves M = E - e sin E across eccentricities and anomalies"), [this]()
		{
			const double Eccentricities[] = { 0.0, 0.0167, 0.2056, 0.5, 0.9, 0.97, 0.999 };
			const double Anomalies[] = { -3.1, -1.0, -1.0e-6, 0.0, 1.0e-6, 0.3, 1.0, 2.5, 3.14159 };
			for (const double E : Eccentricities)
			{
				for (const double M : Anomalies)
				{
					const FRueKeplerSolution Solution = Rue::Orbit::SolveKepler(M, E);
					const double Residual = Solution.EccentricAnomalyRad - E * FMath::Sin(Solution.EccentricAnomalyRad) - M;
					TestTrue(FString::Printf(TEXT("converged e=%g M=%g"), E, M), Solution.bConverged);
					TestTrue(FString::Printf(TEXT("residual e=%g M=%g: %.3g"), E, M, Residual), FMath::Abs(Residual) < 1.0e-13);
				}
			}
		});

		It(TEXT("reduces large mean anomalies and handles the special points"), [this]()
		{
			TestTrue(TEXT("circular: E = M"), Rue::Orbit::SolveKepler(0.7, 0.0).EccentricAnomalyRad == 0.7);
			TestTrue(TEXT("M = 0 -> E = 0"), FMath::Abs(Rue::Orbit::SolveKepler(0.0, 0.6).EccentricAnomalyRad) < 1.0e-15);
			const double AtPi = Rue::Orbit::SolveKepler(UE_DOUBLE_PI, 0.6).EccentricAnomalyRad;
			TestTrue(ValueMessage(TEXT("M = pi -> |E| = pi"), AtPi, UE_DOUBLE_PI), FMath::Abs(FMath::Abs(AtPi) - UE_DOUBLE_PI) < 1.0e-12);
			const double Wrapped = Rue::Orbit::SolveKepler(1.0 + 40.0 * UE_DOUBLE_PI, 0.3).EccentricAnomalyRad;
			const double Direct = Rue::Orbit::SolveKepler(1.0, 0.3).EccentricAnomalyRad;
			TestTrue(ValueMessage(TEXT("M + 20 turns"), Wrapped, Direct), FMath::Abs(Wrapped - Direct) < 1.0e-12);
		});

		It(TEXT("refuses unbound or invalid eccentricities"), [this]()
		{
			TestFalse(TEXT("e = 1"), Rue::Orbit::SolveKepler(1.0, 1.0).bConverged);
			TestFalse(TEXT("e < 0"), Rue::Orbit::SolveKepler(1.0, -0.1).bConverged);
			TestFalse(TEXT("NaN"), Rue::Orbit::SolveKepler(Rue::Tests::NaN(), 0.1).bConverged);
		});
	});

	Describe(TEXT("Two-body propagation"), [this]()
	{
		It(TEXT("keeps a circular orbit at constant radius and circular speed"), [this]()
		{
			const FRueOrbitalElements Elements = MakeElements(Rue::Units::MetersPerAstronomicalUnit, 0.0);
			const double ExpectedSpeed = FMath::Sqrt(SunGM / Rue::Units::MetersPerAstronomicalUnit);
			for (const double T : { 0.0, 1.0e6, 1.0e7, 3.0e7 })
			{
				FRueStateVector State;
				TestTrue(TEXT("ok"), Rue::Orbit::Propagate(Elements, SunGM, T, State) == ERueOrbitStatus::Ok);
				TestTrue(ValueMessage(TEXT("radius"), State.PositionM.Size(), Rue::Units::MetersPerAstronomicalUnit),
					NearlyEqualRelative(State.PositionM.Size(), Rue::Units::MetersPerAstronomicalUnit, 1.0e-12));
				TestTrue(ValueMessage(TEXT("speed"), State.VelocityMPerS.Size(), ExpectedSpeed), NearlyEqualRelative(State.VelocityMPerS.Size(), ExpectedSpeed, 1.0e-12));
			}
		});

		It(TEXT("places periapsis and apoapsis at a(1-e) and a(1+e) with vis-viva speeds"), [this]()
		{
			const double A = 2.0e11, E = 0.5;
			FRueStateVector Peri, Apo;
			Rue::Orbit::Propagate(MakeElements(A, E, 0.0, 0.0, 0.0, 0.0), SunGM, 0.0, Peri);
			Rue::Orbit::Propagate(MakeElements(A, E, 0.0, 0.0, 0.0, UE_DOUBLE_PI), SunGM, 0.0, Apo);
			TestTrue(ValueMessage(TEXT("periapsis radius"), Peri.PositionM.Size(), A * (1 - E)), NearlyEqualRelative(Peri.PositionM.Size(), A * (1 - E), 1.0e-12));
			TestTrue(ValueMessage(TEXT("apoapsis radius"), Apo.PositionM.Size(), A * (1 + E)), NearlyEqualRelative(Apo.PositionM.Size(), A * (1 + E), 1.0e-12));
			TestTrue(TEXT("periapsis on +X (omega = 0)"), Peri.PositionM.X > 0.0 && FMath::Abs(Peri.PositionM.Y) < 1.0e-3);
			const double PeriSpeed = FMath::Sqrt(SunGM * (1 + E) / (A * (1 - E)));
			TestTrue(ValueMessage(TEXT("periapsis speed"), Peri.VelocityMPerS.Size(), PeriSpeed), NearlyEqualRelative(Peri.VelocityMPerS.Size(), PeriSpeed, 1.0e-12));
		});

		It(TEXT("conserves vis-viva and angular-momentum direction on inclined, eccentric orbits"), [this]()
		{
			for (const double E : { 0.2056, 0.7, 0.97 })
			{
				const FRueOrbitalElements Elements = MakeElements(5.79e10, E, 0.5, 1.2, 2.1, 0.3);
				const FVector3d Normal = Rue::Orbit::OrbitNormal(0.5, 1.2);
				for (const double T : { 0.0, 1.234e5, 4.0e6, 9.9e7 })
				{
					FRueStateVector State;
					Rue::Orbit::Propagate(Elements, SunGM, T, State);
					const double R = State.PositionM.Size();
					const double V2 = State.VelocityMPerS.SizeSquared();
					const double VisViva = SunGM * (2.0 / R - 1.0 / Elements.SemiMajorAxisM);
					TestTrue(FString::Printf(TEXT("vis-viva e=%g t=%g"), E, T), NearlyEqualRelative(V2, VisViva, 1.0e-10));
					const FVector3d H = State.PositionM.Cross(State.VelocityMPerS).GetSafeNormal();
					TestTrue(FString::Printf(TEXT("h along orbit normal e=%g t=%g"), E, T), H.Dot(Normal) > 1.0 - 1.0e-12);
				}
			}
		});

		It(TEXT("uses an explicit mean motion over the parent's GM, and reports missing data"), [this]()
		{
			FRueOrbitalElements Elements = MakeElements(1.0e11, 0.1);
			FRueStateVector State;
			TestTrue(TEXT("no GM, no n"), Rue::Orbit::Propagate(Elements, 0.0, 0.0, State) == ERueOrbitStatus::NoMeanMotion);
			Elements.MeanMotionRadPerS = 1.0e-7;
			TestTrue(TEXT("explicit n wins"), Rue::Orbit::ResolveMeanMotionRadPerS(Elements, SunGM) == 1.0e-7);
			TestTrue(TEXT("period"), NearlyEqualRelative(Rue::Orbit::PeriodS(1.0e-7), UE_DOUBLE_TWO_PI * 1.0e7, 1.0e-15));
		});

		It(TEXT("rejects invalid elements, including rates that drive e out of range"), [this]()
		{
			FRueStateVector State;
			TestTrue(TEXT("e >= 1"), Rue::Orbit::Propagate(MakeElements(1.0e11, 1.0), SunGM, 0.0, State) == ERueOrbitStatus::InvalidElements);
			TestTrue(TEXT("a <= 0"), Rue::Orbit::Propagate(MakeElements(-1.0, 0.1), SunGM, 0.0, State) == ERueOrbitStatus::InvalidElements);
			TestTrue(TEXT("NaN"), Rue::Orbit::Propagate(MakeElements(1.0e11, Rue::Tests::NaN()), SunGM, 0.0, State) == ERueOrbitStatus::InvalidElements);
			// No validity span, so the e rate is not held anywhere (with a span it stops at the span's edges; RUE.Audit.OrbitValidity).
			FRueOrbitalElements Drifting = MakeElements(1.0e11, 0.5);
			Drifting.EccentricityRatePerS = 1.0e-8;
			TestTrue(TEXT("valid at epoch"), Rue::Orbit::Propagate(Drifting, SunGM, 0.0, State) == ERueOrbitStatus::Ok);
			TestTrue(TEXT("e > 1 after 1e8 s"), Rue::Orbit::Propagate(Drifting, SunGM, 1.0e8, State) == ERueOrbitStatus::InvalidElements);
		});

		It(TEXT("samples a closed orbit path through periapsis and apoapsis"), [this]()
		{
			TArray<FVector3d> Points;
			TestTrue(TEXT("sampled"), Rue::Orbit::SampleOrbitPath(MakeElements(1.0e11, 0.3), SunGM, 0.0, 64, Points));
			TestEqual(TEXT("closed loop"), Points.Num(), 65);
			TestTrue(TEXT("first = last"), Points[0].Equals(Points.Last(), 1.0e-3));
			TestTrue(TEXT("periapsis"), NearlyEqualRelative(Points[0].Size(), 0.7e11, 1.0e-12));
			TestTrue(TEXT("apoapsis"), NearlyEqualRelative(Points[32].Size(), 1.3e11, 1.0e-12));
		});

		It(TEXT("samples a drawing path that passes exactly through the body, refined around it"), [this]()
		{
			const FRueOrbitalElements Elements = MakeElements(1.5e11, 0.2, 0.1, 0.4, 1.1, 2.0);
			const double Time = 3.0e7;
			FRueStateVector State;
			TestTrue(TEXT("propagated"), Rue::Orbit::Propagate(Elements, SunGM, Time, State) == ERueOrbitStatus::Ok);
			TArray<FVector3d> Points;
			int32 BodyIndex = INDEX_NONE;
			TestTrue(TEXT("sampled"), Rue::Orbit::SampleOrbitPathAroundBody(Elements, SunGM, Time, 64, Points, &BodyIndex));
			if (!TestTrue(TEXT("body index"), Points.IsValidIndex(BodyIndex) && BodyIndex > 0 && BodyIndex < Points.Num() - 1))
			{
				return;
			}
			TestTrue(TEXT("passes through the body"), Points[BodyIndex].Equals(State.PositionM, 1.0e-3));
			TestTrue(TEXT("closed loop"), Points[0].Equals(Points.Last(), 1.0e-2));
			TestTrue(TEXT("more points than the uniform grid"), Points.Num() > 65);
			const double Circumference = UE_DOUBLE_TWO_PI * 1.5e11;
			const double NearStep = FVector3d::Dist(Points[BodyIndex], Points[BodyIndex + 1]);
			TestTrue(ValueMessage(TEXT("first step after the body is tiny"), NearStep, 1.0e-6 * Circumference), NearStep < 1.0e-6 * Circumference);
			TestTrue(TEXT("refined on both sides"), FVector3d::Dist(Points[BodyIndex], Points[BodyIndex - 1]) < 1.0e-6 * Circumference);
			for (const FVector3d& Point : Points)
			{
				const double R = Point.Size();
				if (!TestTrue(TEXT("on the ellipse (r within periapsis..apoapsis)"), R > 1.2e11 * (1.0 - 1.0e-12) && R < 1.8e11 * (1.0 + 1.0e-12)))
				{
					break;
				}
			}
			TestFalse(TEXT("rejects too few points"), Rue::Orbit::SampleOrbitPathAroundBody(Elements, SunGM, Time, 4, Points));
		});
	});
}

#endif
