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
	return FString::Printf(TEXT("%.3f ly"), Meters / Rue::Units::MetersPerLightYear);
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
	const int32 Exponent = FMath::FloorToInt(FMath::LogX(10.0, FMath::Abs(Value)));
	const double Mantissa = Value / FMath::Pow(10.0, static_cast<double>(Exponent));
	if (Exponent >= -3 && Exponent <= 4)
	{
		return FString::Printf(TEXT("%.*g %s"), SignificantDigits, Value, Unit);
	}
	return FString::Printf(TEXT("%.*f × 10^%d %s"), FMath::Max(0, SignificantDigits - 1), Mantissa, Exponent, Unit);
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
