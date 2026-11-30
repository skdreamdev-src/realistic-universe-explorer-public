#include "Tests/RueTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Astronomy/RueUnits.h"

using namespace Rue::Units;
using Rue::Tests::ValueMessage;
using Rue::Tests::NearlyEqualRelative;

BEGIN_DEFINE_SPEC(FRueUnitsSpec, "RUE.Astronomy.Units", RUE_UNIT_TEST_FLAGS)
END_DEFINE_SPEC(FRueUnitsSpec)

void FRueUnitsSpec::Define()
{
	It(TEXT("uses the exact IAU / SI defining constants"), [this]()
	{
		TestTrue(TEXT("au exact"), MetersPerAstronomicalUnit == 149597870700.0);
		TestTrue(TEXT("Julian year exact"), SecondsPerJulianYear == 31557600.0);
		TestTrue(TEXT("light-year exact"), MetersPerLightYear == 9460730472580800.0);
		// IAU 2015 B2: 1 pc = 3.0856775814913673e16 m (648000/pi au).
		TestTrue(ValueMessage(TEXT("parsec"), MetersPerParsec, 3.0856775814913673e16), NearlyEqualRelative(MetersPerParsec, 3.0856775814913673e16, 1.0e-15));
	});

	It(TEXT("converts m <-> km <-> au with known values"), [this]()
	{
		TestTrue(ValueMessage(TEXT("1 au in km"), MetersToKilometers(MetersPerAstronomicalUnit), 149597870.7),
			NearlyEqualRelative(MetersToKilometers(MetersPerAstronomicalUnit), 149597870.7, 1.0e-15));
		TestTrue(TEXT("1 km = 1000 m"), KilometersToMeters(1.0) == 1000.0);
		TestTrue(TEXT("1 au -> 1"), MetersToAstronomicalUnits(AstronomicalUnitsToMeters(1.0)) == 1.0);
		// Earth's semi-major axis in the fixture: 1.496e11 m = 1.00001 au (approximately).
		TestTrue(ValueMessage(TEXT("1.496e11 m in au"), MetersToAstronomicalUnits(1.496e11), 1.0000142),
			NearlyEqualRelative(MetersToAstronomicalUnits(1.496e11), 1.496e11 / 149597870700.0, 1.0e-15));
	});

	It(TEXT("round-trips light-years and parsecs at interstellar scale"), [this]()
	{
		const double ProximaDistanceLy = 4.2465;
		const double Meters = LightYearsToMeters(ProximaDistanceLy);
		TestTrue(ValueMessage(TEXT("ly round trip"), MetersToLightYears(Meters), ProximaDistanceLy),
			NearlyEqualRelative(MetersToLightYears(Meters), ProximaDistanceLy, 1.0e-15));
		TestTrue(ValueMessage(TEXT("1 pc in ly"), MetersToLightYears(ParsecsToMeters(1.0)), 3.26156),
			NearlyEqualRelative(MetersToLightYears(ParsecsToMeters(1.0)), 3.261563777, 1.0e-9));
	});

	It(TEXT("converts angles without mixing degrees and radians"), [this]()
	{
		TestTrue(TEXT("180 deg = pi"), NearlyEqualRelative(DegreesToRadians(180.0), UE_DOUBLE_PI, 1.0e-15));
		TestTrue(TEXT("pi/2 rad = 90 deg"), NearlyEqualRelative(RadiansToDegrees(UE_DOUBLE_PI / 2.0), 90.0, 1.0e-15));
		TestTrue(TEXT("round trip"), NearlyEqualRelative(RadiansToDegrees(DegreesToRadians(23.4392811)), 23.4392811, 1.0e-15));
	});

	It(TEXT("maps meters to Unreal centimeters"), [this]()
	{
		TestTrue(TEXT("1 m = 100 uu"), MetersToUnrealUnits(1.0) == 100.0);
		TestTrue(TEXT("100 uu = 1 m"), UnrealUnitsToMeters(100.0) == 1.0);
	});
}

#endif
