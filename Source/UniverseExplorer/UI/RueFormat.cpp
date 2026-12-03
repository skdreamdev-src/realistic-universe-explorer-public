#include "UI/RueFormat.h"

#include "Astronomy/RueUnits.h"

FString Rue::Format::Grouped(double Value)
{
	const bool bNegative = Value < 0.0;
	FString Digits = FString::Printf(TEXT("%.0f"), FMath::Abs(Value));
	FString Result;
	for (int32 Index = 0; Index < Digits.Len(); ++Index)
	{
		if (Index > 0 && (Digits.Len() - Index) % 3 == 0)
		{
			Result.AppendChar(TEXT(','));
		}
		Result.AppendChar(Digits[Index]);
	}
	return bNegative ? TEXT("-") + Result : Result;
}

FString Rue::Format::Distance(double Meters)
{
	const double Abs = FMath::Abs(Meters);
	if (!FMath::IsFinite(Meters))
	{
		return TEXT("unknown");
	}
	if (Abs < 1.0e4)
	{
		return FString::Printf(TEXT("%.0f m"), Meters);
	}
	if (Abs < 1.0e10)
	{
		return Grouped(Meters / 1000.0) + TEXT(" km");
	}
	if (Abs < 0.1 * Rue::Units::MetersPerLightYear)
	{
		return FString::Printf(TEXT("%.4f au"), Meters / Rue::Units::MetersPerAstronomicalUnit);
	}
	const double LightYears = Meters / Rue::Units::MetersPerLightYear;
	if (FMath::Abs(LightYears) < 1.0e4)
	{
		return FString::Printf(TEXT("%.3f ly"), LightYears);
	}
	// Galactic and intergalactic distances: light-years with the parsec value (catalog unit) alongside.
	const double Parsecs = Meters / Rue::Units::MetersPerParsec;
	if (FMath::Abs(LightYears) < 1.0e7)
	{
		return FString::Printf(TEXT("%s ly (%.2f kpc)"), *Grouped(LightYears), Parsecs / 1.0e3);
	}
	return FString::Printf(TEXT("%.2f million ly (%.2f Mpc)"), LightYears / 1.0e6, Parsecs / 1.0e6);
}

FString Rue::Format::Scientific(double Value, const TCHAR* Unit, int32 SignificantDigits)
{
	if (!FMath::IsFinite(Value))
	{
		return TEXT("unknown");
	}
	if (Value == 0.0)
	{
		return FString::Printf(TEXT("0 %s"), Unit);
	}
	const int32 Digits = FMath::Max(1, SignificantDigits);
	// Mantissa and exponent of the value rounded to the shown digits, by the C runtime: 999.7 at three digits is
	// 1.00 x 10^3, and the mantissa never reads 10 (a floored log10 is one too low for values that round up and for
	// some exact powers of ten).
	const FString Rounded = FString::Printf(TEXT("%.*e"), Digits - 1, Value); // e.g. "3.99e+04"
	int32 ExponentAt = INDEX_NONE;
	Rounded.FindLastChar(TEXT('e'), ExponentAt);
	const int32 Exponent = FCString::Atoi(*Rounded.RightChop(ExponentAt + 1)); // "+04" -> 4
	// Plain digits only below 10^Digits, where %g prints them fixed-point (from there on it switches to "3.99e+04"),
	// and with at most five digits before the point.
	if (Exponent >= -3 && Exponent < FMath::Min(Digits, 5))
	{
		return FString::Printf(TEXT("%.*g %s"), Digits, Value, Unit);
	}
	return FString::Printf(TEXT("%s × 10^%d %s"), *Rounded.Left(ExponentAt), Exponent, Unit);
}

FString Rue::Format::Duration(double Seconds)
{
	const double Abs = FMath::Abs(Seconds);
	if (!FMath::IsFinite(Seconds))
	{
		return TEXT("unknown");
	}
	if (Abs < 2.0 * Rue::Units::SecondsPerDay)
	{
		return FString::Printf(TEXT("%.4f h"), Seconds / 3600.0);
	}
	if (Abs < 2.0 * Rue::Units::SecondsPerJulianYear)
	{
		return FString::Printf(TEXT("%.3f d"), Seconds / Rue::Units::SecondsPerDay);
	}
	return FString::Printf(TEXT("%.3f yr"), Seconds / Rue::Units::SecondsPerJulianYear);
}

FString Rue::Format::AngleDegrees(double Radians)
{
	return FString::Printf(TEXT("%.3f°"), FMath::RadiansToDegrees(Radians));
}

FString Rue::Format::Speed(double MetersPerSecond)
{
	// Spacecraft speeds near a surface read better in m/s; orbital speeds keep km/s.
	return FMath::Abs(MetersPerSecond) < 1000.0 ? FString::Printf(TEXT("%.1f m/s"), MetersPerSecond) : FString::Printf(TEXT("%.3f km/s"), MetersPerSecond / 1000.0);
}

FString Rue::Format::Classification(ERueClassification Classification)
{
	return Rue::ToSerializedName(Classification);
}

FString Rue::Format::ObjectType(ERueObjectType Type)
{
	FString Name = Rue::ToSerializedName(Type);
	if (!Name.IsEmpty())
	{
		Name[0] = FChar::ToUpper(Name[0]);
	}
	return Name;
}
