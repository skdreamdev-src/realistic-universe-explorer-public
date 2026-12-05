// Audit fixes of the input layer and the player controller.
// - RUE.Audit.Controller (unit spec, no game session): key rebinding refuses the keys the engine keeps (F11, the console
//   key), the engine's debug key bindings no longer run next to the game's keys in non-Shipping builds, and messages can
//   name the key bound now instead of the default.
// - RUE.Runtime.AuditControllerScenario (Tools/test.ps1 -Runtime): the controller in a game session. The system and galaxy
//   maps replace each other and every other view leaves them; a selection stays selectable across star-system switches;
//   Escape closes the settings panel before it deselects; gamepad RB selects; eclipse Go keeps the movement speed; messages
//   name the current keys; a failed load or bookmark jump leaves the active star system as it was. The display mode is
//   only read, never switched: switching it saves the engine's GameUserSettings.ini, which is the user's.

#include "Tests/RueTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Core/RueClockSubsystem.h"
#include "Core/RueSimulationClock.h"
#include "Core/RueUniverseSubsystem.h"
#include "Core/RueUserSettings.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EnhancedPlayerInput.h"
#include "Exploration/RueExplorationSubsystem.h"
#include "Exploration/RueExplorerPawn.h"
#include "Exploration/RuePlayerController.h"
#include "GameFramework/InputSettings.h"
#include "GameFramework/PlayerInput.h"
#include "HAL/FileManager.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Procedural/RueGalaxyModel.h"
#include "Save/RueExplorationState.h"
#include "Simulation/RueEclipses.h"
#include "Simulation/RueSimulationSubsystem.h"
#include "Tests/AutomationCommon.h"
#include "Tests/RueAuditScenarioHelpers.h"

BEGIN_DEFINE_SPEC(FRueAuditControllerSpec, "RUE.Audit.Controller", RUE_UNIT_TEST_FLAGS)
END_DEFINE_SPEC(FRueAuditControllerSpec)

void FRueAuditControllerSpec::Define()
{
	Describe(TEXT("KeyRebinding"), [this]()
	{
		It(TEXT("refuses F11 which toggles fullscreen before the game sees it"), [this]()
		{
			FRueUserSettings Settings;
			const FString Error = Settings.Rebind(TEXT("QuickSave"), EKeys::F11);
			TestFalse(TEXT("F11 refused"), Error.IsEmpty());
			TestTrue(FString::Printf(TEXT("the reason names fullscreen (%s)"), *Error), Error.Contains(TEXT("fullscreen")));
			TestTrue(TEXT("Quick save keeps F5"), Settings.KeyFor(TEXT("QuickSave")) == EKeys::F5 && Settings.KeyBindings.IsEmpty());

			// A hand-edited settings file is refused the same way (and URueUserSettingsSubsystem::Set validates through it).
			FRueUserSettings Parsed;
			TArray<FString> Warnings;
			TestTrue(TEXT("parses"), FRueUserSettings::ParseJson(TEXT("{\"schema\":\"rue.user-settings\",\"schemaVersion\":1,\"keyBindings\":{\"QuickSave\":\"F11\",\"Map\":\"K\"}}"),
				Parsed, Warnings));
			TestTrue(TEXT("F11 from the file warned"), Warnings.ContainsByPredicate([](const FString& Warning) { return Warning.Contains(TEXT("F11")); }));
			TestFalse(TEXT("F11 from the file dropped"), Parsed.KeyBindings.Contains(TEXT("QuickSave")));
			TestTrue(TEXT("the valid entry beside it kept"), Parsed.KeyFor(TEXT("Map")) == EKeys::K);
		});

#if ALLOW_CONSOLE
		It(TEXT("refuses the developer console keys in builds with a console"), [this]()
		{
			const TArray<FKey>& ConsoleKeys = GetDefault<UInputSettings>()->ConsoleKeys;
			TestTrue(TEXT("a console key is configured (DefaultInput.ini)"), ConsoleKeys.Num() > 0);
			for (const FKey& ConsoleKey : ConsoleKeys)
			{
				FRueUserSettings Settings;
				const FString Error = Settings.Rebind(TEXT("Pause"), ConsoleKey);
				TestTrue(FString::Printf(TEXT("%s refused (%s)"), *ConsoleKey.ToString(), *Error), Error.Contains(TEXT("console")));
				TestTrue(TEXT("Pause keeps Space"), Settings.KeyFor(TEXT("Pause")) == EKeys::SpaceBar);
			}
		});
#endif

		It(TEXT("keeps every default key bindable"), [this]()
		{
			FRueUserSettings Settings;
			for (const FName& Action : FRueUserSettings::RemappableActions())
			{
				const FKey Key = FRueUserSettings::DefaultKey(Action);
				TestTrue(FString::Printf(TEXT("%s: the engine leaves %s to the game"), *Action.ToString(), *Key.ToString()), FRueUserSettings::EngineKeyUse(Key).IsEmpty());
				TestTrue(FString::Printf(TEXT("%s may use its default key"), *Action.ToString()), Settings.ValidateBinding(Action, Key).IsEmpty());
			}
		});
	});

	Describe(TEXT("EngineDebugBindings"), [this]()
	{
		It(TEXT("leave no plain key to engine debug commands"), [this]()
		{
			// Outside Shipping, UPlayerInput::InputKey runs a matching DebugExecBinding next to the game's own action:
			// F5 (quick save) also switched to the shader-complexity view and F9 (quick load) wrote a screenshot. Every
			// keyboard key but W A S D Q E Z C can be rebound, so no binding may fire on a key without modifiers.
			const UPlayerInput* Inputs[] = { GetDefault<UPlayerInput>(), GetDefault<UEnhancedPlayerInput>() };
			for (const UPlayerInput* Input : Inputs)
			{
				for (const FKeyBind& Bind : Input->DebugExecBindings)
				{
					const bool bNeedsModifier = Bind.Control || Bind.Shift || Bind.Alt || Bind.Cmd;
					TestTrue(FString::Printf(TEXT("%s: '%s' on %s needs a modifier"), *Input->GetClass()->GetName(), *Bind.Command, *Bind.Key.ToString()), bNeedsModifier);
				}
				for (const FName& Action : FRueUserSettings::RemappableActions())
				{
					const FKey Key = FRueUserSettings::DefaultKey(Action);
					TestFalse(FString::Printf(TEXT("%s: no debug command on %s (%s)"), *Input->GetClass()->GetName(), *Key.ToString(), *Action.ToString()),
						Input->DebugExecBindings.ContainsByPredicate([&Key](const FKeyBind& Existing) { return Existing.Key == Key; }));
				}
			}
		});
	});

	Describe(TEXT("KeyNames"), [this]()
	{
		It(TEXT("name the key bound now and not the default"), [this]()
		{
			FRueUserSettings Settings;
			TestEqual(TEXT("default key of the system map"), Settings.KeyName(TEXT("Map")), FString(TEXT("M")));
			TestTrue(TEXT("rebound to K"), Settings.Rebind(TEXT("Map"), EKeys::K).IsEmpty());
			TestEqual(TEXT("messages then name K"), Settings.KeyName(TEXT("Map")), FString(TEXT("K")));
			TestEqual(TEXT("without a game instance: the defaults"), URueUserSettingsSubsystem::GetOrDefault(nullptr).KeyName(TEXT("GalaxyMap")), FString(TEXT("N")));
		});
	});
}

namespace
{
	/** Save slots of the runtime scenario, deleted before and after it. */
	const TCHAR* const AuditSlot = TEXT("rue_test_auditcontroller");
	const TCHAR* const UnknownAnchorSlot = TEXT("rue_test_audit_unknown_anchor");
	/** Bookmark names of the runtime scenario (a duplicate name gets a " (2)" suffix). */
	const TCHAR* const AuditBookmark = TEXT("Audit controller");
	const TCHAR* const UnknownAnchorBookmark = TEXT("Audit unknown anchor");

	FRueObjectId AuditId(const FString& Text)
	{
		FRueObjectId Id;
		FRueObjectId::TryParse(Text, Id);
		return Id;
	}

	/** A canonical ID that no catalog, galaxy model or generator holds: an anchor that cannot be found anywhere. */
	FRueObjectId UnknownAnchor()
	{
		return AuditId(TEXT("no-such-body"));
	}

	void DeleteAuditSlots()
	{
		for (const TCHAR* Slot : { AuditSlot, UnknownAnchorSlot })
		{
			const FString Path = Rue::Save::SlotPath(Slot);
			IFileManager::Get().Delete(*Path, false, true, true);
			IFileManager::Get().Delete(*(Path + TEXT(".bak")), false, true, true);
		}
	}

	struct FAuditContext
	{
		UWorld* World = nullptr;
		ARuePlayerController* Controller = nullptr;
		ARueExplorerPawn* Pawn = nullptr;
		URueUniverseSubsystem* Universe = nullptr;
		URueSimulationSubsystem* Simulation = nullptr;
		URueExplorationSubsystem* Exploration = nullptr;
		URueClockSubsystem* Clock = nullptr;
		URueUserSettingsSubsystem* Settings = nullptr;

		static FAuditContext Get()
		{
			FAuditContext Context;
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
				UGameInstance* GameInstance = Context.World->GetGameInstance();
				Context.Universe = GameInstance ? GameInstance->GetSubsystem<URueUniverseSubsystem>() : nullptr;
				Context.Settings = GameInstance ? GameInstance->GetSubsystem<URueUserSettingsSubsystem>() : nullptr;
				Context.Simulation = Context.World->GetSubsystem<URueSimulationSubsystem>();
				Context.Exploration = Context.World->GetSubsystem<URueExplorationSubsystem>();
				Context.Clock = Context.World->GetSubsystem<URueClockSubsystem>();
			}
			return Context;
		}

		bool IsValid() const { return Controller && Pawn && Universe && Simulation && Exploration && Clock && Settings; }

		/** Camera position, galactocentric (pc). */
		FVector3d CameraPc() const { return Universe->SystemToGalactocentricPc(Pawn->GetCameraPositionM()); }
	};

	struct FAuditState
	{
		double WaitedS = 0.0;
		/** The clock and the movement speed as the scenario found them; put back at its end for the following scenarios. */
		double StartTimeS = 0.0;
		double StartRate = 1.0;
		bool bStartPaused = false;
		float StartMoveSpeed = 1.0f;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRueAuditControllerScenarioTest, "RUE.Runtime.AuditControllerScenario",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FRueAuditControllerScenarioTest::RunTest(const FString& Parameters)
{
	const FAuditContext Context = FAuditContext::Get();
	if (!TestTrue(TEXT("game world, controller, pawn and subsystems"), Context.IsValid()))
	{
		return false;
	}
	Rue::Tests::BeginRuntimeScenario(TEXT("auditcontroller")); // scratch user settings, never the user's
	DeleteAuditSlots();
	// F83 loads a save and jumps to a bookmark anchored to an unknown object on purpose; their rejection is logged.
	AddExpectedMessage(TEXT("Object 'no-such-body' is not in any available catalog"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2, false);
	FAutomationTestBase* Test = this;
	const TSharedRef<FAuditState> State = MakeShared<FAuditState>();
	State->StartTimeS = Context.Clock->GetClock().GetSecondsSinceJ2000();
	State->StartRate = Context.Clock->GetClock().GetRate();
	State->bStartPaused = Context.Clock->GetClock().IsPaused();
	State->StartMoveSpeed = Context.Pawn->MoveSpeedMultiplier;

	// 0) A known start, whatever the previous scenario left: the solar system, the opening view of Earth, Earth selected.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FAuditContext C = FAuditContext::Get();
		if (!Test->TestTrue(TEXT("game session"), C.IsValid()))
		{
			return true;
		}
		State->WaitedS += C.World->GetDeltaSeconds();
		if (!C.Controller->HasInitialView() && State->WaitedS < 30.0)
		{
			return false;
		}
		Test->TestTrue(TEXT("the opening view was placed"), C.Controller->HasInitialView());
		Test->TestTrue(TEXT("start in the solar system"), C.Controller->ReturnToSol());
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(0.5f)); // the system view places the reloaded bodies

	// 1) In the solar system, at the opening view of Earth (orbit camera, Earth at the centre of the view).
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test]()
	{
		const FAuditContext C = FAuditContext::Get();
		if (!Test->TestTrue(TEXT("game session"), C.IsValid()))
		{
			return true;
		}
		const FRueObjectId Earth = AuditId(TEXT("earth"));

		// F119: gamepad RB selects what is nearest the centre of the view; A (focus) and B (deselect) keep their buttons.
		Test->TestTrue(TEXT("F119: RB selects at the view centre"), C.Controller->IsKeyMapped(TEXT("SelectCentre"), EKeys::Gamepad_RightShoulder));
		Test->TestTrue(TEXT("F119: B still deselects"), C.Controller->IsKeyMapped(TEXT("Clear"), EKeys::Gamepad_FaceButton_Right));
		Test->TestTrue(TEXT("F119: A still focuses"), C.Controller->IsKeyMapped(TEXT("Focus"), EKeys::Gamepad_FaceButton_Bottom));
		if (FApp::CanEverRender())
		{
			C.Controller->ClearSelection();
			const FRueObjectId Picked = C.Controller->SelectAtViewCentre();
			Test->TestEqual(TEXT("F119: RB picks the body the orbit camera centres"), Picked.ToString(), FString(TEXT("earth")));
			Test->TestEqual(TEXT("F119: ... and selects it"), C.Controller->GetSelectedId().ToString(), FString(TEXT("earth")));
		}
		else
		{
			Test->AddInfo(TEXT("F119: no viewport to project into (-nullrhi); rendered runs (Tools/test.ps1 -Runtime -Rendered) check the centre pick"));
		}

		// F48: the settings panel marks the display mode in effect. Only read here (see the top of the file).
		if (!FApp::CanEverRender())
		{
			Test->TestEqual(TEXT("F48: without a game window the display mode is the stored choice"), static_cast<int32>(C.Controller->GetWindowDisplayMode()),
				static_cast<int32>(C.Settings->Get().DisplayMode));
		}
		else if (FParse::Param(FCommandLine::Get(), TEXT("windowed")))
		{
			Test->TestEqual(TEXT("F48: the display mode in effect is the -windowed window's"), static_cast<int32>(C.Controller->GetWindowDisplayMode()),
				static_cast<int32>(ERueDisplayMode::Windowed));
		}

		// F118: Escape (and gamepad B) closes an open settings panel and keeps the selection; the next press deselects. With
		// the UI hidden (H) the panel is not drawn: Escape deselects and leaves the panel for when the UI returns.
		const bool bUiWasVisible = C.Controller->IsUiVisible();
		const bool bPanelWasOpen = C.Controller->IsSettingsPanelVisible();
		if (!bUiWasVisible)
		{
			C.Controller->ToggleUi();
		}
		if (bPanelWasOpen)
		{
			C.Controller->ToggleSettingsPanel();
		}
		C.Controller->SelectObject(Earth);
		C.Controller->ToggleSettingsPanel();
		C.Controller->DismissOrDeselect();
		Test->TestFalse(TEXT("F118: Escape closes the open settings panel"), C.Controller->IsSettingsPanelVisible());
		Test->TestEqual(TEXT("F118: ... and keeps the selection"), C.Controller->GetSelectedId().ToString(), FString(TEXT("earth")));
		C.Controller->DismissOrDeselect();
		Test->TestFalse(TEXT("F118: the next Escape deselects"), C.Controller->GetSelectedId().IsValid());
		C.Controller->SelectObject(Earth);
		C.Controller->ToggleSettingsPanel();
		C.Controller->ToggleUi();
		C.Controller->DismissOrDeselect();
		Test->TestFalse(TEXT("F118: with the UI hidden, Escape deselects"), C.Controller->GetSelectedId().IsValid());
		Test->TestTrue(TEXT("F118: ... and leaves the hidden panel open"), C.Controller->IsSettingsPanelVisible());
		C.Controller->ToggleUi();
		C.Controller->ToggleSettingsPanel();
		if (!bUiWasVisible)
		{
			C.Controller->ToggleUi();
		}
		if (bPanelWasOpen)
		{
			C.Controller->ToggleSettingsPanel();
		}
		C.Controller->SelectObject(Earth);

		// F64: a view that replaces the camera's leaves the galaxy map: the top bar stops reading "Galaxy map", and the next
		// N opens the map instead of restoring the view from before it. A bookmark first:
		const int32 Bookmark = C.Controller->AddBookmark(AuditBookmark);
		if (Test->TestTrue(TEXT("F64: bookmark made at the opening view"), Bookmark != INDEX_NONE))
		{
			C.Controller->ToggleGalaxyMap();
			Test->TestTrue(TEXT("F64: galaxy map open"), C.Controller->IsGalaxyMap());
			C.Controller->GoToBookmark(Bookmark);
			Test->TestFalse(TEXT("F64: a bookmark leaves the galaxy map"), C.Controller->IsGalaxyMap() || C.Controller->IsMapView());
			Test->TestEqual(TEXT("F64: ... for the bookmarked view"), C.Pawn->GetFocusId().ToString(), FString(TEXT("earth")));
			C.Controller->ToggleGalaxyMap();
			const double FromCentrePc = C.CameraPc().Size();
			Test->TestTrue(Rue::Tests::ValueMessage(TEXT("F64: the next N opens the galaxy map (pc from the Galactic centre)"), FromCentrePc, 45000.0),
				C.Controller->IsGalaxyMap() && Rue::Tests::NearlyEqualRelative(FromCentrePc, 45000.0, 1.0e-6));
			C.Controller->ToggleGalaxyMap();
			Test->TestEqual(TEXT("F64: ... and the second N returns to the bookmarked view"), C.Pawn->GetFocusId().ToString(), FString(TEXT("earth")));
			C.Controller->RemoveBookmark(Bookmark);
		}
		// ... a load:
		Test->TestTrue(TEXT("F64: saved at the opening view"), C.Controller->SaveToSlot(AuditSlot));
		C.Controller->ToggleGalaxyMap();
		Test->TestTrue(TEXT("F64: loaded"), C.Controller->LoadFromSlot(AuditSlot));
		Test->TestFalse(TEXT("F64: a load leaves the galaxy map"), C.Controller->IsGalaxyMap() || C.Controller->IsMapView());
		// ... and the system map: the two maps replace each other, and leaving returns to the view from before the first.
		const FString FocusBefore = C.Pawn->GetFocusId().ToString();
		const double DistanceBefore = C.Pawn->GetOrbitDistanceM();
		C.Controller->ToggleGalaxyMap();
		C.Controller->ToggleMapView();
		Test->TestTrue(TEXT("F64: M in the galaxy map opens the system map in its place"), C.Controller->IsMapView() && !C.Controller->IsGalaxyMap());
		C.Controller->ToggleMapView();
		Test->TestFalse(TEXT("F64: the second M leaves both maps"), C.Controller->IsMapView() || C.Controller->IsGalaxyMap());
		Test->TestEqual(TEXT("F64: ... for the view from before the galaxy map (focus)"), C.Pawn->GetFocusId().ToString(), FocusBefore);
		Test->TestTrue(Rue::Tests::ValueMessage(TEXT("F64: ... (orbit distance, m)"), C.Pawn->GetOrbitDistanceM(), DistanceBefore),
			Rue::Tests::NearlyEqualRelative(C.Pawn->GetOrbitDistanceM(), DistanceBefore, 1.0e-9));
		C.Controller->ToggleMapView();
		C.Controller->ToggleGalaxyMap();
		Test->TestTrue(TEXT("F64: N in the system map opens the galaxy map in its place"), C.Controller->IsGalaxyMap() && !C.Controller->IsMapView());
		C.Controller->ToggleGalaxyMap();
		Test->TestFalse(TEXT("F64: the second N leaves both maps"), C.Controller->IsMapView() || C.Controller->IsGalaxyMap());
		Test->TestEqual(TEXT("F64: ... for the view from before the system map (focus)"), C.Pawn->GetFocusId().ToString(), FocusBefore);
		Test->TestTrue(Rue::Tests::ValueMessage(TEXT("F64: ... (orbit distance, m)"), C.Pawn->GetOrbitDistanceM(), DistanceBefore),
			Rue::Tests::NearlyEqualRelative(C.Pawn->GetOrbitDistanceM(), DistanceBefore, 1.0e-9));

		// F74: messages name the key bound now. With the default keys the text is the one from before the fix (the video
		// guide films it).
		C.Controller->ToggleMapView();
		Test->TestEqual(TEXT("F74: system map message with the default keys"), C.Exploration->GetMessage(),
			FString(TEXT("System map (selection kept). M returns to the 3D view; F or double-click flies to a body.")));
		C.Controller->ToggleMapView();
		if (Test->TestTrue(TEXT("F74: system map rebound to K"), C.Controller->RebindKey(TEXT("Map"), EKeys::K).IsEmpty()))
		{
			C.Controller->ToggleMapView();
			const FString MapMessage = C.Exploration->GetMessage();
			Test->TestTrue(FString::Printf(TEXT("F74: the message names K, the key that works now (%s)"), *MapMessage), MapMessage.Contains(TEXT("K returns to the 3D view")));
			C.Controller->ToggleMapView();
		}
		FRueUserSettings DefaultKeys = C.Settings->Get();
		DefaultKeys.ResetKeyBindings();
		C.Settings->Set(DefaultKeys);
		C.Controller->ApplyUserSettings();
		Test->TestTrue(TEXT("F74: default keys back"), C.Controller->IsKeyMapped(TEXT("Map"), EKeys::M));

		// F83, prepared in the solar system: a save whose view is anchored to an ID that no system holds (its datasets are
		// the solar system's, so loading it in another system switches to Sol for its checks), and a loaded log with a
		// bookmark to that ID.
		FRueExplorationState UnknownSave = C.Exploration->CaptureState();
		UnknownSave.View.AnchorId = UnknownAnchor();
		TArray<FString> SaveErrors;
		FString WriteError;
		const bool bUnknownWritten = Rue::Save::Validate(UnknownSave, SaveErrors)
			&& Rue::Save::WriteFileAtomic(Rue::Save::SlotPath(UnknownAnchorSlot), Rue::Save::ToJson(UnknownSave), &WriteError);
		Test->TestTrue(FString::Printf(TEXT("F83: save anchored to an unknown body written %s%s"), *FString::Join(SaveErrors, TEXT("; ")), *WriteError), bUnknownWritten);
		FRueExplorationState WithUnknownBookmark = C.Exploration->CaptureState();
		WithUnknownBookmark.Log.Bookmarks.RemoveAll([](const FRueBookmark& Existing) { return Existing.Name == UnknownAnchorBookmark; });
		FRueBookmark ToUnknown;
		ToUnknown.Name = UnknownAnchorBookmark;
		ToUnknown.View = WithUnknownBookmark.View;
		ToUnknown.View.AnchorId = UnknownAnchor();
		ToUnknown.CreatedAtSecondsSinceJ2000 = WithUnknownBookmark.SimulationSecondsSinceJ2000;
		WithUnknownBookmark.Log.Bookmarks.Add(ToUnknown);
		TArray<FString> LoadWarnings;
		FString LoadError;
		const bool bLogLoaded = C.Exploration->ApplyState(WithUnknownBookmark, LoadWarnings, &LoadError);
		Test->TestTrue(FString::Printf(TEXT("F83: a log with a bookmark to an unknown body loads %s"), *LoadError), bLogLoaded);

		// F25: Go on an eclipse changes time and framing, not the movement speed (a setting or the mouse wheel's).
		const double NowS = C.Clock->GetClock().GetSecondsSinceJ2000();
		const TArray<FRueEclipse> Eclipses = C.Simulation->GetEclipseSource().IsValid()
			? C.Simulation->GetEclipseSource().Find(NowS, NowS + 3.0 * 365.25 * 86400.0) : TArray<FRueEclipse>();
		const FRueEclipse* Solar = Eclipses.FindByPredicate([](const FRueEclipse& Candidate) { return Candidate.Kind == ERueEclipseKind::Solar; });
		if (Test->TestNotNull(TEXT("F25: a solar eclipse within three years"), Solar))
		{
			C.Pawn->MoveSpeedMultiplier = 0.64f;
			C.Controller->GoToEclipse(*Solar);
			Test->TestTrue(TEXT("F25: Go paused at the eclipse"), C.Clock->GetClock().IsPaused());
			Test->TestTrue(Rue::Tests::ValueMessage(TEXT("F25: Go keeps the movement speed"), C.Pawn->MoveSpeedMultiplier, 0.64),
				FMath::IsNearlyEqual(C.Pawn->MoveSpeedMultiplier, 0.64f));
		}
		return true;
	}));

	// 2) Galaxy-star systems, all in one frame: the camera stays near the Sun, so the seamless entry would switch back to the
	//    solar system on a later frame.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test]()
	{
		const FAuditContext C = FAuditContext::Get();
		if (!Test->TestTrue(TEXT("game session"), C.IsValid()) || !Test->TestNotNull(TEXT("galaxy model"), C.Universe->GetGalaxyModel()))
		{
			return true;
		}
		TArray<FRueGalaxyStar> Near;
		C.Universe->GetGalaxyModel()->StarsNear(C.Universe->GetGalacticFrame().GetSunPositionPc(), 8.0, Near);
		Near.RemoveAll([](const FRueGalaxyStar& Candidate) { return Candidate.Star.IsEvolved(); });
		if (!Test->TestTrue(TEXT("two main-sequence galaxy stars within 8 pc of the Sun"), Near.Num() >= 2))
		{
			return true;
		}
		const FRueObjectId First = Near[0].Id;
		const FRueObjectId Second = Near[1].Id;

		// F22: a body of the system left is deselected (it read "No selection", left F without a target and made a save that
		// warned when loaded); the star body of a galaxy-star system stays selected as that galaxy star.
		C.Controller->SelectObject(AuditId(TEXT("earth")));
		Test->TestTrue(TEXT("visit the nearest galaxy star"), C.Controller->VisitGalaxyStar(First, false));
		Test->TestFalse(TEXT("F22: Earth is deselected in the galaxy star's system"), C.Controller->GetSelectedId().IsValid());
		Test->TestTrue(TEXT("its star body selectable"), C.Controller->SelectObject(AuditId(First.ToString() + TEXT(".star"))));
		Test->TestTrue(TEXT("visit the second galaxy star"), C.Controller->VisitGalaxyStar(Second, false));
		Test->TestEqual(TEXT("F22: the star body of the system left is selected as its galaxy star"), C.Controller->GetSelectedId().ToString(), First.ToString());

		// F83: a load that fails after its checks switched to the solar system leaves everything as it was.
		const FVector3d CameraBefore = C.Pawn->GetCameraPositionM();
		const FVector3d OriginBefore = C.Universe->GetActiveSystemOriginPc();
		const int32 ObjectsBefore = C.Universe->GetCatalog().NumObjects();
		const double TimeBeforeS = C.Clock->GetClock().GetSecondsSinceJ2000();
		Test->TestFalse(TEXT("F83: a save anchored to an unknown body is not loaded"), C.Controller->LoadFromSlot(UnknownAnchorSlot));
		Test->TestTrue(TEXT("F83: ... with a warning"), C.Exploration->IsMessageWarning());
		Test->TestTrue(TEXT("F83: the galaxy star's system is still active"), C.Universe->GetActiveGalaxyStar().IsSet() && C.Universe->GetActiveGalaxyStar()->Id == Second);
		Test->TestTrue(TEXT("F83: ... at the same galactic origin"), C.Universe->GetActiveSystemOriginPc() == OriginBefore);
		Test->TestEqual(TEXT("F83: ... with the same objects"), C.Universe->GetCatalog().NumObjects(), ObjectsBefore);
		Test->TestTrue(TEXT("F83: ... and its star body"), C.Universe->GetCatalog().FindById(AuditId(Second.ToString() + TEXT(".star"))) != nullptr);
		Test->TestTrue(TEXT("F83: the camera did not move"), C.Pawn->GetCameraPositionM() == CameraBefore);
		Test->TestEqual(TEXT("F83: the selection is kept"), C.Controller->GetSelectedId().ToString(), First.ToString());
		Test->TestTrue(TEXT("F83: the simulation time is kept"), C.Clock->GetClock().GetSecondsSinceJ2000() == TimeBeforeS);
		Test->TestTrue(TEXT("back to Sol"), C.Controller->ReturnToSol());
		return true;
	}));

	// 3) A standalone procedural system: a new system leaves the galaxy map; a bookmark jump that fails after switching to the
	//    solar system for its anchor leaves the procedural system active and the galaxy map open.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test]()
	{
		const FAuditContext C = FAuditContext::Get();
		if (!Test->TestTrue(TEXT("game session"), C.IsValid()))
		{
			return true;
		}
		const auto IsSystem42 = [&C]() { return C.Universe->GetActiveProceduralSeed().IsSet() && *C.Universe->GetActiveProceduralSeed() == 42; };
		C.Controller->ToggleGalaxyMap();
		Test->TestTrue(TEXT("F64: galaxy map open in the solar system"), C.Controller->IsGalaxyMap());
		Test->TestTrue(TEXT("F64: system 42 generated"), C.Controller->GenerateSystem(TOptional<uint64>(42)));
		Test->TestFalse(TEXT("F64: a new system leaves the galaxy map"), C.Controller->IsGalaxyMap() || C.Controller->IsMapView());
		Test->TestTrue(TEXT("F64: system 42 active"), IsSystem42());
		const FString FocusIn42 = C.Pawn->GetFocusId().ToString();
		C.Controller->ToggleGalaxyMap();
		Test->TestTrue(TEXT("F64: the next N opens the galaxy map"), C.Controller->IsGalaxyMap());

		const int32 UnknownIndex = C.Exploration->GetLog().Bookmarks.IndexOfByPredicate([](const FRueBookmark& Existing) { return Existing.Name == UnknownAnchorBookmark; });
		if (Test->TestTrue(TEXT("F83: the bookmark to an unknown body is in the log"), UnknownIndex != INDEX_NONE))
		{
			const FVector3d CameraBefore = C.Pawn->GetCameraPositionM();
			const int32 ObjectsBefore = C.Universe->GetCatalog().NumObjects();
			C.Controller->GoToBookmark(UnknownIndex);
			Test->TestTrue(TEXT("F83: the jump fails with a warning"), C.Exploration->IsMessageWarning());
			Test->TestTrue(TEXT("F83: system 42 is still active"), IsSystem42());
			Test->TestEqual(TEXT("F83: ... with the same objects"), C.Universe->GetCatalog().NumObjects(), ObjectsBefore);
			Test->TestTrue(TEXT("F83: the camera did not move"), C.Pawn->GetCameraPositionM() == CameraBefore);
			Test->TestTrue(TEXT("F64: a failed jump keeps the galaxy map"), C.Controller->IsGalaxyMap());
			C.Controller->RemoveBookmark(UnknownIndex);
		}
		C.Controller->ToggleGalaxyMap();
		Test->TestFalse(TEXT("F64: the second N leaves the galaxy map"), C.Controller->IsGalaxyMap());
		Test->TestTrue(TEXT("F64: ... in system 42 (not back in the solar system)"), IsSystem42());
		Test->TestEqual(TEXT("F64: ... at the view from before the galaxy map"), C.Pawn->GetFocusId().ToString(), FocusIn42);
		Test->TestTrue(TEXT("back to Sol"), C.Controller->ReturnToSol());
		return true;
	}));

	// Clean up for the following runtime scenarios: the solar system, the clock and the movement speed as this scenario found
	// them, and no test bookmarks or saves.
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Test, State]()
	{
		const FAuditContext C = FAuditContext::Get();
		if (C.IsValid())
		{
			for (int32 Index = C.Exploration->GetLog().Bookmarks.Num() - 1; Index >= 0; --Index)
			{
				const FString BookmarkName = C.Exploration->GetLog().Bookmarks[Index].Name;
				if (BookmarkName == UnknownAnchorBookmark || BookmarkName.StartsWith(AuditBookmark))
				{
					C.Controller->RemoveBookmark(Index);
				}
			}
			Test->TestTrue(TEXT("back to Sol"), C.Controller->ReturnToSol());
			const double RestoreTimeS = State->StartTimeS;
			const double RestoreRate = State->StartRate;
			const bool bRestorePaused = State->bStartPaused;
			C.Clock->ApplyControl(TEXT("AuditRestoreClock"), [RestoreTimeS, RestoreRate, bRestorePaused](FRueSimulationClock& Clock)
			{
				bRestorePaused ? Clock.Pause() : Clock.Resume();
				const ERueClockResult RateResult = Clock.SetRate(RestoreRate);
				const ERueClockResult TimeResult = Clock.SetSecondsSinceJ2000(RestoreTimeS);
				return RateResult != ERueClockResult::Ok ? RateResult : TimeResult;
			});
			C.Pawn->MoveSpeedMultiplier = State->StartMoveSpeed;
		}
		DeleteAuditSlots();
		Rue::Tests::EndRuntimeScenario(TEXT("auditcontroller"));
		return true;
	}));
	return true;
}

#endif
