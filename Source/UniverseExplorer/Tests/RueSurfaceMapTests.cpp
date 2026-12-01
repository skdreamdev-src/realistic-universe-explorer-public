// M12 unit tests: the surface-map data file, its validation, the map coordinates of body-fixed
// directions (the C++ twin of M_RueBody's surface-map node) and the imported textures, sampled at
// known geographic features through those coordinates (ADR-031).

#include "Tests/RueTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Catalog/RueCatalogParser.h"
#include "Catalog/RueSurfaceMaps.h"
#include "Engine/Texture2D.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

using Rue::Tests::ValueMessage;

namespace
{
	FString SurfaceMapsPath() { return FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Data/Imagery/surface_maps.json")); }

	FVector3d FromLatLonDeg(double LatDeg, double LonDeg)
	{
		const double Lat = FMath::DegreesToRadians(LatDeg), Lon = FMath::DegreesToRadians(LonDeg);
		return FVector3d(FMath::Cos(Lat) * FMath::Cos(Lon), FMath::Cos(Lat) * FMath::Sin(Lon), FMath::Sin(Lat));
	}

	bool ParseFails(FAutomationTestBase& Test, const FString& Text, const FString& From, const FString& To, const TCHAR* Expected)
	{
		if (!Text.Contains(From))
		{
			Test.AddError(TEXT("test setup: missing ") + From);
			return false;
		}
		TArray<FRueSurfaceMap> Maps;
		TArray<FString> Errors;
		const bool bParsed = Rue::SurfaceMaps::ParseJson(Text.Replace(*From, *To), Maps, Errors);
		const FString All = FString::Join(Errors, TEXT(" | "));
		return Test.TestTrue(FString::Printf(TEXT("'%s' -> '%s' rejected naming '%s' (got: %s)"), *From, *To, Expected, *All), !bParsed && All.Contains(Expected));
	}

#if WITH_EDITORONLY_DATA
	/** Mean brightness (0-255) of the texture's source pixels in a small box around a body-fixed direction. */
	bool SampleBrightness(const UTexture2D& Texture, const FRueSurfaceMap& Map, double LatDeg, double LonDeg, double& OutBrightness)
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
		const FVector2d Uv = Rue::SurfaceMaps::MapUv(Map, FromLatLonDeg(LatDeg, LonDeg));
		const int32 Cx = FMath::Clamp(FMath::FloorToInt32(Uv.X * Width), 0, Width - 1);
		const int32 Cy = FMath::Clamp(FMath::FloorToInt32(Uv.Y * Height), 0, Height - 1);
		double Sum = 0.0;
		int32 Count = 0;
		for (int32 Dy = -12; Dy <= 12; ++Dy)
		{
			for (int32 Dx = -12; Dx <= 12; ++Dx)
			{
				const int32 X = (Cx + Dx + Width) % Width;
				const int32 Y = FMath::Clamp(Cy + Dy, 0, Height - 1);
				const int64 Offset = (static_cast<int64>(Y) * Width + X) * 4;
				Sum += (Mip[Offset] + Mip[Offset + 1] + Mip[Offset + 2]) / 3.0;
				++Count;
			}
		}
		OutBrightness = Sum / Count;
		return true;
	}
#endif
}

BEGIN_DEFINE_SPEC(FRueSurfaceMapSpec, "RUE.Imagery", RUE_UNIT_TEST_FLAGS)
END_DEFINE_SPEC(FRueSurfaceMapSpec)

void FRueSurfaceMapSpec::Define()
{
	It(TEXT("loads the shipped surface maps for real bodies, with public-domain sources"), [this]()
	{
		TArray<FRueSurfaceMap> Maps;
		TArray<FString> Errors;
		if (!TestTrue(TEXT("surface_maps.json parses: ") + FString::Join(Errors, TEXT("; ")), Rue::SurfaceMaps::LoadFile(SurfaceMapsPath(), Maps, Errors)))
		{
			return;
		}
		TestEqual(TEXT("maps"), Maps.Num(), 5);
		const FRueCatalogParseResult Solar = Rue::Catalog::LoadDatasetFile(FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Data/Catalogs/solar_system.json")));
		if (!TestTrue(TEXT("solar system catalog"), Solar.Dataset.IsSet()))
		{
			return;
		}
		for (const FRueSurfaceMap& Map : Maps)
		{
			const FString Body = Map.BodyId.ToString();
			TestTrue(Body + TEXT(" is a body of the solar-system catalog"), Solar.Dataset->Objects.ContainsByPredicate([&Map](const FRueCelestialBodyRecord& R) { return R.Id == Map.BodyId; }));
			TestTrue(Body + TEXT(": public-domain source"), Map.License.Contains(TEXT("public domain")) && Map.SourceUrl.StartsWith(TEXT("https://")));
			TestTrue(Body + TEXT(": normalised convention"), Map.LongitudeAtLeftEdgeDeg == -180.0 && Map.bEastToRight);
			TestEqual(Body + TEXT(": classification"), static_cast<int32>(Map.Classification),
				static_cast<int32>(Body == TEXT("jupiter") ? ERueClassification::Approximate : ERueClassification::Observed));
			const UTexture2D* Texture = LoadObject<UTexture2D>(nullptr, *Map.TextureObjectPath());
			if (TestNotNull(Body + TEXT(": texture imported"), Texture))
			{
#if WITH_EDITORONLY_DATA
				TestTrue(Body + TEXT(": 4096 x 2048 source"), Texture->Source.GetSizeX() == 4096 && Texture->Source.GetSizeY() == 2048);
#endif
				TestTrue(Body + TEXT(": sRGB, U wraps, V clamps"), Texture->SRGB && Texture->AddressX == TA_Wrap && Texture->AddressY == TA_Clamp);
			}
		}
	});

	It(TEXT("rejects invalid surface-map entries"), [this]()
	{
		FString Text;
		FFileHelper::LoadFileToString(Text, *SurfaceMapsPath());
		Text.ReplaceInline(TEXT("\r\n"), TEXT("\n"));
		ParseFails(*this, Text, TEXT("\"schema\": \"rue.surface-maps\""), TEXT("\"schema\": \"rue.other\""), TEXT("$.schema"));
		ParseFails(*this, Text, TEXT("\"schemaVersion\": 1"), TEXT("\"schemaVersion\": 2"), TEXT("newer than supported"));
		ParseFails(*this, Text, TEXT("/Game/Generated/Textures/T_Map_Earth"), TEXT("/Game/Elsewhere/T_Map_Earth"), TEXT(".texture"));
		ParseFails(*this, Text, TEXT("\"bodyId\": \"moon\""), TEXT("\"bodyId\": \"earth\""), TEXT("at most one map"));
		ParseFails(*this, Text, TEXT("\"projection\": \"equirectangular\""), TEXT("\"projection\": \"mercator\""), TEXT(".projection"));
		ParseFails(*this, Text, TEXT("\"classification\": \"observed\""), TEXT("\"classification\": \"procedural\""), TEXT(".classification"));
		ParseFails(*this, Text, TEXT("\"longitudeAtLeftEdgeDeg\": -180.0"), TEXT("\"longitudeAtLeftEdgeDeg\": 999.0"), TEXT("longitudeAtLeftEdgeDeg"));
		ParseFails(*this, Text, TEXT("\"includesClouds\": false"), TEXT("\"includesClouds\": \"no\""), TEXT("includesClouds"));
	});

	It(TEXT("maps body-fixed directions to equirectangular coordinates like the body material"), [this]()
	{
		FRueSurfaceMap Map;
		auto Check = [this, &Map](const TCHAR* What, double Lat, double Lon, double U, double V)
		{
			const FVector2d Uv = Rue::SurfaceMaps::MapUv(Map, FromLatLonDeg(Lat, Lon));
			TestTrue(FString::Printf(TEXT("%s: (%.6f, %.6f), expected (%.6f, %.6f)"), What, Uv.X, Uv.Y, U, V),
				FMath::Abs(Uv.X - U) < 1.0e-9 && FMath::Abs(Uv.Y - V) < 1.0e-9);
		};
		Check(TEXT("lon 0 at the centre"), 0.0, 0.0, 0.5, 0.5);
		Check(TEXT("90 E three quarters across"), 0.0, 90.0, 0.75, 0.5);
		Check(TEXT("90 W one quarter across"), 0.0, -90.0, 0.25, 0.5);
		Check(TEXT("Greenwich latitude"), 51.4769, 0.0, 0.5, 0.5 - 51.4769 / 180.0);
		Check(TEXT("south pole at the bottom"), -90.0, 0.0, 0.5, 1.0);
		Map.LongitudeAtLeftEdgeDeg = 0.0; // a 0-360 east map
		Check(TEXT("0-360 map: 90 E a quarter across"), 0.0, 90.0, 0.25, 0.5);
		Map.bEastToRight = false;         // a west-longitude map with 0 at the left edge
		Check(TEXT("west map: 90 W a quarter across"), 0.0, -90.0, 0.25, 0.5);
	});

#if WITH_EDITORONLY_DATA
	It(TEXT("puts known features where the maps show them (sampled through the map coordinates)"), [this]()
	{
		TArray<FRueSurfaceMap> Maps;
		TArray<FString> Errors;
		if (!Rue::SurfaceMaps::LoadFile(SurfaceMapsPath(), Maps, Errors))
		{
			AddError(TEXT("surface maps"));
			return;
		}
		struct FFeature { const TCHAR* Body; const TCHAR* Dark; double DarkLat, DarkLon; const TCHAR* Bright; double BrightLat, BrightLon; };
		const FFeature Features[] = {
			{ TEXT("earth"), TEXT("Atlantic"), 0.0, -30.0, TEXT("Sahara"), 23.0, 10.0 },
			{ TEXT("earth"), TEXT("Pacific"), -20.0, -150.0, TEXT("Australian interior"), -25.0, 133.0 },
			{ TEXT("moon"), TEXT("Mare Crisium"), 17.0, 59.1, TEXT("highlands 30S 30E"), -30.0, 30.0 },
			{ TEXT("moon"), TEXT("Oceanus Procellarum"), 18.4, -57.4, TEXT("far-side highlands"), -20.0, 150.0 },
			{ TEXT("mars"), TEXT("Syrtis Major"), 8.4, 69.5, TEXT("Hellas floor"), -42.4, 70.5 },
			{ TEXT("mars"), TEXT("Acidalia Planitia"), 46.7, -22.0, TEXT("Arabia Terra"), 22.8, 5.0 },
		};
		for (const FFeature& Feature : Features)
		{
			const FRueSurfaceMap* Map = Maps.FindByPredicate([&Feature](const FRueSurfaceMap& M) { return M.BodyId.ToString() == Feature.Body; });
			const UTexture2D* Texture = Map ? LoadObject<UTexture2D>(nullptr, *Map->TextureObjectPath()) : nullptr;
			double Dark = 0.0, Bright = 0.0;
			if (!TestNotNull(TEXT("texture"), Texture) || !TestTrue(TEXT("source pixels readable"),
				SampleBrightness(*Texture, *Map, Feature.DarkLat, Feature.DarkLon, Dark) && SampleBrightness(*Texture, *Map, Feature.BrightLat, Feature.BrightLon, Bright)))
			{
				continue;
			}
			TestTrue(FString::Printf(TEXT("%s: %s (%.0f) darker than %s (%.0f)"), Feature.Body, Feature.Dark, Dark, Feature.Bright, Bright), Dark < 0.85 * Bright);
		}
	});
#endif
}

#endif
