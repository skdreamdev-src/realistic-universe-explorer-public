#pragma once

#include "CoreMinimal.h"

/**
 * Time scales for display (M8, "improved time models"). The simulation runs on TDB seconds since
 * J2000.0 (ADR-006); people read UTC. Conversion: TT = TDB (the periodic TDB - TT difference is
 * below 2 ms and ignored), TAI = TT - 32.184 s, UTC = TAI - (TAI - UTC) from the IERS leap-second
 * table (Content/Data/Time/leap_seconds.json, built by Tools/Data/build_m8_data.py).
 * UTC exists from 1972; after the table's expiry no future leap seconds are known, so the value is
 * an estimate and is labelled as such.
 */
struct FRueLeapSecond
{
	/** Modified Julian Date (UTC, 0h) from which the offset applies. */
	double Mjd = 0.0;
	int32 TaiMinusUtcS = 0;
};

enum class ERueUtcStatus : uint8
{
	/** Within the leap-second table. */
	Defined,
	/** After the table's expiry: no future leap seconds known (estimate). */
	Estimated,
	/** Before 1972-01-01 00:00:00 UTC (TAI 1972-01-01 00:00:10): UTC with leap seconds did not exist; show TDB. */
	BeforeUtc
};

class UNIVERSEEXPLORER_API FRueLeapSecondTable
{
public:
	/** Strict parse ("rue.leap-seconds", schema 1): entries in increasing MJD order, offsets increasing by whole seconds. */
	static bool ParseJson(const FString& Text, FRueLeapSecondTable& OutTable, FString* OutError = nullptr);
	bool LoadFile(const FString& Path, FString* OutError = nullptr);

	bool IsValid() const { return !Entries.IsEmpty(); }
	const TArray<FRueLeapSecond>& GetEntries() const { return Entries; }
	/** Last day the table is guaranteed (as published); UTC after it is an estimate. */
	const FDateTime& GetExpiry() const { return Expiry; }

	/** TAI - UTC (s) in effect at a UTC Modified Julian Date; 0 before the table. */
	int32 TaiMinusUtcAt(double UtcMjd) const;

	/** UTC calendar time for a TDB time (seconds since J2000.0). */
	ERueUtcStatus TdbToUtc(double TdbSecondsSinceJ2000, FDateTime& OutUtc) const;

	/**
	 * M10: TT - UTC (s) = 32.184 + (TAI - UTC) at a TDB time; false before 1972 (no UTC). bOutEstimated
	 * when past the table's expiry. With UT1 ~ UTC (|UT1 - UTC| < 0.9 s) this is Delta T for Earth's rotation.
	 */
	bool TtMinusUtcS(double TdbSecondsSinceJ2000, double& OutSeconds, bool& bOutEstimated) const;

	/** "2026-11-30 00:00:00 UTC", "... UTC (estimate)", or the TDB text before 1972. */
	FString FormatUtc(double TdbSecondsSinceJ2000) const;

	/** TT - TAI (s), fixed by definition. */
	static constexpr double TtMinusTaiS = 32.184;

private:
	TArray<FRueLeapSecond> Entries;
	FDateTime Expiry = FDateTime::MaxValue();
};
