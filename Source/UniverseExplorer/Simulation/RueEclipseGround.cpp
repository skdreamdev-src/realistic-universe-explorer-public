#include "Simulation/RueEclipseGround.h"

using Rue::Galactic::FRueRotation3;

namespace
{
	constexpr double ArcsecToRad = UE_DOUBLE_PI / (180.0 * 3600.0);
	constexpr double SecondsPerJulianCentury = 36525.0 * 86400.0;

	/** Frame rotations about x, y and z (the coordinates of a fixed vector in a frame turned by Angle). */
	FRueRotation3 R1(double Angle)
	{
		const double C = FMath::Cos(Angle), S = FMath::Sin(Angle);
		FRueRotation3 R;
		R.Rows[0] = FVector3d(1.0, 0.0, 0.0);
		R.Rows[1] = FVector3d(0.0, C, S);
		R.Rows[2] = FVector3d(0.0, -S, C);
		return R;
	}

	FRueRotation3 R2(double Angle)
	{
		const double C = FMath::Cos(Angle), S = FMath::Sin(Angle);
		FRueRotation3 R;
		R.Rows[0] = FVector3d(C, 0.0, -S);
		R.Rows[1] = FVector3d(0.0, 1.0, 0.0);
		R.Rows[2] = FVector3d(S, 0.0, C);
		return R;
	}

	FRueRotation3 R3(double Angle)
	{
		const double C = FMath::Cos(Angle), S = FMath::Sin(Angle);
		FRueRotation3 R;
		R.Rows[0] = FVector3d(C, S, 0.0);
		R.Rows[1] = FVector3d(-S, C, 0.0);
		R.Rows[2] = FVector3d(0.0, 0.0, 1.0);
		return R;
	}

	/** Sun and Moon in Earth-fixed coordinates at one instant, with the rotation used. */
	struct FEarthFixedScene
	{
		FVector3d SunM;
		FVector3d MoonM;
		FRueRotation3 EclipticToEarthFixed;
	};

	/** The shadow axis meeting the ellipsoid (closer to the Moon), or the surface point nearest the axis when it misses. */
	bool AxisGroundPoint(const FVector3d& SunM, const FVector3d& MoonM, const FRueEarthEllipsoid& Earth, FVector3d& OutPointM)
	{
		// Scale z so the ellipsoid becomes a sphere of the equatorial radius.
		const double K = 1.0 / (1.0 - Earth.Flattening);
		const double A2 = Earth.EquatorialRadiusM * Earth.EquatorialRadiusM;
		const FVector3d U = (MoonM - SunM).GetSafeNormal();
		const FVector3d Ms(MoonM.X, MoonM.Y, MoonM.Z * K), Us(U.X, U.Y, U.Z * K);
		const double A = Us.Dot(Us), B = 2.0 * Ms.Dot(Us), C = Ms.Dot(Ms) - A2;
		const double Discriminant = B * B - 4.0 * A * C;
		FVector3d Ps;
		bool bHit = false;
		if (Discriminant >= 0.0)
		{
			Ps = Ms + Us * ((-B - FMath::Sqrt(Discriminant)) / (2.0 * A));
			bHit = true;
		}
		else
		{
			const FVector3d Closest = Ms + Us * (-B / (2.0 * A));
			Ps = Closest.GetSafeNormal() * Earth.EquatorialRadiusM;
		}
		OutPointM = FVector3d(Ps.X, Ps.Y, Ps.Z / K);
		return bHit;
	}

	/** Projects a point onto the ellipsoid along the scaled-sphere radius. */
	FVector3d ToSurface(const FVector3d& PointM, const FRueEarthEllipsoid& Earth)
	{
		const double K = 1.0 / (1.0 - Earth.Flattening);
		const FVector3d Scaled = FVector3d(PointM.X, PointM.Y, PointM.Z * K).GetSafeNormal() * Earth.EquatorialRadiusM;
		return FVector3d(Scaled.X, Scaled.Y, Scaled.Z / K);
	}

	FVector3d GeodeticNormal(const FVector3d& SurfacePointM, const FRueEarthEllipsoid& Earth)
	{
		double Latitude = 0.0, Longitude = 0.0;
		Rue::EclipseGround::GeodeticFromEarthFixed(SurfacePointM, Earth, Latitude, Longitude);
		return FVector3d(FMath::Cos(Latitude) * FMath::Cos(Longitude), FMath::Cos(Latitude) * FMath::Sin(Longitude), FMath::Sin(Latitude));
	}

	/** Apparent discs seen from an Earth-fixed point: angular radii and centre separation (rad). */
	struct FDiscs
	{
		double SunRadius = 0.0;
		double MoonRadius = 0.0;
		double Separation = 0.0;
	};

	FDiscs DiscsFrom(const FVector3d& ObserverM, const FEarthFixedScene& Scene, const FRueEclipseBodies& Bodies)
	{
		const FVector3d ToSun = Scene.SunM - ObserverM, ToMoon = Scene.MoonM - ObserverM;
		FDiscs Discs;
		Discs.SunRadius = FMath::Asin(FMath::Min(1.0, Bodies.SunRadiusM / ToSun.Size()));
		Discs.MoonRadius = FMath::Asin(FMath::Min(1.0, Bodies.MoonRadiusM / ToMoon.Size()));
		Discs.Separation = FMath::Atan2(ToSun.Cross(ToMoon).Size(), ToSun.Dot(ToMoon));
		return Discs;
	}

	/** Negative while the observer is inside the umbra or antumbra (central phase). */
	double CentralMargin(const FDiscs& Discs)
	{
		return Discs.Separation - FMath::Abs(Discs.MoonRadius - Discs.SunRadius);
	}

	double MagnitudeOf(const FDiscs& Discs)
	{
		return CentralMargin(Discs) <= 0.0 ? Discs.MoonRadius / Discs.SunRadius
			: (Discs.SunRadius + Discs.MoonRadius - Discs.Separation) / (2.0 * Discs.SunRadius);
	}

	/** Root of F between A (F < 0) and B (F > 0) by bisection to Tolerance. */
	double Bisect(TFunctionRef<double(double)> F, double A, double B, double Tolerance)
	{
		for (int32 Iteration = 0; Iteration < 200 && FMath::Abs(B - A) > Tolerance; ++Iteration)
		{
			const double Mid = 0.5 * (A + B);
			(F(Mid) < 0.0 ? A : B) = Mid;
		}
		return 0.5 * (A + B);
	}
}

double Rue::EclipseGround::GreenwichMeanSiderealTimeRad(double Ut1SecondsSinceJ2000)
{
	const double D = Ut1SecondsSinceJ2000 / 86400.0;
	const double T = D / 36525.0;
	const double Degrees = 280.46061837 + 360.98564736629 * D + 0.000387933 * T * T - T * T * T / 38710000.0;
	return FMath::DegreesToRadians(FMath::Fmod(FMath::Fmod(Degrees, 360.0) + 360.0, 360.0));
}

FRueRotation3 Rue::EclipseGround::PrecessionFromJ2000(double TtSecondsSinceJ2000)
{
	const double T = TtSecondsSinceJ2000 / SecondsPerJulianCentury;
	const double Zeta = (2306.2181 * T + 0.30188 * T * T + 0.017998 * T * T * T) * ArcsecToRad;
	const double Z = (2306.2181 * T + 1.09468 * T * T + 0.018203 * T * T * T) * ArcsecToRad;
	const double Theta = (2004.3109 * T - 0.42665 * T * T - 0.041833 * T * T * T) * ArcsecToRad;
	return R3(-Z) * R2(Theta) * R3(-Zeta);
}

FRueRotation3 Rue::EclipseGround::EclipticToEarthFixed(double TtSecondsSinceJ2000, double Ut1SecondsSinceJ2000)
{
	return R3(GreenwichMeanSiderealTimeRad(Ut1SecondsSinceJ2000)) * PrecessionFromJ2000(TtSecondsSinceJ2000) * Rue::Galactic::EclipticToIcrs();
}

void Rue::EclipseGround::GeodeticFromEarthFixed(const FVector3d& SurfacePointM, const FRueEarthEllipsoid& Earth, double& OutLatitudeRad, double& OutLongitudeRad)
{
	const double Rho = FMath::Sqrt(SurfacePointM.X * SurfacePointM.X + SurfacePointM.Y * SurfacePointM.Y);
	const double OneMinusF = 1.0 - Earth.Flattening;
	// On the surface the geodetic latitude is exactly atan(z / ((1 - f)^2 rho)).
	OutLatitudeRad = FMath::Atan2(SurfacePointM.Z, OneMinusF * OneMinusF * Rho);
	OutLongitudeRad = FMath::Atan2(SurfacePointM.Y, SurfacePointM.X);
}

FVector3d Rue::EclipseGround::EarthFixedFromGeodetic(double LatitudeRad, double LongitudeRad, const FRueEarthEllipsoid& Earth)
{
	const double E2 = Earth.Flattening * (2.0 - Earth.Flattening);
	const double SinLat = FMath::Sin(LatitudeRad);
	const double N = Earth.EquatorialRadiusM / FMath::Sqrt(1.0 - E2 * SinLat * SinLat);
	return FVector3d(N * FMath::Cos(LatitudeRad) * FMath::Cos(LongitudeRad), N * FMath::Cos(LatitudeRad) * FMath::Sin(LongitudeRad), N * (1.0 - E2) * SinLat);
}

FRueSolarEclipseGround Rue::EclipseGround::Compute(const FRueEclipse& Eclipse, Rue::Eclipses::FPositions Positions, FUt1 Ut1,
	const FRueEclipseBodies& Bodies, const FRueEarthEllipsoid& Earth)
{
	FRueSolarEclipseGround Out;
	if (Eclipse.Kind != ERueEclipseKind::Solar)
	{
		return Out;
	}
	bool bEstimated = false;
	auto Scene = [&](double Time, FEarthFixedScene& OutScene) -> bool
	{
		FVector3d SunEcliptic, MoonEcliptic;
		double Ut1S = 0.0;
		bool bInstantEstimated = false;
		if (!Positions(Time, SunEcliptic, MoonEcliptic) || !Ut1(Time, Ut1S, bInstantEstimated))
		{
			return false;
		}
		OutScene.EclipticToEarthFixed = EclipticToEarthFixed(Time, Ut1S);
		OutScene.SunM = OutScene.EclipticToEarthFixed.Apply(SunEcliptic);
		OutScene.MoonM = OutScene.EclipticToEarthFixed.Apply(MoonEcliptic);
		bEstimated |= bInstantEstimated;
		return true;
	};

	const double T = Eclipse.GreatestSecondsSinceJ2000;
	FEarthFixedScene Greatest;
	if (!Scene(T, Greatest))
	{
		return Out;
	}
	FVector3d Point;
	Out.bCentral = AxisGroundPoint(Greatest.SunM, Greatest.MoonM, Earth, Point);
	GeodeticFromEarthFixed(Point, Earth, Out.LatitudeRad, Out.LongitudeRad);

	// Signed gamma in the fundamental plane (through Earth's centre, normal to the shadow axis).
	const FVector3d Axis = (Greatest.MoonM - Greatest.SunM).GetSafeNormal();
	const FVector3d Closest = Greatest.MoonM - Axis * Greatest.MoonM.Dot(Axis);
	const FVector3d North = (FVector3d(0.0, 0.0, 1.0) - Axis * Axis.Z).GetSafeNormal();
	Out.Gamma = Closest.Size() / Earth.EquatorialRadiusM * (Closest.Dot(North) >= 0.0 ? 1.0 : -1.0);

	const FDiscs AtGreatest = DiscsFrom(Point, Greatest, Bodies);
	Out.Magnitude = MagnitudeOf(AtGreatest);
	const FVector3d Normal = GeodeticNormal(Point, Earth);
	Out.SunAltitudeRad = FMath::Asin(FMath::Clamp(Normal.Dot((Greatest.SunM - Point).GetSafeNormal()), -1.0, 1.0));

	if (Out.bCentral)
	{
		// Central duration at the greatest-eclipse point (fixed on the rotating Earth).
		auto MarginAt = [&](double Time)
		{
			FEarthFixedScene At;
			return Scene(Time, At) ? CentralMargin(DiscsFrom(Point, At, Bodies)) : 1.0;
		};
		double Contacts[2] = { T, T };
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const double Direction = Side == 0 ? -1.0 : 1.0;
			double Inside = T;
			for (double Step = 5.0; Step <= 1800.0; Step += 5.0)
			{
				const double Time = T + Direction * Step;
				if (MarginAt(Time) > 0.0)
				{
					Contacts[Side] = Bisect([&](double X) { return MarginAt(X); }, Inside, Time, 0.01);
					break;
				}
				Inside = Time;
			}
		}
		Out.CentralDurationS = Contacts[1] - Contacts[0];

		// Path width: the swept width of the umbra (antumbra) footprint at greatest eclipse, i.e. the
		// footprint's extent projected on the direction across the ground track. With a low Sun the
		// footprint is a long, tilted oval, so its chord across the track would be too short.
		FEarthFixedScene Before, After;
		FVector3d PointBefore, PointAfter;
		if (Scene(T - 30.0, Before) && Scene(T + 30.0, After) && AxisGroundPoint(Before.SunM, Before.MoonM, Earth, PointBefore)
			&& AxisGroundPoint(After.SunM, After.MoonM, Earth, PointAfter))
		{
			FVector3d Track = PointAfter - PointBefore;
			Track = (Track - Normal * Track.Dot(Normal)).GetSafeNormal();
			const FVector3d Across = Normal.Cross(Track);
			double MinAcross = 0.0, MaxAcross = 0.0;
			constexpr int32 Rays = 180;
			for (int32 Ray = 0; Ray < Rays; ++Ray)
			{
				const double Angle = UE_DOUBLE_TWO_PI * Ray / Rays;
				const FVector3d Direction = Across * FMath::Cos(Angle) + Track * FMath::Sin(Angle);
				auto MarginAlong = [&](double DistanceM) { return CentralMargin(DiscsFrom(ToSurface(Point + Direction * DistanceM, Earth), Greatest, Bodies)); };
				double Inside = 0.0;
				for (double Distance = 10000.0; Distance <= 6.0e6; Distance *= 1.25)
				{
					if (MarginAlong(Distance) > 0.0)
					{
						const double Edge = Bisect(MarginAlong, Inside, Distance, 10.0);
						const double Offset = (ToSurface(Point + Direction * Edge, Earth) - Point).Dot(Across);
						MinAcross = FMath::Min(MinAcross, Offset);
						MaxAcross = FMath::Max(MaxAcross, Offset);
						break;
					}
					Inside = Distance;
				}
			}
			Out.PathWidthM = MaxAcross - MinAcross;
		}

		// Central line: the axis on the ground, one point per minute.
		for (double Time = T - 4.0 * 3600.0; Time <= T + 4.0 * 3600.0; Time += 60.0)
		{
			FEarthFixedScene At;
			FVector3d Ground;
			if (Scene(Time, At) && AxisGroundPoint(At.SunM, At.MoonM, Earth, Ground))
			{
				double Latitude = 0.0, Longitude = 0.0;
				GeodeticFromEarthFixed(Ground, Earth, Latitude, Longitude);
				Out.CentralLineTimes.Add(Time);
				Out.CentralLineEclipticM.Add(At.EclipticToEarthFixed.ApplyInverse(Ground));
				Out.CentralLineLatLonRad.Add(FVector2d(Latitude, Longitude));
			}
		}
	}
	Out.bEstimatedUt1 = bEstimated;
	Out.bValid = true;
	return Out;
}
