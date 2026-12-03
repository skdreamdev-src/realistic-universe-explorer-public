#include "Tests/RueTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Astronomy/RueUnits.h"
#include "Catalog/RueCatalogParser.h"
#include "Core/RueUniverseSubsystem.h"
#include "Misc/Paths.h"
#include "Rendering/RueScaledSpace.h"
#include "Simulation/RueEphemeris.h"
#include "UI/RueFormat.h"
#include "UI/RueHUD.h"
#include "UI/RueInspectorModel.h"

using Rue::Tests::NearlyEqualRelative;
using Rue::Tests::ValueMessage;

BEGIN_DEFINE_SPEC(FRueScaledSpaceSpec, "RUE.Rendering.ScaledSpace", RUE_UNIT_TEST_FLAGS)
END_DEFINE_SPEC(FRueScaledSpaceSpec)

void FRueScaledSpaceSpec::Define()
{
	It(TEXT("is the identity inside the linear range and compresses beyond it"), [this]()
	{
		TestTrue(TEXT("1 km unchanged"), Rue::ScaledSpace::CompressDistanceM(1000.0) == 1000.0);
		TestTrue(TEXT("at the boundary"), Rue::ScaledSpace::CompressDistanceM(Rue::ScaledSpace::LinearRangeM) == Rue::ScaledSpace::LinearRangeM);
		TestTrue(TEXT("1 au compressed"), Rue::ScaledSpace::CompressDistanceM(Rue::Units::MetersPerAstronomicalUnit) < Rue::Units::MetersPerAstronomicalUnit / 100.0);
	});

	It(TEXT("is monotonic and continuous so depth order is preserved"), [this]()
	{
		double Previous = 0.0;
		for (double D = 1.0; D < 1.0e22; D *= 1.37)
		{
			const double C = Rue::ScaledSpace::CompressDistanceM(D);
			TestTrue(FString::Printf(TEXT("monotonic at %g m"), D), C > Previous);
			Previous = C;
		}
		const double R = Rue::ScaledSpace::LinearRangeM;
		TestTrue(TEXT("continuous at boundary"), NearlyEqualRelative(Rue::ScaledSpace::CompressDistanceM(R * (1 + 1e-9)), R, 1e-8));
	});

	It(TEXT("keeps the galaxy inside Unreal's float-safe range"), [this]()
	{
		const double GalaxyUU = Rue::ScaledSpace::CompressDistanceM(1.0e21) * 100.0;
		TestTrue(ValueMessage(TEXT("100,000 ly in uu"), GalaxyUU, 4.4e12), GalaxyUU < 4.4e12);
	});

	It(TEXT("preserves direction and true angular size of placed objects"), [this]()
	{
		const FVector3d Relative(3.0e11, -4.0e11, 1.2e11);
		const double RadiusM = 6.9911e7;
		const Rue::ScaledSpace::FPlacement Placement = Rue::ScaledSpace::Place(Relative);
		const FVector3d ExpectedDirection = Rue::ScaledSpace::DomainDirectionToUnreal(Relative.GetSafeNormal());
		TestTrue(TEXT("direction preserved (axis-converted)"), Placement.PositionUU.GetSafeNormal().Equals(ExpectedDirection, 1.0e-12));
		const double TrueAngle = RadiusM / Relative.Size();
		const double RenderedAngle = Rue::ScaledSpace::RenderRadiusUU(Placement, RadiusM) / Placement.PositionUU.Size();
		TestTrue(ValueMessage(TEXT("angular size"), RenderedAngle, TrueAngle), NearlyEqualRelative(RenderedAngle, TrueAngle, 1.0e-12));
	});

	It(TEXT("converts rotations consistently with the mirrored axes"), [this]()
	{
		const FQuat4d Domain(FVector3d(0.3, -0.5, 0.81).GetSafeNormal(), 1.1);
		const FVector3d V(1.0, 2.0, -0.5);
		const FVector3d RotatedThenConverted = Rue::ScaledSpace::DomainDirectionToUnreal(Domain.RotateVector(V));
		const FVector3d ConvertedThenRotated = Rue::ScaledSpace::DomainRotationToUnreal(Domain).RotateVector(Rue::ScaledSpace::DomainDirectionToUnreal(V));
		TestTrue(TEXT("S R v == R' S v"), RotatedThenConverted.Equals(ConvertedThenRotated, 1.0e-12));
	});
}

BEGIN_DEFINE_SPEC(FRueUiModelSpec, "RUE.UI", RUE_UNIT_TEST_FLAGS)
	FRueCatalog Catalog;
	FRueEphemeris Ephemeris;
	void Load()
	{
		if (Catalog.NumObjects() > 0)
		{
			return;
		}
		FRueCatalogParseResult Result = Rue::Catalog::LoadDatasetFile(FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("Data/Catalogs/solar_system.json")));
		TArray<FRueCatalogDiagnostic> Diagnostics;
		if (Result.Dataset.IsSet())
		{
			Catalog.AddDataset(MoveTemp(Result.Dataset.GetValue()), Diagnostics);
			Ephemeris.Build(Catalog);
		}
	}
END_DEFINE_SPEC(FRueUiModelSpec)

void FRueUiModelSpec::Define()
{
	BeforeEach([this]() { Load(); });

	It(TEXT("formats values with explicit units"), [this]()
	{
		TestEqual(TEXT("km"), Rue::Format::Distance(6.371e6), FString(TEXT("6,371 km")));
		TestEqual(TEXT("au"), Rue::Format::Distance(Rue::Units::MetersPerAstronomicalUnit), FString(TEXT("1.0000 au")));
		TestEqual(TEXT("ly"), Rue::Format::Distance(Rue::Units::MetersPerLightYear), FString(TEXT("1.000 ly")));
		TestEqual(TEXT("hours"), Rue::Format::Duration(86164.0905), FString(TEXT("23.9345 h")));
		TestEqual(TEXT("days"), Rue::Format::Duration(365.25 * 86400.0), FString(TEXT("365.250 d")));
		TestEqual(TEXT("scientific"), Rue::Format::Scientific(5.9722e24, TEXT("kg")), FString(TEXT("5.9722 × 10^24 kg")));
		TestEqual(TEXT("grouped"), Rue::Format::Grouped(1234567.0), FString(TEXT("1,234,567")));
		TestEqual(TEXT("slow speed in m/s"), Rue::Format::Speed(2.26), FString(TEXT("2.3 m/s")));
		TestEqual(TEXT("orbital speed in km/s"), Rue::Format::Speed(29784.7), FString(TEXT("29.785 km/s")));
	});

	It(TEXT("hides markers behind nearer bodies, including a body whose centre is behind the camera"), [this]()
	{
		// Standing on a surface: the ground fills the lower hemisphere (angular radius ~90 deg), its centre straight down.
		const FVector Down(0.0, 0.0, -1.0);
		TestTrue(TEXT("below the horizon is hidden"), Rue::Hud::IsOccluded(FVector(1.0, 0.0, -0.3), 1.0e11, Down, UE_DOUBLE_HALF_PI - 1.0e-3, 1.7e6));
		TestFalse(TEXT("above the horizon stays visible"), Rue::Hud::IsOccluded(FVector(1.0, 0.0, 0.3), 1.0e11, Down, UE_DOUBLE_HALF_PI - 1.0e-3, 1.7e6));
		TestFalse(TEXT("a farther body never occludes"), Rue::Hud::IsOccluded(FVector(0.0, 0.0, -1.0), 1.0e6, Down, 1.0, 1.7e6));
		TestTrue(TEXT("small disc in front"), Rue::Hud::IsOccluded(FVector(1.0, 0.001, 0.0), 1.0e12, FVector(1.0, 0.0, 0.0), 0.01, 1.0e9));
	});

	It(TEXT("ranks search results: ID, then name, then prefix, with parent context"), [this]()
	{
		TArray<FRueSearchResult> Results = Rue::Search::Run(Catalog, TEXT("earth"));
		TestTrue(TEXT("exact ID first"), !Results.IsEmpty() && Results[0].Id.ToString() == TEXT("earth") && Results[0].Score == 100);
		Results = Rue::Search::Run(Catalog, TEXT("MOON"));
		TestTrue(TEXT("case-insensitive name with parent"), !Results.IsEmpty() && Results[0].Name == TEXT("Moon") && Results[0].ParentName == TEXT("Earth"));
		Results = Rue::Search::Run(Catalog, TEXT("ju"));
		TestTrue(TEXT("prefix"), !Results.IsEmpty() && Results[0].Id.ToString() == TEXT("jupiter"));
		Results = Rue::Search::Run(Catalog, TEXT("gas-giant"));
		TestEqual(TEXT("tag search finds Jupiter and Saturn"), Results.Num(), 2);
		TestEqual(TEXT("no match"), Rue::Search::Run(Catalog, TEXT("vulcan")).Num(), 0);
		TestEqual(TEXT("empty query"), Rue::Search::Run(Catalog, TEXT("   ")).Num(), 0);
	});

	It(TEXT("builds an inspector with units, classification, provenance and caveats"), [this]()
	{
		FRueObjectId Earth;
		FRueObjectId::TryParse(TEXT("earth"), Earth);
		TArray<FRueBodyState> States;
		Ephemeris.Evaluate(849268800.0, States);
		const FRueInspectorModel Model = Rue::Inspector::Build(Ephemeris, States, Ephemeris.FindIndex(Earth), Catalog.FindDatasetContaining(Earth), 849268800.0);
		TestEqual(TEXT("title"), Model.Title, FString(TEXT("Earth")));
		FString All;
		for (const FRueInspectorSection& Section : Model.Sections)
		{
			for (const FRueInspectorRow& Row : Section.Rows)
			{
				All += Row.Label + TEXT("=") + Row.Value + TEXT(" [") + Row.Classification + TEXT("]\n");
			}
		}
		TestTrue(TEXT("stable ID"), All.Contains(TEXT("Stable ID=earth")));
		TestTrue(TEXT("parent"), All.Contains(TEXT("Parent=Sun (sol)")));
		TestTrue(TEXT("sidereal day"), All.Contains(TEXT("Sidereal rotation=23.9345 h")));
		// Against the orbit plane of 2026-11-30: 23.4358 deg (IAU 2006 mean obliquity of date); 23.439 is the J2000 value.
		// Checked with a tolerance: the computed 23.43579 deg lies 0.0003 deg above the rounding boundary of the shown "23.436°".
		const FRueInspectorRow* TiltRow = nullptr;
		for (const FRueInspectorSection& Section : Model.Sections)
		{
			for (const FRueInspectorRow& Row : Section.Rows)
			{
				if (Row.Label == TEXT("Axial tilt (to orbit)"))
				{
					TiltRow = &Row;
				}
			}
		}
		const double TiltDeg = TiltRow ? FCString::Atod(*TiltRow->Value) : 0.0;
		TestTrue(ValueMessage(TEXT("axial tilt (to orbit), deg"), TiltDeg, 23.4358), TiltRow != nullptr && FMath::Abs(TiltDeg - 23.4358) < 0.002);
		TestTrue(TEXT("mass labelled derived"), All.Contains(TEXT("[derived (GM/G)]")));
		TestTrue(TEXT("orbit source cited"), All.Contains(TEXT("Approximate Positions of the Planets")));
		TestTrue(TEXT("illustrative visuals disclosed"), Model.Notices.ContainsByPredicate([](const FString& N) { return N.Contains(TEXT("illustrative")); }));

		Ephemeris.Evaluate(-7.0e9, States);
		const FRueInspectorModel Old = Rue::Inspector::Build(Ephemeris, States, Ephemeris.FindIndex(Earth), nullptr, -7.0e9);
		TestTrue(TEXT("validity warning outside 1800-2050"), Old.Notices.ContainsByPredicate([](const FString& N) { return N.Contains(TEXT("validity")); }));
		TestEqual(TEXT("invalid index"), Rue::Inspector::Build(Ephemeris, States, -1, nullptr, 0.0).Title, FString(TEXT("No selection")));
	});
}

#endif
