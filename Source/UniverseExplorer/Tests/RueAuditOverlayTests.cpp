// Audit regression tests for the main overlay and the search box: the EVENTS tab's eclipse search spread over frames
// (F103) and its relative dates (F104), search by designation (F116) and of procedural galaxy stars (F117), object-list
// clicks (F71) and Escape during key capture (F26), the last also on the overlay widget itself. No game session.

#include "Tests/RueTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Astronomy/RueGalacticFrame.h"
#include "Catalog/RueCatalog.h"
#include "Catalog/RueCatalogParser.h"
#include "Core/RueUniverseSubsystem.h"
#include "Core/RueUserSettings.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformTime.h"
#include "Misc/DateTime.h"
#include "Misc/Paths.h"
#include "Procedural/RueGalaxyModel.h"
#include "Procedural/RueGenerationProfile.h"
#include "Simulation/RueEclipses.h"
#include "Simulation/RueEphemeris.h"
#include "Simulation/RueEphemerisTable.h"
#include "UI/SRueMainOverlay.h"
#include "Widgets/DeclarativeSyntaxSupport.h"

using Rue::Tests::ValueMessage;

namespace
{
	/** 2026-11-30 00:00 TDB, the scenario start (Config/DefaultGame.ini). */
	constexpr double AuditScenarioStartS = 849268800.0;
	constexpr double AuditDayS = 86400.0;
	constexpr double AuditYearS = 365.25 * AuditDayS;

	FString AuditContentFile(const TCHAR* Relative)
	{
		return FPaths::Combine(FPaths::ProjectContentDir(), Relative);
	}

	FRueObjectId AuditId(const TCHAR* Text)
	{
		FRueObjectId Id;
		FRueObjectId::TryParse(Text, Id);
		return Id;
	}

	/** TDB seconds since J2000 for a TT calendar date at 0 h (TT = TDB to < 2 ms). */
	double AuditTtSeconds(int32 Year, int32 Month, int32 Day)
	{
		return (FDateTime(Year, Month, Day) - FDateTime(2000, 1, 1, 12, 0, 0)).GetTotalSeconds();
	}

	/** Adds one catalog file; false with the reason when it does not load. */
	bool AuditAddCatalog(FRueCatalog& Catalog, const TCHAR* Relative, FString& OutError)
	{
		FRueCatalogParseResult Result = Rue::Catalog::LoadDatasetFile(AuditContentFile(Relative));
		TArray<FRueCatalogDiagnostic> Diagnostics;
		if (!Result.Dataset.IsSet() || !Catalog.AddDataset(MoveTemp(Result.Dataset.GetValue()), Diagnostics))
		{
			OutError = FString::Printf(TEXT("%s failed to load"), Relative);
			return false;
		}
		return true;
	}

	/** The procedural Milky Way as the universe subsystem builds it (frame from the home galaxy's record). */
	bool AuditLoadGalaxyModel(FAutomationTestBase& Test, const FRueCatalog& GalaxyCatalog, FRueGalaxyModel& OutModel)
	{
		FRueGalaxyProfile GalaxyProfile;
		FRueGenerationProfile StarProfile;
		TArray<FString> Errors;
		if (!Rue::Galaxy::LoadProfileFile(AuditContentFile(Rue::Galaxy::DefaultProfilePath), GalaxyProfile, Errors)
			|| !Rue::Procedural::LoadProfileFile(AuditContentFile(Rue::Procedural::DefaultProfilePath), StarProfile, Errors))
		{
			Test.AddError(TEXT("profiles: ") + FString::Join(Errors, TEXT("; ")));
			return false;
		}
		const FRueCelestialBodyRecord* Home = GalaxyCatalog.FindById(AuditId(Rue::Galaxy::HomeGalaxyId));
		FRueGalacticFrame Frame;
		FString Error;
		if (!Home || !Home->Astrometry.IsSet() || !Frame.Initialize(Home->Astrometry->Value.RightAscensionRad, Home->Astrometry->Value.DeclinationRad,
				GalaxyProfile.CentreDistancePc, GalaxyProfile.SunHeightPc, &Error)
			|| !OutModel.Initialize(GalaxyProfile, StarProfile, Frame.GetSunPositionPc(), &Error))
		{
			Test.AddError(TEXT("galaxy frame / model: ") + Error);
			return false;
		}
		return true;
	}
}

BEGIN_DEFINE_SPEC(FRueAuditOverlayEventsSpec, "RUE.Audit.Overlay.Events", RUE_UNIT_TEST_FLAGS)
	FRueCatalog Catalog;
	FRueEphemeris Ephemeris;
	FRueEphemerisTable MoonTable;
	FRueEclipseSource Source;
	bool bLoadAttempted = false;
	bool bLoaded = false;
	FString LoadError;

	/**
	 * The eclipse source of the game: the solar system's Earth and Sun, the JPL Horizons Moon table. Loaded once (the spec
	 * object lives as long as the process); a failure is reported by every test that needs the data, in every run.
	 */
	bool Load()
	{
		if (!bLoadAttempted)
		{
			bLoadAttempted = true;
			if (AuditAddCatalog(Catalog, TEXT("Data/Catalogs/solar_system.json"), LoadError)
				&& MoonTable.LoadFile(AuditContentFile(TEXT("Data/Ephemerides/moon_geocentric_1950_2050.json")), &LoadError))
			{
				Ephemeris.Build(Catalog);
				bLoaded = Source.Initialize(Ephemeris, MoonTable, &LoadError);
			}
		}
		if (!bLoaded)
		{
			AddError(TEXT("eclipse source not loaded: ") + LoadError);
		}
		return bLoaded;
	}

	/** Searches every missing chunk of the window; returns the number of chunks searched. */
	int32 SearchAll(FRueEclipseSearchCache& Cache, double From, double To)
	{
		int32 Searched = 0;
		while (Searched < 100000 && Cache.SearchNextChunk(Source, From, To))
		{
			++Searched;
		}
		return Searched;
	}
END_DEFINE_SPEC(FRueAuditOverlayEventsSpec)

void FRueAuditOverlayEventsSpec::Define()
{
	It(TEXT("searches the window one chunk per step, and a moved window only in its new chunks (F103)"), [this]()
	{
		if (!Load())
		{
			return;
		}
		const double From = AuditScenarioStartS - AuditYearS;
		const double To = AuditScenarioStartS + 3.0 * AuditYearS;
		const double ChunkS = FRueEclipseSearchCache::ChunkDays * AuditDayS;
		const int32 ExpectedChunks = static_cast<int32>(FMath::FloorToInt64(To / ChunkS) - FMath::FloorToInt64(From / ChunkS)) + 1;
		FRueEclipseSearchCache Cache;
		int32 Steps = 0;
		bool bOneChunkPerStep = true;
		double LongestStepS = 0.0;
		for (;;)
		{
			const double StartS = FPlatformTime::Seconds();
			if (!Cache.SearchNextChunk(Source, From, To))
			{
				break;
			}
			LongestStepS = FMath::Max(LongestStepS, FPlatformTime::Seconds() - StartS);
			++Steps;
			bOneChunkPerStep &= Cache.NumCachedChunks() == Steps;
		}
		AddInfo(FString::Printf(TEXT("4-year EVENTS window: %d steps of %d days, longest %.2f ms (the old tab searched it all in one frame)"),
			Steps, FRueEclipseSearchCache::ChunkDays, LongestStepS * 1000.0));
		TestTrue(TEXT("each step searches exactly one chunk"), bOneChunkPerStep);
		TestEqual(TEXT("one step per chunk of the window"), Steps, ExpectedChunks);
		TestTrue(TEXT("a step is a small part of the window"), ExpectedChunks > 80);

		// The window moves after 180 days: only the chunks it gained are searched.
		const double ShiftS = 180.0 * AuditDayS;
		const int32 NewChunks = static_cast<int32>(FMath::FloorToInt64((To + ShiftS) / ChunkS) - FMath::FloorToInt64(To / ChunkS));
		TestEqual(TEXT("a moved window searches only its new chunks"), SearchAll(Cache, From + ShiftS, To + ShiftS), NewChunks);
		TestTrue(TEXT("a window already searched needs no step"), !Cache.SearchNextChunk(Source, From, To));
		TestTrue(TEXT("nothing to search outside the Moon table"), !Cache.SearchNextChunk(Source, -2.0e9, -1.9e9) && Cache.Collect(Source, -2.0e9, -1.9e9).IsEmpty());
		Cache.Reset();
		TestEqual(TEXT("reset forgets every chunk"), Cache.NumCachedChunks(), 0);
	});

	It(TEXT("finds exactly the eclipses of one search of the window on the same day grid (F103)"), [this]()
	{
		if (!Load())
		{
			return;
		}
		const double From = AuditScenarioStartS - AuditYearS;
		const double To = AuditScenarioStartS + 3.0 * AuditYearS;
		FRueEclipseSearchCache Cache;
		SearchAll(Cache, From, To);
		const TArray<FRueEclipse> Chunked = Cache.Collect(Source, From, To);
		// One search sampling the same whole days, a few days beyond the window on both sides, kept to the window.
		const double SpanFromS = FMath::FloorToDouble(From / AuditDayS) * AuditDayS - 5.0 * AuditDayS;
		TArray<FRueEclipse> Whole = Rue::Eclipses::Find(SpanFromS, To + 5.0 * AuditDayS,
			[this](double TimeS, FVector3d& OutSunM, FVector3d& OutMoonM) { return Source.GetApparentPositions(TimeS, OutSunM, OutMoonM); }, Source.GetBodies());
		Whole.RemoveAll([From, To](const FRueEclipse& Eclipse) { return Eclipse.GreatestSecondsSinceJ2000 < From || Eclipse.GreatestSecondsSinceJ2000 > To; });
		TestTrue(TEXT("the 4-year window holds eclipses"), Chunked.Num() >= 8);
		if (!TestEqual(TEXT("same number of eclipses as one search"), Chunked.Num(), Whole.Num()))
		{
			return;
		}
		for (int32 Index = 0; Index < Chunked.Num(); ++Index)
		{
			const FRueEclipse& A = Chunked[Index];
			const FRueEclipse& B = Whole[Index];
			TestTrue(FString::Printf(TEXT("eclipse %d identical (kind, type, greatest instant, gamma, magnitude)"), Index),
				A.Kind == B.Kind && A.Type == B.Type && A.GreatestSecondsSinceJ2000 == B.GreatestSecondsSinceJ2000 && A.Gamma == B.Gamma && A.Magnitude == B.Magnitude);
		}
	});

	It(TEXT("finds exactly the eclipses FRueEclipseSource::Find does: NASA's 44 of 2021-2030 (F103)"), [this]()
	{
		if (!Load())
		{
			return;
		}
		// 2021-01-01 00:00 TT is half a day off the whole days from J2000.0 (noon): Rue::Eclipses::Find samples those whole
		// days whatever the window's start, so one search from it brackets every eclipse as the chunks do. Before, its grid
		// started a day before the window's start, so its greatest instants differed from the chunks' by fractions of a
		// second, and an eclipse listed by rue.Eclipses had its ground circumstances computed and cached again under another
		// key by the EVENTS tab and the active-path search.
		const double From = AuditTtSeconds(2021, 1, 1);
		const double To = AuditTtSeconds(2031, 1, 1);
		FRueEclipseSearchCache Cache;
		SearchAll(Cache, From, To);
		const TArray<FRueEclipse> Chunked = Cache.Collect(Source, From, To);
		const TArray<FRueEclipse> Direct = Source.Find(From, To);
		TestEqual(TEXT("NASA eclipses 2021-2030"), Chunked.Num(), 44);
		if (!TestEqual(TEXT("as many as one search from the window start"), Chunked.Num(), Direct.Num()))
		{
			return;
		}
		double WorstS = 0.0;
		for (int32 Index = 0; Index < Chunked.Num(); ++Index)
		{
			TestTrue(FString::Printf(TEXT("eclipse %d: same kind and type"), Index), Chunked[Index].Kind == Direct[Index].Kind && Chunked[Index].Type == Direct[Index].Type);
			WorstS = FMath::Max(WorstS, FMath::Abs(Chunked[Index].GreatestSecondsSinceJ2000 - Direct[Index].GreatestSecondsSinceJ2000));
		}
		TestTrue(ValueMessage(TEXT("largest greatest-eclipse difference from FRueEclipseSource::Find (s)"), WorstS, 0.0), WorstS == 0.0);
	});

	It(TEXT("dates events relative to the clock time it is given (F104)"), [this]()
	{
		// The 2027-02-06 annular eclipse is 68.67 days after the scenario start.
		const double EventS = AuditScenarioStartS + 68.67 * AuditDayS;
		TestEqual(TEXT("upcoming"), Rue::Overlay::RelativeDaysText(EventS, AuditScenarioStartS), FString(TEXT("in 69 d")));
		TestEqual(TEXT("at the event (Go)"), Rue::Overlay::RelativeDaysText(EventS, EventS), FString(TEXT("today")));
		TestEqual(TEXT("within a day before"), Rue::Overlay::RelativeDaysText(EventS, EventS - 0.99 * AuditDayS), FString(TEXT("today")));
		TestEqual(TEXT("within a day after"), Rue::Overlay::RelativeDaysText(EventS, EventS + 0.5 * AuditDayS), FString(TEXT("today")));
		TestEqual(TEXT("180 days on"), Rue::Overlay::RelativeDaysText(EventS, AuditScenarioStartS + 180.0 * AuditDayS), FString(TEXT("111 d ago")));
		TestEqual(TEXT("no clock time"), Rue::Overlay::RelativeDaysText(EventS, Rue::Tests::NaN()), FString());
	});
}

BEGIN_DEFINE_SPEC(FRueAuditOverlaySearchSpec, "RUE.Audit.Overlay.Search", RUE_UNIT_TEST_FLAGS)
	FRueCatalog System;
	FRueCatalog Galaxy;
	bool bLoadAttempted = false;
	bool bLoaded = false;
	FString LoadError;

	/**
	 * The catalogs the search box searches in the game (DefaultGame.ini). Loaded once (the spec object lives as long as
	 * the process); a failure is reported by every test that needs them, in every run.
	 */
	bool Load()
	{
		if (!bLoadAttempted)
		{
			bLoadAttempted = true;
			bLoaded = AuditAddCatalog(System, TEXT("Data/Catalogs/solar_system.json"), LoadError)
				&& AuditAddCatalog(System, TEXT("Data/Catalogs/fictional_station.json"), LoadError)
				&& AuditAddCatalog(Galaxy, TEXT("Data/Catalogs/deep_sky.json"), LoadError)
				&& AuditAddCatalog(Galaxy, TEXT("Data/Catalogs/named_stars.json"), LoadError);
		}
		if (!bLoaded)
		{
			AddError(TEXT("catalogs not loaded: ") + LoadError);
		}
		return bLoaded;
	}

	TArray<FRueSearchResult> Search(const FString& Query, int32 MaxResults = 8) const
	{
		const FRueCatalog* Both[] = { &System, &Galaxy };
		return Rue::Search::Run(MakeArrayView(Both), Query, MaxResults);
	}

	FString FirstId(const FString& Query) const
	{
		const TArray<FRueSearchResult> Results = Search(Query);
		return Results.IsEmpty() ? FString() : Results[0].Id.ToString();
	}
END_DEFINE_SPEC(FRueAuditOverlaySearchSpec)

void FRueAuditOverlaySearchSpec::Define()
{
	It(TEXT("finds a designation printed in a name after a parenthesis (F116)"), [this]()
	{
		if (!Load())
		{
			return;
		}
		TestEqual(TEXT("NGC 6822 (Barnard's Galaxy)"), FirstId(TEXT("NGC 6822")), FString(TEXT("ngc6822")));
		TestEqual(TEXT("NGC 3372 (Carina Nebula)"), FirstId(TEXT("NGC 3372")), FString(TEXT("ngc3372")));
		TestEqual(TEXT("ngc 5139 (Omega Centauri)"), FirstId(TEXT("ngc 5139")), FString(TEXT("ngc5139")));
		// A word starts after any character that is not a letter or digit, "(" included; never inside a word.
		FRueSearchResult Cloud;
		Cloud.Id = AuditId(TEXT("audit.test-cloud"));
		Cloud.Name = TEXT("Test Cloud (XYZ 42)");
		Cloud.ObjectType = ERueObjectType::Nebula;
		TArray<FRueSearchResult> Results;
		Rue::Search::AddExtraObjects(Results, MakeArrayView(&Cloud, 1), TEXT("xyz 42"), 8);
		TestTrue(TEXT("a word after '(' matches as a word of the name (50)"), Results.Num() == 1 && Results[0].Score == 50);
		Results.Reset();
		Rue::Search::AddExtraObjects(Results, MakeArrayView(&Cloud, 1), TEXT("yz 42"), 8);
		TestEqual(TEXT("not from the middle of a word"), Results.Num(), 0);
	});

	It(TEXT("finds an ID written with spaces or punctuation (F116)"), [this]()
	{
		if (!Load())
		{
			return;
		}
		const TArray<FRueSearchResult> Hip = Search(TEXT("HIP 677"));
		TestTrue(TEXT("HIP 677 (the inspector's reference for Alpheratz)"), !Hip.IsEmpty() && Hip[0].Id.ToString() == TEXT("hip.677") && Hip[0].Score == 95);
		TestEqual(TEXT("M 31"), FirstId(TEXT("M 31")), FString(TEXT("m31")));
		TestEqual(TEXT("NGC6822"), FirstId(TEXT("NGC6822")), FString(TEXT("ngc6822")));
		TestTrue(TEXT("a partial designation keeps the object listed while typing"),
			Search(TEXT("NGC 68")).ContainsByPredicate([](const FRueSearchResult& Result) { return Result.Id.ToString() == TEXT("ngc6822"); }));
		TestEqual(TEXT("other names need alias data (none in the catalogs)"), Search(TEXT("Luna")).Num(), 0);
	});

	It(TEXT("keeps the ranking of IDs, names, prefixes, words and tags"), [this]()
	{
		if (!Load())
		{
			return;
		}
		const TArray<FRueSearchResult> Earth = Search(TEXT("earth"));
		TestTrue(TEXT("exact ID first"), !Earth.IsEmpty() && Earth[0].Id.ToString() == TEXT("earth") && Earth[0].Score == 100);
		TestEqual(TEXT("case-insensitive"), FirstId(TEXT("MOON")), FString(TEXT("moon")));
		TestEqual(TEXT("ID of a deep-sky object"), FirstId(TEXT("m42")), FString(TEXT("m42")));
		TestEqual(TEXT("name prefix"), FirstId(TEXT("andromeda")), FString(TEXT("m31")));
		TestEqual(TEXT("name prefix of a planet"), FirstId(TEXT("ju")), FString(TEXT("jupiter")));
		TestEqual(TEXT("a word of a name"), FirstId(TEXT("6822")), FString(TEXT("ngc6822")));
		TestEqual(TEXT("tag"), Search(TEXT("gas-giant")).Num(), 2);
		TestEqual(TEXT("no match"), Search(TEXT("vulcan")).Num(), 0);
		TestEqual(TEXT("blank query"), Search(TEXT("   ")).Num(), 0);
		TestEqual(TEXT("capped"), Search(TEXT("hip"), 3).Num(), 3);
	});

	It(TEXT("finds a procedural galaxy star by its stable ID and its PS- name (F117)"), [this]()
	{
		FRueGalaxyModel Model;
		if (!Load() || !AuditLoadGalaxyModel(*this, Galaxy, Model))
		{
			return;
		}
		TArray<FRueGalaxyStar> Near;
		Model.StarsNear(Model.GetSunPositionPc(), 6.0, Near);
		if (!TestTrue(TEXT("a procedural star near the Sun"), Near.Num() > 0))
		{
			return;
		}
		const FRueGalaxyStar& Star = Near[0];
		const FString IdText = Star.Id.ToString();
		auto Lists = [&Star](const TArray<FRueSearchResult>& Results, int32 Score)
		{
			return Results.ContainsByPredicate([&Star, Score](const FRueSearchResult& Result) { return Result.Id == Star.Id && (Score < 0 || Result.Score == Score); });
		};
		TestFalse(TEXT("the catalogs alone do not hold it"), Lists(Search(IdText), -1));

		// The ID typed in any case, with spaces around it, resolves to the star (SearchObjects looks it up in the model).
		FRueObjectId Typed;
		FRueGalaxyStar Found;
		TestTrue(TEXT("a typed stable ID resolves to the star"), Rue::Search::ParseQueryId(TEXT("  ") + IdText.ToUpper() + TEXT(" "), Typed)
			&& Typed == Star.Id && Model.FindStar(Typed, Found) && Found.Name == Star.Name);

		FRueSearchResult Extra;
		Extra.Id = Star.Id;
		Extra.Name = Star.Name;
		Extra.ObjectType = ERueObjectType::Star;
		Extra.Classification = ERueClassification::Procedural;
		auto Merged = [this, &Extra](const FString& Query, int32 MaxResults)
		{
			TArray<FRueSearchResult> Results = Search(Query, MaxResults);
			Rue::Search::AddExtraObjects(Results, MakeArrayView(&Extra, 1), Query, MaxResults);
			return Results;
		};
		const TArray<FRueSearchResult> ById = Merged(IdText.ToUpper(), 8);
		TestTrue(TEXT("by stable ID: first, exact, marked procedural"), !ById.IsEmpty() && ById[0].Id == Star.Id && ById[0].Score == 100
			&& ById[0].Classification == ERueClassification::Procedural);
		const TArray<FRueSearchResult> ByName = Merged(Star.Name.ToLower(), 8);
		TestTrue(TEXT("by its PS- name: first, exact name"), !ByName.IsEmpty() && ByName[0].Id == Star.Id && ByName[0].Score == 90);
		TestTrue(TEXT("by the start of its name"), Lists(Merged(Star.Name.Left(5), 8), 70));
		TestFalse(TEXT("not for other queries"), Lists(Merged(TEXT("earth"), 8), -1));

		// Listed once, and the cap holds.
		const FRueSearchResult Twice[] = { Extra, Extra };
		TArray<FRueSearchResult> Once;
		Rue::Search::AddExtraObjects(Once, MakeArrayView(Twice), IdText, 8);
		TestEqual(TEXT("listed once"), Once.Num(), 1);
		TestEqual(TEXT("capped"), Merged(TEXT("hip"), 3).Num(), 3);
	});
}

BEGIN_DEFINE_SPEC(FRueAuditOverlayInputSpec, "RUE.Audit.Overlay.Input", RUE_UNIT_TEST_FLAGS)
END_DEFINE_SPEC(FRueAuditOverlayInputSpec)

void FRueAuditOverlayInputSpec::Define()
{
	It(TEXT("object-list rows select on a click and fly on a second click of the same row (F71)"), [this]()
	{
		FRueListClickTracker Clicks;
		const FRueObjectId Mars = AuditId(TEXT("mars"));
		const FRueObjectId Earth = AuditId(TEXT("earth"));
		const double WindowS = FRueListClickTracker::DoubleClickSeconds;
		TestTrue(TEXT("same window as clicks in the 3D view"), WindowS == 0.35);
		TestFalse(TEXT("a click only selects"), Clicks.Click(Mars, 100.0));
		TestTrue(TEXT("a second click on the row within the window flies"), Clicks.Click(Mars, 100.0 + 0.5 * WindowS));
		TestFalse(TEXT("a third click starts a new pair"), Clicks.Click(Mars, 100.0 + 0.6 * WindowS));
		TestTrue(TEXT("which the next click completes"), Clicks.Click(Mars, 100.0 + 0.9 * WindowS));
		TestFalse(TEXT("a click after a pair only selects"), Clicks.Click(Mars, 200.0));
		TestFalse(TEXT("too slow for a double click"), Clicks.Click(Mars, 200.0 + WindowS + 0.01));
		TestFalse(TEXT("a click on another row only selects"), Clicks.Click(Earth, 200.0 + WindowS + 0.02));
		TestFalse(TEXT("back on the first row: a new first click"), Clicks.Click(Mars, 200.0 + WindowS + 0.03));
		TestTrue(TEXT("and its pair flies"), Clicks.Click(Mars, 200.0 + WindowS + 0.04));
	});

	It(TEXT("Escape cancels a key capture, except for Deselect, whose default key it gives back (F26)"), [this]()
	{
		TestTrue(TEXT("Escape cancels for Land"), Rue::Overlay::IsCaptureCancelKey(TEXT("Land"), EKeys::Escape));
		TestTrue(TEXT("Escape cancels for Pause"), Rue::Overlay::IsCaptureCancelKey(TEXT("Pause"), EKeys::Escape));
		TestFalse(TEXT("Escape is Deselect's default key, not a cancel"), Rue::Overlay::IsCaptureCancelKey(TEXT("Clear"), EKeys::Escape));
		TestFalse(TEXT("other keys never cancel"), Rue::Overlay::IsCaptureCancelKey(TEXT("Land"), EKeys::K));
		// What the capture then applies (ARuePlayerController::RebindKey -> FRueUserSettings::Rebind).
		FRueUserSettings Settings;
		TestTrue(TEXT("Deselect moved to X"), Settings.Rebind(TEXT("Clear"), EKeys::X).IsEmpty() && Settings.KeyFor(TEXT("Clear")) == EKeys::X);
		TestTrue(TEXT("Escape gives Deselect its default back"), Settings.Rebind(TEXT("Clear"), EKeys::Escape).IsEmpty()
			&& Settings.KeyFor(TEXT("Clear")) == EKeys::Escape && Settings.KeyBindings.IsEmpty());
		TestTrue(TEXT("Escape on Escape changes nothing"), Settings.Rebind(TEXT("Clear"), EKeys::Escape).IsEmpty() && Settings == FRueUserSettings());
	});

	It(TEXT("the settings panel's key capture takes Escape as Deselect's key and cancels on a second click of the button (F26)"), [this]()
	{
		if (!FSlateApplication::IsInitialized())
		{
			AddInfo(TEXT("No Slate application in this session (server or commandlet): the overlay widget is not built."));
			return;
		}
		// The overlay without a player controller: its capture logic runs as in the game, and a key it hands over to be
		// applied is refused for want of a controller (RUE.Runtime.PolishScenario applies keys through a real one).
		const TSharedRef<SRueMainOverlay> Overlay = SNew(SRueMainOverlay);
		auto StatusIs = [&Overlay](const TCHAR* Expected) { return Overlay->GetCaptureStatus().Equals(Expected, ESearchCase::CaseSensitive); };

		Overlay->ClickKeyButton(TEXT("Land"));
		TestTrue(TEXT("a click on Land's key button waits for a key (Esc cancels)"),
			Overlay->GetCapturingAction() == FName(TEXT("Land")) && Overlay->GetCaptureStatus().Contains(TEXT("(Esc cancels)")));
		Overlay->HandleCapturedKey(EKeys::Escape);
		TestTrue(TEXT("Escape cancels the capture for Land"), Overlay->GetCapturingAction().IsNone() && StatusIs(TEXT("Rebinding cancelled.")));

		Overlay->ClickKeyButton(TEXT("Clear"));
		TestTrue(TEXT("Deselect's prompt says Escape restores its default key"),
			Overlay->GetCapturingAction() == FName(TEXT("Clear")) && Overlay->GetCaptureStatus().Contains(TEXT("Esc restores its default key")));
		Overlay->HandleCapturedKey(EKeys::Escape);
		TestTrue(TEXT("Escape is handed over as Deselect's new key, not taken as a cancel"),
			Overlay->GetCapturingAction().IsNone() && StatusIs(TEXT("Not changed: no player controller.")));

		Overlay->ClickKeyButton(TEXT("Clear"));
		Overlay->ClickKeyButton(TEXT("Clear"));
		TestTrue(TEXT("a second click on the same key button cancels"), Overlay->GetCapturingAction().IsNone() && StatusIs(TEXT("Rebinding cancelled.")));

		Overlay->ClickKeyButton(TEXT("Land"));
		Overlay->ClickKeyButton(TEXT("Pause"));
		TestTrue(TEXT("a click on another action's button waits for that action instead"), Overlay->GetCapturingAction() == FName(TEXT("Pause")));
		Overlay->HandleCapturedKey(EKeys::Escape);
		TestTrue(TEXT("and Escape cancels it"), Overlay->GetCapturingAction().IsNone() && StatusIs(TEXT("Rebinding cancelled.")));
	});
}

#endif
