// Audit fixes that span several parts of the program (the integration of the audit groups' work):
// - RUE.Audit.Eclipses.SunFromEarthOrbitAlone (unit, no game session): the eclipse source's Sun comes from Earth's orbit
//   alone, exactly the whole-catalog evaluation's, at a fraction of its cost, and searches that start at any time of day
//   find the same greatest instants (F103).
// - RUE.Audit.ValidityNotices.Inspector (unit): outside the stated spans the inspector says that the a, e, i rates
//   and the linear pole terms are held, and marks the axial tilt approximate (F98, F100).
// - RUE.Audit.OrbitLines.ShowAndHideOneBody (unit): the inspector's Show orbit / Hide orbit against the global toggle, kept
//   only in the star system they were made in (F120).
// - RUE.Runtime.AuditIntegrationScenario (Tools/test.ps1 -Runtime): in a game session, one body's orbit line shown while the
//   lines are off and hidden while they are on, until the toggle or a star-system switch, the inspector's bookmark of an
//   object it does not frame (F120), the orbit camera's zoom limit outside Jupiter's drawn ellipsoid (F28), and a pawn
//   message that names the key bound now (F74).

#include "Tests/RueTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Astronomy/RueUnits.h"
#include "Catalog/RueCatalog.h"
#include "Catalog/RueCatalogParser.h"
#include "Core/RueClockSubsystem.h"
#include "Core/RueSimulationClock.h"
#include "Core/RueUserSettings.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Exploration/RueExplorationSubsystem.h"
#include "Exploration/RueExplorerPawn.h"
#include "Exploration/RuePlayerController.h"
#include "HAL/PlatformTime.h"
#include "Misc/Paths.h"
#include "Rendering/RueSystemView.h"
#include "Save/RueExplorationState.h"
#include "Simulation/RueEclipses.h"
#include "Simulation/RueEphemeris.h"
#include "Simulation/RueEphemerisTable.h"
#include "Simulation/RueSimulationSubsystem.h"
#include "Tests/AutomationCommon.h"
#include "Tests/RueAuditScenarioHelpers.h"
#include "UI/RueInspectorModel.h"

using Rue::Tests::ValueMessage;

namespace
{
	/** Config/DefaultGame.ini ScenarioStartSecondsSinceJ2000 (2026-11-30). */
	constexpr double IntegrationStartS = 849268800.0;
	/** About 31,700 years after J2000: outside every orbit span (1800-2051) and every rotation span (years 0-4000). */
	constexpr double FarFutureS = 1.0e12;
	const TCHAR* IntegrationBookmarkPrefix = TEXT("Audit integration");

	FRueObjectId IntegrationId(const TCHAR* Text)
	{
		FRueObjectId Id;
		FRueObjectId::TryParse(Text, Id);
		return Id;
	}

	FString IntegrationContentFile(const TCHAR* Relative)
	{
		return FPaths::Combine(FPaths::ProjectContentDir(), Relative);
	}

	/** Adds Content/<Relative> to Catalog; false with the reason when it does not load. */
	bool IntegrationAddCatalog(FRueCatalog& Catalog, const TCHAR* Relative, FString& OutError)
	{
		FRueCatalogParseResult Result = Rue::Catalog::LoadDatasetFile(IntegrationContentFile(Relative));
		TArray<FRueCatalogDiagnostic> Diagnostics;
		if (!Result.Dataset.IsSet() || !Catalog.AddDataset(MoveTemp(Result.Dataset.GetValue()), Diagnostics))
		{
			OutError = FString::Printf(TEXT("%s failed to load"), Relative);
			return false;
		}
		return true;
	}

	/** The first inspector row whose label starts with Prefix, or nullptr. */
	const FRueInspectorRow* IntegrationRow(const FRueInspectorModel& Model, const TCHAR* Prefix)
	{
		for (const FRueInspectorSection& Section : Model.Sections)
		{
			for (const FRueInspectorRow& Row : Section.Rows)
			{
				if (Row.Label.StartsWith(Prefix, ESearchCase::CaseSensitive))
				{
					return &Row;
				}
			}
		}
		return nullptr;
	}

	/** The first notice that starts with Prefix, or an empty string. */
	FString IntegrationNotice(const FRueInspectorModel& Model, const TCHAR* Prefix)
	{
		const FString* Notice = Model.Notices.FindByPredicate([Prefix](const FString& Each) { return Each.StartsWith(Prefix, ESearchCase::CaseSensitive); });
		return Notice ? *Notice : FString();
	}
}

// F103: GetApparentPositions evaluated the whole catalog twice per call (Kepler orbits and IAU rotations of every body) to
// use Earth's position alone; the EVENTS tab's search makes thousands of these calls.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRueAuditIntegrationEclipseSunTest, "RUE.Audit.Eclipses.SunFromEarthOrbitAlone", RUE_UNIT_TEST_FLAGS)

bool FRueAuditIntegrationEclipseSunTest::RunTest(const FString& Parameters)
{
	FRueCatalog Catalog;
	FRueEphemerisTable MoonTable;
	FString Error;
	if (!TestTrue(TEXT("solar system and Moon table load ") + Error, IntegrationAddCatalog(Catalog, TEXT("Data/Catalogs/solar_system.json"), Error)
		&& MoonTable.LoadFile(IntegrationContentFile(TEXT("Data/Ephemerides/moon_geocentric_1950_2050.json")), &Error)))
	{
		return false;
	}
	FRueEphemeris Ephemeris;
	Ephemeris.Build(Catalog);
	FRueEclipseSource Source;
	if (!TestTrue(TEXT("eclipse source ") + Error, Source.Initialize(Ephemeris, MoonTable, &Error)))
	{
		return false;
	}
	const int32 Earth = Ephemeris.FindIndex(Source.GetPlanetId());
	if (!TestTrue(TEXT("Earth in the ephemeris"), Earth != INDEX_NONE))
	{
		return false;
	}

	// The path before F103: the whole catalog evaluated at T, then at T minus the Sun's light time.
	TArray<FRueBodyState> States;
	auto WholeCatalogSunM = [&Ephemeris, &States, Earth](double TimeS)
	{
		Ephemeris.Evaluate(TimeS, States);
		const double LightTimeS = States[Earth].PositionM.Size() / Rue::Units::SpeedOfLightMetersPerSecond;
		Ephemeris.Evaluate(TimeS - LightTimeS, States);
		return -States[Earth].PositionM;
	};
	// Inside the source's span (the Moon table, 1950-01-01 to 2050-01-01 TDB, less a day at each end), where positions
	// exist: the span's ends, 1968, J2000.0, 2020, 2026 and 2047.
	const double Times[] = { Source.GetValidFromSecondsSinceJ2000(), -1.0e9, 0.0, 6.43e8, IntegrationStartS, 1.5e9, Source.GetValidToSecondsSinceJ2000() };
	for (const double TimeS : Times)
	{
		FVector3d SunM = FVector3d::ZeroVector;
		FVector3d MoonM = FVector3d::ZeroVector;
		TestTrue(FString::Printf(TEXT("positions at %.0f s"), TimeS), Source.GetApparentPositions(TimeS, SunM, MoonM));
		const FVector3d ExpectedM = WholeCatalogSunM(TimeS);
		TestTrue(ValueMessage(*FString::Printf(TEXT("Sun at %.0f s, the same as the whole-catalog evaluation (m)"), TimeS), SunM, ExpectedM), SunM == ExpectedM);
	}

	// Cost: the same calls over two months of hours, best of three rounds, against the old path with the same Moon work.
	constexpr int32 Calls = 1500;
	double BestSourceS = TNumericLimits<double>::Max();
	double BestWholeCatalogS = TNumericLimits<double>::Max();
	FVector3d Sink = FVector3d::ZeroVector; // used below, so neither loop can be optimised away
	for (int32 Round = 0; Round < 3; ++Round)
	{
		double StartS = FPlatformTime::Seconds();
		for (int32 Call = 0; Call < Calls; ++Call)
		{
			FVector3d SunM = FVector3d::ZeroVector;
			FVector3d MoonM = FVector3d::ZeroVector;
			Source.GetApparentPositions(IntegrationStartS + Call * 3600.0, SunM, MoonM);
			Sink += SunM + MoonM;
		}
		BestSourceS = FMath::Min(BestSourceS, FPlatformTime::Seconds() - StartS);
		StartS = FPlatformTime::Seconds();
		for (int32 Call = 0; Call < Calls; ++Call)
		{
			const double TimeS = IntegrationStartS + Call * 3600.0;
			FVector3d MoonM = FVector3d::ZeroVector;
			FVector3d MoonVelocityMPerS = FVector3d::ZeroVector;
			MoonTable.Evaluate(TimeS, MoonM, MoonVelocityMPerS);
			MoonTable.Evaluate(TimeS - MoonM.Size() / Rue::Units::SpeedOfLightMetersPerSecond, MoonM, MoonVelocityMPerS);
			Sink += WholeCatalogSunM(TimeS) + MoonM;
		}
		BestWholeCatalogS = FMath::Min(BestWholeCatalogS, FPlatformTime::Seconds() - StartS);
	}
	const double SearchStartS = FPlatformTime::Seconds();
	const TArray<FRueEclipse> FourYears = Source.Find(IntegrationStartS - 365.25 * 86400.0, IntegrationStartS + 3.0 * 365.25 * 86400.0);
	const double SearchS = FPlatformTime::Seconds() - SearchStartS;
	AddInfo(FString::Printf(TEXT("%d calls: %.2f ms (Earth's orbit) against %.2f ms (whole catalog); the EVENTS window's 4-year search: %d eclipses in %.1f ms"),
		Calls, BestSourceS * 1000.0, BestWholeCatalogS * 1000.0, FourYears.Num(), SearchS * 1000.0));
	TestFalse(TEXT("finite positions"), Sink.ContainsNaN());
	TestTrue(TEXT("at least 4 times cheaper than evaluating the whole catalog"), BestWholeCatalogS > 4.0 * BestSourceS);
	TestTrue(TEXT("the 4-year window holds eclipses"), FourYears.Num() >= 6);

	// Every search samples the whole days from J2000.0: a window that starts at another time of day (rue.Eclipses searches
	// from the clock's time) finds the same greatest instants, the keys of the cached ground circumstances. Before, the grid
	// started a day before each window's start and the instants differed by fractions of a second.
	const TArray<FRueEclipse> OtherHours = Source.Find(IntegrationStartS - 365.25 * 86400.0 + 0.37 * 86400.0, IntegrationStartS + 3.0 * 365.25 * 86400.0 - 0.21 * 86400.0);
	int32 Matched = 0;
	bool bSameInstants = true;
	for (const FRueEclipse& Eclipse : OtherHours)
	{
		const FRueEclipse* Same = FourYears.FindByPredicate([&Eclipse](const FRueEclipse& Each)
		{
			return Each.Kind == Eclipse.Kind && FMath::Abs(Each.GreatestSecondsSinceJ2000 - Eclipse.GreatestSecondsSinceJ2000) < 3600.0;
		});
		Matched += Same ? 1 : 0;
		bSameInstants &= Same != nullptr && Same->GreatestSecondsSinceJ2000 == Eclipse.GreatestSecondsSinceJ2000;
	}
	TestTrue(FString::Printf(TEXT("a window starting at other times of day finds the same greatest instants (%d of %d eclipses matched)"), Matched, OtherHours.Num()),
		Matched >= 6 && Matched == OtherHours.Num() && bSameInstants);
	return true;
}

// F98, F100: past the orbit span the a, e and i rates are held at its edge, past the rotation span the linear pole terms
// are; the inspector says so, and the axial tilt (a held pole against a moving orbit plane) is tagged approximate.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRueAuditIntegrationValidityNoticesTest, "RUE.Audit.ValidityNotices.Inspector", RUE_UNIT_TEST_FLAGS)

bool FRueAuditIntegrationValidityNoticesTest::RunTest(const FString& Parameters)
{
	FRueCatalog Catalog;
	FString Error;
	if (!TestTrue(TEXT("solar system loads ") + Error, IntegrationAddCatalog(Catalog, TEXT("Data/Catalogs/solar_system.json"), Error)))
	{
		return false;
	}
	FRueEphemeris Ephemeris;
	Ephemeris.Build(Catalog);
	auto Inspect = [&Ephemeris](const TCHAR* Body, double TimeS)
	{
		TArray<FRueBodyState> States;
		Ephemeris.Evaluate(TimeS, States);
		return Rue::Inspector::Build(Ephemeris, States, Ephemeris.FindIndex(IntegrationId(Body)), nullptr, TimeS);
	};
	const TCHAR* OrbitNotice = TEXT("Simulation time is outside the orbit model's stated validity range");
	const TCHAR* RotationNotice = TEXT("Simulation time is outside the rotation model's validity range");
	const TCHAR* ShapeHeld = TEXT("size, shape and inclination stay at their values at the range's edge");
	const TCHAR* Tilt = TEXT("Axial tilt (to orbit)");

	// Earth in 2026: inside both spans.
	const FRueInspectorModel EarthNow = Inspect(TEXT("earth"), IntegrationStartS);
	TestTrue(TEXT("Earth 2026: no orbit notice"), IntegrationNotice(EarthNow, OrbitNotice).IsEmpty());
	TestTrue(TEXT("Earth 2026: no rotation notice"), IntegrationNotice(EarthNow, RotationNotice).IsEmpty());
	const FRueInspectorRow* EarthNowTilt = IntegrationRow(EarthNow, Tilt);
	TestTrue(TEXT("Earth 2026: tilt derived"), EarthNowTilt && EarthNowTilt->Classification == TEXT("derived"));

	// Earth 31,700 years on: outside both. The pole is held at the year 4000, so the tilt stays near 23.4 deg (the linear
	// pole terms alone would have tipped it to about 156 deg).
	const FRueInspectorModel EarthFar = Inspect(TEXT("earth"), FarFutureS);
	TestTrue(TEXT("Earth +31.7 kyr: the orbit notice says a, e and i are held"), IntegrationNotice(EarthFar, OrbitNotice).Contains(ShapeHeld));
	TestFalse(TEXT("Earth +31.7 kyr: rotation notice"), IntegrationNotice(EarthFar, RotationNotice).IsEmpty());
	const FRueInspectorRow* EarthFarTilt = IntegrationRow(EarthFar, Tilt);
	const double EarthFarTiltDeg = EarthFarTilt ? FCString::Atod(*EarthFarTilt->Value) : 0.0;
	TestTrue(TEXT("Earth +31.7 kyr: tilt approximate"), EarthFarTilt && EarthFarTilt->Classification == TEXT("approximate"));
	TestTrue(ValueMessage(TEXT("Earth +31.7 kyr: tilt (deg)"), EarthFarTiltDeg, 23.47), EarthFarTiltDeg > 23.0 && EarthFarTiltDeg < 24.0);

	// Venus: a constant pole (no rotation span, never a rotation notice), an orbit with a, e, i rates.
	const FRueInspectorModel VenusFar = Inspect(TEXT("venus"), FarFutureS);
	TestTrue(TEXT("Venus +31.7 kyr: no rotation notice (constant pole)"), IntegrationNotice(VenusFar, RotationNotice).IsEmpty());
	TestTrue(TEXT("Venus +31.7 kyr: the orbit notice says a, e and i are held"), IntegrationNotice(VenusFar, OrbitNotice).Contains(ShapeHeld));
	const FRueInspectorRow* VenusFarTilt = IntegrationRow(VenusFar, Tilt);
	TestTrue(TEXT("Venus +31.7 kyr: tilt approximate (orbit plane outside its span)"), VenusFarTilt && VenusFarTilt->Classification == TEXT("approximate"));

	// The Moon's elements have no a, e, i rates: the short orbit notice; its pole has linear terms: the rotation notice.
	const FRueInspectorModel MoonFar = Inspect(TEXT("moon"), FarFutureS);
	const FString MoonOrbitNotice = IntegrationNotice(MoonFar, OrbitNotice);
	TestTrue(TEXT("Moon +31.7 kyr: orbit notice without the a, e, i hold"), !MoonOrbitNotice.IsEmpty() && !MoonOrbitNotice.Contains(ShapeHeld));
	TestFalse(TEXT("Moon +31.7 kyr: rotation notice"), IntegrationNotice(MoonFar, RotationNotice).IsEmpty());
	return true;
}

// F120: Show orbit / Hide orbit set one body's line against the orbit-line toggle (O), which forgets them, in the star
// system they were made in (the active catalog's revision).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRueAuditIntegrationOrbitLinesTest, "RUE.Audit.OrbitLines.ShowAndHideOneBody", RUE_UNIT_TEST_FLAGS)

bool FRueAuditIntegrationOrbitLinesTest::RunTest(const FString& Parameters)
{
	const FRueObjectId Mars = IntegrationId(TEXT("mars"));
	const FRueObjectId Venus = IntegrationId(TEXT("venus"));
	constexpr uint32 SolRevision = 7; // a catalog revision
	FRueOrbitLineChoices Choices;
	// Lines off: Show orbit draws that body's line alone; Hide orbit takes it away again.
	TestFalse(TEXT("lines off: Mars not drawn"), Choices.IsShown(Mars, false, SolRevision));
	Choices.Toggle(Mars, false, SolRevision);
	TestTrue(TEXT("lines off, Show orbit on Mars: Mars drawn"), Choices.IsShown(Mars, false, SolRevision));
	TestFalse(TEXT("lines off, Show orbit on Mars: Venus still not drawn"), Choices.IsShown(Venus, false, SolRevision));
	Choices.Toggle(Mars, false, SolRevision);
	TestFalse(TEXT("lines off, Hide orbit on Mars: Mars not drawn"), Choices.IsShown(Mars, false, SolRevision));
	TestEqual(TEXT("a choice equal to the toggle's state is not kept"), Choices.Num(), 0);
	// Lines on: Hide orbit takes one line out.
	Choices.Toggle(Venus, true, SolRevision);
	TestFalse(TEXT("lines on, Hide orbit on Venus: Venus not drawn"), Choices.IsShown(Venus, true, SolRevision));
	TestTrue(TEXT("lines on, Hide orbit on Venus: Mars drawn"), Choices.IsShown(Mars, true, SolRevision));
	// The global toggle forgets every choice: all lines follow it again.
	Choices.Reset();
	TestTrue(TEXT("after the toggle: Venus drawn with the lines on"), Choices.IsShown(Venus, true, SolRevision));
	TestFalse(TEXT("after the toggle: Venus not drawn with the lines off"), Choices.IsShown(Venus, false, SolRevision));
	// A star-system switch (a new catalog revision, also when the solar system is loaded again) forgets them too: Venus,
	// hidden before a visit elsewhere, is drawn on return.
	Choices.Toggle(Venus, true, SolRevision);
	constexpr uint32 ReloadedRevision = SolRevision + 3;
	TestTrue(TEXT("Hide orbit on Venus, then the system reloaded: Venus drawn"), !Choices.IsShown(Venus, true, SolRevision) && Choices.IsShown(Venus, true, ReloadedRevision));
	Choices.Toggle(Mars, true, ReloadedRevision);
	TestEqual(TEXT("a choice in the reloaded system drops the earlier ones"), Choices.Num(), 1);
	TestTrue(TEXT("... and applies there: Mars hidden, Venus drawn"), !Choices.IsShown(Mars, true, ReloadedRevision) && Choices.IsShown(Venus, true, ReloadedRevision));
	return true;
}

namespace
{
	struct FIntegrationContext
	{
		UWorld* World = nullptr;
		ARuePlayerController* Controller = nullptr;
		ARueExplorerPawn* Pawn = nullptr;
		ARueSystemView* SystemView = nullptr;
		URueSimulationSubsystem* Simulation = nullptr;
		URueExplorationSubsystem* Exploration = nullptr;
		URueClockSubsystem* Clock = nullptr;
		URueUserSettingsSubsystem* Settings = nullptr;

		static FIntegrationContext Get()
		{
			FIntegrationContext Context;
			Context.World = Rue::Tests::RuntimeScenarioWorld();
			if (Context.World)
			{
				Context.Controller = Cast<ARuePlayerController>(Context.World->GetFirstPlayerController());
				Context.Pawn = Context.Controller ? Context.Controller->GetExplorerPawn() : nullptr;
				Context.SystemView = Context.Controller ? Context.Controller->GetSystemView() : nullptr;
				Context.Simulation = Context.World->GetSubsystem<URueSimulationSubsystem>();
				Context.Exploration = Context.World->GetSubsystem<URueExplorationSubsystem>();
				Context.Clock = Context.World->GetSubsystem<URueClockSubsystem>();
				UGameInstance* GameInstance = Context.World->GetGameInstance();
				Context.Settings = GameInstance ? GameInstance->GetSubsystem<URueUserSettingsSubsystem>() : nullptr;
			}
			return Context;
		}

		bool IsValid() const { return Controller && Pawn && SystemView && Simulation && Exploration && Clock && Settings; }

		bool DrewOrbitOf(const TCHAR* Body) const { return SystemView->GetOrbitLinesDrawn().Contains(IntegrationId(Body)); }
	};

	struct FIntegrationState
	{
		double WaitedS = 0.0;
		/** The clock and the orbit-line toggle as the scenario found them; put back at its end. */
		double StartTimeS = 0.0;
		double StartRate = 1.0;
		bool bStartPaused = false;
		bool bStartOrbitsVisible = true;
		/** Orbit lines drawn while every line is on. */
		int32 AllOrbitLines = 0;
		int32 JupiterBookmark = INDEX_NONE;
		double JupiterBookmarkDistanceM = 0.0;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRueAuditIntegrationScenarioTest, "RUE.Runtime.AuditIntegrationScenario",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FRueAuditIntegrationScenarioTest::RunTest(const FString& Parameters)
{
	const FIntegrationContext Context = FIntegrationContext::Get();
	if (!TestTrue(TEXT("game world, controller, pawn, system view and subsystems"), Context.IsValid()))
	{
		return false;
	}
	if (!TestTrue(TEXT("scratch user settings (defaults), not the user's file"), Rue::Tests::BeginRuntimeScenario(TEXT("auditintegration"))))
	{
		return false;
	}
	FAutomationTestBase* Test = this;
	const TSharedRef<FIntegrationState> State = MakeShared<FIntegrationState>();
	State->StartTimeS = Context.Clock->GetClock().GetSecondsSinceJ2000();
	State->StartRate = Context.Clock->GetClock().GetRate();
	State->bStartPaused = Context.Clock->GetClock().IsPaused();
	State->bStartOrbitsVisible = Context.Controller->AreOrbitsVisible();

	// 0) A known start: the solar system, the opening view of Earth, time paused, every orbit line on.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FIntegrationContext C = FIntegrationContext::Get();
		if (!Test->TestTrue(TEXT("game session"), C.IsValid()))
		{
			return true;
		}
		State->WaitedS += C.World->GetDeltaSeconds();
		if (!C.Controller->HasInitialView() && State->WaitedS < 30.0)
		{
			return false;
		}
		Test->TestTrue(TEXT("start in the solar system"), C.Controller->ReturnToSol());
		C.Clock->ApplyControl(TEXT("AuditIntegrationPause"), [](FRueSimulationClock& Clock) { Clock.Pause(); return ERueClockResult::Ok; });
		if (!C.Controller->AreOrbitsVisible())
		{
			C.Controller->ToggleOrbits();
		}
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(0.5f)); // the system view places the reloaded bodies and draws the lines

	// 1) F120: with every line on, then off, Show orbit on Mars draws Mars's line alone.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FIntegrationContext C = FIntegrationContext::Get();
		if (!Test->TestTrue(TEXT("game session"), C.IsValid()))
		{
			return true;
		}
		State->AllOrbitLines = C.SystemView->GetOrbitLinesDrawn().Num();
		Test->AddInfo(FString::Printf(TEXT("orbit lines with every line on: %d"), State->AllOrbitLines));
		Test->TestTrue(TEXT("every planet's line is drawn while the lines are on"), State->AllOrbitLines >= 8 && C.DrewOrbitOf(TEXT("mars")) && C.DrewOrbitOf(TEXT("venus")));
		C.Controller->ToggleOrbits(); // off
		C.Controller->ToggleOrbitOf(IntegrationId(TEXT("mars")));
		Test->TestTrue(TEXT("lines off, Show orbit on Mars: Mars's line counts as shown"), C.Controller->IsOrbitShown(IntegrationId(TEXT("mars"))));
		Test->TestFalse(TEXT("lines off: Venus's line is not shown"), C.Controller->IsOrbitShown(IntegrationId(TEXT("venus"))));
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(0.3f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test]()
	{
		const FIntegrationContext C = FIntegrationContext::Get();
		if (!Test->TestTrue(TEXT("game session"), C.IsValid()))
		{
			return true;
		}
		Test->TestTrue(FString::Printf(TEXT("lines off, Show orbit on Mars: Mars's line is the only one drawn (%d drawn)"), C.SystemView->GetOrbitLinesDrawn().Num()),
			C.SystemView->GetOrbitLinesDrawn().Num() == 1 && C.DrewOrbitOf(TEXT("mars")));
		C.Controller->ToggleOrbitOf(IntegrationId(TEXT("mars"))); // Hide orbit
		C.Controller->ToggleOrbits(); // every line on again
		C.Controller->ToggleOrbitOf(IntegrationId(TEXT("venus"))); // Hide orbit on Venus alone
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(0.3f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FIntegrationContext C = FIntegrationContext::Get();
		if (!Test->TestTrue(TEXT("game session"), C.IsValid()))
		{
			return true;
		}
		Test->TestTrue(FString::Printf(TEXT("lines on, Hide orbit on Venus: every line but Venus's (%d of %d)"), C.SystemView->GetOrbitLinesDrawn().Num(), State->AllOrbitLines),
			C.SystemView->GetOrbitLinesDrawn().Num() == State->AllOrbitLines - 1 && !C.DrewOrbitOf(TEXT("venus")) && C.DrewOrbitOf(TEXT("mars")));
		C.Controller->ToggleOrbits(); // off: the toggle forgets Venus's choice
		C.Controller->ToggleOrbits(); // on
		Test->TestTrue(TEXT("the orbit-line toggle forgets the inspector's choices"), C.Controller->IsOrbitShown(IntegrationId(TEXT("venus"))));
		// So does a star-system switch: Venus hidden again, then the solar system loaded again (Sol, as on a return from
		// another system), and its line is drawn.
		C.Controller->ToggleOrbitOf(IntegrationId(TEXT("venus")));
		const bool bVenusHidden = !C.Controller->IsOrbitShown(IntegrationId(TEXT("venus")));
		Test->TestTrue(TEXT("a star-system switch forgets the inspector's choices (Hide orbit on Venus, then Sol)"),
			bVenusHidden && C.Controller->ReturnToSol() && C.Controller->IsOrbitShown(IntegrationId(TEXT("venus"))));
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(0.5f)); // the system view places the reloaded bodies and draws the lines

	// 2) F120: the inspector's bookmark of a body it does not frame: anchored to that body, named after it, the camera stays.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FIntegrationContext C = FIntegrationContext::Get();
		if (!Test->TestTrue(TEXT("game session"), C.IsValid()))
		{
			return true;
		}
		Test->TestEqual(TEXT("every line is drawn again, Venus's included (the reloaded system forgot Hide orbit)"), C.SystemView->GetOrbitLinesDrawn().Num(), State->AllOrbitLines);
		const FRueObjectId Jupiter = IntegrationId(TEXT("jupiter"));
		const FString FocusBefore = C.Pawn->GetFocusId().ToString();
		const FVector3d CameraBeforeM = C.Pawn->GetCameraPositionM();
		Test->TestTrue(TEXT("Jupiter selected, not focused"), C.Controller->SelectObject(Jupiter) && FocusBefore != TEXT("jupiter"));
		State->JupiterBookmark = C.Controller->BookmarkObject(Jupiter, FString(IntegrationBookmarkPrefix) + TEXT(" Jupiter"));
		if (!Test->TestTrue(TEXT("bookmark of Jupiter added"), C.Exploration->GetLog().Bookmarks.IsValidIndex(State->JupiterBookmark)))
		{
			return true;
		}
		const FRueSavedView& View = C.Exploration->GetLog().Bookmarks[State->JupiterBookmark].View;
		State->JupiterBookmarkDistanceM = View.OrbitDistanceM;
		const int32 JupiterIndex = C.Simulation->GetEphemeris().FindIndex(Jupiter);
		const double JupiterMeanRadiusM = JupiterIndex != INDEX_NONE ? C.Simulation->GetEphemeris().GetRecord(JupiterIndex).MeanRadiusM.Get(0.0) : 0.0;
		Test->TestEqual(TEXT("the bookmark is anchored to Jupiter"), View.AnchorId.ToString(), FString(TEXT("jupiter")));
		Test->TestTrue(TEXT("an orbit view"), View.Mode == ERueSavedViewMode::Orbit);
		Test->TestTrue(ValueMessage(TEXT("at the distance Focus stops at, 4 mean radii (m)"), View.OrbitDistanceM, 4.0 * JupiterMeanRadiusM),
			JupiterMeanRadiusM > 0.0 && Rue::Tests::NearlyEqualRelative(View.OrbitDistanceM, 4.0 * JupiterMeanRadiusM, 1.0e-12));
		Test->TestEqual(TEXT("the camera keeps its focus"), C.Pawn->GetFocusId().ToString(), FocusBefore);
		Test->TestTrue(TEXT("the camera did not move"), C.Pawn->GetCameraPositionM() == CameraBeforeM);
		// The focus itself: exactly the current view.
		const int32 FocusBookmark = C.Controller->BookmarkObject(C.Pawn->GetFocusId(), FString(IntegrationBookmarkPrefix) + TEXT(" focus"));
		Test->TestTrue(TEXT("a bookmark of the focus keeps the current orbit"), C.Exploration->GetLog().Bookmarks.IsValidIndex(FocusBookmark)
			&& Rue::Tests::NearlyEqualRelative(C.Exploration->GetLog().Bookmarks[FocusBookmark].View.OrbitDistanceM, C.Pawn->GetOrbitDistanceM(), 1.0e-12));
		C.Controller->GoToBookmark(State->JupiterBookmark);
		Test->TestEqual(TEXT("going to the bookmark orbits Jupiter"), C.Pawn->GetFocusId().ToString(), FString(TEXT("jupiter")));
		Test->TestTrue(TEXT("... at the bookmarked distance"), Rue::Tests::NearlyEqualRelative(C.Pawn->GetOrbitDistanceM(), State->JupiterBookmarkDistanceM, 1.0e-12));

		// 3) F28: zoomed in as far as the wheel goes over Jupiter's equator, the orbit camera stays outside the drawn
		//    ellipsoid (the globe is single-sided: from inside it, nothing of Jupiter was drawn).
		const FRueRadii* Radii = JupiterIndex != INDEX_NONE && C.Simulation->GetEphemeris().GetRecord(JupiterIndex).Radii.IsSet()
			? &C.Simulation->GetEphemeris().GetRecord(JupiterIndex).Radii.GetValue() : nullptr;
		if (!Test->TestTrue(TEXT("Jupiter's radii"), Radii != nullptr))
		{
			return true;
		}
		C.Pawn->SnapToFocus(Jupiter, 4.0 * JupiterMeanRadiusM, 0.0, 0.0);
		C.Pawn->AddZoomInput(50.0f);
		const double LargestSemiAxisM = FMath::Max3(Radii->EquatorialAM, Radii->EquatorialBM, Radii->PolarM);
		Test->TestTrue(ValueMessage(TEXT("zoom limit: 1.02 x the largest semi-axis (m)"), C.Pawn->GetOrbitDistanceM(), 1.02 * LargestSemiAxisM),
			Rue::Tests::NearlyEqualRelative(C.Pawn->GetOrbitDistanceM(), 1.02 * LargestSemiAxisM, 1.0e-12));
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(0.3f)); // the camera is placed and the system view decides on the patch
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test]()
	{
		const FIntegrationContext C = FIntegrationContext::Get();
		if (!Test->TestTrue(TEXT("game session"), C.IsValid()))
		{
			return true;
		}
		const FRueObjectId Jupiter = IntegrationId(TEXT("jupiter"));
		const FRueBodyState* JupiterState = C.Simulation->FindState(Jupiter);
		const int32 JupiterIndex = C.Simulation->GetEphemeris().FindIndex(Jupiter);
		if (!Test->TestTrue(TEXT("Jupiter placed"), JupiterState && JupiterIndex != INDEX_NONE && C.Simulation->GetEphemeris().GetRecord(JupiterIndex).Radii.IsSet()))
		{
			return true;
		}
		const double EquatorialM = C.Simulation->GetEphemeris().GetRecord(JupiterIndex).Radii->EquatorialAM;
		const double FromCentreM = (C.Pawn->GetCameraPositionM() - JupiterState->PositionM).Size();
		Test->TestTrue(ValueMessage(TEXT("the camera is outside Jupiter's drawn equator (m from its centre)"), FromCentreM, EquatorialM), FromCentreM > EquatorialM);
		Test->TestEqual(TEXT("the cloud-top globe is drawn, not the near-surface patch"), C.SystemView->GetSurfacePatchBodyIndex(), static_cast<int32>(INDEX_NONE));

		// 4) F74: a pawn message names the key bound now, not the default.
		Test->TestTrue(TEXT("Ship rebound to K"), C.Controller->RebindKey(TEXT("ToggleShip"), EKeys::K).IsEmpty());
		const FString Message = C.Pawn->ToggleLanding(); // not in the ship
		Test->TestEqual(TEXT("landing without the ship names the ship's key now"), Message, FString(TEXT("Landing needs the ship (K).")));
		FRueUserSettings Defaults = C.Settings->Get();
		Defaults.ResetKeyBindings();
		C.Settings->Set(Defaults);
		C.Controller->ApplyUserSettings();
		Test->TestEqual(TEXT("default keys: the message names V again"), C.Pawn->ToggleLanding(), FString(TEXT("Landing needs the ship (V).")));
		return true;
	}));

	// Clean up for the following runtime scenarios: no test bookmarks, the orbit lines, the solar system and the clock as
	// this scenario found them.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FIntegrationContext C = FIntegrationContext::Get();
		if (C.IsValid())
		{
			for (int32 Index = C.Exploration->GetLog().Bookmarks.Num() - 1; Index >= 0; --Index)
			{
				if (C.Exploration->GetLog().Bookmarks[Index].Name.StartsWith(IntegrationBookmarkPrefix))
				{
					C.Controller->RemoveBookmark(Index);
				}
			}
			if (C.Controller->AreOrbitsVisible() != State->bStartOrbitsVisible)
			{
				C.Controller->ToggleOrbits();
			}
			Test->TestTrue(TEXT("back to Sol"), C.Controller->ReturnToSol());
			const double RestoreTimeS = State->StartTimeS;
			const double RestoreRate = State->StartRate;
			const bool bRestorePaused = State->bStartPaused;
			C.Clock->ApplyControl(TEXT("AuditIntegrationRestoreClock"), [RestoreTimeS, RestoreRate, bRestorePaused](FRueSimulationClock& Clock)
			{
				bRestorePaused ? Clock.Pause() : Clock.Resume();
				const ERueClockResult RateResult = Clock.SetRate(RestoreRate);
				const ERueClockResult TimeResult = Clock.SetSecondsSinceJ2000(RestoreTimeS);
				return RateResult != ERueClockResult::Ok ? RateResult : TimeResult;
			});
		}
		Rue::Tests::EndRuntimeScenario(TEXT("auditintegration"));
		return true;
	}));
	return true;
}

#endif
