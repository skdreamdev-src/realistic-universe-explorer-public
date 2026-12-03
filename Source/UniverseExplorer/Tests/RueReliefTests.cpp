// M13 unit tests: the relief data file and its validation, the elevation grids sampled at known
// features (the build's checks reproduced through the C++ sampler), the slope textures' signs checked
// against the grids, and the flight model landing on the terrain (ADR-032).

#include "Tests/RueTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Catalog/RueCatalogParser.h"
#include "Catalog/RueReliefMaps.h"
#include "Engine/Texture2D.h"
#include "Exploration/RueFlightModel.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
	FString ReliefMapsPath() { return FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Data/Imagery/relief_maps.json")); }

	bool LoadShipped(FAutomationTestBase& Test, TArray<FRueReliefMap>& OutMaps)
	{
		TArray<FString> Errors;
		return Test.TestTrue(TEXT("relief_maps.json and its grids load: ") + FString::Join(Errors, TEXT("; ")),
			Rue::Relief::LoadFile(ReliefMapsPath(), FPaths::ProjectDir(), OutMaps, Errors));
	}

	const FRueReliefMap* Find(const TArray<FRueReliefMap>& Maps, const TCHAR* Body)
	{
		return Maps.FindByPredicate([Body](const FRueReliefMap& Map) { return Map.BodyId.ToString() == Body; });
	}

	bool ParseFails(FAutomationTestBase& Test, const FString& Text, const FString& From, const FString& To, const TCHAR* Expected)
	{
		if (!Text.Contains(From))
		{
			Test.AddError(TEXT("test setup: missing ") + From);
			return false;
		}
		TArray<FRueReliefMap> Maps;
		TArray<FString> Errors;
		const bool bParsed = Rue::Relief::ParseJson(Text.Replace(*From, *To), Maps, Errors);
		const FString All = FString::Join(Errors, TEXT(" | "));
		return Test.TestTrue(FString::Printf(TEXT("'%s' -> '%s' rejected naming '%s' (got: %s)"), *From, *To, Expected, *All), !bParsed && All.Contains(Expected));
	}

	/** A synthetic global grid (row 0 = north, -180 deg at the left edge) with the statistics LoadHeightGrid expects. */
	FRueReliefMap SyntheticMap(int32 Width, const TArray<int16>& Heights)
	{
		FRueReliefMap Map;
		Map.GridWidth = Width;
		Map.GridHeight = Width / 2;
		Map.HeightsM = Heights;
		Map.MinHeightM = Heights.Num() ? FMath::Min(Heights) : 0;
		Map.MaxHeightM = Heights.Num() ? FMath::Max(Heights) : 0;
		return Map;
	}

	/** East slope dh/ds of the grid over +-Step deg of longitude (m/m), on a sphere of the datum radius. */
	double GridEastSlope(const FRueReliefMap& Map, double LatDeg, double LonDeg, double StepDeg)
	{
		const double Dh = Rue::Relief::SampleHeightAtM(Map, LatDeg, LonDeg + StepDeg) - Rue::Relief::SampleHeightAtM(Map, LatDeg, LonDeg - StepDeg);
		return Dh / (2.0 * FMath::DegreesToRadians(StepDeg) * Map.DatumRadiusM * FMath::Cos(FMath::DegreesToRadians(LatDeg)));
	}

#if WITH_EDITORONLY_DATA
	/**
	 * Mean decoded east and north slopes of the slope texture's source pixels in a (2 Half + 1)^2 box around a
	 * latitude / east longitude (the material's layout: -180 deg at the left edge, row 0 at the north pole).
	 */
	bool SampleTextureSlopes(const UTexture2D& Texture, double MaxSlope, double LatDeg, double LonDeg, int32 Half, double& OutEast, double& OutNorth)
	{
		const FTextureSource& Source = Texture.Source;
		if (Source.GetFormat() != TSF_BGRA8)
		{
			return false;
		}
		TArray64<uint8> Mip;
		if (!const_cast<FTextureSource&>(Source).GetMipData(Mip, 0))
		{
			return false;
		}
		const int32 Width = static_cast<int32>(Source.GetSizeX()), Height = static_cast<int32>(Source.GetSizeY());
		const int32 Cx = FMath::FloorToInt32((LonDeg + 180.0) / 360.0 * Width);
		const int32 Cy = FMath::FloorToInt32((90.0 - LatDeg) / 180.0 * Height);
		auto Decode = [MaxSlope](uint8 Value)
		{
			const double C = Value / 255.0 * 2.0 - 1.0;
			return FMath::Sign(C) * C * C * MaxSlope;
		};
		double East = 0.0, North = 0.0;
		int32 Count = 0;
		for (int32 Dy = -Half; Dy <= Half; ++Dy)
		{
			for (int32 Dx = -Half; Dx <= Half; ++Dx)
			{
				const int32 X = ((Cx + Dx) % Width + Width) % Width;
				const int32 Y = FMath::Clamp(Cy + Dy, 0, Height - 1);
				const int64 Offset = (static_cast<int64>(Y) * Width + X) * 4; // B, G, R, A
				East += Decode(Mip[Offset + 2]);
				North += Decode(Mip[Offset + 1]);
				++Count;
			}
		}
		OutEast = East / Count;
		OutNorth = North / Count;
		return true;
	}
#endif
}

BEGIN_DEFINE_SPEC(FRueReliefSpec, "RUE.Relief", RUE_UNIT_TEST_FLAGS)
END_DEFINE_SPEC(FRueReliefSpec)

void FRueReliefSpec::Define()
{
	It(TEXT("loads the shipped relief of the Moon, Mars and Mercury with public-domain sources"), [this]()
	{
		TArray<FRueReliefMap> Maps;
		if (!LoadShipped(*this, Maps))
		{
			return;
		}
		TestEqual(TEXT("relief maps"), Maps.Num(), 3);
		const FRueCatalogParseResult Solar = Rue::Catalog::LoadDatasetFile(FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Data/Catalogs/solar_system.json")));
		if (!TestTrue(TEXT("solar system catalog"), Solar.Dataset.IsSet()))
		{
			return;
		}
		for (const TCHAR* Body : { TEXT("moon"), TEXT("mars"), TEXT("mercury") })
		{
			const FRueReliefMap* Map = Find(Maps, Body);
			if (!TestNotNull(FString(Body) + TEXT(" has relief"), Map))
			{
				continue;
			}
			const FRueCelestialBodyRecord* Record = Solar.Dataset->Objects.FindByPredicate([Map](const FRueCelestialBodyRecord& R) { return R.Id == Map->BodyId; });
			if (TestNotNull(FString(Body) + TEXT(" is a body of the solar-system catalog"), Record) && Record->MeanRadiusM.IsSet())
			{
				// The grids are drawn on the mean sphere; their datums are within 0.2 % of it (Mars: the areoid's 3396 km equator).
				TestTrue(FString::Printf(TEXT("%s: datum %.1f km vs mean radius %.1f km"), Body, Map->DatumRadiusM / 1000.0, *Record->MeanRadiusM / 1000.0),
					FMath::Abs(Map->DatumRadiusM / *Record->MeanRadiusM - 1.0) < 0.002);
			}
			TestTrue(FString(Body) + TEXT(": public-domain source"), Map->License.Contains(TEXT("public domain")) && Map->SourceUrl.StartsWith(TEXT("https://")));
			TestTrue(FString(Body) + TEXT(": normalised layout"), Map->LongitudeAtLeftEdgeDeg == -180.0 && Map->bEastToRight);
			TestTrue(FString(Body) + TEXT(": 1440 x 720 grid loaded"), Map->HasHeights() && Map->GridWidth == 1440 && Map->GridHeight == 720);
			TestEqual(FString(Body) + TEXT(": observed"), static_cast<int32>(Map->Classification), static_cast<int32>(ERueClassification::Observed));
			const UTexture2D* Texture = LoadObject<UTexture2D>(nullptr, *Map->NormalTextureObjectPath());
			if (TestNotNull(FString(Body) + TEXT(": slope texture imported"), Texture))
			{
#if WITH_EDITORONLY_DATA
				TestTrue(FString(Body) + TEXT(": 4096 x 2048 source"), Texture->Source.GetSizeX() == 4096 && Texture->Source.GetSizeY() == 2048);
#endif
				TestTrue(FString(Body) + TEXT(": linear BC5 normal map, U wraps, V clamps"),
					!Texture->SRGB && Texture->CompressionSettings == TC_Normalmap && Texture->AddressX == TA_Wrap && Texture->AddressY == TA_Clamp);
			}
		}
	});

	It(TEXT("rejects invalid relief entries and grids that do not match their statistics"), [this]()
	{
		FString Text;
		FFileHelper::LoadFileToString(Text, *ReliefMapsPath());
		Text.ReplaceInline(TEXT("\r\n"), TEXT("\n"));
		ParseFails(*this, Text, TEXT("\"schema\": \"rue.relief-maps\""), TEXT("\"schema\": \"rue.other\""), TEXT("$.schema"));
		ParseFails(*this, Text, TEXT("\"schemaVersion\": 1"), TEXT("\"schemaVersion\": 2"), TEXT("newer than supported"));
		ParseFails(*this, Text, TEXT("/Game/Generated/Textures/T_Relief_Mars"), TEXT("/Game/Elsewhere/T_Relief_Mars"), TEXT(".normalTexture"));
		ParseFails(*this, Text, TEXT("\"bodyId\": \"mars\""), TEXT("\"bodyId\": \"moon\""), TEXT("at most one relief map"));
		ParseFails(*this, Text, TEXT("\"slopeEncoding\": \"signed-square\""), TEXT("\"slopeEncoding\": \"linear\""), TEXT(".slopeEncoding"));
		ParseFails(*this, Text, TEXT("\"heightGrid\": \"Content/Data/Imagery/mars_height_1440x720.r16\""), TEXT("\"heightGrid\": \"Content/Data/../../mars.r16\""), TEXT(".heightGrid"));
		ParseFails(*this, Text, TEXT("\"heightGrid\": \"Content/Data/Imagery/mars_height_1440x720.r16\""), TEXT("\"heightGrid\": \"Saved/mars.r16\""), TEXT(".heightGrid"));
		ParseFails(*this, Text, TEXT("\"heightGridHeight\": 720"), TEXT("\"heightGridHeight\": 700"), TEXT("twice as wide"));
		ParseFails(*this, Text, TEXT("\"classification\": \"observed\""), TEXT("\"classification\": \"procedural\""), TEXT(".classification"));
		ParseFails(*this, Text, TEXT("\"eastToRight\": true"), TEXT("\"eastToRight\": 1"), TEXT("eastToRight"));
		ParseFails(*this, Text, TEXT("\"maxHeightM\": 21124"), TEXT("\"maxHeightM\": -9000"), TEXT("minHeightM <= meanHeightM <= maxHeightM"));

		// A parsed entry whose recorded statistics differ from its grid (a stale or swapped file) is refused.
		TArray<FRueReliefMap> Maps;
		TArray<FString> Errors;
		if (TestTrue(TEXT("shipped file parses"), Rue::Relief::ParseJson(Text, Maps, Errors)))
		{
			FRueReliefMap Mars = *Find(Maps, TEXT("mars"));
			Mars.MaxHeightM += 1;
			FString Error;
			TestFalse(TEXT("stale statistics rejected"), Rue::Relief::LoadHeightGrid(Mars, FPaths::ProjectDir(), Error));
			TestTrue(TEXT("the error names the statistics: ") + Error, Error.Contains(TEXT("statistics")));
			TestFalse(TEXT("no heights kept after a failed load"), Mars.HasHeights());
		}

		// A truncated grid is refused before any value is used.
		const FString Scratch = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("RueTests/relief/"));
		const FString Truncated = FPaths::Combine(Scratch, TEXT("Content/Data/truncated.r16"));
		TArray<uint8> Bytes;
		Bytes.SetNumZeroed(4 * 2 * 2 - 1);
		FFileHelper::SaveArrayToFile(Bytes, *Truncated);
		FRueReliefMap Small = SyntheticMap(4, {});
		Small.HeightGridPath = TEXT("Content/Data/truncated.r16");
		FString Error;
		TestFalse(TEXT("truncated grid rejected"), Rue::Relief::LoadHeightGrid(Small, Scratch, Error));
		TestTrue(TEXT("the error names the size: ") + Error, Error.Contains(TEXT("expected 16")));
		IFileManager::Get().DeleteDirectory(*Scratch, false, true);
	});

	It(TEXT("reads little-endian grids and samples them bilinearly, wrapping at 180 deg and converging to one height at each pole"), [this]()
	{
		// 4 x 2 cells: centres at 135 W, 45 W, 45 E, 135 E and 45 N (row 0), 45 S (row 1).
		const TArray<int16> Heights = { 100, 200, 300, -400, 1000, 2000, 3000, -4000 };
		const FString Scratch = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("RueTests/relief/"));
		TArray<uint8> Bytes;
		for (const int16 Value : Heights)
		{
			Bytes.Add(static_cast<uint8>(static_cast<uint16>(Value) & 0xFF));
			Bytes.Add(static_cast<uint8>(static_cast<uint16>(Value) >> 8));
		}
		FFileHelper::SaveArrayToFile(Bytes, *FPaths::Combine(Scratch, TEXT("Content/Data/small.r16")));
		FRueReliefMap Map = SyntheticMap(4, Heights);
		Map.HeightsM.Reset();
		Map.MeanHeightM = (100 + 200 + 300 - 400 + 1000 + 2000 + 3000 - 4000) / 8.0;
		Map.HeightGridPath = TEXT("Content/Data/small.r16");
		FString Error;
		if (!TestTrue(TEXT("small grid loads: ") + Error, Rue::Relief::LoadHeightGrid(Map, Scratch, Error)))
		{
			IFileManager::Get().DeleteDirectory(*Scratch, false, true);
			return;
		}
		IFileManager::Get().DeleteDirectory(*Scratch, false, true);
		TestTrue(TEXT("little-endian values"), Map.HeightsM == Heights);
		auto Check = [this, &Map](const TCHAR* What, double Lat, double Lon, double Expected)
		{
			const double Got = Rue::Relief::SampleHeightAtM(Map, Lat, Lon);
			TestTrue(FString::Printf(TEXT("%s: %.6f, expected %.6f"), What, Got, Expected), FMath::Abs(Got - Expected) < 1.0e-6);
		};
		Check(TEXT("cell centre"), 45.0, -135.0, 100.0);
		Check(TEXT("between two cells"), 45.0, -90.0, 150.0);
		Check(TEXT("across the 180 deg seam"), 45.0, 180.0, (100.0 - 400.0) / 2.0);
		Check(TEXT("between rows"), 0.0, -135.0, (100.0 + 1000.0) / 2.0);
		// Beyond the polar rows' centres (45 deg here) the row blends linearly to its mean: 50 m north, 500 m south.
		Check(TEXT("7/9 of the way from the north row to the pole"), 80.0, 45.0, 300.0 + (50.0 - 300.0) * 7.0 / 9.0);
		Check(TEXT("44/45 of the way from the south row to the pole"), -89.0, 135.0, -4000.0 + (500.0 + 4000.0) * 44.0 / 45.0);
		for (const double Lon : { -180.0, -135.0, -60.0, 0.0, 45.0, 170.0 })
		{
			Check(*FString::Printf(TEXT("north pole seen along %.0f E: the row's mean"), Lon), 90.0, Lon, 50.0);
			Check(*FString::Printf(TEXT("south pole seen along %.0f E: the row's mean"), Lon), -90.0, Lon, 500.0);
		}
		TestEqual(TEXT("no grid: zero"), Rue::Relief::SampleHeightAtM(FRueReliefMap(), 10.0, 10.0), 0.0);
		TestEqual(TEXT("zero direction: zero"), Rue::Relief::SampleHeightM(Map, FVector3d::ZeroVector), 0.0);
	});

	It(TEXT("puts known features at their elevations"), [this]()
	{
		TArray<FRueReliefMap> Maps;
		if (!LoadShipped(*this, Maps))
		{
			return;
		}
		const FRueReliefMap* Moon = Find(Maps, TEXT("moon"));
		const FRueReliefMap* Mars = Find(Maps, TEXT("mars"));
		const FRueReliefMap* Mercury = Find(Maps, TEXT("mercury"));
		if (!Moon || !Mars || !Mercury)
		{
			AddError(TEXT("missing relief"));
			return;
		}
		auto Expect = [this](const FRueReliefMap& Map, const TCHAR* Feature, double Lat, double Lon, double Min, double Max)
		{
			const double H = Rue::Relief::SampleHeightAtM(Map, Lat, Lon);
			const FString Line = FString::Printf(TEXT("%s %s: %.0f m, expected %.0f to %.0f"), *Map.BodyId.ToString(), Feature, H, Min, Max);
			AddInfo(Line);
			TestTrue(Line, H >= Min && H <= Max);
		};
		// Values are 0.25-degree cell means (the summits and floors of the full-resolution models are 0.5-2 km more extreme).
		Expect(*Mars, TEXT("Olympus Mons summit (18.65 N, 133.8 W)"), 18.65, -133.8, 17000.0, 21300.0);
		Expect(*Mars, TEXT("Hellas floor (42.4 S, 70.5 E)"), -42.4, 70.5, -8200.0, -5500.0);
		Expect(*Mars, TEXT("Acidalia Planitia (46.7 N, 22 W)"), 46.7, -22.0, -5500.0, -2500.0);
		Expect(*Moon, TEXT("far-side summit (5.4 N, 158.6 W)"), 5.4, -158.6, 8500.0, 10800.0);
		Expect(*Moon, TEXT("Antoniadi floor, South Pole-Aitken (70.3 S, 172.5 W)"), -70.3, -172.5, -9100.0, -6500.0);
		Expect(*Moon, TEXT("Mare Imbrium (33 N, 16 W)"), 33.0, -16.0, -3500.0, -1500.0);
		Expect(*Mercury, TEXT("Rachmaninoff floor (27.6 N, 57.6 E)"), 27.6, 57.6, -5400.0, -3000.0);
		// Tycho's floor lies below its rim (the crater is 85 km across: 11 grid cells).
		const double Floor = Rue::Relief::SampleHeightAtM(*Moon, -43.31, -11.36);
		double Rim = 0.0;
		for (int32 K = 0; K < 8; ++K)
		{
			const double A = UE_DOUBLE_TWO_PI * K / 8.0;
			Rim += Rue::Relief::SampleHeightAtM(*Moon, -43.31 + 1.6 * FMath::Sin(A), -11.36 + 1.6 * FMath::Cos(A) / FMath::Cos(FMath::DegreesToRadians(43.31))) / 8.0;
		}
		AddInfo(FString::Printf(TEXT("Tycho: floor %.0f m, rim %.0f m"), Floor, Rim));
		TestTrue(FString::Printf(TEXT("Tycho: floor %.0f m at least 1.5 km below its rim (%.0f m)"), Floor, Rim), Rim - Floor > 1500.0);
	});

#if WITH_EDITORONLY_DATA
	It(TEXT("encodes slopes in the textures with the signs of the elevation grids"), [this]()
	{
		TArray<FRueReliefMap> Maps;
		if (!LoadShipped(*this, Maps))
		{
			return;
		}
		const FRueReliefMap* Mars = Find(Maps, TEXT("mars"));
		const UTexture2D* MarsTexture = Mars ? LoadObject<UTexture2D>(nullptr, *Mars->NormalTextureObjectPath()) : nullptr;
		if (!TestNotNull(TEXT("Mars slope texture"), MarsTexture))
		{
			return;
		}
		// Olympus Mons: the terrain rises towards the summit (18.65 N, 133.8 W) from every side.
		struct FFlank { const TCHAR* Name; double Lat, Lon; int32 EastSign, NorthSign; };
		for (const FFlank& Flank : { FFlank{ TEXT("west"), 18.65, -136.3, 1, 0 }, FFlank{ TEXT("east"), 18.65, -131.3, -1, 0 },
			FFlank{ TEXT("south"), 16.4, -133.8, 0, 1 }, FFlank{ TEXT("north"), 20.9, -133.8, 0, -1 } })
		{
			double East = 0.0, North = 0.0;
			if (!TestTrue(TEXT("texture source readable"), SampleTextureSlopes(*MarsTexture, Mars->MaxSlope, Flank.Lat, Flank.Lon, 3, East, North)))
			{
				return;
			}
			const double Along = Flank.EastSign != 0 ? East * Flank.EastSign : North * Flank.NorthSign;
			AddInfo(FString::Printf(TEXT("Olympus Mons %s flank: %.2f deg towards the summit"), Flank.Name, FMath::RadiansToDegrees(FMath::Atan(Along))));
			TestTrue(FString::Printf(TEXT("Olympus Mons %s flank rises towards the summit: %.2f deg"), Flank.Name, FMath::RadiansToDegrees(FMath::Atan(Along))),
				Along > FMath::Tan(FMath::DegreesToRadians(0.5)) && Along < FMath::Tan(FMath::DegreesToRadians(20.0)));
		}
		// Every body: where the grid has a clear east slope (over +-0.5 deg), the texture agrees in sign.
		for (const FRueReliefMap& Map : Maps)
		{
			const UTexture2D* Texture = LoadObject<UTexture2D>(nullptr, *Map.NormalTextureObjectPath());
			if (!Texture)
			{
				continue;
			}
			int32 Tested = 0, Agreed = 0;
			for (double Lat = -60.0; Lat <= 60.0; Lat += 2.5)
			{
				for (double Lon = -177.5; Lon < 180.0; Lon += 5.0)
				{
					const double Grid = GridEastSlope(Map, Lat, Lon, 0.5);
					if (FMath::Abs(Grid) < FMath::Tan(FMath::DegreesToRadians(1.5)))
					{
						continue;
					}
					double East = 0.0, North = 0.0;
					SampleTextureSlopes(*Texture, Map.MaxSlope, Lat, Lon, 5, East, North);
					++Tested;
					Agreed += FMath::Sign(East) == FMath::Sign(Grid) ? 1 : 0;
				}
			}
			AddInfo(FString::Printf(TEXT("%s: %d of %d steep samples agree in east-slope sign"), *Map.BodyId.ToString(), Agreed, Tested));
			TestTrue(FString::Printf(TEXT("%s: %d of %d steep samples agree in east-slope sign"), *Map.BodyId.ToString(), Agreed, Tested),
				Tested >= 20 && Agreed >= 0.9 * Tested);
		}
	});
#endif

	It(TEXT("lands the ship on the terrain: above it by the gear clearance, wherever the surface is"), [this]()
	{
		const FRueFlightTuning Tuning;
		TArray<int16> Raised, Lowered;
		Raised.Init(1500, 8 * 4);
		Lowered.Init(-2000, 8 * 4);
		const FRueReliefMap High = SyntheticMap(8, Raised);
		const FRueReliefMap Low = SyntheticMap(8, Lowered);
		for (const FRueReliefMap* Relief : { &High, &Low, static_cast<const FRueReliefMap*>(nullptr) })
		{
			const double Ground = Relief ? Relief->HeightsM[0] : 0.0;
			FRueFlightBody Body;
			Body.RadiusM = 1.0e6;
			Body.Relief = Relief;
			FRueShipState State;
			State.PositionM = FVector3d(1.0e6 + Ground + 500.0, 0.0, 0.0);
			const FString Case = FString::Printf(TEXT("ground %+.0f m"), Ground);
			TestTrue(Case + TEXT(": altitude above the terrain"), FMath::Abs(Rue::Flight::AltitudeM(State, Body) - 500.0) < 1.0e-6);
			TestTrue(Case + TEXT(": landing engages"), Rue::Flight::BeginLanding(State, Body));
			ERueFlightEvent Event = ERueFlightEvent::None;
			for (int32 Step = 0; Step < 20000 && State.Phase != ERueShipPhase::Landed; ++Step)
			{
				Event = Rue::Flight::Step(State, FRueShipInput(), Body, 1.0 / 60.0, Tuning);
			}
			TestTrue(Case + TEXT(": touched down"), State.Phase == ERueShipPhase::Landed && Event == ERueFlightEvent::Touchdown);
			TestTrue(FString::Printf(TEXT("%s: resting at the terrain plus the clearance (%.4f m from the centre)"), *Case, State.PositionM.Size()),
				FMath::Abs(State.PositionM.Size() - (1.0e6 + Ground + Tuning.ClearanceM)) < 1.0e-6);
		}

		// A landed pose from before the body had relief (a save on the mean sphere) is moved onto the terrain.
		FRueFlightBody Body;
		Body.RadiusM = 1.0e6;
		FRueShipState State;
		State.Phase = ERueShipPhase::Landed;
		State.LandedBodyFixedM = FVector3d(0.0, 1.0e6 + Tuning.ClearanceM, 0.0);
		Rue::Flight::Step(State, FRueShipInput(), Body, 1.0 / 60.0, Tuning);
		TestTrue(TEXT("no relief: the landed pose is unchanged"), State.LandedBodyFixedM == FVector3d(0.0, 1.0e6 + Tuning.ClearanceM, 0.0));
		Body.Relief = &High;
		Rue::Flight::Step(State, FRueShipInput(), Body, 1.0 / 60.0, Tuning);
		TestTrue(FString::Printf(TEXT("with relief: moved onto the terrain (%.3f m)"), State.LandedBodyFixedM.Size()),
			FMath::Abs(State.LandedBodyFixedM.Size() - (1.0e6 + 1500.0 + Tuning.ClearanceM)) < 1.0e-6 && State.Phase == ERueShipPhase::Landed);

		// Flying into rising terrain is a surface contact at the terrain, not at the mean sphere.
		FRueShipState Low2;
		Low2.PositionM = FVector3d(1.0e6 + 1000.0, 0.0, 0.0);
		Low2.VelocityMPerS = FVector3d(-50.0, 0.0, 0.0);
		const ERueFlightEvent Contact = Rue::Flight::Step(Low2, FRueShipInput(), Body, 1.0 / 60.0, Tuning);
		TestTrue(TEXT("contact with the raised terrain"), Contact == ERueFlightEvent::SurfaceContact && Low2.PositionM.Size() >= 1.0e6 + 1500.0 + Tuning.ClearanceM - 1.0e-6);
	});
}

#endif
