#include "Tests/RueTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Core/RueSimulationClock.h"

using Rue::Tests::ValueMessage;
using Rue::Tests::NearlyEqualRelative;

BEGIN_DEFINE_SPEC(FRueClockSpec, "RUE.Core.Clock", RUE_UNIT_TEST_FLAGS)
END_DEFINE_SPEC(FRueClockSpec)

void FRueClockSpec::Define()
{
	Describe(TEXT("Defaults"), [this]()
	{
		It(TEXT("starts at J2000.0, running at 1 s/s"), [this]()
		{
			const FRueSimulationClock Clock;
			TestTrue(TEXT("t = 0"), Clock.GetSecondsSinceJ2000() == 0.0);
			TestTrue(TEXT("rate 1"), Clock.GetRate() == 1.0);
			TestFalse(TEXT("running"), Clock.IsPaused());
		});
	});

	Describe(TEXT("Pause and rate"), [this]()
	{
		It(TEXT("does not advance while paused, resumes afterwards"), [this]()
		{
			FRueSimulationClock Clock;
			Clock.Pause();
			TestTrue(TEXT("tick ok"), Clock.Tick(10.0) == ERueClockResult::Ok);
			TestTrue(TEXT("unchanged while paused"), Clock.GetSecondsSinceJ2000() == 0.0);
			Clock.Resume();
			Clock.Tick(2.0);
			TestTrue(TEXT("advanced after resume"), Clock.GetSecondsSinceJ2000() == 2.0);
		});

		It(TEXT("scales wall time by the rate, including negative (reverse) rates"), [this]()
		{
			FRueSimulationClock Clock;
			TestTrue(TEXT("set 3600"), Clock.SetRate(3600.0) == ERueClockResult::Ok);
			Clock.Tick(0.5);
			TestTrue(TEXT("+1800 s"), Clock.GetSecondsSinceJ2000() == 1800.0);
			TestTrue(TEXT("set -86400"), Clock.SetRate(-86400.0) == ERueClockResult::Ok);
			Clock.Tick(1.0);
			TestTrue(ValueMessage(TEXT("reversed"), Clock.GetSecondsSinceJ2000(), -84600.0), Clock.GetSecondsSinceJ2000() == -84600.0);
		});

		It(TEXT("rejects invalid inputs without changing state"), [this]()
		{
			FRueSimulationClock Clock;
			Clock.SetRate(60.0);
			TestTrue(TEXT("NaN rate"), Clock.SetRate(Rue::Tests::NaN()) == ERueClockResult::RejectedNonFinite);
			TestTrue(TEXT("inf rate"), Clock.SetRate(Rue::Tests::Infinity()) == ERueClockResult::RejectedNonFinite);
			TestTrue(TEXT("rate above max"), Clock.SetRate(1.0e12) == ERueClockResult::RejectedOutOfRange);
			TestTrue(TEXT("rate unchanged"), Clock.GetRate() == 60.0);
			TestTrue(TEXT("negative delta"), Clock.Tick(-0.1) == ERueClockResult::RejectedNegativeDelta);
			TestTrue(TEXT("NaN delta"), Clock.Tick(Rue::Tests::NaN()) == ERueClockResult::RejectedNonFinite);
			TestTrue(TEXT("NaN step"), Clock.Step(Rue::Tests::NaN()) == ERueClockResult::RejectedNonFinite);
			TestTrue(TEXT("time unchanged"), Clock.GetSecondsSinceJ2000() == 0.0);
		});

		It(TEXT("steps faster/slower along the ladder, keeping direction"), [this]()
		{
			FRueSimulationClock Clock;
			TestTrue(TEXT("faster ok"), Clock.Faster() == ERueClockResult::Ok);
			TestTrue(TEXT("1 -> 10"), Clock.GetRate() == 10.0);
			Clock.Faster();
			TestTrue(TEXT("10 -> 60"), Clock.GetRate() == 60.0);
			Clock.Slower();
			Clock.Slower();
			TestTrue(TEXT("back to 1"), Clock.GetRate() == 1.0);
			TestTrue(TEXT("cannot go below 1 s/s"), Clock.Slower() == ERueClockResult::RejectedOutOfRange);
			Clock.ReverseDirection();
			Clock.Faster();
			TestTrue(TEXT("reverse keeps sign"), Clock.GetRate() == -10.0);

			// Off-ladder rates snap to the next ladder value.
			Clock.SetRate(100.0);
			Clock.Faster();
			TestTrue(TEXT("100 -> 600"), Clock.GetRate() == 600.0);

			// Top of the ladder.
			const TConstArrayView<double> Ladder = FRueSimulationClock::GetRateLadder();
			Clock.SetRate(Ladder.Last());
			TestTrue(TEXT("no faster than the top"), Clock.Faster() == ERueClockResult::RejectedOutOfRange);
		});
	});

	Describe(TEXT("Step and reset"), [this]()
	{
		It(TEXT("steps by simulation seconds even while paused, ignoring the rate"), [this]()
		{
			FRueSimulationClock Clock;
			Clock.Pause();
			Clock.SetRate(1000.0);
			TestTrue(TEXT("step ok"), Clock.Step(86400.0) == ERueClockResult::Ok);
			TestTrue(TEXT("one day"), Clock.GetSecondsSinceJ2000() == 86400.0);
			TestTrue(TEXT("still paused"), Clock.IsPaused());
		});

		It(TEXT("resets to the configured scenario start and counts discontinuities"), [this]()
		{
			FRueSimulationClock Clock;
			FRueClockConfig Config;
			Config.ScenarioStartSecondsSinceJ2000 = 7.0e8;
			TestTrue(TEXT("configure"), Clock.Configure(Config));
			const uint64 Before = Clock.GetDiscontinuityCount();
			Clock.Tick(5.0);
			TestTrue(TEXT("flowing time is not a discontinuity"), Clock.GetDiscontinuityCount() == Before);
			Clock.ResetToScenarioStart();
			TestTrue(TEXT("back at start"), Clock.GetSecondsSinceJ2000() == 7.0e8);
			TestTrue(TEXT("reset counted"), Clock.GetDiscontinuityCount() == Before + 1);
			TestTrue(TEXT("set time ok"), Clock.SetSecondsSinceJ2000(-1.0e9) == ERueClockResult::Ok);
			TestTrue(TEXT("set counted"), Clock.GetDiscontinuityCount() == Before + 2);
		});

		It(TEXT("rejects invalid configs and keeps the previous one"), [this]()
		{
			FRueSimulationClock Clock;
			FRueClockConfig Bad;
			Bad.MinRate = 2.0; // excludes real time
			FString Error;
			TestFalse(TEXT("rejected"), Clock.Configure(Bad, &Error));
			TestFalse(TEXT("reason given"), Error.IsEmpty());
			TestTrue(TEXT("previous config kept"), Clock.GetConfig().MinRate == FRueClockConfig().MinRate);
		});
	});

	Describe(TEXT("Limits"), [this]()
	{
		It(TEXT("stops exactly at the supported time limit, pauses and reports it"), [this]()
		{
			FRueSimulationClock Clock;
			FRueClockConfig Config;
			Config.MaxSecondsSinceJ2000 = 100.0;
			Clock.Configure(Config);
			Clock.SetRate(60.0);
			TestTrue(TEXT("limit reported"), Clock.Tick(2.0) == ERueClockResult::ReachedTimeLimit);
			TestTrue(TEXT("exactly at limit"), Clock.GetSecondsSinceJ2000() == 100.0);
			TestTrue(TEXT("paused at limit"), Clock.IsPaused());
			TestTrue(TEXT("out-of-range jump rejected"), Clock.SetSecondsSinceJ2000(101.0) == ERueClockResult::RejectedOutOfRange);
		});
	});

	Describe(TEXT("Precision and determinism"), [this]()
	{
		It(TEXT("keeps accumulating small ticks at very large elapsed times"), [this]()
		{
			// At 1e15 s one double ULP is 0.125 s, so a naive sum of 1/60 s ticks would never move.
			const double Start = 1.0e15;
			FRueSimulationClock Clock;
			Clock.SetSecondsSinceJ2000(Start);
			for (int32 Frame = 0; Frame < 600; ++Frame)
			{
				Clock.Tick(1.0 / 60.0);
			}
			const double Advanced = Clock.GetSecondsSinceJ2000() - Start;
			TestTrue(ValueMessage(TEXT("advanced ~10 s"), Advanced, 10.0), FMath::Abs(Advanced - 10.0) <= 0.125);

			double Naive = Start;
			for (int32 Frame = 0; Frame < 600; ++Frame)
			{
				Naive += 1.0 / 60.0;
			}
			TestTrue(TEXT("control: naive double accumulation stalls"), Naive == Start);
		});

		It(TEXT("fixed-step mode ignores frame deltas and is bit-for-bit reproducible"), [this]()
		{
			FRueSimulationClock A, B;
			A.SetStepMode(ERueClockStepMode::FixedStep);
			B.SetStepMode(ERueClockStepMode::FixedStep);
			A.SetRate(3600.0);
			B.SetRate(3600.0);
			const double JitteryDeltas[] = { 0.016, 0.033, 0.001, 0.25, 0.0 };
			for (int32 Frame = 0; Frame < 1000; ++Frame)
			{
				A.Tick(JitteryDeltas[Frame % UE_ARRAY_COUNT(JitteryDeltas)]);
				B.Tick(1.0);
			}
			TestTrue(TEXT("identical"), A.GetSecondsSinceJ2000() == B.GetSecondsSinceJ2000());
			TestTrue(ValueMessage(TEXT("1000 steps of 60 s"), A.GetSecondsSinceJ2000(), 60000.0),
				NearlyEqualRelative(A.GetSecondsSinceJ2000(), 60000.0, 1.0e-12));
		});
	});

	Describe(TEXT("Calendar formatting"), [this]()
	{
		It(TEXT("formats TDB calendar dates from the J2000.0 epoch"), [this]()
		{
			TestEqual(TEXT("epoch"), FRueSimulationClock::FormatTdbCalendar(0.0), FString(TEXT("2000-01-01 12:00:00.000 TDB")));
			TestEqual(TEXT("+1 day"), FRueSimulationClock::FormatTdbCalendar(86400.0), FString(TEXT("2000-01-02 12:00:00.000 TDB")));
			TestEqual(TEXT("-12 h"), FRueSimulationClock::FormatTdbCalendar(-43200.0), FString(TEXT("2000-01-01 00:00:00.000 TDB")));
			// 2000 is a leap year: J2000 + 59.5 days = 2000-03-01 00:00.
			TestEqual(TEXT("leap day handled"), FRueSimulationClock::FormatTdbCalendar(59.5 * 86400.0), FString(TEXT("2000-03-01 00:00:00.000 TDB")));
		});

		It(TEXT("falls back to an epoch offset outside years 1..9999"), [this]()
		{
			const FString Far = FRueSimulationClock::FormatTdbCalendar(1.0e15);
			TestTrue(FString::Printf(TEXT("offset format: %s"), *Far), Far.StartsWith(TEXT("J2000 +1.000000e+15 s TDB")));
			TestEqual(TEXT("non-finite"), FRueSimulationClock::FormatTdbCalendar(Rue::Tests::NaN()), FString(TEXT("invalid time")));
		});
	});
}

#endif
