#include "Tests/RueTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Save/RueExplorationState.h"

namespace
{
	FRueObjectId MakeSaveId(const TCHAR* Text)
	{
		FRueObjectId Id;
		FRueObjectId::TryParse(Text, Id);
		return Id;
	}

	FRueSavedView MakeShipView()
	{
		FRueSavedView View;
		View.Mode = ERueSavedViewMode::Ship;
		View.AnchorId = MakeSaveId(TEXT("moon"));
		View.OffsetFromAnchorM = FVector3d(1737403.0000000002, -0.1, 1.0 / 3.0);
		View.LookDirection = FVector3d(0.6, 0.8, 0.0);
		View.OrbitDistanceM = 5.0e6;
		View.OrbitAzimuthRad = -2.5;
		View.OrbitElevationRad = 0.123456789012345678;
		View.SpeedMultiplier = 0.37;
		View.ShipPhase = ERueSavedShipPhase::Landed;
		View.ShipOrientation = FQuat4d(FVector3d(0.0, 0.0, 1.0), 0.3);
		View.ShipVelocityMPerS = FVector3d(1.0e-300, 2.5, -7.0);
		View.ShipLandedBodyFixedM = FVector3d(1737403.0, 0.0, 0.0);
		View.ShipLandedBodyFixedOrientation = FQuat4d(FVector3d(1.0, 0.0, 0.0), -1.1);
		return View;
	}

	FRueExplorationState MakeState()
	{
		FRueExplorationState State;
		State.SavedAtUtc = TEXT("2026-11-30T10:00:00Z");
		State.DatasetIds = { MakeSaveId(TEXT("rue.solar-system.jpl")) };
		State.SimulationSecondsSinceJ2000 = 849268800.123456789;
		State.ClockRate = -86400.0;
		State.bClockPaused = true;
		State.View.Mode = ERueSavedViewMode::Orbit;
		State.View.AnchorId = MakeSaveId(TEXT("earth"));
		State.View.OffsetFromAnchorM = FVector3d(UE_DOUBLE_PI * 1.0e7, -2.0e7 / 3.0, 12345.678);
		State.View.LookDirection = FVector3d(-1.0, 0.0, 0.0);
		State.View.OrbitDistanceM = 2.2e7;
		State.View.OrbitAzimuthRad = 0.6;
		State.View.OrbitElevationRad = 0.25;
		State.SelectedId = MakeSaveId(TEXT("mars"));
		FRueBookmark Bookmark;
		Bookmark.Name = TEXT("Over the Moon");
		Bookmark.View = MakeShipView();
		Bookmark.CreatedAtSecondsSinceJ2000 = 1.0e8 + 0.5;
		State.Log.Bookmarks.Add(Bookmark);
		Bookmark.Name = TEXT("Ünïcødé ★ name");
		Bookmark.View = State.View;
		State.Log.Bookmarks.Add(Bookmark);
		State.Log.Discoveries.Add({ MakeSaveId(TEXT("earth")), 849268800.0, TEXT("2026-11-30T09:00:00Z") });
		State.Log.Discoveries.Add({ MakeSaveId(TEXT("moon")), 849300000.25, TEXT("2026-11-30T09:05:00Z") });
		return State;
	}

	bool SameView(const FRueSavedView& A, const FRueSavedView& B)
	{
		return A.Mode == B.Mode && A.AnchorId == B.AnchorId && A.OffsetFromAnchorM == B.OffsetFromAnchorM && A.LookDirection == B.LookDirection
			&& A.bBodyFixed == B.bBodyFixed && A.OrbitDistanceM == B.OrbitDistanceM && A.OrbitAzimuthRad == B.OrbitAzimuthRad && A.OrbitElevationRad == B.OrbitElevationRad
			&& A.SpeedMultiplier == B.SpeedMultiplier
			&& (A.Mode != ERueSavedViewMode::Ship || (A.ShipPhase == B.ShipPhase && A.ShipOrientation == B.ShipOrientation
				&& A.ShipVelocityMPerS == B.ShipVelocityMPerS && A.ShipLandedBodyFixedM == B.ShipLandedBodyFixedM
				&& A.ShipLandedBodyFixedOrientation == B.ShipLandedBodyFixedOrientation));
	}

	/** Serializes a valid state, applies a textual edit and returns whether loading failed with an error mentioning Expected. */
	bool LoadFailsAfter(FAutomationTestBase& Test, const FString& From, const FString& To, const TCHAR* Expected)
	{
		FString Json = Rue::Save::ToJson(MakeState());
		if (!Json.Contains(From))
		{
			Test.AddError(FString::Printf(TEXT("test setup: '%s' not found in the JSON"), *From));
			return false;
		}
		Json = Json.Replace(*From, *To);
		FRueExplorationState Out;
		Out.ClockRate = 12345.0; // sentinel: must stay untouched on failure
		TArray<FString> Errors;
		const bool bLoaded = Rue::Save::FromJson(Json, Out, Errors);
		const FString All = FString::Join(Errors, TEXT(" | "));
		if (bLoaded || Out.ClockRate != 12345.0)
		{
			Test.AddError(FString::Printf(TEXT("'%s' -> '%s' should fail without touching the output"), *From, *To));
			return false;
		}
		if (!All.Contains(Expected))
		{
			Test.AddError(FString::Printf(TEXT("expected an error containing '%s', got: %s"), Expected, *All));
			return false;
		}
		return true;
	}
}

BEGIN_DEFINE_SPEC(FRueSaveSpec, "RUE.Save.ExplorationState", RUE_UNIT_TEST_FLAGS)
END_DEFINE_SPEC(FRueSaveSpec)

void FRueSaveSpec::Define()
{
	It(TEXT("round-trips every field exactly, including stable IDs and the schema version"), [this]()
	{
		const FRueExplorationState State = MakeState();
		TArray<FString> Errors;
		TestTrue(TEXT("source state is valid"), Rue::Save::Validate(State, Errors));
		const FString Json = Rue::Save::ToJson(State);
		TestTrue(TEXT("schema name written"), Json.Contains(TEXT("\"rue.exploration-state\"")));

		FRueExplorationState Loaded;
		TArray<FString> Warnings;
		if (!TestTrue(TEXT("loads: ") + FString::Join(Errors, TEXT("; ")), Rue::Save::FromJson(Json, Loaded, Errors, &Warnings)))
		{
			return;
		}
		TestEqual(TEXT("no warnings"), Warnings.Num(), 0);
		TestEqual(TEXT("schema version"), Loaded.SchemaVersion, FRueExplorationState::CurrentSchemaVersion);
		TestEqual(TEXT("saved at"), Loaded.SavedAtUtc, State.SavedAtUtc);
		TestTrue(TEXT("datasets"), Loaded.DatasetIds == State.DatasetIds);
		TestTrue(TEXT("time is bit-exact"), Loaded.SimulationSecondsSinceJ2000 == State.SimulationSecondsSinceJ2000);
		TestTrue(TEXT("rate"), Loaded.ClockRate == State.ClockRate);
		TestTrue(TEXT("paused"), Loaded.bClockPaused);
		TestTrue(TEXT("selection"), Loaded.SelectedId == State.SelectedId);
		TestTrue(TEXT("view"), SameView(Loaded.View, State.View));
		if (TestEqual(TEXT("bookmarks"), Loaded.Log.Bookmarks.Num(), 2))
		{
			TestEqual(TEXT("bookmark name"), Loaded.Log.Bookmarks[0].Name, State.Log.Bookmarks[0].Name);
			TestEqual(TEXT("unicode bookmark name"), Loaded.Log.Bookmarks[1].Name, State.Log.Bookmarks[1].Name);
			TestTrue(TEXT("ship bookmark view (landed pose, tiny velocity)"), SameView(Loaded.Log.Bookmarks[0].View, State.Log.Bookmarks[0].View));
			TestTrue(TEXT("bookmark time"), Loaded.Log.Bookmarks[0].CreatedAtSecondsSinceJ2000 == State.Log.Bookmarks[0].CreatedAtSecondsSinceJ2000);
		}
		if (TestEqual(TEXT("discoveries"), Loaded.Log.Discoveries.Num(), 2))
		{
			TestTrue(TEXT("discovery order and IDs"), Loaded.Log.Discoveries[1].Id == MakeSaveId(TEXT("moon")));
			TestTrue(TEXT("discovery time"), Loaded.Log.Discoveries[1].FirstVisitSecondsSinceJ2000 == 849300000.25);
		}
		TestEqual(TEXT("re-serialization is stable"), Rue::Save::ToJson(Loaded), Json);
	});

	It(TEXT("rejects other schemas, newer versions and malformed JSON"), [this]()
	{
		LoadFailsAfter(*this, TEXT("\"rue.exploration-state\""), TEXT("\"something-else\""), TEXT("schema"));
		LoadFailsAfter(*this, TEXT("\"schemaVersion\": 1"), TEXT("\"schemaVersion\": 2"), TEXT("newer version"));
		LoadFailsAfter(*this, TEXT("\"schemaVersion\": 1"), TEXT("\"schemaVersion\": 1.5"), TEXT("positive integer"));
		FRueExplorationState Out;
		TArray<FString> Errors;
		TestFalse(TEXT("truncated file"), Rue::Save::FromJson(Rue::Save::ToJson(MakeState()).Left(200), Out, Errors));
		TestFalse(TEXT("empty file"), Rue::Save::FromJson(FString(), Out, Errors));
	});

	It(TEXT("rejects non-finite, out-of-range and invalid values all-or-nothing"), [this]()
	{
		LoadFailsAfter(*this, TEXT("\"rate\": -86400"), TEXT("\"rate\": NaN"), TEXT("rate"));
		LoadFailsAfter(*this, TEXT("\"speedMultiplier\": 0.37"), TEXT("\"speedMultiplier\": 1000"), TEXT("speedMultiplier"));
		LoadFailsAfter(*this, TEXT("\"selectedId\": \"mars\""), TEXT("\"selectedId\": \"Mars\""), TEXT("selectedId"));
		LoadFailsAfter(*this, TEXT("\"anchorId\": \"earth\""), TEXT("\"anchorId\": null"), TEXT("anchorId"));
		LoadFailsAfter(*this, TEXT("\"mode\": \"orbit\""), TEXT("\"mode\": \"warp\""), TEXT("unknown value"));
		LoadFailsAfter(*this, TEXT("\"name\": \"Over the Moon\""), TEXT("\"name\": \"Ünïcødé ★ name\""), TEXT("duplicate bookmark name"));
		LoadFailsAfter(*this, TEXT("\"id\": \"moon\""), TEXT("\"id\": \"earth\""), TEXT("listed twice"));
		// The original number becomes the value of an unknown key (a warning); the required key gets a string.
		LoadFailsAfter(*this, TEXT("\"secondsSinceJ2000\": "), TEXT("\"secondsSinceJ2000\": \"soon\", \"unused\": "), TEXT("wrong type"));
	});

	It(TEXT("ignores unknown keys with a warning"), [this]()
	{
		const FString Json = Rue::Save::ToJson(MakeState()).Replace(TEXT("\"schemaVersion\": 1,"), TEXT("\"schemaVersion\": 1, \"futureField\": true,"));
		FRueExplorationState Out;
		TArray<FString> Errors, Warnings;
		TestTrue(TEXT("loads"), Rue::Save::FromJson(Json, Out, Errors, &Warnings));
		TestTrue(TEXT("warns about futureField"), Warnings.Num() == 1 && Warnings[0].Contains(TEXT("futureField")));
	});

	It(TEXT("applies bookmark rules: default names, unique names, limits, removal"), [this]()
	{
		FRueExplorationLog Log;
		FRueBookmark Bookmark;
		Bookmark.View.AnchorId = MakeSaveId(TEXT("earth"));
		Bookmark.Name = TEXT("   ");
		TestEqual(TEXT("empty name gets a default"), Log.AddBookmark(Bookmark), 0);
		TestEqual(TEXT("default name"), Log.Bookmarks[0].Name, FString(TEXT("Bookmark 1")));
		Bookmark.Name = TEXT("  Saturn rings  ");
		Log.AddBookmark(Bookmark);
		TestEqual(TEXT("trimmed"), Log.Bookmarks[1].Name, FString(TEXT("Saturn rings")));
		Bookmark.Name = TEXT("saturn RINGS");
		Log.AddBookmark(Bookmark);
		TestEqual(TEXT("case-insensitive duplicate gets a suffix"), Log.Bookmarks[2].Name, FString(TEXT("saturn RINGS (2)")));
		FString Error;
		Bookmark.Name = TEXT("bad\tname");
		TestEqual(TEXT("control characters rejected"), Log.AddBookmark(Bookmark, &Error), static_cast<int32>(INDEX_NONE));
		TestTrue(TEXT("explains"), Error.Contains(TEXT("control")));
		TestTrue(TEXT("remove"), Log.RemoveBookmark(0));
		TestFalse(TEXT("remove out of range"), Log.RemoveBookmark(10));
		while (Log.Bookmarks.Num() < FRueExplorationLog::MaxBookmarks)
		{
			Bookmark.Name = FString::Printf(TEXT("B%d"), Log.Bookmarks.Num());
			Log.AddBookmark(Bookmark);
		}
		TestEqual(TEXT("full list rejected"), Log.AddBookmark(Bookmark, &Error), static_cast<int32>(INDEX_NONE));
	});

	It(TEXT("keeps only the first visit in the discovery log"), [this]()
	{
		FRueExplorationLog Log;
		TestTrue(TEXT("first visit"), Log.RecordDiscovery(MakeSaveId(TEXT("mars")), 100.0, TEXT("t1")));
		TestFalse(TEXT("second visit ignored"), Log.RecordDiscovery(MakeSaveId(TEXT("mars")), 200.0, TEXT("t2")));
		TestFalse(TEXT("invalid ID ignored"), Log.RecordDiscovery(FRueObjectId(), 300.0, TEXT("t3")));
		TestFalse(TEXT("non-finite time ignored"), Log.RecordDiscovery(MakeSaveId(TEXT("venus")), Rue::Tests::NaN(), TEXT("t4")));
		TestTrue(TEXT("first time kept"), Log.Discoveries.Num() == 1 && Log.Discoveries[0].FirstVisitSecondsSinceJ2000 == 100.0);
	});

	It(TEXT("writes atomically and keeps the previous save as a backup"), [this]()
	{
		const FString Folder = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Automation"), TEXT("RueSaveTests"));
		const FString Path = FPaths::Combine(Folder, TEXT("slot.rue.json"));
		IFileManager::Get().DeleteDirectory(*Folder, false, true);
		FString Error;
		TestTrue(TEXT("first write"), Rue::Save::WriteFileAtomic(Path, TEXT("{\"first\": 1}"), &Error));
		TestTrue(TEXT("second write"), Rue::Save::WriteFileAtomic(Path, TEXT("{\"second\": 2}"), &Error));
		FString Current, Backup;
		FFileHelper::LoadFileToString(Current, *Path);
		FFileHelper::LoadFileToString(Backup, *(Path + TEXT(".bak")));
		TestEqual(TEXT("current"), Current, FString(TEXT("{\"second\": 2}")));
		TestEqual(TEXT("backup"), Backup, FString(TEXT("{\"first\": 1}")));
		TestFalse(TEXT("no temporary file left"), IFileManager::Get().FileExists(*(Path + TEXT(".tmp"))));
		IFileManager::Get().DeleteDirectory(*Folder, false, true);
	});

	It(TEXT("validates slot names"), [this]()
	{
		TestTrue(TEXT("quicksave"), Rue::Save::IsValidSlotName(TEXT("quicksave")));
		TestTrue(TEXT("dash and underscore"), Rue::Save::IsValidSlotName(TEXT("slot-1_a")));
		TestFalse(TEXT("empty"), Rue::Save::IsValidSlotName(TEXT("")));
		TestFalse(TEXT("path traversal"), Rue::Save::IsValidSlotName(TEXT("../evil")));
		TestFalse(TEXT("too long"), Rue::Save::IsValidSlotName(FString::ChrN(33, TEXT('a'))));
		TestTrue(TEXT("slot path"), Rue::Save::SlotPath(TEXT("quicksave")).EndsWith(TEXT("SaveGames/quicksave.rue.json")));
	});
}

#endif
