#pragma once

#include "CoreMinimal.h"
#include "Astronomy/RueCelestialTypes.h"

/** Human-readable formatting with explicit units (UX_SPECIFICATION.md: key properties with units). */
namespace Rue::Format
{
	/** m, km (thousands separators), au or light-years depending on magnitude. */
	UNIVERSEEXPLORER_API FString Distance(double Meters);
	/**
	 * Scientific notation with a unit, rounded to SignificantDigits: "5.9722 x 10^24 kg", "3.99 x 10^4 Lsun".
	 * Plain digits from 10^-3 up to below 10^min(SignificantDigits, 5), trailing zeros dropped ("123 Lsun", "0.00123 Lsun").
	 */
	UNIVERSEEXPLORER_API FString Scientific(double Value, const TCHAR* Unit, int32 SignificantDigits = 5);
	/** h, d or Julian years depending on magnitude. */
	UNIVERSEEXPLORER_API FString Duration(double Seconds);
	/** Degrees with three decimals. */
	UNIVERSEEXPLORER_API FString AngleDegrees(double Radians);
	/** m/s below 1 km/s (one decimal), else km/s (three decimals). */
	UNIVERSEEXPLORER_API FString Speed(double MetersPerSecond);
	/** Integer with thousands separators. */
	UNIVERSEEXPLORER_API FString Grouped(double Value);
	UNIVERSEEXPLORER_API FString Classification(ERueClassification Classification);
	UNIVERSEEXPLORER_API FString ObjectType(ERueObjectType Type);
}
