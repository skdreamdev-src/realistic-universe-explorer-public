#include "Astronomy/RueGalacticFrame.h"

#include "Astronomy/RueCelestialBody.h"

#include "Astronomy/RueRotation.h"
#include "Astronomy/RueUnits.h"

using Rue::Galactic::FRueRotation3;

FRueRotation3 FRueRotation3::operator*(const FRueRotation3& Other) const
{
	FRueRotation3 Result;
	for (int32 Row = 0; Row < 3; ++Row)
	{
		Result.Rows[Row] = Other.Rows[0] * Rows[Row].X + Other.Rows[1] * Rows[Row].Y + Other.Rows[2] * Rows[Row].Z;
	}
	return Result;
}

const FRueRotation3& Rue::Galactic::IcrsToGalactic()
{
	// ESA (1997), Vol. 1, Sect. 1.5.3, eq. 1.5.11: rows are the Galactic axes in ICRS.
	static const FRueRotation3 Matrix = []()
	{
		FRueRotation3 M;
		M.Rows[0] = FVector3d(-0.0548755604162154, -0.8734370902348850, -0.4838350155487132);
		M.Rows[1] = FVector3d(0.4941094278755837, -0.4448296299600112, 0.7469822444972189);
		M.Rows[2] = FVector3d(-0.8676661490190047, -0.1980763734312015, 0.4559837761750669);
		return M;
	}();
	return Matrix;
}

FVector3d Rue::Galactic::IcrsDirection(double RightAscensionRad, double DeclinationRad)
{
	const double CosDec = FMath::Cos(DeclinationRad);
	return FVector3d(CosDec * FMath::Cos(RightAscensionRad), CosDec * FMath::Sin(RightAscensionRad), FMath::Sin(DeclinationRad));
}

void Rue::Galactic::GalacticLongitudeLatitude(const FVector3d& GalacticDirection, double& OutLongitudeRad, double& OutLatitudeRad)
{
	const FVector3d D = GalacticDirection.GetSafeNormal();
	OutLongitudeRad = FMath::Atan2(D.Y, D.X);
	if (OutLongitudeRad < 0.0)
	{
		OutLongitudeRad += UE_DOUBLE_TWO_PI;
	}
	OutLatitudeRad = FMath::Asin(FMath::Clamp(D.Z, -1.0, 1.0));
}

void Rue::Galactic::RightAscensionDeclination(const FVector3d& IcrsDirectionIn, double& OutRightAscensionRad, double& OutDeclinationRad)
{
	GalacticLongitudeLatitude(IcrsDirectionIn, OutRightAscensionRad, OutDeclinationRad); // same spherical convention
}

FRueRotation3 Rue::Galactic::EclipticToIcrs()
{
	// Columns are the ecliptic basis vectors expressed in ICRS (inverse of the ICRF -> ecliptic rotation).
	const FQuat4d ToIcrs = Rue::Rotation::IcrfToEclipticJ2000().Inverse();
	const FVector3d C0 = ToIcrs.RotateVector(FVector3d(1.0, 0.0, 0.0));
	const FVector3d C1 = ToIcrs.RotateVector(FVector3d(0.0, 1.0, 0.0));
	const FVector3d C2 = ToIcrs.RotateVector(FVector3d(0.0, 0.0, 1.0));
	FRueRotation3 M;
	M.Rows[0] = FVector3d(C0.X, C1.X, C2.X);
	M.Rows[1] = FVector3d(C0.Y, C1.Y, C2.Y);
	M.Rows[2] = FVector3d(C0.Z, C1.Z, C2.Z);
	return M;
}

bool FRueGalacticFrame::Initialize(double CentreRightAscensionRad, double CentreDeclinationRad, double InCentreDistancePc, double InSunHeightPc, FString* OutError)
{
	bValid = false;
	if (!FMath::IsFinite(CentreRightAscensionRad) || !FMath::IsFinite(CentreDeclinationRad) || !FMath::IsFinite(InCentreDistancePc)
		|| !FMath::IsFinite(InSunHeightPc) || !(InCentreDistancePc > 0.0) || FMath::Abs(InSunHeightPc) >= 0.1 * InCentreDistancePc)
	{
		if (OutError)
		{
			*OutError = TEXT("Galactic frame: the centre distance must be > 0 and the Sun's height finite and below 10% of it.");
		}
		return false;
	}
	CentreDistancePc = InCentreDistancePc;
	SunHeightPc = InSunHeightPc;

	// Sun -> centre line, and the Galactic north pole made orthogonal to it.
	const FVector3d ToCentre = Rue::Galactic::IcrsDirection(CentreRightAscensionRad, CentreDeclinationRad);
	const FVector3d Pole = Rue::Galactic::IcrsToGalactic().Rows[2];
	const FVector3d Z0 = (Pole - ToCentre * Pole.Dot(ToCentre)).GetSafeNormal();
	const FVector3d Y0 = Z0.Cross(ToCentre);

	// Tilt about Y so that the Sun sits z_sun above the plane through the centre.
	const double SinTheta = SunHeightPc / CentreDistancePc;
	const double CosTheta = FMath::Sqrt(1.0 - SinTheta * SinTheta);
	IcrsToGalactocentric.Rows[0] = ToCentre * CosTheta + Z0 * SinTheta;
	IcrsToGalactocentric.Rows[1] = Y0;
	IcrsToGalactocentric.Rows[2] = Z0 * CosTheta - ToCentre * SinTheta;
	EclipticToGalactocentric = IcrsToGalactocentric * Rue::Galactic::EclipticToIcrs();
	SunPositionPc = IcrsToGalactocentric.Apply(-ToCentre * CentreDistancePc);
	bValid = true;
	return true;
}

FVector3d FRueGalacticFrame::SkyToGalactocentricPc(double RightAscensionRad, double DeclinationRad, double DistancePc) const
{
	return SunPositionPc + IcrsToGalactocentric.Apply(Rue::Galactic::IcrsDirection(RightAscensionRad, DeclinationRad) * DistancePc);
}

FVector3d FRueGalacticFrame::SystemToGalactocentricPc(const FVector3d& SystemOriginPc, const FVector3d& PointSystemM) const
{
	return SystemOriginPc + EclipticToGalactocentric.Apply(PointSystemM / Rue::Units::MetersPerParsec);
}

FVector3d FRueGalacticFrame::GalactocentricPcToSystemM(const FVector3d& SystemOriginPc, const FVector3d& PointPc) const
{
	return EclipticToGalactocentric.ApplyInverse(PointPc - SystemOriginPc) * Rue::Units::MetersPerParsec;
}

FVector3d Rue::Galactic::PropagateIcrsPc(double RightAscensionRad, double DeclinationRad, double DistancePc,
	double ProperMotionRaCosDecRadPerS, double ProperMotionDecRadPerS, double DeltaS)
{
	const double SinA = FMath::Sin(RightAscensionRad), CosA = FMath::Cos(RightAscensionRad);
	const double SinD = FMath::Sin(DeclinationRad), CosD = FMath::Cos(DeclinationRad);
	const FVector3d Direction(CosD * CosA, CosD * SinA, SinD);
	// Unit vectors towards increasing right ascension and declination at the catalogue position.
	const FVector3d East(-SinA, CosA, 0.0);
	const FVector3d North(-SinD * CosA, -SinD * SinA, CosD);
	const FVector3d VelocityPcPerS = (East * ProperMotionRaCosDecRadPerS + North * ProperMotionDecRadPerS) * DistancePc;
	return Direction * DistancePc + VelocityPcPerS * DeltaS;
}

FVector3d Rue::Galactic::AstrometryIcrsPc(const FRueAstrometry& Astrometry, double SecondsSinceJ2000)
{
	const double DistancePc = Astrometry.DistanceM / Rue::Units::MetersPerParsec;
	if (!Astrometry.HasProperMotion() || !FMath::IsFinite(SecondsSinceJ2000))
	{
		return IcrsDirection(Astrometry.RightAscensionRad, Astrometry.DeclinationRad) * DistancePc;
	}
	return PropagateIcrsPc(Astrometry.RightAscensionRad, Astrometry.DeclinationRad, DistancePc, *Astrometry.ProperMotionRaCosDecRadPerS,
		*Astrometry.ProperMotionDecRadPerS, SecondsSinceJ2000 - *Astrometry.PositionEpochSecondsSinceJ2000);
}
