#pragma once

#include "CoreMinimal.h"

enum class ERueClockStepMode : uint8
{
	/** Each Tick advances by the wall-clock delta it is given. */
	RealTime,
	/** Each Tick ignores its delta and advances by FixedWallStepSeconds (deterministic tests and recordings). */
	FixedStep
};

enum class ERueClockResult : uint8
{
	Ok,
	/** Input was NaN or infinite. State unchanged. */
	RejectedNonFinite,
	/** Input is outside the configured supported range. State unchanged. */
	RejectedOutOfRange,
	/** A negative wall-clock delta was passed to Tick. State unchanged. */
	RejectedNegativeDelta,
	/** Time reached a configured limit. It was set exactly to the limit and the clock paused. */
	ReachedTimeLimit
};

UNIVERSEEXPLORER_API const TCHAR* LexToString(ERueClockResult Result);

struct FRueClockConfig
{
	/** Simulation time at scenario start and on reset, seconds since J2000.0 (TDB). */
	double ScenarioStartSecondsSinceJ2000 = 0.0;

	/** Supported rate range, simulated seconds per wall-clock second. Negative runs time backwards. Default +/-100 Julian years per second. */
	double MinRate = -3155760000.0;
	double MaxRate = 3155760000.0;

	/** Supported simulation time range, seconds since J2000.0. Default +/-1e17 s (about +/-3.17 billion Julian years). */
	double MinSecondsSinceJ2000 = -1.0e17;
	double MaxSecondsSinceJ2000 = 1.0e17;

	/** Wall-clock seconds per Tick in FixedStep mode. */
	double FixedWallStepSeconds = 1.0 / 60.0;
};

/**
 * Authoritative simulation clock (TIME_GRAVITY_AND_ROTATION.md, RUE-005).
 *
 * Time is seconds since J2000.0 on the TDB scale (DECISIONS.md ADR-006). It is kept as a
 * double-double sum, so small per-frame increments still accumulate at very large elapsed
 * times where a single double would stall (at 1e15 s one ULP is 0.125 s). The sum needs IEEE
 * arithmetic, so the module is compiled with precise floating point for every target
 * (UniverseExplorer.Build.cs; UBT's default for Game targets is /fp:fast).
 * Wall-clock time and simulation time are never mixed: Tick takes wall seconds, Step takes
 * simulation seconds.
 */
class UNIVERSEEXPLORER_API FRueSimulationClock
{
public:
	FRueSimulationClock();

	/** Validates and applies a config, then resets time to its scenario start and the rate to 1. Returns false (config unchanged) if invalid. */
	bool Configure(const FRueClockConfig& NewConfig, FString* OutError = nullptr);
	static bool ValidateConfig(const FRueClockConfig& InConfig, FString* OutError = nullptr);

	/** Advances by WallDeltaSeconds x rate (or the fixed step). No-op while paused. */
	ERueClockResult Tick(double WallDeltaSeconds);

	/** Advances by SimSeconds (may be negative) regardless of pause state and rate. This is the "step" control. */
	ERueClockResult Step(double SimSeconds);

	ERueClockResult SetRate(double NewRate);

	/** Next ladder magnitude above the current one, keeping direction. A rate of 0 becomes 1 s/s. */
	ERueClockResult Faster();
	/** Next ladder magnitude below the current one, keeping direction. The minimum magnitude is 1 s/s. */
	ERueClockResult Slower();
	/** Flips the sign of the rate. */
	ERueClockResult ReverseDirection();

	/** Jumps to an absolute time (a discontinuity). */
	ERueClockResult SetSecondsSinceJ2000(double Seconds);
	void ResetToScenarioStart();

	void Pause() { bPaused = true; }
	void Resume() { bPaused = false; }
	void TogglePause() { bPaused = !bPaused; }

	void SetStepMode(ERueClockStepMode Mode) { StepMode = Mode; }

	double GetSecondsSinceJ2000() const { return TimeHi; }
	double GetRate() const { return Rate; }
	bool IsPaused() const { return bPaused; }
	ERueClockStepMode GetStepMode() const { return StepMode; }
	const FRueClockConfig& GetConfig() const { return Config; }

	/** Increments whenever time jumps rather than flows (set, reset, limit reached). Lets listeners re-evaluate state. */
	uint64 GetDiscontinuityCount() const { return DiscontinuityCount; }

	/**
	 * Proleptic Gregorian calendar date on the TDB scale, e.g. "2000-01-01 12:00:00.000 TDB".
	 * TDB is treated as TT for display; the difference is under 2 ms. Times outside years
	 * 1..9999 are formatted as an offset from J2000. This is not UTC (no leap seconds).
	 */
	static FString FormatTdbCalendar(double SecondsSinceJ2000);

	/** Rate magnitudes used by Faster/Slower, in simulated seconds per wall second. */
	static TConstArrayView<double> GetRateLadder();

private:
	ERueClockResult AdvanceBy(double SimSeconds);
	void SetTimeExact(double Seconds);

	FRueClockConfig Config;
	/** Seconds since J2000; the reported value. */
	double TimeHi = 0.0;
	/** Remainder below TimeHi's precision (|TimeLo| <= ULP(TimeHi) / 2). */
	double TimeLo = 0.0;
	double Rate = 1.0;
	bool bPaused = false;
	ERueClockStepMode StepMode = ERueClockStepMode::RealTime;
	uint64 DiscontinuityCount = 0;
};
