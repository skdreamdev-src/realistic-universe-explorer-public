#pragma once

#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include <limits>

/** Flags for pure unit tests: any application context (editor, client, commandlet), product filter. */
#define RUE_UNIT_TEST_FLAGS (EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

namespace Rue::Tests
{
	inline double NaN() { return std::numeric_limits<double>::quiet_NaN(); }
	inline double Infinity() { return std::numeric_limits<double>::infinity(); }

	/** |Actual - Expected| <= RelativeTolerance * max(|Expected|, AbsoluteFloor). */
	inline bool NearlyEqualRelative(double Actual, double Expected, double RelativeTolerance, double AbsoluteFloor = 1.0)
	{
		return FMath::Abs(Actual - Expected) <= RelativeTolerance * FMath::Max(FMath::Abs(Expected), AbsoluteFloor);
	}

	inline FString ValueMessage(const TCHAR* What, double Actual, double Expected)
	{
		return FString::Printf(TEXT("%s: actual %.17g, expected %.17g"), What, Actual, Expected);
	}

	inline FString ValueMessage(const TCHAR* What, const FVector3d& Actual, const FVector3d& Expected)
	{
		return FString::Printf(TEXT("%s: actual (%.17g, %.17g, %.17g), expected (%.17g, %.17g, %.17g)"), What,
			Actual.X, Actual.Y, Actual.Z, Expected.X, Expected.Y, Expected.Z);
	}

	inline bool VectorNearlyEqual(const FVector3d& Actual, const FVector3d& Expected, double AbsoluteTolerance)
	{
		return FMath::Abs(Actual.X - Expected.X) <= AbsoluteTolerance
			&& FMath::Abs(Actual.Y - Expected.Y) <= AbsoluteTolerance
			&& FMath::Abs(Actual.Z - Expected.Z) <= AbsoluteTolerance;
	}
}

#endif
