#include "Simulation/RueEclipses.h"

#include "Astronomy/RueOrbit.h"
#include "Astronomy/RueUnits.h"
#include "Simulation/RueEphemeris.h"
#include "Simulation/RueEphemerisTable.h"

const TCHAR* LexToString(ERueEclipseKind Kind)
{
	return Kind == ERueEclipseKind::Solar ? TEXT("Solar") : TEXT("Lunar");
}

const TCHAR* LexToString(ERueEclipseType Type)
{
	switch (Type)
	{
	case ERueEclipseType::Annular: return TEXT("Annular");
	case ERueEclipseType::Total: return TEXT("Total");
	case ERueEclipseType::Hybrid: return TEXT("Hybrid");
	case ERueEclipseType::Penumbral: return TEXT("Penumbral");
	case ERueEclipseType::Partial:
	default: return TEXT("Partial");
	}
}

namespace
{
	constexpr double SecondsPerDay = 86400.0;

	/** Solar fundamental-plane quantities: shadow-axis distance from Earth's centre and cone radii (m). */
	struct FSolarGeometry
	{
		double AxisDistanceM = 0.0;
		double PenumbraRadiusM = 0.0;
		double UmbraRadiusM = 0.0;
		bool bMoonBetween = false;
	};

	FSolarGeometry SolarGeometry(const FVector3d& Sun, const FVector3d& Moon, const FRueEclipseBodies& Bodies)
	{
		FSolarGeometry G;
		const FVector3d SunToMoon = Moon - Sun;
		const double SunMoonDistance = SunToMoon.Size();
		const FVector3d Axis = SunToMoon / SunMoonDistance;
		// Distance along the axis from the Moon to the fundamental plane through Earth's centre.
		const double Z = -FVector3d::DotProduct(Moon, Axis);
		G.bMoonBetween = Z > 0.0;
		G.AxisDistanceM = (Moon + Axis * Z).Size();
		const double SinF1 = (Bodies.SunRadiusM + Bodies.MoonRadiusM) / SunMoonDistance;
		const double SinF2 = (Bodies.SunRadiusM - Bodies.MoonRadiusM) / SunMoonDistance;
		const double CosF1 = FMath::Sqrt(1.0 - SinF1 * SinF1), CosF2 = FMath::Sqrt(1.0 - SinF2 * SinF2);
		G.PenumbraRadiusM = Z * SinF1 / CosF1 + Bodies.MoonRadiusM / CosF1;
		G.UmbraRadiusM = Bodies.MoonRadiusM / CosF2 - Z * SinF2 / CosF2;
		return G;
	}

	/** Lunar quantities: Moon's distance from Earth's shadow axis and the shadow radii at the Moon (m). */
	struct FLunarGeometry
	{
		double AxisDistanceM = 0.0;
		double UmbraRadiusM = 0.0;
		double PenumbraRadiusM = 0.0;
		bool bMoonBehind = false;
	};

	FLunarGeometry LunarGeometry(const FVector3d& Sun, const FVector3d& Moon, const FRueEclipseBodies& Bodies)
	{
		FLunarGeometry G;
		const double SunDistance = Sun.Size();
		const FVector3d Axis = -Sun / SunDistance;
		const double Z = FVector3d::DotProduct(Moon, Axis);
		G.bMoonBehind = Z > 0.0;
		G.AxisDistanceM = (Moon - Axis * Z).Size();
		// Danjon: Earth's (mean) radius enlarged by 1/85 for the atmosphere.
		const double EarthRadius = Bodies.EarthEquatorialRadiusM * 0.998340 * (1.0 + 1.0 / 85.0);
		const double SinU = (Bodies.SunRadiusM - EarthRadius) / SunDistance;
		const double SinP = (Bodies.SunRadiusM + EarthRadius) / SunDistance;
		const double CosU = FMath::Sqrt(1.0 - SinU * SinU), CosP = FMath::Sqrt(1.0 - SinP * SinP);
		G.UmbraRadiusM = EarthRadius / CosU - Z * SinU / CosU;
		G.PenumbraRadiusM = EarthRadius / CosP + Z * SinP / CosP;
		return G;
	}

	double Separation(const FVector3d& A, const FVector3d& B)
	{
		return FMath::Atan2(FVector3d::CrossProduct(A, B).Size(), FVector3d::DotProduct(A, B));
	}

	/** Golden-section minimum of F on [A, B] to ~0.5 s; NaN results count as +infinity. */
	template <typename FunctionType>
	double GoldenMinimum(double A, double B, FunctionType&& F)
	{
		const double InvPhi = (FMath::Sqrt(5.0) - 1.0) / 2.0;
		double C = B - (B - A) * InvPhi, D = A + (B - A) * InvPhi;
		double FC = F(C), FD = F(D);
		while (B - A > 0.5)
		{
			if (FC < FD)
			{
				B = D; D = C; FD = FC;
				C = B - (B - A) * InvPhi; FC = F(C);
			}
			else
			{
				A = C; C = D; FC = FD;
				D = A + (B - A) * InvPhi; FD = F(D);
			}
		}
		return 0.5 * (A + B);
	}
}

bool Rue::Eclipses::ClassifySolar(const FVector3d& SunM, const FVector3d& MoonM, const FRueEclipseBodies& Bodies, FRueEclipse& OutEclipse)
{
	const FSolarGeometry G = SolarGeometry(SunM, MoonM, Bodies);
	const double Re = Bodies.EarthEquatorialRadiusM;
	const double Gamma = G.AxisDistanceM / Re;
	const double U = -G.UmbraRadiusM / Re; // Meeus' u: negative when the umbra reaches the fundamental plane
	const double L1 = G.PenumbraRadiusM / Re;
	if (!G.bMoonBetween || Gamma > 1.0 + L1)
	{
		return false;
	}
	OutEclipse = FRueEclipse();
	OutEclipse.Kind = ERueEclipseKind::Solar;
	OutEclipse.Gamma = Gamma;
	OutEclipse.Magnitude = U;
	OutEclipse.PenumbralMagnitude = L1;
	if (Gamma < 0.9972)
	{
		if (U < 0.0)
		{
			OutEclipse.Type = ERueEclipseType::Total;
		}
		else if (U > 0.0047 || U >= 0.00464 * FMath::Sqrt(1.0 - Gamma * Gamma))
		{
			OutEclipse.Type = ERueEclipseType::Annular;
		}
		else
		{
			OutEclipse.Type = ERueEclipseType::Hybrid;
		}
	}
	else if (Gamma < 0.9972 + FMath::Abs(U))
	{
		// Non-central: the umbra or antumbra grazes Earth's limb.
		OutEclipse.Type = U < 0.0 ? ERueEclipseType::Total : ERueEclipseType::Annular;
	}
	else
	{
		OutEclipse.Type = ERueEclipseType::Partial;
	}
	return true;
}

bool Rue::Eclipses::ClassifyLunar(const FVector3d& SunM, const FVector3d& MoonM, const FRueEclipseBodies& Bodies, FRueEclipse& OutEclipse)
{
	const FLunarGeometry G = LunarGeometry(SunM, MoonM, Bodies);
	const double MoonDiameter = 2.0 * Bodies.MoonRadiusM;
	const double Umbral = (G.UmbraRadiusM + Bodies.MoonRadiusM - G.AxisDistanceM) / MoonDiameter;
	const double Penumbral = (G.PenumbraRadiusM + Bodies.MoonRadiusM - G.AxisDistanceM) / MoonDiameter;
	if (!G.bMoonBehind || Penumbral <= 0.0)
	{
		return false;
	}
	OutEclipse = FRueEclipse();
	OutEclipse.Kind = ERueEclipseKind::Lunar;
	OutEclipse.Gamma = G.AxisDistanceM / Bodies.EarthEquatorialRadiusM;
	OutEclipse.Magnitude = Umbral;
	OutEclipse.PenumbralMagnitude = Penumbral;
	OutEclipse.Type = Umbral >= 1.0 ? ERueEclipseType::Total : Umbral > 0.0 ? ERueEclipseType::Partial : ERueEclipseType::Penumbral;
	return true;
}

TArray<FRueEclipse> Rue::Eclipses::Find(double From, double To, FPositions Positions, const FRueEclipseBodies& Bodies)
{
	TArray<FRueEclipse> Out;
	if (!FMath::IsFinite(From) || !FMath::IsFinite(To) || To < From)
	{
		return Out;
	}
	// Sun-Moon elongation on a 1-day grid: minima are new moons, maxima full moons. The grid is the whole days from J2000.0
	// TDB, whatever From is: every search brackets an eclipse between the same instants and finds the same greatest instant
	// (F103: the EVENTS tab, rue.Eclipses and the active-path search share the ground circumstances cached under it).
	TArray<double> Times, Elongations;
	for (double T = FMath::FloorToDouble(From / SecondsPerDay) * SecondsPerDay - SecondsPerDay; T <= To + SecondsPerDay * 1.5; T += SecondsPerDay)
	{
		FVector3d Sun, Moon;
		if (Positions(T, Sun, Moon))
		{
			Times.Add(T);
			Elongations.Add(Separation(Sun, Moon));
		}
	}
	auto SolarDistance = [&](double T)
	{
		FVector3d Sun, Moon;
		return Positions(T, Sun, Moon) ? SolarGeometry(Sun, Moon, Bodies).AxisDistanceM : TNumericLimits<double>::Max();
	};
	auto LunarDistance = [&](double T)
	{
		FVector3d Sun, Moon;
		return Positions(T, Sun, Moon) ? LunarGeometry(Sun, Moon, Bodies).AxisDistanceM : TNumericLimits<double>::Max();
	};
	for (int32 Index = 1; Index + 1 < Times.Num(); ++Index)
	{
		const bool bNewMoon = Elongations[Index] <= Elongations[Index - 1] && Elongations[Index] < Elongations[Index + 1];
		const bool bFullMoon = Elongations[Index] >= Elongations[Index - 1] && Elongations[Index] > Elongations[Index + 1];
		if (!bNewMoon && !bFullMoon)
		{
			continue;
		}
		const double Greatest = bNewMoon ? GoldenMinimum(Times[Index - 1], Times[Index + 1], SolarDistance)
			: GoldenMinimum(Times[Index - 1], Times[Index + 1], LunarDistance);
		FVector3d Sun, Moon;
		FRueEclipse Eclipse;
		if (Greatest < From || Greatest > To || !Positions(Greatest, Sun, Moon))
		{
			continue;
		}
		if (bNewMoon ? ClassifySolar(Sun, Moon, Bodies, Eclipse) : ClassifyLunar(Sun, Moon, Bodies, Eclipse))
		{
			Eclipse.GreatestSecondsSinceJ2000 = Greatest;
			Out.Add(Eclipse);
		}
	}
	return Out;
}

bool FRueEclipseSource::Initialize(const FRueEphemeris& InEphemeris, const FRueEphemerisTable& InMoonTable, FString* OutError)
{
	*this = FRueEclipseSource();
	auto Fail = [OutError](const FString& Message)
	{
		if (OutError)
		{
			*OutError = Message;
		}
		return false;
	};
	const int32 Moon = InEphemeris.FindIndex(InMoonTable.GetBody());
	const int32 Earth = InEphemeris.FindIndex(InMoonTable.GetCenter());
	const int32 Star = InEphemeris.GetPrimaryStarIndex();
	if (!InMoonTable.IsValid() || Moon == INDEX_NONE || Earth == INDEX_NONE || InEphemeris.GetParentIndex(Moon) != Earth
		|| Star == INDEX_NONE || InEphemeris.GetParentIndex(Earth) != Star)
	{
		return Fail(TEXT("needs a tabulated moon whose centre orbits the root star"));
	}
	const FRueCelestialBodyRecord& SunRecord = InEphemeris.GetRecord(Star);
	const FRueCelestialBodyRecord& EarthRecord = InEphemeris.GetRecord(Earth);
	const FRueCelestialBodyRecord& MoonRecord = InEphemeris.GetRecord(Moon);
	if (!SunRecord.MeanRadiusM.IsSet() || !MoonRecord.MeanRadiusM.IsSet() || !(EarthRecord.Radii.IsSet() || EarthRecord.MeanRadiusM.IsSet()))
	{
		return Fail(TEXT("radii of the star, planet and moon are required"));
	}
	if (!EarthRecord.Orbit.IsSet())
	{
		return Fail(TEXT("the planet needs a catalog orbit around the star"));
	}
	Bodies.SunRadiusM = *SunRecord.MeanRadiusM;
	Bodies.EarthEquatorialRadiusM = EarthRecord.Radii.IsSet() ? EarthRecord.Radii->EquatorialAM : *EarthRecord.MeanRadiusM;
	Bodies.MoonRadiusM = *MoonRecord.MeanRadiusM;
	Ephemeris = &InEphemeris;
	MoonTable = &InMoonTable;
	EarthIndex = Earth;
	MoonIndex = Moon;
	return true;
}

FRueObjectId FRueEclipseSource::GetPlanetId() const
{
	return IsValid() ? Ephemeris->GetRecord(EarthIndex).Id : FRueObjectId();
}

FRueObjectId FRueEclipseSource::GetMoonId() const
{
	return IsValid() ? Ephemeris->GetRecord(MoonIndex).Id : FRueObjectId();
}

double FRueEclipseSource::GetValidFromSecondsSinceJ2000() const
{
	// One day of margin for the light-time and the search bracket.
	return MoonTable ? MoonTable->GetStartSecondsSinceJ2000() + 86400.0 : 0.0;
}

double FRueEclipseSource::GetValidToSecondsSinceJ2000() const
{
	return MoonTable ? MoonTable->GetEndSecondsSinceJ2000() - 86400.0 : 0.0;
}

bool FRueEclipseSource::GetApparentPositions(double Time, FVector3d& OutSunM, FVector3d& OutMoonM) const
{
	if (!IsValid())
	{
		return false;
	}
	constexpr double C = Rue::Units::SpeedOfLightMetersPerSecond;
	// The Sun as seen from Earth: the geocentric Sun at T - tau (tau = distance / c, iterated once). Initialize bound Earth
	// to the root star, which FRueEphemeris::Evaluate places at the origin, and no overrides apply: Earth's state there is
	// its catalog orbit propagated with the star's GM, exactly as here, without evaluating the rest of the catalog (F103:
	// a search makes thousands of these calls).
	const FRueOrbitalElements& EarthOrbit = Ephemeris->GetRecord(EarthIndex).Orbit->Value;
	const double StarGravitationalParameter = Ephemeris->GetParentGravitationalParameter(EarthIndex);
	FRueStateVector Earth;
	if (Rue::Orbit::Propagate(EarthOrbit, StarGravitationalParameter, Time, Earth) != ERueOrbitStatus::Ok)
	{
		return false; // no Sun vector at the star's centre: it would divide by zero in the shadow geometry
	}
	const double SunLightTime = Earth.PositionM.Size() / C;
	if (Rue::Orbit::Propagate(EarthOrbit, StarGravitationalParameter, Time - SunLightTime, Earth) != ERueOrbitStatus::Ok)
	{
		return false;
	}
	OutSunM = -Earth.PositionM;
	// The Moon at T - tau_moon, relative to Earth.
	FVector3d Moon, MoonVelocity;
	if (!MoonTable->Evaluate(Time, Moon, MoonVelocity))
	{
		return false;
	}
	return MoonTable->Evaluate(Time - Moon.Size() / C, OutMoonM, MoonVelocity);
}

TArray<FRueEclipse> FRueEclipseSource::Find(double From, double To) const
{
	if (!IsValid())
	{
		return {};
	}
	From = FMath::Max(From, GetValidFromSecondsSinceJ2000());
	To = FMath::Min(To, GetValidToSecondsSinceJ2000());
	return Rue::Eclipses::Find(From, To, [this](double T, FVector3d& Sun, FVector3d& Moon) { return GetApparentPositions(T, Sun, Moon); }, Bodies);
}
