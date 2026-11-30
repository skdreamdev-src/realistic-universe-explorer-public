#pragma once

#include "CoreMinimal.h"

/**
 * Physical constants and unit conversions.
 *
 * Internal convention (DATA_DICTIONARY.md): meters, kilograms, seconds, radians, kelvin.
 * Identifiers carry their unit as a suffix (e.g. SemiMajorAxisM, MassKg, OrbitalPeriodS).
 */
namespace Rue::Units
{
	/** Astronomical unit in meters. Exact by definition (IAU 2012 Resolution B2). */
	inline constexpr double MetersPerAstronomicalUnit = 149597870700.0;

	inline constexpr double MetersPerKilometer = 1000.0;

	inline constexpr double SecondsPerDay = 86400.0;

	/** Julian year in seconds (365.25 d). Exact by definition (IAU). */
	inline constexpr double SecondsPerJulianYear = 31557600.0;

	/** Speed of light in vacuum, m/s. Exact by definition (SI). */
	inline constexpr double SpeedOfLightMetersPerSecond = 299792458.0;

	/** Light-year in meters: c x Julian year. Exact by definition (IAU); 9460730472580800 m. */
	inline constexpr double MetersPerLightYear = SpeedOfLightMetersPerSecond * SecondsPerJulianYear;

	/** Parsec in meters: (648000 / pi) au (IAU 2015 Resolution B2). */
	inline constexpr double MetersPerParsec = (648000.0 / UE_DOUBLE_PI) * MetersPerAstronomicalUnit;

	/**
	 * Newtonian constant of gravitation, m^3 kg^-1 s^-2 (CODATA 2018 recommended value,
	 * relative standard uncertainty 2.2e-5). Prefer a body's measured GM when it is known.
	 */
	inline constexpr double GravitationalConstant = 6.67430e-11;

	/** Unreal world units are centimeters. */
	inline constexpr double UnrealUnitsPerMeter = 100.0;

	constexpr double KilometersToMeters(double Kilometers) { return Kilometers * MetersPerKilometer; }
	constexpr double MetersToKilometers(double Meters) { return Meters / MetersPerKilometer; }

	constexpr double AstronomicalUnitsToMeters(double AstronomicalUnits) { return AstronomicalUnits * MetersPerAstronomicalUnit; }
	constexpr double MetersToAstronomicalUnits(double Meters) { return Meters / MetersPerAstronomicalUnit; }

	constexpr double LightYearsToMeters(double LightYears) { return LightYears * MetersPerLightYear; }
	constexpr double MetersToLightYears(double Meters) { return Meters / MetersPerLightYear; }

	constexpr double ParsecsToMeters(double Parsecs) { return Parsecs * MetersPerParsec; }
	constexpr double MetersToParsecs(double Meters) { return Meters / MetersPerParsec; }

	constexpr double DegreesToRadians(double Degrees) { return Degrees * (UE_DOUBLE_PI / 180.0); }
	constexpr double RadiansToDegrees(double Radians) { return Radians * (180.0 / UE_DOUBLE_PI); }

	constexpr double MetersToUnrealUnits(double Meters) { return Meters * UnrealUnitsPerMeter; }
	constexpr double UnrealUnitsToMeters(double UnrealUnits) { return UnrealUnits / UnrealUnitsPerMeter; }
}
