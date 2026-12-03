// Audit unit tests for the procedural galaxy and the terrain relief: Poisson cell counts that keep generator
// 1.2.0's draws without its 2049-term table, StarsNear's sphere culling, the cheap random-star pick behind
// "New system" (dense, sparse and empty space, and the density bound it relies on), the procedural sky when the
// real star catalog is missing, and single-valued relief poles.

#include "Tests/RueTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Catalog/RueReliefMaps.h"
#include "HAL/PlatformTime.h"
#include "Misc/Paths.h"
#include "Procedural/RueGalaxyModel.h"
#include "Procedural/RueGenerationProfile.h"
#include "Procedural/RueRandom.h"

#include <cmath>

namespace
{
	/** FRueRandom::Weighted, verbatim: the sum of the weights, then the walk. */
	int32 FullTableWeighted(FRueRandom& Random, TConstArrayView<double> Weights)
	{
		double Total = 0.0;
		for (const double Weight : Weights)
		{
			Total += Weight;
		}
		double Target = Random.Uniform() * Total;
		for (int32 Index = 0; Index < Weights.Num(); ++Index)
		{
			Target -= Weights[Index];
			if (Target < 0.0)
			{
				return Index;
			}
		}
		return Weights.Num() - 1; // rounding at the very end of the range
	}

	/** FRueRandom::PoissonTruncated of generator 1.2.0, verbatim: all Max + 1 terms, then Weighted. */
	int32 FullTablePoissonTruncated(FRueRandom& Random, double Mean, int32 Max)
	{
		if (Max <= 0 || !(Mean > 0.0))
		{
			return 0;
		}
		// p(k) = e^-m m^k / k!, renormalised over 0..Max.
		TArray<double, TInlineAllocator<32>> Weights;
		double Term = std::exp(-Mean);
		for (int32 K = 0; K <= Max; ++K)
		{
			Weights.Add(Term);
			Term *= Mean / static_cast<double>(K + 1);
		}
		return FullTableWeighted(Random, Weights);
	}

	/** Inverse of FRueRandom::Mix (the SplitMix64 finaliser is a bijection). */
	uint64 Unmix(uint64 Value)
	{
		Value ^= (Value >> 31) ^ (Value >> 62);
		Value *= 0x319642B2D24D8EC3ull; // inverse of 0x94D049BB133111EB modulo 2^64
		Value ^= (Value >> 27) ^ (Value >> 54);
		Value *= 0x96DE1B173F119089ull; // inverse of 0xBF58476D1CE4E5B9 modulo 2^64
		Value ^= (Value >> 30) ^ (Value >> 60);
		return Value;
	}

	/** A generator state whose first Uniform() is Mantissa * 2^-53 (Mantissa < 2^53). */
	uint64 StateForFirstUniform(uint64 Mantissa)
	{
		return Unmix((Mantissa << 11) | 0x7FFull) - 0x9E3779B97F4A7C15ull;
	}

	/** The shipped galaxy and star profiles, and a model with the Sun at (-R0 cos t, 0, z_sun), t = asin(z_sun / R0). */
	struct FAuditGalaxy
	{
		FRueGalaxyProfile Galaxy;
		FRueGenerationProfile Stars;
		FVector3d SunPc = FVector3d::ZeroVector;
		FRueGalaxyModel Model;
	};

	bool LoadAuditGalaxy(FAutomationTestBase& Test, FAuditGalaxy& Out)
	{
		TArray<FString> Errors;
		if (!Rue::Galaxy::LoadProfileFile(FPaths::Combine(FPaths::ProjectContentDir(), Rue::Galaxy::DefaultProfilePath), Out.Galaxy, Errors)
			|| !Rue::Procedural::LoadProfileFile(FPaths::Combine(FPaths::ProjectContentDir(), Rue::Procedural::DefaultProfilePath), Out.Stars, Errors))
		{
			Test.AddError(TEXT("profiles: ") + FString::Join(Errors, TEXT("; ")));
			return false;
		}
		const double Theta = FMath::Asin(Out.Galaxy.SunHeightPc / Out.Galaxy.CentreDistancePc);
		Out.SunPc = FVector3d(-Out.Galaxy.CentreDistancePc * FMath::Cos(Theta), 0.0, Out.Galaxy.SunHeightPc);
		FString Error;
		if (!Out.Model.Initialize(Out.Galaxy, Out.Stars, Out.SunPc, &Error))
		{
			Test.AddError(TEXT("galaxy model: ") + Error);
			return false;
		}
		return true;
	}

	/** StarsNear before the audit: every cell of the bounding cube, each star's ID and name made with its cell. */
	void StarsNearFullScan(const FRueGalaxyModel& Model, const FVector3d& CenterPc, double RadiusPc, TArray<FRueGalaxyStar>& OutStars)
	{
		OutStars.Reset();
		TArray<FRueGalaxyStar> CellStars;
		for (int32 BandIndex = 0; BandIndex < Model.GetBands().Num(); ++BandIndex)
		{
			const double Edge = Model.GetBands()[BandIndex].CellEdgePc;
			const FIntVector Lo(FMath::FloorToInt32((CenterPc.X - RadiusPc) / Edge), FMath::FloorToInt32((CenterPc.Y - RadiusPc) / Edge), FMath::FloorToInt32((CenterPc.Z - RadiusPc) / Edge));
			const FIntVector Hi(FMath::FloorToInt32((CenterPc.X + RadiusPc) / Edge), FMath::FloorToInt32((CenterPc.Y + RadiusPc) / Edge), FMath::FloorToInt32((CenterPc.Z + RadiusPc) / Edge));
			for (int32 X = Lo.X; X <= Hi.X; ++X)
			{
				for (int32 Y = Lo.Y; Y <= Hi.Y; ++Y)
				{
					for (int32 Z = Lo.Z; Z <= Hi.Z; ++Z)
					{
						Model.GenerateCell(FRueGalaxyCellKey{ BandIndex, FIntVector(X, Y, Z) }, CellStars);
						for (FRueGalaxyStar& Star : CellStars)
						{
							if ((Star.PositionPc - CenterPc).SizeSquared() <= RadiusPc * RadiusPc && !Model.IsReplacedByRealSky(Star))
							{
								OutStars.Add(MoveTemp(Star));
							}
						}
					}
				}
			}
		}
		OutStars.Sort([&CenterPc](const FRueGalaxyStar& A, const FRueGalaxyStar& B)
		{
			return (A.PositionPc - CenterPc).SizeSquared() < (B.PositionPc - CenterPc).SizeSquared();
		});
	}

	bool SameStar(const FRueGalaxyStar& A, const FRueGalaxyStar& B)
	{
		return A.Id == B.Id && A.Name.Equals(B.Name, ESearchCase::CaseSensitive) && A.Cell == B.Cell && A.Index == B.Index && A.PositionPc == B.PositionPc
			&& A.SystemSeed == B.SystemSeed && A.ClassIndex == B.ClassIndex && A.Color == B.Color && A.Star.MassSolar == B.Star.MassSolar
			&& A.Star.LuminositySolar == B.Star.LuminositySolar && A.Star.TemperatureK == B.Star.TemperatureK && A.Star.Stage == B.Star.Stage;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRueAuditGalaxyPoissonDrawsTest, "RUE.Audit.Galaxy.PoissonDrawsMatchFullTable", RUE_UNIT_TEST_FLAGS)

bool FRueAuditGalaxyPoissonDrawsTest::RunTest(const FString& Parameters)
{
	// The crafted generator states give the uniforms they claim.
	for (const uint64 Value : { 0ull, 1ull, 0x0123456789ABCDEFull, 0xFFFFFFFFFFFFFFFFull })
	{
		TestTrue(FString::Printf(TEXT("Mix(Unmix(%016llx)) round trip"), Value), FRueRandom::Mix(Unmix(Value)) == Value);
	}
	constexpr uint64 TopMantissa = (1ull << 53) - 1;
	TestTrue(TEXT("crafted state: the largest uniform below 1"), FRueRandom(StateForFirstUniform(TopMantissa)).Uniform() == static_cast<double>(TopMantissa) / 9007199254740992.0);
	TestTrue(TEXT("crafted state: a uniform of 0"), FRueRandom(StateForFirstUniform(0)).Uniform() == 0.0);

	// GenerateCell draws a Poisson count for means below 64 (a normal one above). Every star ID depends on these counts,
	// so the shortened table must give the very draws of the full one: for random states, for uniforms within 64 ulps of 0
	// and of 1 (where rounding decides how far the walk goes, up to the full table's fallback), and for other maxima.
	int32 Draws = 0, Mismatches = 0, EndOfTable = 0;
	auto Compare = [&](uint64 State, double Mean, int32 Max)
	{
		FRueRandom Shortened(State), Full(State);
		const int32 Drawn = Shortened.PoissonTruncated(Mean, Max);
		const int32 Expected = FullTablePoissonTruncated(Full, Mean, Max);
		++Draws;
		EndOfTable += (Max == FRueGalaxyModel::MaxStarsPerCell && Expected == Max) ? 1 : 0;
		// The same count, and the same number of uniforms consumed (the next outputs agree).
		if (Drawn != Expected || Shortened.NextUInt64() != Full.NextUInt64())
		{
			if (++Mismatches <= 10)
			{
				AddError(FString::Printf(TEXT("mean %.17g, max %d, state %016llx: %d drawn, the full table draws %d"), Mean, Max, State, Drawn, Expected));
			}
		}
	};
	for (int32 Step = 0; Step < 64; ++Step)
	{
		const double Mean = 1.0e-6 * FMath::Pow(63.999 / 1.0e-6, Step / 63.0);
		for (uint64 Seed = 0; Seed < 200ull; ++Seed)
		{
			Compare(FRueRandom::DeriveSeed(2026, 12, Seed * 64ull + static_cast<uint64>(Step)), Mean, FRueGalaxyModel::MaxStarsPerCell);
		}
		for (uint64 Ulps = 0; Ulps < 64ull; ++Ulps)
		{
			Compare(StateForFirstUniform(TopMantissa - Ulps), Mean, FRueGalaxyModel::MaxStarsPerCell);
			Compare(StateForFirstUniform(Ulps), Mean, FRueGalaxyModel::MaxStarsPerCell);
		}
		for (const int32 Max : { 1, 2, 5, 40 })
		{
			for (uint64 Seed = 0; Seed < 8ull; ++Seed)
			{
				Compare(FRueRandom::DeriveSeed(7, static_cast<uint64>(Max), Seed * 64ull + static_cast<uint64>(Step)), Mean, Max);
			}
		}
	}
	AddInfo(FString::Printf(TEXT("%d draws compared with the full 2049-term table (%d of them ended at its last index)"), Draws, EndOfTable));
	TestEqual(TEXT("draws that differ from the full table"), Mismatches, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRueAuditGalaxyPoissonCostTest, "RUE.Audit.Galaxy.PoissonSmallMeanIsCheap", RUE_UNIT_TEST_FLAGS)

bool FRueAuditGalaxyPoissonCostTest::RunTest(const FString& Parameters)
{
	// The 2 pc cells expect 0.002 to 0.5 stars each (about 400,000 of them lie within 50 pc). With all 2049 terms a
	// draw took about 8 us (these 200,000 draws: about 1.6 s); the shortened table needs a few terms.
	FRueRandom Random(FRueRandom::DeriveSeed(2026, 8));
	constexpr int32 Draws = 200000;
	int64 Stars = 0;
	double Expected = 0.0;
	const double Start = FPlatformTime::Seconds();
	for (int32 Index = 0; Index < Draws; ++Index)
	{
		const double Mean = 0.002 + 0.5 * Random.Uniform();
		Expected += Mean;
		Stars += Random.PoissonTruncated(Mean, FRueGalaxyModel::MaxStarsPerCell);
	}
	const double Seconds = FPlatformTime::Seconds() - Start;
	TestTrue(FString::Printf(TEXT("%d small-mean Poisson draws in %.3f s (under 0.4 s)"), Draws, Seconds), Seconds < 0.4);
	TestTrue(FString::Printf(TEXT("%lld stars drawn for %.0f expected (within 6 sigma)"), Stars, Expected), FMath::Abs(static_cast<double>(Stars) - Expected) < 6.0 * FMath::Sqrt(Expected));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRueAuditGalaxyStarsNearTest, "RUE.Audit.Galaxy.StarsNearMatchesFullScan", RUE_UNIT_TEST_FLAGS)

bool FRueAuditGalaxyStarsNearTest::RunTest(const FString& Parameters)
{
	FAuditGalaxy G;
	if (!LoadAuditGalaxy(*this, G))
	{
		return true;
	}
	// StarsNear now skips the cells outside the sphere and names only the stars it keeps: the result must not change.
	struct FCase { FVector3d CenterPc; double RadiusPc; };
	const FCase Cases[] = {
		{ G.SunPc, 6.0 },
		{ G.SunPc + FVector3d(17.0, -9.0, 4.0), 9.5 },
		{ G.SunPc + FVector3d(-310.0, 120.0, -45.0), 4.0 },
		{ FVector3d(150.0, -100.0, 5.0), 1.0 } // in the bar: capped cells of 2048 stars
	};
	int32 Compared = 0;
	for (const FCase& Case : Cases)
	{
		TArray<FRueGalaxyStar> Culled, Full;
		G.Model.StarsNear(Case.CenterPc, Case.RadiusPc, Culled);
		StarsNearFullScan(G.Model, Case.CenterPc, Case.RadiusPc, Full);
		bool bSame = Culled.Num() == Full.Num();
		for (int32 Index = 0; bSame && Index < Culled.Num(); ++Index)
		{
			bSame = SameStar(Culled[Index], Full[Index]);
		}
		TestTrue(FString::Printf(TEXT("%d stars within %.1f pc of (%.1f, %.1f, %.1f) pc, as the full scan's %d"), Culled.Num(), Case.RadiusPc,
			Case.CenterPc.X, Case.CenterPc.Y, Case.CenterPc.Z, Full.Num()), bSame);
		Compared += Full.Num();
	}
	TestTrue(FString::Printf(TEXT("stars compared: %d"), Compared), Compared > 50);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRueAuditGalaxyRandomStarTest, "RUE.Audit.Galaxy.RandomStarNearStaysCheap", RUE_UNIT_TEST_FLAGS)

bool FRueAuditGalaxyRandomStarTest::RunTest(const FString& Parameters)
{
	FAuditGalaxy G;
	if (!LoadAuditGalaxy(*this, G))
	{
		return true;
	}
	const FRueGalaxyModel& Model = G.Model;
	constexpr double SearchRadiusPc = 50.0; // "New system": a random galaxy star within 50 pc of the camera
	// Around the Sun the 50 pc sphere has about 410,000 cells and 45,000 stars; listing them all took 6-9 s.
	TSet<FString> Distinct;
	double DistanceSum = 0.0;
	int32 Picks = 0;
	double Start = FPlatformTime::Seconds();
	for (uint64 Seed = 1; Seed <= 24ull; ++Seed)
	{
		FRueGalaxyStar Star, Again, Other, Found;
		if (!TestTrue(FString::Printf(TEXT("seed %llu: a star near the Sun"), Seed), Model.RandomStarNear(G.SunPc, SearchRadiusPc, Seed, Star)))
		{
			break;
		}
		const double DistancePc = (Star.PositionPc - G.SunPc).Size();
		TestTrue(FString::Printf(TEXT("%s lies within 50 pc (%.2f pc)"), *Star.Id.ToString(), DistancePc), DistancePc <= SearchRadiusPc);
		TestFalse(Star.Id.ToString() + TEXT(" is not replaced by the real sky"), Model.IsReplacedByRealSky(Star));
		TestTrue(Star.Id.ToString() + TEXT(" is found by its ID, unchanged"), Model.FindStar(Star.Id, Found) && Found.PositionPc == Star.PositionPc
			&& Found.SystemSeed == Star.SystemSeed && Found.Name.Equals(Star.Name, ESearchCase::CaseSensitive));
		TestTrue(TEXT("the same seed picks the same star"), Model.RandomStarNear(G.SunPc, SearchRadiusPc, Seed, Again) && Again.Id == Star.Id);
		TestTrue(TEXT("an excluded star (the active one) is not picked"), Model.RandomStarNear(G.SunPc, SearchRadiusPc, Seed, Other, Star.Id) && Other.Id != Star.Id);
		Distinct.Add(Star.Id.ToString());
		DistanceSum += DistancePc;
		++Picks;
	}
	const double SunSeconds = FPlatformTime::Seconds() - Start;
	const double MeanDistancePc = Picks > 0 ? DistanceSum / Picks : 0.0;
	AddInfo(FString::Printf(TEXT("%d picks near the Sun (72 calls) in %.3f s: %d distinct stars, mean distance %.1f pc"), Picks, SunSeconds, Distinct.Num(), MeanDistancePc));
	TestTrue(FString::Printf(TEXT("72 calls near the Sun in %.3f s (under 3 s)"), SunSeconds), SunSeconds < 3.0);
	TestTrue(FString::Printf(TEXT("%d distinct stars of 24 picks"), Distinct.Num()), Distinct.Num() >= 20);
	// Stars spread evenly through the sphere lie 3/4 of its radius (37.5 pc) from its centre on average.
	TestTrue(FString::Printf(TEXT("mean distance of the picks %.1f pc (about 37.5)"), MeanDistancePc), MeanDistancePc > 28.0 && MeanDistancePc < 46.0);

	// In the bar (several systems per cubic parsec) the 50 pc sphere holds millions of stars.
	const FVector3d BarPc(150.0, -100.0, 5.0);
	FRueGalaxyStar BarStar;
	Start = FPlatformTime::Seconds();
	const bool bBarStar = Model.RandomStarNear(BarPc, SearchRadiusPc, 11, BarStar);
	const double BarSeconds = FPlatformTime::Seconds() - Start;
	TestTrue(FString::Printf(TEXT("a star within 50 pc of a point in the bar (%.2f systems per pc^3)"), Model.DensityPerPc3(BarPc)),
		bBarStar && (BarStar.PositionPc - BarPc).Size() <= SearchRadiusPc);
	TestTrue(FString::Printf(TEXT("picked in the bar in %.3f s (under 5 s)"), BarSeconds), BarSeconds < 5.0);

	// Far above the disc (the galaxy map's viewpoint) there is no star to pick, and the density bound shows it without
	// listing the sphere's 410,000 cells (about 0.1 s each time): 100 calls take well under a second.
	const FVector3d HighPc(0.0, 0.0, 45000.0);
	FRueGalaxyStar None;
	int32 FoundHigh = 0;
	Start = FPlatformTime::Seconds();
	for (uint64 Seed = 1; Seed <= 100ull; ++Seed)
	{
		FoundHigh += Model.RandomStarNear(HighPc, SearchRadiusPc, Seed, None) ? 1 : 0;
	}
	const double EmptySeconds = FPlatformTime::Seconds() - Start;
	TestEqual(TEXT("stars found within 50 pc of a point 45 kpc above the disc (100 calls)"), FoundHigh, 0);
	TestTrue(FString::Printf(TEXT("100 calls in empty space in %.3f s (under 0.5 s)"), EmptySeconds), EmptySeconds < 0.5);
	TestFalse(TEXT("no search with a zero radius"), Model.RandomStarNear(G.SunPc, 0.0, 1, None));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRueAuditGalaxySparsePickTest, "RUE.Audit.Galaxy.RandomStarNearFindsSparseStars", RUE_UNIT_TEST_FLAGS)

bool FRueAuditGalaxySparsePickTest::RunTest(const FString& Parameters)
{
	FAuditGalaxy G;
	if (!LoadAuditGalaxy(*this, G))
	{
		return true;
	}
	const FRueGalaxyModel& Model = G.Model;
	// Wherever StarsNear lists a star, RandomStarNear must pick one of those. Kiloparsecs above the disc the 50 pc sphere
	// holds a few dozen stars (3 kpc) or a few (5 kpc), which small probes could all miss: the whole sphere is listed
	// there. Just beyond the disc's edge only a sliver of the sphere has stars. In the inner disc probes do the work.
	struct FCase
	{
		const TCHAR* Name;
		FVector3d CenterPc;
		double RadiusPc;
	};
	const double EdgePc = G.Galaxy.DiskOuterRadiusPc;
	const FCase Cases[] = {
		{ TEXT("3 kpc above the Sun"), FVector3d(G.SunPc.X, G.SunPc.Y, 3000.0), 50.0 },
		{ TEXT("5 kpc above the Sun"), FVector3d(G.SunPc.X, G.SunPc.Y, 5000.0), 50.0 },
		{ TEXT("20 pc beyond the disc's edge"), FVector3d(-(EdgePc + 20.0), 0.0, 0.0), 30.0 },
		{ TEXT("inner disc"), FVector3d(-4000.0, 0.0, 0.0), 10.0 }
	};
	int32 CasesWithStars = 0;
	for (const FCase& Case : Cases)
	{
		TArray<FRueGalaxyStar> Listed;
		Model.StarsNear(Case.CenterPc, Case.RadiusPc, Listed);
		TSet<FString> ListedIds;
		for (const FRueGalaxyStar& Star : Listed)
		{
			ListedIds.Add(Star.Id.ToString());
		}
		CasesWithStars += Listed.IsEmpty() ? 0 : 1;
		AddInfo(FString::Printf(TEXT("%s: %d stars within %.0f pc (%.3g systems per pc^3 at the centre)"), Case.Name, Listed.Num(), Case.RadiusPc, Model.DensityPerPc3(Case.CenterPc)));
		for (uint64 Seed = 1; Seed <= 2ull; ++Seed)
		{
			FRueGalaxyStar Picked;
			const double Start = FPlatformTime::Seconds();
			const bool bPicked = Model.RandomStarNear(Case.CenterPc, Case.RadiusPc, Seed, Picked);
			const double Seconds = FPlatformTime::Seconds() - Start;
			TestTrue(FString::Printf(TEXT("%s, seed %llu: a star picked exactly when StarsNear lists one"), Case.Name, Seed), bPicked == !Listed.IsEmpty());
			if (bPicked)
			{
				TestTrue(FString::Printf(TEXT("%s, seed %llu: %s is one of the listed stars"), Case.Name, Seed, *Picked.Id.ToString()), ListedIds.Contains(Picked.Id.ToString()));
			}
			// Listing a 50 pc sphere costs about 0.1-0.2 s; with the old 2049-term Poisson tables it took 6-9 s.
			TestTrue(FString::Printf(TEXT("%s, seed %llu: picked in %.3f s (under 1.5 s)"), Case.Name, Seed, Seconds), Seconds < 1.5);
		}
		if (!Listed.IsEmpty())
		{
			// With the nearest star excluded (the active one), another one, or none if it was the only star.
			FRueGalaxyStar Other;
			const bool bOther = Model.RandomStarNear(Case.CenterPc, Case.RadiusPc, 3, Other, Listed[0].Id);
			TestTrue(FString::Printf(TEXT("%s: with %s excluded, a pick exactly when another star is listed"), Case.Name, *Listed[0].Id.ToString()), bOther == (Listed.Num() >= 2));
			if (bOther)
			{
				TestTrue(FString::Printf(TEXT("%s: %s is listed and not the excluded star"), Case.Name, *Other.Id.ToString()),
					Other.Id != Listed[0].Id && ListedIds.Contains(Other.Id.ToString()));
			}
		}
	}
	// About 65 stars are expected 3 kpc above the Sun, 7 at 5 kpc, 24 in the sliver beyond the edge, 1,500 in the inner disc.
	TestTrue(FString::Printf(TEXT("cases with stars: %d of 4"), CasesWithStars), CasesWithStars >= 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRueAuditGalaxyDensityBoundTest, "RUE.Audit.Galaxy.DensityBoundHolds", RUE_UNIT_TEST_FLAGS)

bool FRueAuditGalaxyDensityBoundTest::RunTest(const FString& Parameters)
{
	FAuditGalaxy G;
	if (!LoadAuditGalaxy(*this, G))
	{
		return true;
	}
	const FRueGalaxyModel& Model = G.Model;
	// RandomStarNear returns at once where DensityBoundPerPc3 proves the space empty, so the bound must hold at every
	// point of the sphere: at random points inside it, on its surface, and where the components peak (the points nearest
	// the mid-plane, the axis, the centre and along the bar towards it).
	const double EdgePc = G.Galaxy.DiskOuterRadiusPc;
	const FVector3d BarDirection = FVector3d(-FMath::Cos(FMath::DegreesToRadians(G.Galaxy.BarAngleDeg)), FMath::Sin(FMath::DegreesToRadians(G.Galaxy.BarAngleDeg)), 0.0);
	const FVector3d Centers[] = {
		FVector3d::ZeroVector, FVector3d(150.0, -100.0, 5.0), G.SunPc, FVector3d(3000.0, 2500.0, -120.0), FVector3d(-4000.0, 0.0, 0.0),
		FVector3d(G.SunPc.X, G.SunPc.Y, 3000.0), FVector3d(-(EdgePc - 10.0), 0.0, 0.0), FVector3d(0.0, EdgePc + 20.0, 5.0),
		BarDirection * (G.Galaxy.BarHalfLengthPc + 200.0), BarDirection * (G.Galaxy.BarHalfLengthPc + 1000.0) + FVector3d(0.0, 0.0, 30.0),
		FVector3d(0.0, 0.0, 45000.0)
	};
	const double Radii[] = { 1.0, 50.0, 600.0 };
	FRueRandom Random(FRueRandom::DeriveSeed(2026, 1202));
	int32 Points = 0, Above = 0;
	auto Check = [&](const FVector3d& CenterPc, double RadiusPc, double BoundPerPc3, const FVector3d& PointPc)
	{
		const double Density = Model.DensityPerPc3(PointPc);
		++Points;
		if (!(Density <= BoundPerPc3 * (1.0 + 1.0e-9)) && ++Above <= 10)
		{
			AddError(FString::Printf(TEXT("density %.17g per pc^3 at (%.3f, %.3f, %.3f) pc exceeds the bound %.17g within %.0f pc of (%.3f, %.3f, %.3f) pc"),
				Density, PointPc.X, PointPc.Y, PointPc.Z, BoundPerPc3, RadiusPc, CenterPc.X, CenterPc.Y, CenterPc.Z));
		}
	};
	for (const FVector3d& CenterPc : Centers)
	{
		for (const double RadiusPc : Radii)
		{
			const double BoundPerPc3 = Model.DensityBoundPerPc3(CenterPc, RadiusPc);
			if (!TestTrue(FString::Printf(TEXT("bound within %.0f pc of (%.1f, %.1f, %.1f) pc is finite and not negative"), RadiusPc, CenterPc.X, CenterPc.Y, CenterPc.Z),
				FMath::IsFinite(BoundPerPc3) && BoundPerPc3 >= 0.0))
			{
				continue;
			}
			for (int32 K = 0; K < 2000; ++K)
			{
				// Uniform in the ball, every tenth point on its surface.
				const double CosTheta = Random.Range(-1.0, 1.0);
				const double SinTheta = std::sqrt(FMath::Max(0.0, 1.0 - CosTheta * CosTheta));
				const double Phi = Random.Range(-UE_DOUBLE_PI, UE_DOUBLE_PI);
				const double DistancePc = RadiusPc * (K % 10 == 0 ? 1.0 : std::cbrt(Random.Uniform()));
				Check(CenterPc, RadiusPc, BoundPerPc3, CenterPc + FVector3d(SinTheta * std::cos(Phi), SinTheta * std::sin(Phi), CosTheta) * DistancePc);
			}
			const FVector3d Towards[] = { FVector3d(0.0, 0.0, -FMath::Sign(CenterPc.Z)), -FVector3d(CenterPc.X, CenterPc.Y, 0.0).GetSafeNormal(), -CenterPc.GetSafeNormal(),
				-BarDirection * FMath::Sign(CenterPc.Dot(BarDirection)) };
			for (const FVector3d& Direction : Towards)
			{
				for (const double Fraction : { 0.25, 0.5, 0.75, 1.0 })
				{
					Check(CenterPc, RadiusPc, BoundPerPc3, CenterPc + Direction * (Fraction * RadiusPc));
				}
			}
		}
	}
	AddInfo(FString::Printf(TEXT("%d points checked against the density bound"), Points));
	TestEqual(TEXT("points where the density exceeds its bound"), Above, 0);

	// The bound is useful: near the Sun within the spiral crest (2.6) of the density, at the galaxy map's viewpoint
	// negligible (the 50 pc sphere's cells hold about 1e-17 stars there).
	const double SunDensity = Model.DensityPerPc3(G.SunPc);
	const double SunBound = Model.DensityBoundPerPc3(G.SunPc, 1.0);
	TestTrue(FString::Printf(TEXT("bound within 1 pc of the Sun %.4g per pc^3, density %.4g"), SunBound, SunDensity), SunBound >= SunDensity && SunBound < 4.0 * SunDensity);
	const double MapBound = Model.DensityBoundPerPc3(FVector3d(0.0, 0.0, 45000.0), 600.0);
	TestTrue(FString::Printf(TEXT("bound within 600 pc of the galaxy map's viewpoint %.3g per pc^3"), MapBound), MapBound < 1.0e-18);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRueAuditGalaxyRealSkyFallbackTest, "RUE.Audit.Galaxy.RealSkyFallbackKeepsNakedEyeStars", RUE_UNIT_TEST_FLAGS)

bool FRueAuditGalaxyRealSkyFallbackTest::RunTest(const FString& Parameters)
{
	// Without the real star catalog (bright_stars.json missing, rejected or not configured) nothing stands in for the
	// naked-eye stars: Rue::Galaxy::ApplyRealSkyAvailability, which the universe subsystem calls before it builds the
	// model, then turns the replacement off, and the model lists them again under the IDs they always had.
	FAuditGalaxy WithSky;
	if (!LoadAuditGalaxy(*this, WithSky))
	{
		return true;
	}
	if (!TestTrue(TEXT("the shipped profile replaces the naked-eye sky"), WithSky.Galaxy.RealSkyLimitingMagnitude > 0.0))
	{
		return true;
	}
	// The decision: a loaded catalog keeps the replacement, a missing one turns it off, and a profile without it stays so.
	FRueGalaxyProfile KeptProfile = WithSky.Galaxy;
	TestFalse(TEXT("with a real catalog the profile is left as it is"), Rue::Galaxy::ApplyRealSkyAvailability(KeptProfile, true));
	TestEqual(TEXT("with a real catalog: realSkyLimitingMagnitude"), KeptProfile.RealSkyLimitingMagnitude, WithSky.Galaxy.RealSkyLimitingMagnitude);
	FRueGalaxyProfile NoSkyProfile = WithSky.Galaxy;
	TestTrue(TEXT("without a real catalog the replacement is turned off (a warning is due)"), Rue::Galaxy::ApplyRealSkyAvailability(NoSkyProfile, false));
	TestEqual(TEXT("without a real catalog: realSkyLimitingMagnitude"), NoSkyProfile.RealSkyLimitingMagnitude, 0.0);
	TestFalse(TEXT("a profile that replaces nothing is left as it is (no warning)"), Rue::Galaxy::ApplyRealSkyAvailability(NoSkyProfile, false));
	TestEqual(TEXT("a profile that replaces nothing: realSkyLimitingMagnitude"), NoSkyProfile.RealSkyLimitingMagnitude, 0.0);
	TestTrue(TEXT("the profile key, the prefix of every star ID, is the same"), NoSkyProfile.Key() == WithSky.Galaxy.Key());
	FRueGalaxyModel NoSky;
	FString Error;
	const bool bNoSky = NoSky.Initialize(NoSkyProfile, WithSky.Stars, WithSky.SunPc, &Error);
	if (!TestTrue(TEXT("model without the real sky: ") + Error, bNoSky))
	{
		return true;
	}
	// A replaced star: from the cells holding the Sun, band by band.
	TOptional<FRueGalaxyStar> Replaced;
	TArray<FRueGalaxyStar> Cell;
	for (int32 Band = 0; Band < WithSky.Model.GetBands().Num() && !Replaced.IsSet(); ++Band)
	{
		const double Edge = WithSky.Model.GetBands()[Band].CellEdgePc;
		const FIntVector SunCell(FMath::FloorToInt32(WithSky.SunPc.X / Edge), FMath::FloorToInt32(WithSky.SunPc.Y / Edge), FMath::FloorToInt32(WithSky.SunPc.Z / Edge));
		WithSky.Model.GenerateCell(FRueGalaxyCellKey{ Band, SunCell }, Cell);
		for (const FRueGalaxyStar& Star : Cell)
		{
			if (WithSky.Model.IsReplacedByRealSky(Star))
			{
				Replaced = Star;
				break;
			}
		}
	}
	if (!TestTrue(TEXT("a star near the Sun that the real sky replaces"), Replaced.IsSet()))
	{
		return true;
	}
	const FRueGalaxyStar& Star = Replaced.GetValue();
	FRueGalaxyStar Found;
	TestFalse(TEXT("with the real sky, ") + Star.Id.ToString() + TEXT(" is not visitable"), WithSky.Model.FindStar(Star.Id, Found));
	TestFalse(TEXT("without it, nothing is replaced"), NoSky.IsReplacedByRealSky(Star));
	TestTrue(TEXT("without it, the same star is found under the same ID"), NoSky.FindStar(Star.Id, Found) && Found.PositionPc == Star.PositionPc
		&& Found.SystemSeed == Star.SystemSeed && Found.Star.LuminositySolar == Star.Star.LuminositySolar);

	// Around the Sun: the naked-eye stars are listed only without the real sky, every other star either way.
	TArray<FRueGalaxyStar> NearWith, NearWithout;
	WithSky.Model.StarsNear(WithSky.SunPc, 12.0, NearWith);
	NoSky.StarsNear(WithSky.SunPc, 12.0, NearWithout);
	int32 NakedEye = 0;
	TSet<FString> WithoutIds;
	for (const FRueGalaxyStar& Near : NearWithout)
	{
		NakedEye += FVector3d::Distance(Near.PositionPc, WithSky.SunPc) < Rue::Galaxy::VisibilityDistancePc(Near.Star.LuminositySolar, WithSky.Galaxy.RealSkyLimitingMagnitude) ? 1 : 0;
		WithoutIds.Add(Near.Id.ToString());
	}
	bool bKept = true;
	for (const FRueGalaxyStar& Near : NearWith)
	{
		bKept = bKept && WithoutIds.Contains(Near.Id.ToString());
	}
	AddInfo(FString::Printf(TEXT("within 12 pc of the Sun: %d stars with the real sky, %d without it (%d of them naked-eye)"), NearWith.Num(), NearWithout.Num(), NakedEye));
	TestTrue(TEXT("naked-eye procedural stars are listed without the real sky"), NakedEye > 0);
	TestEqual(TEXT("the other stars are those listed with the real sky"), NearWithout.Num() - NakedEye, NearWith.Num());
	TestTrue(TEXT("every star listed with the real sky keeps its ID without it"), bKept);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRueAuditGalaxyReliefPolesTest, "RUE.Audit.Relief.PolesHaveOneHeight", RUE_UNIT_TEST_FLAGS)

bool FRueAuditGalaxyReliefPolesTest::RunTest(const FString& Parameters)
{
	TArray<FRueReliefMap> Maps;
	TArray<FString> Errors;
	const bool bLoaded = Rue::Relief::LoadFile(FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Data/Imagery/relief_maps.json")), FPaths::ProjectDir(), Maps, Errors);
	if (!TestTrue(TEXT("relief maps and grids load: ") + FString::Join(Errors, TEXT("; ")), bLoaded))
	{
		return true;
	}
	const FRueReliefMap* Moon = Maps.FindByPredicate([](const FRueReliefMap& Map) { return Map.BodyId.ToString() == TEXT("moon"); });
	if (!TestNotNull(TEXT("lunar relief"), Moon) || !TestTrue(TEXT("lunar grid loaded, -180 deg at the left edge, east to the right"),
		Moon->HasHeights() && Moon->LongitudeAtLeftEdgeDeg == -180.0 && Moon->bEastToRight))
	{
		return true;
	}
	// The polar rows' cells all meet at the pole: the lunar south row spans -923 to +1505 m, and with the row clamped
	// every meridian kept its own height up to the pole (2.4 km cliffs within 3.8 km of it).
	const int32 Width = Moon->GridWidth;
	const double HalfCellDeg = 90.0 / Moon->GridHeight;
	for (const bool bNorth : { true, false })
	{
		const TCHAR* Pole = bNorth ? TEXT("north") : TEXT("south");
		const double Sign = bNorth ? 1.0 : -1.0;
		const int32 Row = bNorth ? 0 : Moon->GridHeight - 1;
		int64 Sum = 0;
		int32 Lowest = MAX_int32, Highest = MIN_int32;
		for (int32 Ix = 0; Ix < Width; ++Ix)
		{
			const int32 Value = Moon->HeightsM[Row * Width + Ix];
			Sum += Value;
			Lowest = FMath::Min(Lowest, Value);
			Highest = FMath::Max(Highest, Value);
		}
		const double MeanM = static_cast<double>(Sum) / Width;
		const double SpreadM = static_cast<double>(Highest - Lowest);
		AddInfo(FString::Printf(TEXT("lunar %s polar row: %d to %d m, mean %.2f m"), Pole, Lowest, Highest, MeanM));

		// At the pole itself: one height, the row's mean, whatever the longitude.
		double PoleLowest = TNumericLimits<double>::Max(), PoleHighest = -TNumericLimits<double>::Max();
		for (int32 K = 0; K < 24; ++K)
		{
			const double H = Rue::Relief::SampleHeightAtM(*Moon, Sign * 90.0, -180.0 + 15.0 * K);
			PoleLowest = FMath::Min(PoleLowest, H);
			PoleHighest = FMath::Max(PoleHighest, H);
		}
		TestTrue(FString::Printf(TEXT("%s pole: %.4f to %.4f m over 24 longitudes, the row's mean %.4f m"), Pole, PoleLowest, PoleHighest, MeanM),
			FMath::Abs(PoleLowest - MeanM) < 1.0e-6 && FMath::Abs(PoleHighest - MeanM) < 1.0e-6);

		// 0.001 deg (30 m) from the pole the heights stay within 0.8 % of the row's spread of each other.
		double NearLowest = TNumericLimits<double>::Max(), NearHighest = -TNumericLimits<double>::Max();
		for (int32 K = 0; K < 72; ++K)
		{
			const double H = Rue::Relief::SampleHeightAtM(*Moon, Sign * (90.0 - 0.001), -180.0 + 5.0 * K);
			NearLowest = FMath::Min(NearLowest, H);
			NearHighest = FMath::Max(NearHighest, H);
		}
		TestTrue(FString::Printf(TEXT("%s, 30 m from the pole: heights span %.2f m (the row spans %.0f m)"), Pole, NearHighest - NearLowest, SpreadM),
			NearHighest - NearLowest <= 0.01 * SpreadM + 1.0e-6);

		// At the row's centres the surface is the grid's own (continuous with the rest), halfway to the pole the mean of both
		// (to 0.1 mm: asin is poorly conditioned this close to a pole, about 1e-7 m here).
		for (int32 Ix = 0; Ix < Width; Ix += FMath::Max(1, Width / 16))
		{
			const double LonDeg = -180.0 + (Ix + 0.5) * 360.0 / Width;
			const double Cell = Moon->HeightsM[Row * Width + Ix];
			const double AtRow = Rue::Relief::SampleHeightAtM(*Moon, Sign * (90.0 - HalfCellDeg), LonDeg);
			const double Halfway = Rue::Relief::SampleHeightAtM(*Moon, Sign * (90.0 - 0.5 * HalfCellDeg), LonDeg);
			TestTrue(FString::Printf(TEXT("%s row centre at %.3f E: %.4f m, the cell's %.0f m"), Pole, LonDeg, AtRow, Cell), FMath::Abs(AtRow - Cell) < 1.0e-6);
			TestTrue(FString::Printf(TEXT("%s, halfway to the pole at %.3f E: %.4f m, expected %.4f m"), Pole, LonDeg, Halfway, 0.5 * (Cell + MeanM)),
				FMath::Abs(Halfway - 0.5 * (Cell + MeanM)) < 1.0e-4);
		}
	}
	return true;
}

#endif
