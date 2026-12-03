// M12 runtime scenario: in a game session at Sol, the bodies with surface maps are drawn with them
// (texture loaded and set on the body material) and the inspector names the imagery; the others keep
// the illustrative look and say so. Run with Tools/test.ps1 -Runtime.

#include "Tests/RueTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Core/RueUniverseSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Exploration/RuePlayerController.h"
#include "Rendering/RueSystemView.h"
#include "Simulation/RueSimulationSubsystem.h"
#include "Tests/AutomationCommon.h"
#include "Tests/RueAuditScenarioHelpers.h"
#include "UI/RueInspectorModel.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRueImageryScenarioTest, "RUE.Runtime.ImageryScenario", EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FRueImageryScenarioTest::RunTest(const FString& Parameters)
{
	UWorld* World = nullptr;
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		if (Context.WorldType == EWorldType::Game && Context.World())
		{
			World = Context.World();
		}
	}
	ARuePlayerController* Controller = World ? Cast<ARuePlayerController>(World->GetFirstPlayerController()) : nullptr;
	URueUniverseSubsystem* Universe = World ? World->GetGameInstance()->GetSubsystem<URueUniverseSubsystem>() : nullptr;
	URueSimulationSubsystem* Simulation = World ? World->GetSubsystem<URueSimulationSubsystem>() : nullptr;
	if (!TestTrue(TEXT("game world, controller, system view and subsystems"), Controller && Universe && Simulation && Controller->GetSystemView()))
	{
		return false;
	}
	if (!TestTrue(TEXT("scratch user settings (defaults), not the user's file"), Rue::Tests::BeginRuntimeScenario(TEXT("imagery"))))
	{
		return false;
	}
	TestTrue(TEXT("at Sol"), Controller->ReturnToSol());
	FAutomationTestBase* Test = this;
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.5f)); // the system view rebuilds on its next tick
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, Controller, Universe, Simulation]()
	{
		const TArray<FRueObjectId> Mapped = Controller->GetSystemView()->GetMappedBodyIds();
		Test->AddInfo(FString::Printf(TEXT("%d surface maps loaded, %d bodies drawn with one"), Universe->GetSurfaceMaps().Num(), Mapped.Num()));
		Test->TestEqual(TEXT("every surface map is drawn"), Mapped.Num(), Universe->GetSurfaceMaps().Num());
		for (const TCHAR* Body : { TEXT("mercury"), TEXT("earth"), TEXT("moon"), TEXT("mars"), TEXT("jupiter") })
		{
			FRueObjectId Id;
			FRueObjectId::TryParse(Body, Id);
			Test->TestTrue(FString(Body) + TEXT(" drawn with its map"), Mapped.Contains(Id));
		}
		const FRueEphemeris& Ephemeris = Simulation->GetEphemeris();
		auto Notices = [&](const TCHAR* Body)
		{
			FRueObjectId Id;
			FRueObjectId::TryParse(Body, Id);
			const FRueInspectorModel Model = Rue::Inspector::Build(Ephemeris, Simulation->GetStates(), Ephemeris.FindIndex(Id), nullptr, Simulation->GetStatesTime(), Universe->FindSurfaceMap(Id));
			return FString::Join(Model.Notices, TEXT(" | "));
		};
		const FString Earth = Notices(TEXT("earth"));
		const FString Venus = Notices(TEXT("venus"));
		Test->TestTrue(TEXT("Earth's inspector names the imagery: ") + Earth, Earth.Contains(TEXT("Surface:")) && Earth.Contains(TEXT("NASA")));
		Test->TestTrue(TEXT("Venus stays illustrative: ") + Venus, Venus.Contains(TEXT("illustrative")) && !Venus.Contains(TEXT("Surface:")));
		Rue::Tests::EndRuntimeScenario(TEXT("imagery"));
		return true;
	}));
	return true;
}

#endif
