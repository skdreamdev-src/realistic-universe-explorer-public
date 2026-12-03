// M6 gate (runtime part): visit a procedural system, check labelling, save/load and bookmarks across
// systems, return to the solar system. Run with Tools/test.ps1 -Runtime.

#include "Tests/RueTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Core/RueSelectionSubsystem.h"
#include "Core/RueUniverseSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Exploration/RueExplorationSubsystem.h"
#include "Exploration/RueExplorerPawn.h"
#include "Exploration/RuePlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Rendering/RueSystemView.h"
#include "Save/RueExplorationState.h"
#include "Simulation/RueSimulationSubsystem.h"
#include "Tests/AutomationCommon.h"
#include "Tests/RueAuditScenarioHelpers.h"
#include "UI/RueInspectorModel.h"

namespace
{
	const TCHAR* ProceduralSlot = TEXT("rue_test_procedural");

	struct FProcContext
	{
		UWorld* World = nullptr;
		ARuePlayerController* Controller = nullptr;
		ARueExplorerPawn* Pawn = nullptr;
		URueUniverseSubsystem* Universe = nullptr;
		URueSimulationSubsystem* Simulation = nullptr;
		URueExplorationSubsystem* Exploration = nullptr;

		static FProcContext Get()
		{
			FProcContext Context;
			for (const FWorldContext& WorldContext : GEngine->GetWorldContexts())
			{
				if (WorldContext.WorldType == EWorldType::Game && WorldContext.World())
				{
					Context.World = WorldContext.World();
				}
			}
			if (Context.World)
			{
				Context.Controller = Cast<ARuePlayerController>(Context.World->GetFirstPlayerController());
				Context.Pawn = Context.Controller ? Context.Controller->GetExplorerPawn() : nullptr;
				Context.Universe = Context.World->GetGameInstance()->GetSubsystem<URueUniverseSubsystem>();
				Context.Simulation = Context.World->GetSubsystem<URueSimulationSubsystem>();
				Context.Exploration = Context.World->GetSubsystem<URueExplorationSubsystem>();
			}
			return Context;
		}

		bool IsValid() const { return Controller && Pawn && Universe && Simulation && Exploration; }
	};

	FRueObjectId ProcId(const FString& Text)
	{
		FRueObjectId Id;
		FRueObjectId::TryParse(Text, Id);
		return Id;
	}

	void DeleteProceduralSlot()
	{
		const FString Path = Rue::Save::SlotPath(ProceduralSlot);
		IFileManager::Get().Delete(*Path, false, true, true);
		IFileManager::Get().Delete(*(Path + TEXT(".bak")), false, true, true);
	}

	struct FProcState
	{
		FRueObjectId PlanetId;
		int32 ObjectCount = 0;
		double DistanceM = 0.0;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRueProceduralScenarioTest, "RUE.Runtime.ProceduralScenario",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FRueProceduralScenarioTest::RunTest(const FString& Parameters)
{
	const FProcContext Context = FProcContext::Get();
	if (!TestTrue(TEXT("game world, controller and subsystems"), Context.IsValid()))
	{
		return false;
	}
	if (!TestTrue(TEXT("scratch user settings (defaults), not the user's file"), Rue::Tests::BeginRuntimeScenario(TEXT("procedural"))))
	{
		return false;
	}
	DeleteProceduralSlot();
	FAutomationTestBase* Test = this;
	const TSharedRef<FProcState> State = MakeShared<FProcState>();

	// 1) Visit system 42 through the console; the catalog, simulation and view switch to it.
	IConsoleManager::Get().ProcessUserConsoleInput(TEXT("rue.System.Generate 42"), *GLog, Context.World);
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(0.3f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FProcContext C = FProcContext::Get();
		Test->TestTrue(TEXT("procedural system active (seed 42)"), C.Universe->GetActiveProceduralSeed().IsSet() && *C.Universe->GetActiveProceduralSeed() == 42);
		State->ObjectCount = C.Universe->GetCatalog().NumObjects();
		Test->TestTrue(TEXT("star plus planets"), State->ObjectCount >= 2);
		const ARueSystemView* View = C.Controller->GetSystemView();
		Test->TestTrue(TEXT("one visual per generated body"), View && View->GetNumBodyVisuals() == State->ObjectCount);
		Test->TestEqual(TEXT("star selected"), C.Controller->GetSelectedId().ToString(), FString(TEXT("proc.neighbourhood-v1.s000000000000002a.star")));

		// Search finds generated bodies by name and marks them procedural.
		const TArray<FRueSearchResult> Results = Rue::Search::Run(C.Universe->GetCatalog(), TEXT("PS-2A b"), 3);
		if (Test->TestTrue(TEXT("search finds PS-2A b"), !Results.IsEmpty() && Results[0].Name == TEXT("PS-2A b")))
		{
			Test->TestTrue(TEXT("search result is labelled procedural"), Results[0].Classification == ERueClassification::Procedural);
			State->PlanetId = Results[0].Id;
		}
		// The inspector tells the user the object is not observed.
		const FRueEphemeris& Ephemeris = C.Simulation->GetEphemeris();
		const int32 Index = Ephemeris.FindIndex(State->PlanetId);
		const FRueInspectorModel Model = Rue::Inspector::Build(Ephemeris, C.Simulation->GetStates(), Index,
			C.Universe->GetCatalog().FindDatasetContaining(State->PlanetId), C.Simulation->GetStatesTime());
		Test->TestTrue(TEXT("inspector notice: procedural, not observed"), Model.Notices.ContainsByPredicate([](const FString& Notice) { return Notice.Contains(TEXT("procedural")) && Notice.Contains(TEXT("not an observed")); }));

		C.Controller->SelectObject(State->PlanetId);
		C.Controller->FocusOn(State->PlanetId);
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FProcContext C = FProcContext::Get();
		if (C.Pawn->IsTransitioning())
		{
			return false;
		}
		Test->TestEqual(TEXT("arrived at the generated planet"), C.Pawn->GetFocusId().ToString(), State->PlanetId.ToString());
		Test->TestTrue(TEXT("outside the planet"), C.Pawn->GetAltitudeAboveFocusM() > 0.0);
		State->DistanceM = C.Pawn->GetOrbitDistanceM();

		// 2) Save and bookmark here, go home, then load: the system is regenerated from the seed in the save.
		// The bookmark is made first: loading restores the log as saved.
		const int32 Bookmark = C.Controller->AddBookmark(TEXT("Procedural planet"));
		Test->TestTrue(TEXT("saved in the procedural system"), C.Controller->SaveToSlot(ProceduralSlot));
		Test->TestTrue(TEXT("returned to Sol"), C.Controller->ReturnToSol());
		Test->TestFalse(TEXT("solar system active"), C.Universe->GetActiveProceduralSeed().IsSet());
		Test->TestEqual(TEXT("solar-system catalog restored (10 bodies + the fictional station, M8)"), C.Universe->GetCatalog().NumObjects(), 11);

		Test->TestTrue(TEXT("load regenerates the saved procedural system"), C.Controller->LoadFromSlot(ProceduralSlot));
		Test->TestTrue(TEXT("seed 42 active again"), C.Universe->GetActiveProceduralSeed().IsSet() && *C.Universe->GetActiveProceduralSeed() == 42);
		Test->TestEqual(TEXT("same objects"), C.Universe->GetCatalog().NumObjects(), State->ObjectCount);
		Test->TestEqual(TEXT("camera back at the planet"), C.Pawn->GetFocusId().ToString(), State->PlanetId.ToString());
		Test->TestTrue(TEXT("same camera distance"), C.Pawn->GetOrbitDistanceM() == State->DistanceM);
		Test->TestEqual(TEXT("selection restored"), C.Controller->GetSelectedId().ToString(), State->PlanetId.ToString());

		// 3) A bookmark into a procedural system works from the solar system too.
		C.Controller->ReturnToSol();
		C.Controller->GoToBookmark(Bookmark);
		Test->TestTrue(TEXT("bookmark regenerated the system"), C.Universe->GetActiveProceduralSeed().IsSet() && *C.Universe->GetActiveProceduralSeed() == 42);
		Test->TestEqual(TEXT("bookmark focus"), C.Pawn->GetFocusId().ToString(), State->PlanetId.ToString());
		C.Controller->RemoveBookmark(Bookmark);
		return true;
	}));

	// Clean up: back to the solar system for the following runtime tests.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test]()
	{
		const FProcContext C = FProcContext::Get();
		Test->TestTrue(TEXT("back to Sol"), C.IsValid() && C.Controller->ReturnToSol());
		DeleteProceduralSlot();
		Rue::Tests::EndRuntimeScenario(TEXT("procedural"));
		return true;
	}));
	return true;
}

#endif
