// M10 (completion) runtime scenario: the eclipse central line drawn on Earth after "Go", and the
// real-sky stars moving with simulation time (proper motion) in a game session. Run with
// Tools/test.ps1 -Runtime.

#include "Tests/RueTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Core/RueClockSubsystem.h"
#include "Core/RueUniverseSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Exploration/RuePlayerController.h"
#include "Rendering/RueGalaxyView.h"
#include "Rendering/RueSystemView.h"
#include "Simulation/RueEclipses.h"
#include "Simulation/RueSimulationSubsystem.h"
#include "Tests/AutomationCommon.h"
#include "Tests/RueAuditScenarioHelpers.h"

namespace
{
	struct FCompletionContext
	{
		ARuePlayerController* Controller = nullptr;
		URueUniverseSubsystem* Universe = nullptr;
		URueSimulationSubsystem* Simulation = nullptr;
		URueClockSubsystem* Clock = nullptr;

		static FCompletionContext Get()
		{
			FCompletionContext Context;
			for (const FWorldContext& WorldContext : GEngine->GetWorldContexts())
			{
				UWorld* World = WorldContext.World();
				if (WorldContext.WorldType == EWorldType::Game && World)
				{
					Context.Controller = Cast<ARuePlayerController>(World->GetFirstPlayerController());
					Context.Universe = World->GetGameInstance()->GetSubsystem<URueUniverseSubsystem>();
					Context.Simulation = World->GetSubsystem<URueSimulationSubsystem>();
					Context.Clock = World->GetSubsystem<URueClockSubsystem>();
				}
			}
			return Context;
		}
		bool IsValid() const { return Controller && Universe && Simulation && Clock && Controller->GetSystemView() && Controller->GetGalaxyView(); }

		void SetTime(double Seconds) const
		{
			Clock->ApplyControl(TEXT("TestTime"), [Seconds](FRueSimulationClock& C) { C.Pause(); return C.SetSecondsSinceJ2000(Seconds); });
		}
	};

	struct FCompletionState
	{
		double StartTimeS = 0.0;
		FVector3d ArcturusBeforeM = FVector3d::ZeroVector;
	};

	FRueObjectId Oid(const TCHAR* Text)
	{
		FRueObjectId Id;
		FRueObjectId::TryParse(Text, Id);
		return Id;
	}

	constexpr double SecondsPerJulianYear = 365.25 * 86400.0;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRueCompletionScenarioTest, "RUE.Runtime.CompletionScenario", EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FRueCompletionScenarioTest::RunTest(const FString& Parameters)
{
	const FCompletionContext Context = FCompletionContext::Get();
	if (!TestTrue(TEXT("game world, controller, views and subsystems"), Context.IsValid()))
	{
		return false;
	}
	if (!TestTrue(TEXT("scratch user settings (defaults), not the user's file"), Rue::Tests::BeginRuntimeScenario(TEXT("completion"))))
	{
		return false;
	}
	FAutomationTestBase* Test = this;
	const TSharedRef<FCompletionState> State = MakeShared<FCompletionState>();
	State->StartTimeS = Context.Clock->GetClock().GetSecondsSinceJ2000();

	// 1) "Go" to the next central solar eclipse: its central line is drawn on Earth.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FCompletionContext C = FCompletionContext::Get();
		const TArray<FRueEclipse> Eclipses = C.Simulation->GetEclipseSource().Find(State->StartTimeS, State->StartTimeS + 3.0 * SecondsPerJulianYear);
		const FRueEclipse* Central = Eclipses.FindByPredicate([&C](const FRueEclipse& E)
		{
			return E.Kind == ERueEclipseKind::Solar && C.Simulation->GetSolarEclipseGround(E).bCentral;
		});
		if (!Test->TestNotNull(TEXT("a central solar eclipse within three years"), Central))
		{
			return true;
		}
		const FRueSolarEclipseGround& Ground = C.Simulation->GetSolarEclipseGround(*Central);
		Test->AddInfo(FString::Printf(TEXT("%s solar eclipse %s: greatest at %.1f, %.1f deg; %.0f s central, path %.0f km, %d central-line points"),
			LexToString(Central->Type), *C.Universe->GetLeapSeconds().FormatUtc(Central->GreatestSecondsSinceJ2000), FMath::RadiansToDegrees(Ground.LatitudeRad),
			FMath::RadiansToDegrees(Ground.LongitudeRad), Ground.CentralDurationS, Ground.PathWidthM / 1000.0, Ground.CentralLineTimes.Num()));
		C.Controller->GoToEclipse(*Central);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.5));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test]()
	{
		const FCompletionContext C = FCompletionContext::Get();
		const double Now = C.Clock->GetClock().GetSecondsSinceJ2000();
		Test->TestNotNull(TEXT("an eclipse path is active at the greatest eclipse"), C.Simulation->FindActiveEclipsePath(Now));
		const int32 Segments = C.Controller->GetSystemView()->GetEclipsePathSegments();
		Test->AddInfo(FString::Printf(TEXT("central line drawn with %d segments"), Segments));
		Test->TestTrue(TEXT("central line drawn on Earth"), Segments > 10);
		// A day later the shadow has left Earth: no line.
		C.SetTime(Now + 86400.0);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.3f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FCompletionContext C = FCompletionContext::Get();
		Test->TestEqual(TEXT("no central line a day later"), C.Controller->GetSystemView()->GetEclipsePathSegments(), 0);

		// 2) Proper motion: Arcturus (2.28 arcsec/yr) a century on.
		C.SetTime(State->StartTimeS);
		double RadiusM = 0.0;
		Test->TestTrue(TEXT("Arcturus located"), C.Universe->LocateGalaxyObject(Oid(TEXT("hip.69673")), State->ArcturusBeforeM, RadiusM));
		C.SetTime(State->StartTimeS + 100.0 * SecondsPerJulianYear);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.0));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FCompletionContext C = FCompletionContext::Get();
		const double Now = C.Clock->GetClock().GetSecondsSinceJ2000();
		const double LayerTime = C.Controller->GetGalaxyView()->GetCatalogStarsTimeS();
		Test->TestTrue(Rue::Tests::ValueMessage(TEXT("catalogue stars re-placed for the new date (yr behind)"), (Now - LayerTime) / SecondsPerJulianYear, 0.0),
			FMath::Abs(Now - LayerTime) < ARueGalaxyView::CatalogRepackSeconds);
		FVector3d After = FVector3d::ZeroVector;
		double RadiusM = 0.0;
		if (Test->TestTrue(TEXT("Arcturus located a century on"), C.Universe->LocateGalaxyObject(Oid(TEXT("hip.69673")), After, RadiusM)))
		{
			const double Arcsec = FMath::RadiansToDegrees(FMath::Atan2(State->ArcturusBeforeM.Cross(After).Size(), State->ArcturusBeforeM.Dot(After))) * 3600.0;
			// Hipparcos: mu_alpha* = -1093.45, mu_delta = -1999.40 mas/yr -> 2.279 arcsec/yr.
			Test->AddInfo(FString::Printf(TEXT("Arcturus moved %.1f arcsec in 100 years"), Arcsec));
			Test->TestTrue(Rue::Tests::ValueMessage(TEXT("Arcturus shift (arcsec)"), Arcsec, 227.9), FMath::Abs(Arcsec - 227.9) < 3.0);
		}
		C.SetTime(State->StartTimeS);
		Rue::Tests::EndRuntimeScenario(TEXT("completion"));
		return true;
	}));
	return true;
}

#endif
