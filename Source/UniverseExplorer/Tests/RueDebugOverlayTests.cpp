#include "Tests/RueTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Astronomy/RueUnits.h"
#include "Developer/RueDebugOverlay.h"

BEGIN_DEFINE_SPEC(FRueDebugOverlaySpec, "RUE.Developer.Overlay", RUE_UNIT_TEST_FLAGS)
END_DEFINE_SPEC(FRueDebugOverlaySpec)

void FRueDebugOverlaySpec::Define()
{
	It(TEXT("formats rates in readable units with direction"), [this]()
	{
		TestEqual(TEXT("1"), Rue::Debug::FormatRate(1.0), FString(TEXT("1 s/s")));
		TestEqual(TEXT("0"), Rue::Debug::FormatRate(0.0), FString(TEXT("0 s/s")));
		TestEqual(TEXT("90"), Rue::Debug::FormatRate(90.0), FString(TEXT("1.5 min/s")));
		TestEqual(TEXT("3600"), Rue::Debug::FormatRate(3600.0), FString(TEXT("1 h/s")));
		TestEqual(TEXT("-1 day"), Rue::Debug::FormatRate(-Rue::Units::SecondsPerDay), FString(TEXT("-1 d/s")));
		TestEqual(TEXT("100 yr"), Rue::Debug::FormatRate(100.0 * Rue::Units::SecondsPerJulianYear), FString(TEXT("100 yr/s")));
	});

	It(TEXT("shows simulation time, rate, pause state, selection and catalog status"), [this]()
	{
		FRueDebugSnapshot Snapshot;
		Snapshot.bClockAvailable = true;
		Snapshot.SecondsSinceJ2000 = 0.0;
		Snapshot.Rate = 3600.0;
		Snapshot.bPaused = true;
		Snapshot.SelectedId = TEXT("earth");
		Snapshot.SelectedName = TEXT("Earth");
		Snapshot.bCatalogAvailable = true;
		Snapshot.NumObjects = 9;

		const FString Text = FString::Join(Rue::Debug::BuildOverlayLines(Snapshot), TEXT("\n"));
		TestTrue(TEXT("date"), Text.Contains(TEXT("Sim time: 2000-01-01 12:00:00.000 TDB")));
		TestTrue(TEXT("rate"), Text.Contains(TEXT("Rate: 1 h/s  [PAUSED]")));
		TestTrue(TEXT("selection"), Text.Contains(TEXT("Selected: earth (Earth)")));
		TestTrue(TEXT("catalog"), Text.Contains(TEXT("Catalog: 9 objects | 0 errors | 0 warnings")));
	});

	It(TEXT("degrades clearly when subsystems are missing"), [this]()
	{
		const FString Text = FString::Join(Rue::Debug::BuildOverlayLines(FRueDebugSnapshot()), TEXT("\n"));
		TestTrue(TEXT("no clock"), Text.Contains(TEXT("Sim time: unavailable")));
		TestTrue(TEXT("no selection"), Text.Contains(TEXT("Selected: none")));
		TestTrue(TEXT("no catalog"), Text.Contains(TEXT("Catalog: unavailable")));
	});
}

#endif
