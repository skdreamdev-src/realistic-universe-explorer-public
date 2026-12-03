#include "Core/RueSimulationClock.h"

#include "Astronomy/RueUnits.h"
#include "Misc/DateTime.h"
#include "Misc/Timespan.h"

// AdvanceBy's TwoSum needs IEEE arithmetic: MSVC's /fp:fast (UBT's default for Game targets) folds its rounding-error
// term to zero, so packaged builds would add time in a single double and stall at large elapsed times.
#if defined(_MSC_VER) && !defined(__clang__) && defined(_M_FP_FAST)
#error "RueSimulationClock.cpp must not be compiled with /fp:fast: UniverseExplorer.Build.cs sets FPSemantics = FPSemanticsMode.Precise."
#endif

namespace
{
	// 1 s/s up to 100 Julian years/s.
	constexpr double RateLadder[] = {
		1.0,
		10.0,
		60.0,
		600.0,
		3600.0,
		21600.0,
		Rue::Units::SecondsPerDay,
		7.0 * Rue::Units::SecondsPerDay,
		Rue::Units::SecondsPerJulianYear / 12.0,
		Rue::Units::SecondsPerJulianYear,
		10.0 * Rue::Units::SecondsPerJulianYear,
		100.0 * Rue::Units::SecondsPerJulianYear,
	};

	// Guards ladder comparisons against representation noise.
	constexpr double LadderRelativeEpsilon = 1.0e-12;
}

const TCHAR* LexToString(ERueClockResult Result)
{
	switch (Result)
	{
	case ERueClockResult::Ok: return TEXT("Ok");
	case ERueClockResult::RejectedNonFinite: return TEXT("RejectedNonFinite");
	case ERueClockResult::RejectedOutOfRange: return TEXT("RejectedOutOfRange");
	case ERueClockResult::RejectedNegativeDelta: return TEXT("RejectedNegativeDelta");
	case ERueClockResult::ReachedTimeLimit: return TEXT("ReachedTimeLimit");
	default: return TEXT("Unknown");
	}
}

FRueSimulationClock::FRueSimulationClock()
{
	SetTimeExact(Config.ScenarioStartSecondsSinceJ2000);
}

bool FRueSimulationClock::ValidateConfig(const FRueClockConfig& InConfig, FString* OutError)
{
	auto Fail = [OutError](const TCHAR* Reason)
	{
		if (OutError)
		{
			*OutError = Reason;
		}
		return false;
	};

	const double Values[] = {
		InConfig.ScenarioStartSecondsSinceJ2000, InConfig.MinRate, InConfig.MaxRate,
		InConfig.MinSecondsSinceJ2000, InConfig.MaxSecondsSinceJ2000, InConfig.FixedWallStepSeconds };
	for (const double Value : Values)
	{
		if (!FMath::IsFinite(Value))
		{
			return Fail(TEXT("clock config contains a non-finite value"));
		}
	}
	if (!(InConfig.MinRate <= 1.0 && 1.0 <= InConfig.MaxRate))
	{
		return Fail(TEXT("rate range must include the real-time rate 1"));
	}
	if (!(InConfig.MinSecondsSinceJ2000 < InConfig.MaxSecondsSinceJ2000))
	{
		return Fail(TEXT("time range is empty"));
	}
	if (InConfig.ScenarioStartSecondsSinceJ2000 < InConfig.MinSecondsSinceJ2000 || InConfig.ScenarioStartSecondsSinceJ2000 > InConfig.MaxSecondsSinceJ2000)
	{
		return Fail(TEXT("scenario start lies outside the supported time range"));
	}
	if (!(InConfig.FixedWallStepSeconds > 0.0))
	{
		return Fail(TEXT("fixed wall step must be > 0"));
	}
	return true;
}

bool FRueSimulationClock::Configure(const FRueClockConfig& NewConfig, FString* OutError)
{
	if (!ValidateConfig(NewConfig, OutError))
	{
		return false;
	}
	Config = NewConfig;
	Rate = 1.0;
	ResetToScenarioStart();
	return true;
}

ERueClockResult FRueSimulationClock::Tick(double WallDeltaSeconds)
{
	if (!FMath::IsFinite(WallDeltaSeconds))
	{
		return ERueClockResult::RejectedNonFinite;
	}
	if (WallDeltaSeconds < 0.0)
	{
		return ERueClockResult::RejectedNegativeDelta;
	}
	if (bPaused)
	{
		return ERueClockResult::Ok;
	}
	const double WallSeconds = StepMode == ERueClockStepMode::FixedStep ? Config.FixedWallStepSeconds : WallDeltaSeconds;
	return AdvanceBy(WallSeconds * Rate);
}

ERueClockResult FRueSimulationClock::Step(double SimSeconds)
{
	if (!FMath::IsFinite(SimSeconds))
	{
		return ERueClockResult::RejectedNonFinite;
	}
	return AdvanceBy(SimSeconds);
}

ERueClockResult FRueSimulationClock::SetRate(double NewRate)
{
	if (!FMath::IsFinite(NewRate))
	{
		return ERueClockResult::RejectedNonFinite;
	}
	if (NewRate < Config.MinRate || NewRate > Config.MaxRate)
	{
		return ERueClockResult::RejectedOutOfRange;
	}
	Rate = NewRate;
	return ERueClockResult::Ok;
}

ERueClockResult FRueSimulationClock::Faster()
{
	const double Magnitude = FMath::Abs(Rate);
	const double Sign = Rate < 0.0 ? -1.0 : 1.0;
	for (const double Candidate : RateLadder)
	{
		if (Candidate > Magnitude * (1.0 + LadderRelativeEpsilon))
		{
			return SetRate(Sign * Candidate);
		}
	}
	return ERueClockResult::RejectedOutOfRange;
}

ERueClockResult FRueSimulationClock::Slower()
{
	const double Magnitude = FMath::Abs(Rate);
	const double Sign = Rate < 0.0 ? -1.0 : 1.0;
	for (int32 Index = static_cast<int32>(UE_ARRAY_COUNT(RateLadder)) - 1; Index >= 0; --Index)
	{
		if (RateLadder[Index] < Magnitude * (1.0 - LadderRelativeEpsilon))
		{
			return SetRate(Sign * RateLadder[Index]);
		}
	}
	return ERueClockResult::RejectedOutOfRange;
}

ERueClockResult FRueSimulationClock::ReverseDirection()
{
	return SetRate(-Rate);
}

ERueClockResult FRueSimulationClock::SetSecondsSinceJ2000(double Seconds)
{
	if (!FMath::IsFinite(Seconds))
	{
		return ERueClockResult::RejectedNonFinite;
	}
	if (Seconds < Config.MinSecondsSinceJ2000 || Seconds > Config.MaxSecondsSinceJ2000)
	{
		return ERueClockResult::RejectedOutOfRange;
	}
	SetTimeExact(Seconds);
	++DiscontinuityCount;
	return ERueClockResult::Ok;
}

void FRueSimulationClock::ResetToScenarioStart()
{
	SetTimeExact(Config.ScenarioStartSecondsSinceJ2000);
	++DiscontinuityCount;
}

ERueClockResult FRueSimulationClock::AdvanceBy(double SimSeconds)
{
	if (SimSeconds == 0.0)
	{
		return ERueClockResult::Ok;
	}

	// Limit check on the full-precision sum. Reaching a limit is reported, never silent.
	const double Projected = (TimeHi + SimSeconds) + TimeLo;
	if (Projected >= Config.MaxSecondsSinceJ2000 || Projected <= Config.MinSecondsSinceJ2000)
	{
		const bool bUpper = Projected >= Config.MaxSecondsSinceJ2000;
		const double Limit = bUpper ? Config.MaxSecondsSinceJ2000 : Config.MinSecondsSinceJ2000;
		if (Projected != Limit)
		{
			SetTimeExact(Limit);
			bPaused = true;
			++DiscontinuityCount;
			return ERueClockResult::ReachedTimeLimit;
		}
	}

	// TwoSum (Knuth): Sum + Error == TimeHi + SimSeconds exactly. Requires IEEE (/fp:precise) arithmetic: UBT gives
	// Game targets /fp:fast by default, so UniverseExplorer.Build.cs sets FPSemantics = Precise (checked at the top of this file).
	const double Sum = TimeHi + SimSeconds;
	const double SumMinusHi = Sum - TimeHi;
	const double RoundingError = (TimeHi - (Sum - SumMinusHi)) + (SimSeconds - SumMinusHi);
	const double Lo = TimeLo + RoundingError;

	// Renormalize so that |TimeLo| stays below half an ULP of TimeHi.
	const double NewHi = Sum + Lo;
	TimeLo = Lo - (NewHi - Sum);
	TimeHi = NewHi;
	return ERueClockResult::Ok;
}

void FRueSimulationClock::SetTimeExact(double Seconds)
{
	TimeHi = Seconds;
	TimeLo = 0.0;
}

FString FRueSimulationClock::FormatTdbCalendar(double SecondsSinceJ2000)
{
	if (!FMath::IsFinite(SecondsSinceJ2000))
	{
		return TEXT("invalid time");
	}

	// J2000.0 = 2000-01-01 12:00:00 TT.
	const FDateTime J2000(2000, 1, 1, 12, 0, 0);
	const double MinSeconds = (FDateTime::MinValue() - J2000).GetTotalSeconds() + 1.0;
	const double MaxSeconds = (FDateTime::MaxValue() - J2000).GetTotalSeconds() - 1.0;
	if (SecondsSinceJ2000 < MinSeconds || SecondsSinceJ2000 > MaxSeconds)
	{
		return FString::Printf(TEXT("J2000 %+.6e s TDB"), SecondsSinceJ2000);
	}

	const FDateTime Time = J2000 + FTimespan::FromSeconds(SecondsSinceJ2000);
	return Time.ToString(TEXT("%Y-%m-%d %H:%M:%S.%s")) + TEXT(" TDB");
}

TConstArrayView<double> FRueSimulationClock::GetRateLadder()
{
	return MakeArrayView(RateLadder);
}
