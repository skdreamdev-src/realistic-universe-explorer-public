// M11 runtime scenario: fly to a red giant and to a white dwarf of the procedural galaxy in a game
// session; each system is generated from its progenitor's layout (engulfed planets gone, white-dwarf
// orbits widened) and the inspector names the stage. Run with Tools/test.ps1 -Runtime.

#include "Tests/RueTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Astronomy/RueUnits.h"
#include "Core/RueUniverseSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Exploration/RueExplorerPawn.h"
#include "Exploration/RuePlayerController.h"
#include "Procedural/RueGalaxyModel.h"
#include "Tests/AutomationCommon.h"
#include "Tests/RueAuditScenarioHelpers.h"
#include "UI/RueInspectorModel.h"

namespace
{
	struct FPopulationContext
	{
		UWorld* World = nullptr;
		ARuePlayerController* Controller = nullptr;
		ARueExplorerPawn* Pawn = nullptr;
		URueUniverseSubsystem* Universe = nullptr;

		static FPopulationContext Get()
		{
			FPopulationContext Context;
			for (const FWorldContext& WorldContext : GEngine->GetWorldContexts())
			{
				UWorld* World = WorldContext.World();
				if (WorldContext.WorldType == EWorldType::Game && World)
				{
					Context.World = World;
					Context.Controller = Cast<ARuePlayerController>(World->GetFirstPlayerController());
					Context.Pawn = Context.Controller ? Cast<ARueExplorerPawn>(Context.Controller->GetPawn()) : nullptr;
					Context.Universe = World->GetGameInstance()->GetSubsystem<URueUniverseSubsystem>();
				}
			}
			return Context;
		}
		bool IsValid() const { return World && Controller && Pawn && Universe && Universe->GetGalaxyModel(); }
	};

	struct FPopulationState
	{
		FRueGalaxyStar Giant;
		FRueGalaxyStar Dwarf;
		double WaitedS = 0.0;
	};

	/** The visible (not replaced by Hipparcos) red giant nearest the Sun. */
	bool NearestVisibleGiant(const FRueGalaxyModel& Model, FRueGalaxyStar& Out)
	{
		double Best = TNumericLimits<double>::Max();
		TArray<FIntVector> Cells;
		TArray<FRueGalaxyStar> Stars;
		for (int32 Band = 0; Band < Model.GetBands().Num(); ++Band)
		{
			if (Model.GetBands()[Band].Population != ERueGalaxyPopulation::Giant)
			{
				continue;
			}
			Model.CellsAround(Band, Model.GetSunPositionPc(), Cells);
			for (const FIntVector& Cell : Cells)
			{
				Model.GenerateCell(FRueGalaxyCellKey{ Band, Cell }, Stars);
				for (const FRueGalaxyStar& Star : Stars)
				{
					const double Distance = (Star.PositionPc - Model.GetSunPositionPc()).Size();
					if (Distance < Best && !Model.IsReplacedByRealSky(Star))
					{
						Best = Distance;
						Out = Star;
					}
				}
			}
		}
		return Best < TNumericLimits<double>::Max();
	}

	/** Checks the loaded system of a visited evolved star: stage tag, present mass, planets outside the cleared zone. */
	void CheckEvolvedSystem(FAutomationTestBase* Test, const FPopulationContext& C, const FRueGalaxyStar& Star, const TCHAR* Tag)
	{
		Test->TestTrue(TEXT("system active"), C.Universe->GetActiveGalaxyStar().IsSet() && C.Universe->GetActiveGalaxyStar()->Id == Star.Id);
		FRueObjectId StarBody;
		FRueObjectId::TryParse(Star.Id.ToString() + TEXT(".star"), StarBody);
		const FRueCelestialBodyRecord* Record = C.Universe->GetCatalog().FindById(StarBody);
		if (!Test->TestNotNull(TEXT("star body in the system catalog"), Record))
		{
			return;
		}
		Test->TestTrue(FString::Printf(TEXT("star tagged %s"), Tag), Record->Tags.Contains(Tag));
		Test->TestTrue(TEXT("present mass"), Record->MassKg.IsSet()
			&& Rue::Tests::NearlyEqualRelative(*Record->MassKg * Rue::Units::GravitationalConstant / 1.3271244e20, Star.Star.MassSolar, 1.0e-9));
		const double ClearedM = Star.Star.ClearedWithinAu * Star.Star.OrbitExpansionFactor * Rue::Units::MetersPerAstronomicalUnit;
		int32 Planets = 0;
		for (const FRueCelestialBodyRecord* Child : C.Universe->GetCatalog().GetChildren(StarBody))
		{
			if (Child->ObjectType == ERueObjectType::Planet && Child->Orbit.IsSet())
			{
				++Planets;
				Test->TestTrue(Child->Name + TEXT(" lies outside the engulfed zone"), Child->Orbit->Value.SemiMajorAxisM * (1.0 - Child->Orbit->Value.Eccentricity) >= ClearedM * (1.0 - 1.0e-12));
			}
		}
		const FRueInspectorModel Inspector = Rue::Inspector::BuildGalaxyStar(Star, C.Universe->GetGalaxyModel()->GetProfile(), 0.0,
			(Star.PositionPc - C.Universe->GetGalaxyModel()->GetSunPositionPc()).Size(), true);
		Test->TestTrue(TEXT("inspector names the stage: ") + Inspector.Subtitle, Inspector.Subtitle.Contains(Rue::Procedural::StellarStageName(Star.Star.Stage)));
		Test->AddInfo(FString::Printf(TEXT("%s %s (%s, class %s): %.3g Lsun, %.0f K, %.3g Rsun, %.3g Msun from %.3g Msun, %.1f pc from the Sun; %d planets"),
			Rue::Procedural::StellarStageName(Star.Star.Stage), *Star.Name, *Star.Id.ToString(), *Star.Star.SpectralClass, Star.Star.LuminositySolar,
			Star.Star.TemperatureK, Star.Star.RadiusSolar, Star.Star.MassSolar, Star.Star.InitialMassSolar,
			(Star.PositionPc - C.Universe->GetGalaxyModel()->GetSunPositionPc()).Size(), Planets));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuePopulationScenarioTest, "RUE.Runtime.PopulationScenario", EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FRuePopulationScenarioTest::RunTest(const FString& Parameters)
{
	const FPopulationContext Context = FPopulationContext::Get();
	if (!TestTrue(TEXT("game world, controller, pawn and galaxy model"), Context.IsValid()))
	{
		return false;
	}
	if (!TestTrue(TEXT("scratch user settings (defaults), not the user's file"), Rue::Tests::BeginRuntimeScenario(TEXT("population"))))
	{
		return false;
	}
	FAutomationTestBase* Test = this;
	const TSharedRef<FPopulationState> State = MakeShared<FPopulationState>();

	// 1) Fly to the nearest red giant the procedural galaxy draws (nearer ones are Hipparcos stars).
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FPopulationContext C = FPopulationContext::Get();
		if (!Test->TestTrue(TEXT("a drawn red giant"), NearestVisibleGiant(*C.Universe->GetGalaxyModel(), State->Giant)))
		{
			return true;
		}
		Test->TestTrue(TEXT("visit the giant"), C.Controller->VisitGalaxyStar(State->Giant.Id, true));
		State->WaitedS = 0.0;
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FPopulationContext C = FPopulationContext::Get();
		State->WaitedS += C.World->GetDeltaSeconds();
		if (C.Pawn->IsTransitioning() && State->WaitedS < 60.0)
		{
			return false;
		}
		Test->TestEqual(TEXT("arrived at the giant"), C.Pawn->GetFocusId().ToString(), State->Giant.Id.ToString() + TEXT(".star"));
		CheckEvolvedSystem(Test, C, State->Giant, TEXT("red-giant"));

		// 2) The white dwarf nearest the Sun.
		TArray<FRueGalaxyStar> Near;
		C.Universe->GetGalaxyModel()->StarsNear(C.Universe->GetGalaxyModel()->GetSunPositionPc(), 25.0, Near);
		const FRueGalaxyStar* Dwarf = Near.FindByPredicate([](const FRueGalaxyStar& Star) { return Star.Star.Stage == Rue::Procedural::ERueStellarStage::WhiteDwarf; });
		if (!Test->TestNotNull(TEXT("a white dwarf within 25 pc of the Sun"), Dwarf))
		{
			return true;
		}
		State->Dwarf = *Dwarf;
		Test->TestTrue(TEXT("visit the white dwarf"), C.Controller->VisitGalaxyStar(State->Dwarf.Id, true));
		State->WaitedS = 0.0;
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FPopulationContext C = FPopulationContext::Get();
		State->WaitedS += C.World->GetDeltaSeconds();
		if (C.Pawn->IsTransitioning() && State->WaitedS < 60.0)
		{
			return false;
		}
		if (State->Dwarf.Id.IsValid())
		{
			Test->TestEqual(TEXT("arrived at the white dwarf"), C.Pawn->GetFocusId().ToString(), State->Dwarf.Id.ToString() + TEXT(".star"));
			CheckEvolvedSystem(Test, C, State->Dwarf, TEXT("white-dwarf"));
		}
		Test->TestTrue(TEXT("back to Sol"), C.Controller->ReturnToSol());
		C.Controller->ClearSelection();
		Rue::Tests::EndRuntimeScenario(TEXT("population"));
		return true;
	}));
	return true;
}

#endif
