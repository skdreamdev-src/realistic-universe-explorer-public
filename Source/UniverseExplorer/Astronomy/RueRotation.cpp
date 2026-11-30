#include "Astronomy/RueRotation.h"

namespace
{
	double ElapsedS(const FRueRotationElements& Rotation, double Time)
	{
		return Time - Rotation.EpochSecondsSinceJ2000;
	}

	double WrapTwoPi(double Angle)
	{
		const double Reduced = FMath::Fmod(Angle, UE_DOUBLE_TWO_PI);
		return Reduced < 0.0 ? Reduced + UE_DOUBLE_TWO_PI : Reduced;
	}

	/** Pole RA/Dec and prime meridian W at time T, including periodic terms. */
	void EvaluateAngles(const FRueRotationElements& Rotation, double Time, double& OutAlpha, double& OutDelta, double& OutW)
	{
		const double Dt = ElapsedS(Rotation, Time);
		OutAlpha = Rotation.PoleRightAscensionRad + Rotation.PoleRightAscensionRateRadPerS * Dt;
		OutDelta = Rotation.PoleDeclinationRad + Rotation.PoleDeclinationRateRadPerS * Dt;
		// Reduce the rate term first: for fast rotators it grows to ~1e5 rad over decades.
		OutW = FMath::Fmod(Rotation.PrimeMeridianRad, UE_DOUBLE_TWO_PI) + FMath::Fmod(Rotation.RotationRateRadPerS * Dt, UE_DOUBLE_TWO_PI);
		for (const FRueRotationPeriodicTerm& Term : Rotation.PeriodicTerms)
		{
			const double Theta = WrapTwoPi(Term.PhaseRad + FMath::Fmod(Term.PhaseRateRadPerS * Dt, UE_DOUBLE_TWO_PI)
				+ FMath::Fmod(Term.PhaseQuadraticRadPerS2 * Dt * Dt, UE_DOUBLE_TWO_PI));
			const double SinTheta = FMath::Sin(Theta);
			OutAlpha += Term.RaAmplitudeRad * SinTheta;
			OutDelta += Term.DecAmplitudeRad * FMath::Cos(Theta);
			OutW += Term.PmAmplitudeRad * SinTheta;
		}
		OutW = WrapTwoPi(OutW);
	}
}

FQuat4d Rue::Rotation::IcrfToEclipticJ2000()
{
	return FQuat4d(FVector3d(1.0, 0.0, 0.0), -EclipticObliquityJ2000Rad);
}

double Rue::Rotation::PrimeMeridianAngleRad(const FRueRotationElements& Rotation, double TimeSecondsSinceJ2000)
{
	double Alpha, Delta, W;
	EvaluateAngles(Rotation, TimeSecondsSinceJ2000, Alpha, Delta, W);
	return W;
}

FVector3d Rue::Rotation::PoleIcrf(const FRueRotationElements& Rotation, double TimeSecondsSinceJ2000)
{
	double Alpha, Delta, W;
	EvaluateAngles(Rotation, TimeSecondsSinceJ2000, Alpha, Delta, W);
	return FVector3d(FMath::Cos(Delta) * FMath::Cos(Alpha), FMath::Cos(Delta) * FMath::Sin(Alpha), FMath::Sin(Delta));
}

FQuat4d Rue::Rotation::BodyFixedToIcrf(const FRueRotationElements& Rotation, double TimeSecondsSinceJ2000)
{
	double Alpha, Delta, W;
	EvaluateAngles(Rotation, TimeSecondsSinceJ2000, Alpha, Delta, W);
	const FVector3d ZAxis(0.0, 0.0, 1.0);
	const FVector3d XAxis(1.0, 0.0, 0.0);
	// UE quaternion products apply the right-hand operand first.
	const FQuat4d Result = FQuat4d(ZAxis, Alpha + UE_DOUBLE_HALF_PI) * FQuat4d(XAxis, UE_DOUBLE_HALF_PI - Delta) * FQuat4d(ZAxis, W);
	return Result.GetNormalized();
}

FQuat4d Rue::Rotation::BodyFixedToEclipticJ2000(const FRueRotationElements& Rotation, double TimeSecondsSinceJ2000)
{
	return (IcrfToEclipticJ2000() * BodyFixedToIcrf(Rotation, TimeSecondsSinceJ2000)).GetNormalized();
}

double Rue::Rotation::SiderealPeriodS(const FRueRotationElements& Rotation)
{
	return Rotation.RotationRateRadPerS != 0.0 ? UE_DOUBLE_TWO_PI / FMath::Abs(Rotation.RotationRateRadPerS) : 0.0;
}

double Rue::Rotation::ObliquityRad(const FRueRotationElements& Rotation, const FVector3d& OrbitNormalEcliptic, double TimeSecondsSinceJ2000)
{
	FVector3d Spin = IcrfToEclipticJ2000().RotateVector(PoleIcrf(Rotation, TimeSecondsSinceJ2000));
	if (Rotation.RotationRateRadPerS < 0.0)
	{
		Spin = -Spin; // Angular momentum points along -Z for negative W rates (e.g. Venus).
	}
	const double CosAngle = FMath::Clamp(Spin.GetSafeNormal().Dot(OrbitNormalEcliptic.GetSafeNormal()), -1.0, 1.0);
	return FMath::Acos(CosAngle);
}
