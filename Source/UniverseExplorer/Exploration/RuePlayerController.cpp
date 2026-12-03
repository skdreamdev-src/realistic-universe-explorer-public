#include "Exploration/RuePlayerController.h"

#include "Core/RueClockSubsystem.h"
#include "Core/RueSelectionSubsystem.h"
#include "Core/RueUniverseSubsystem.h"
#include "Core/RueUserSettings.h"
#include "GameFramework/GameUserSettings.h"
#include "HAL/IConsoleManager.h"
#include "Misc/App.h"
#include "Engine/GameInstance.h"
#include "Procedural/RueRandom.h"
#include "Procedural/RueStarSystemGenerator.h"
#include "EngineUtils.h"
#include "Engine/Engine.h"
#include "Engine/GameEngine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Exploration/RueExplorationSubsystem.h"
#include "Exploration/RueExplorerPawn.h"
#include "Framework/Application/SlateApplication.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "Astronomy/RueUnits.h"
#include "Rendering/RueGalaxyView.h"
#include "Rendering/RueSystemView.h"
#include "Simulation/RueSimulationSubsystem.h"
#include "Slate/SceneViewport.h"
#include "UI/SRueMainOverlay.h"
#include "UniverseExplorer.h"

namespace
{
	/** Clicks in the view and on the object list's rows share one double-click window (F71). */
	constexpr double DoubleClickSeconds = FRueListClickTracker::DoubleClickSeconds;
	const FName LookName(TEXT("Look")), LookPadName(TEXT("LookGamepad")), ZoomName(TEXT("Zoom")), MoveName(TEXT("Move")),
		BoostName(TEXT("Boost")), SelectName(TEXT("Select")), SelectCentreName(TEXT("SelectCentre")), FocusName(TEXT("Focus")), ClearName(TEXT("Clear")),
		PauseName(TEXT("Pause")), FasterName(TEXT("Faster")), SlowerName(TEXT("Slower")), ReverseName(TEXT("Reverse")),
		ToggleUiName(TEXT("ToggleUi")), ToggleOrbitsName(TEXT("ToggleOrbits")), ToggleLabelsName(TEXT("ToggleLabels")),
		ToggleModeName(TEXT("ToggleMode")), ToggleDebugName(TEXT("ToggleDebug")), RollName(TEXT("Roll")), ToggleShipName(TEXT("ToggleShip")),
		LandName(TEXT("Land")), BookmarkName(TEXT("Bookmark")), MapName(TEXT("Map")), QuickSaveName(TEXT("QuickSave")), QuickLoadName(TEXT("QuickLoad")),
		NewSystemName(TEXT("NewSystem")), HomeSystemName(TEXT("HomeSystem")), GalaxyMapName(TEXT("GalaxyMap")), SettingsName(TEXT("Settings"));

	/** Galaxy map: the Milky Way seen from this far above its north pole (pc). */
	constexpr double GalaxyMapDistancePc = 45000.0;
	/** "New system" picks a random galaxy star within this distance of the camera (pc). */
	constexpr double NewSystemSearchRadiusPc = 50.0;
	/** Client size of the window when the display mode goes from a full-screen mode to windowed (px; fitted to the work area). */
	constexpr int32 WindowedSizeX = 1280;
	constexpr int32 WindowedSizeY = 720;

	EWindowMode::Type ToWindowMode(ERueDisplayMode Mode)
	{
		return Mode == ERueDisplayMode::Fullscreen ? EWindowMode::Fullscreen
			: (Mode == ERueDisplayMode::Borderless ? EWindowMode::WindowedFullscreen : EWindowMode::Windowed);
	}

	/** The game window's viewport; null without a game window (-nullrhi). */
	FSceneViewport* GameWindowViewport()
	{
		return FApp::CanEverRender() && GEngine && GEngine->GameViewport ? GEngine->GameViewport->Viewport : nullptr;
	}
}

ARuePlayerController::ARuePlayerController()
{
	bShowMouseCursor = true;
	bEnableClickEvents = false;
}

UInputAction* ARuePlayerController::MakeAction(const TCHAR* Name, int32 ValueType)
{
	if (const TObjectPtr<UInputAction>* Existing = Actions.Find(FName(Name)))
	{
		return *Existing; // a key-mapping rebuild (M10) keeps the actions the input component is bound to
	}
	UInputAction* Action = NewObject<UInputAction>(this, FName(FString(TEXT("IA_")) + Name));
	Action->ValueType = static_cast<EInputActionValueType>(ValueType);
	Actions.Add(FName(Name), Action);
	return Action;
}

void ARuePlayerController::CreateInputActions()
{
	// Each call builds a fresh mapping context (the actions are created once): the M10 in-app
	// rebinding swaps the whole context in RebuildKeyMappings.
	MappingContext = NewObject<UInputMappingContext>(this, MakeUniqueObjectName(this, UInputMappingContext::StaticClass(), TEXT("IMC_RueExplorer")));
	const int32 Bool = static_cast<int32>(EInputActionValueType::Boolean);
	const int32 Axis1D = static_cast<int32>(EInputActionValueType::Axis1D);
	const int32 Axis2D = static_cast<int32>(EInputActionValueType::Axis2D);
	const int32 Axis3D = static_cast<int32>(EInputActionValueType::Axis3D);

	// The user's keyboard remapping (M9 file, M10 settings panel): the keyboard key of a remappable
	// single-key action. Gamepad, mouse and the movement axes stay fixed.
	FRueUserSettings UserSettings;
	if (const UGameInstance* GameInstance = GetGameInstance())
	{
		if (const URueUserSettingsSubsystem* Settings = GameInstance->GetSubsystem<URueUserSettingsSubsystem>())
		{
			UserSettings = Settings->Get();
		}
	}
	AppliedKeyBindings = UserSettings.KeyBindings;
	auto Map = [this, &UserSettings](UInputAction* Action, const FKey& DefaultKey, bool bNegate = false, EInputAxisSwizzle Swizzle = EInputAxisSwizzle::YXZ, bool bSwizzle = false)
	{
		FKey Key = DefaultKey;
		const FName ActionName(*Action->GetName().RightChop(3)); // "IA_<name>"
		if (FRueUserSettings::DefaultKey(ActionName) == DefaultKey)
		{
			Key = UserSettings.KeyFor(ActionName);
		}
		FEnhancedActionKeyMapping& Mapping = MappingContext->MapKey(Action, Key);
		if (bSwizzle)
		{
			UInputModifierSwizzleAxis* SwizzleModifier = NewObject<UInputModifierSwizzleAxis>(this);
			SwizzleModifier->Order = Swizzle;
			Mapping.Modifiers.Add(SwizzleModifier);
		}
		if (bNegate)
		{
			Mapping.Modifiers.Add(NewObject<UInputModifierNegate>(this));
		}
	};

	Map(MakeAction(TEXT("Look"), Axis2D), EKeys::Mouse2D);
	UInputAction* LookPad = MakeAction(TEXT("LookGamepad"), Axis2D);
	Map(LookPad, EKeys::Gamepad_Right2D);
	UInputAction* Zoom = MakeAction(TEXT("Zoom"), Axis1D);
	Map(Zoom, EKeys::MouseWheelAxis);
	Map(Zoom, EKeys::Gamepad_RightTriggerAxis);
	Map(Zoom, EKeys::Gamepad_LeftTriggerAxis, true);
	UInputAction* Move = MakeAction(TEXT("Move"), Axis3D);
	Map(Move, EKeys::W);
	Map(Move, EKeys::S, true);
	Map(Move, EKeys::D, false, EInputAxisSwizzle::YXZ, true);
	Map(Move, EKeys::A, true, EInputAxisSwizzle::YXZ, true);
	Map(Move, EKeys::E, false, EInputAxisSwizzle::ZYX, true);
	Map(Move, EKeys::Q, true, EInputAxisSwizzle::ZYX, true);
	Map(Move, EKeys::Gamepad_LeftY);
	Map(Move, EKeys::Gamepad_LeftX, false, EInputAxisSwizzle::YXZ, true);
	UInputAction* Boost = MakeAction(TEXT("Boost"), Bool);
	Map(Boost, EKeys::LeftShift);
	Map(Boost, EKeys::Gamepad_LeftShoulder);
	Map(MakeAction(TEXT("Select"), Bool), EKeys::LeftMouseButton);
	// The gamepad has no cursor: RB selects what is nearest the centre of the view, so A (focus) and B (deselect) act on a
	// selection the gamepad can make (UX_SPECIFICATION.md "gamepad-ready"). Fixed, like the other gamepad buttons.
	Map(MakeAction(TEXT("SelectCentre"), Bool), EKeys::Gamepad_RightShoulder);
	UInputAction* Focus = MakeAction(TEXT("Focus"), Bool);
	Map(Focus, EKeys::F);
	Map(Focus, EKeys::Gamepad_FaceButton_Bottom);
	UInputAction* Clear = MakeAction(TEXT("Clear"), Bool);
	Map(Clear, EKeys::Escape);
	Map(Clear, EKeys::Gamepad_FaceButton_Right);
	UInputAction* Pause = MakeAction(TEXT("Pause"), Bool);
	Map(Pause, EKeys::SpaceBar);
	Map(Pause, EKeys::Gamepad_Special_Right);
	UInputAction* Faster = MakeAction(TEXT("Faster"), Bool);
	Map(Faster, EKeys::Period);
	Map(Faster, EKeys::Gamepad_DPad_Right);
	UInputAction* Slower = MakeAction(TEXT("Slower"), Bool);
	Map(Slower, EKeys::Comma);
	Map(Slower, EKeys::Gamepad_DPad_Left);
	Map(MakeAction(TEXT("Reverse"), Bool), EKeys::R);
	Map(MakeAction(TEXT("ToggleUi"), Bool), EKeys::H);
	Map(MakeAction(TEXT("ToggleOrbits"), Bool), EKeys::O);
	Map(MakeAction(TEXT("ToggleLabels"), Bool), EKeys::L);
	UInputAction* Mode = MakeAction(TEXT("ToggleMode"), Bool);
	Map(Mode, EKeys::Tab);
	Map(Mode, EKeys::Gamepad_FaceButton_Top);
	Map(MakeAction(TEXT("ToggleDebug"), Bool), EKeys::F3);
	// M5: spacecraft, landing, bookmarks, map, quick save / load.
	UInputAction* Roll = MakeAction(TEXT("Roll"), Axis1D);
	Map(Roll, EKeys::C);
	Map(Roll, EKeys::Z, true);
	UInputAction* ShipAction = MakeAction(TEXT("ToggleShip"), Bool);
	Map(ShipAction, EKeys::V);
	Map(ShipAction, EKeys::Gamepad_FaceButton_Left);
	UInputAction* Land = MakeAction(TEXT("Land"), Bool);
	Map(Land, EKeys::J);
	Map(Land, EKeys::Gamepad_DPad_Down);
	Map(MakeAction(TEXT("Bookmark"), Bool), EKeys::B);
	UInputAction* MapAction = MakeAction(TEXT("Map"), Bool);
	Map(MapAction, EKeys::M);
	Map(MapAction, EKeys::Gamepad_DPad_Up);
	Map(MakeAction(TEXT("QuickSave"), Bool), EKeys::F5);
	Map(MakeAction(TEXT("QuickLoad"), Bool), EKeys::F9);
	// M6: procedural systems.
	Map(MakeAction(TEXT("NewSystem"), Bool), EKeys::G);
	Map(MakeAction(TEXT("HomeSystem"), Bool), EKeys::Home);
	// M7: galaxy map.
	Map(MakeAction(TEXT("GalaxyMap"), Bool), EKeys::N);
	// M9: settings panel.
	Map(MakeAction(TEXT("Settings"), Bool), EKeys::F10);
}

void ARuePlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	CreateInputActions();
	UEnhancedInputComponent* Input = Cast<UEnhancedInputComponent>(InputComponent);
	if (!Input)
	{
		UE_LOG(LogRue, Error, TEXT("Enhanced Input component missing; check DefaultInput.ini DefaultInputComponentClass"));
		return;
	}
	Input->BindAction(Actions[LookName], ETriggerEvent::Triggered, this, &ARuePlayerController::OnLook);
	Input->BindAction(Actions[LookPadName], ETriggerEvent::Triggered, this, &ARuePlayerController::OnLookGamepad);
	Input->BindAction(Actions[ZoomName], ETriggerEvent::Triggered, this, &ARuePlayerController::OnZoom);
	Input->BindAction(Actions[MoveName], ETriggerEvent::Triggered, this, &ARuePlayerController::OnMove);
	Input->BindAction(Actions[BoostName], ETriggerEvent::Started, this, &ARuePlayerController::OnBoostStarted);
	Input->BindAction(Actions[BoostName], ETriggerEvent::Completed, this, &ARuePlayerController::OnBoostCompleted);
	Input->BindAction(Actions[SelectName], ETriggerEvent::Started, this, &ARuePlayerController::OnSelect);
	Input->BindAction(Actions[SelectCentreName], ETriggerEvent::Started, this, &ARuePlayerController::OnSelectCentre);
	Input->BindAction(Actions[FocusName], ETriggerEvent::Started, this, &ARuePlayerController::OnFocus);
	Input->BindAction(Actions[ClearName], ETriggerEvent::Started, this, &ARuePlayerController::OnClear);
	Input->BindAction(Actions[PauseName], ETriggerEvent::Started, this, &ARuePlayerController::OnPause);
	Input->BindAction(Actions[FasterName], ETriggerEvent::Started, this, &ARuePlayerController::OnFaster);
	Input->BindAction(Actions[SlowerName], ETriggerEvent::Started, this, &ARuePlayerController::OnSlower);
	Input->BindAction(Actions[ReverseName], ETriggerEvent::Started, this, &ARuePlayerController::OnReverse);
	Input->BindAction(Actions[ToggleUiName], ETriggerEvent::Started, this, &ARuePlayerController::OnToggleUi);
	Input->BindAction(Actions[ToggleOrbitsName], ETriggerEvent::Started, this, &ARuePlayerController::OnToggleOrbits);
	Input->BindAction(Actions[ToggleLabelsName], ETriggerEvent::Started, this, &ARuePlayerController::OnToggleLabels);
	Input->BindAction(Actions[ToggleModeName], ETriggerEvent::Started, this, &ARuePlayerController::OnToggleMode);
	Input->BindAction(Actions[ToggleDebugName], ETriggerEvent::Started, this, &ARuePlayerController::OnToggleDebug);
	Input->BindAction(Actions[RollName], ETriggerEvent::Triggered, this, &ARuePlayerController::OnRoll);
	Input->BindAction(Actions[ToggleShipName], ETriggerEvent::Started, this, &ARuePlayerController::OnToggleShip);
	Input->BindAction(Actions[LandName], ETriggerEvent::Started, this, &ARuePlayerController::OnLand);
	Input->BindAction(Actions[BookmarkName], ETriggerEvent::Started, this, &ARuePlayerController::OnBookmark);
	Input->BindAction(Actions[MapName], ETriggerEvent::Started, this, &ARuePlayerController::OnMap);
	Input->BindAction(Actions[QuickSaveName], ETriggerEvent::Started, this, &ARuePlayerController::OnQuickSave);
	Input->BindAction(Actions[QuickLoadName], ETriggerEvent::Started, this, &ARuePlayerController::OnQuickLoad);
	Input->BindAction(Actions[NewSystemName], ETriggerEvent::Started, this, &ARuePlayerController::OnNewSystem);
	Input->BindAction(Actions[HomeSystemName], ETriggerEvent::Started, this, &ARuePlayerController::OnHomeSystem);
	Input->BindAction(Actions[GalaxyMapName], ETriggerEvent::Started, this, &ARuePlayerController::OnGalaxyMap);
	Input->BindAction(Actions[SettingsName], ETriggerEvent::Started, this, &ARuePlayerController::OnSettings);
}

void ARuePlayerController::BeginPlay()
{
	Super::BeginPlay();
	if (!IsLocalController())
	{
		return;
	}
	if (UEnhancedInputLocalPlayerSubsystem* InputSubsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
	{
		InputSubsystem->AddMappingContext(MappingContext, 0);
	}

	FInputModeGameAndUI InputMode;
	InputMode.SetHideCursorDuringCapture(false);
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	SetInputMode(InputMode);

	ApplyUserSettings(true); // builds the overlay with the user's text scale and contrast
}

void ARuePlayerController::RebuildOverlay(bool bKeepUiState)
{
	if (!GEngine || !GEngine->GameViewport)
	{
		return;
	}
	// F112: the overlay being replaced (a text size or contrast change) hands over what only it keeps: the open tab, the
	// search, a key capture in progress, the settings panel's status line ("All settings restored ...") and the scroll
	// positions. It is kept alive until the new overlay, in the viewport, has taken them over. A forced apply of the
	// settings (bKeepUiState false: startup, the start of each runtime scenario) builds a fresh overlay instead.
	const TSharedPtr<SRueMainOverlay> Previous = Overlay;
	if (Previous.IsValid())
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(Previous.ToSharedRef());
	}
	const URueUserSettingsSubsystem* Settings = GetGameInstance() ? GetGameInstance()->GetSubsystem<URueUserSettingsSubsystem>() : nullptr;
	Overlay = SNew(SRueMainOverlay).Controller(this)
		.TextScale(Settings ? Settings->Get().UiScale : 1.0f)
		.HighContrast(Settings && Settings->Get().bHighContrast);
	GEngine->GameViewport->AddViewportWidgetContent(Overlay.ToSharedRef(), 10);
	Overlay->SetVisibility(bUiVisible ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed);
	if (Previous.IsValid() && bKeepUiState)
	{
		Overlay->CarryOverUiState(*Previous);
	}
}

void ARuePlayerController::RebuildKeyMappings()
{
	UEnhancedInputLocalPlayerSubsystem* InputSubsystem = GetLocalPlayer() ? ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()) : nullptr;
	if (InputSubsystem && MappingContext)
	{
		InputSubsystem->RemoveMappingContext(MappingContext);
	}
	CreateInputActions();
	if (InputSubsystem)
	{
		InputSubsystem->AddMappingContext(MappingContext, 0);
	}
}

bool ARuePlayerController::IsKeyMapped(FName ActionName, const FKey& Key) const
{
	const TObjectPtr<UInputAction>* Action = Actions.Find(ActionName);
	if (!MappingContext || !Action)
	{
		return false;
	}
	return MappingContext->GetMappings().ContainsByPredicate([&](const FEnhancedActionKeyMapping& Mapping) { return Mapping.Action == *Action && Mapping.Key == Key; });
}

FString ARuePlayerController::RebindKey(FName ActionName, const FKey& Key)
{
	URueUserSettingsSubsystem* Subsystem = GetGameInstance() ? GetGameInstance()->GetSubsystem<URueUserSettingsSubsystem>() : nullptr;
	if (!Subsystem)
	{
		return TEXT("settings are not available");
	}
	FRueUserSettings Changed = Subsystem->Get();
	const FString Error = Changed.Rebind(ActionName, Key);
	if (Error.IsEmpty())
	{
		Subsystem->Set(Changed);
		ApplyUserSettings(); // swaps the mapping context now
		if (URueExplorationSubsystem* Exploration = GetExploration())
		{
			Exploration->PostMessage(FString::Printf(TEXT("%s is now on %s"), *FRueUserSettings::ActionLabel(ActionName), *Key.GetDisplayName().ToString()));
		}
	}
	return Error;
}

void ARuePlayerController::ApplyUserSettings(bool bForce)
{
	URueUserSettingsSubsystem* Subsystem = GetGameInstance() ? GetGameInstance()->GetSubsystem<URueUserSettingsSubsystem>() : nullptr;
	if (!Subsystem || (!bForce && Subsystem->GetRevision() == AppliedSettingsRevision))
	{
		return;
	}
	AppliedSettingsRevision = Subsystem->GetRevision();
	const FRueUserSettings& S = Subsystem->Get();
	if (ARueExplorerPawn* Explorer = GetExplorerPawn())
	{
		Explorer->LookSensitivity = BaseLookSensitivity * S.LookSensitivity;
		if (S.MovementSpeed != AppliedMoveSpeed)
		{
			Explorer->MoveSpeedMultiplier = S.MovementSpeed; // the mouse wheel changes it further during play
			AppliedMoveSpeed = S.MovementSpeed;
		}
	}
	bInvertLookY = S.bInvertLookY;
	if (MappingContext && !S.KeyBindings.OrderIndependentCompareEqual(AppliedKeyBindings))
	{
		RebuildKeyMappings(); // M10: rebinding takes effect immediately
	}
	if (bForce || S.UiScale != AppliedUiScale || S.bHighContrast != bAppliedHighContrast)
	{
		AppliedUiScale = S.UiScale;
		bAppliedHighContrast = S.bHighContrast;
		RebuildOverlay(!bForce); // a change keeps the overlay's UI state (F112); a forced apply starts from none
	}
	if (URueSimulationSubsystem* Simulation = GetWorld()->GetSubsystem<URueSimulationSubsystem>())
	{
		Simulation->SetGravityMode(S.bNBodyGravity ? ERueGravityMode::NBody : ERueGravityMode::Kepler);
	}
	if (ARueGalaxyView* Galaxy = GetGalaxyView())
	{
		Galaxy->SetEnhancedVisibility(S.bEnhancedVisibility);
	}
	if (AppliedQuality != static_cast<int32>(S.Quality))
	{
		AppliedQuality = static_cast<int32>(S.Quality);
		if (ARueGalaxyView* Galaxy = GetGalaxyView())
		{
			Galaxy->SetQualityLevel(S.Quality);
		}
		// The presets scale the galaxy budgets only. Render resolution stays the engine's: an explicit
		// 85% measured slower than its automatic default at 1280x720 on the audited iGPU (ADR-028).
	}
	if (AppliedDisplayMode != static_cast<int32>(S.DisplayMode))
	{
		// The first apply only records the stored choice: the window the game was launched with (command line,
		// or the engine's saved GameUserSettings) is kept, and the settings panel shows the mode in effect
		// (GetWindowDisplayMode). Applying it at startup used to switch the window to the stored 1920x1080 and
		// override -ResX/-ResY. Later the window follows a changed stored choice.
		const bool bFirstApply = AppliedDisplayMode == -1;
		AppliedDisplayMode = static_cast<int32>(S.DisplayMode);
		if (!bFirstApply)
		{
			ApplyWindowMode(S.DisplayMode);
		}
	}
}

ERueDisplayMode ARuePlayerController::GetWindowDisplayMode() const
{
	if (const FSceneViewport* WindowViewport = GameWindowViewport())
	{
		switch (WindowViewport->GetWindowMode())
		{
		case EWindowMode::Fullscreen: return ERueDisplayMode::Fullscreen;
		case EWindowMode::WindowedFullscreen: return ERueDisplayMode::Borderless;
		default: return ERueDisplayMode::Windowed;
		}
	}
	return URueUserSettingsSubsystem::GetOrDefault(GetGameInstance()).DisplayMode;
}

void ARuePlayerController::SetDisplayMode(ERueDisplayMode Mode)
{
	if (URueUserSettingsSubsystem* Subsystem = GetGameInstance() ? GetGameInstance()->GetSubsystem<URueUserSettingsSubsystem>() : nullptr)
	{
		FRueUserSettings Changed = Subsystem->Get();
		Changed.DisplayMode = Mode;
		Subsystem->Set(Changed); // saved; unchanged (no new revision) when Mode already was the stored choice
	}
	AppliedDisplayMode = static_cast<int32>(Mode); // ApplyUserSettings must not apply it a second time
	ApplyWindowMode(Mode); // also when the stored choice did not change: a fresh install, Alt+Enter or F11 set another mode
}

void ARuePlayerController::ApplyWindowMode(ERueDisplayMode Mode)
{
	UGameUserSettings* GameSettings = GEngine ? GEngine->GetGameUserSettings() : nullptr;
	FSceneViewport* WindowViewport = GameWindowViewport();
	if (!GameSettings || !WindowViewport || GetWindowDisplayMode() == Mode)
	{
		return;
	}
	const EWindowMode::Type WindowMode = ToWindowMode(Mode);
	FIntPoint Resolution = GameSettings->GetDesktopResolution();
	if (WindowMode == EWindowMode::Windowed)
	{
		// From a full-screen mode: a 1280 x 720 window, smaller when the monitor's work area is (the engine centres it).
		// The full-screen viewport's own size made a desktop-sized window whose frame ran past the work area. The engine
		// helper also rewrites the mode it is given (-Res=<w>x<h>f on the command line): it gets a copy, so the pick stands.
		int32 SizeX = WindowedSizeX;
		int32 SizeY = WindowedSizeY;
		EWindowMode::Type FittedMode = WindowMode;
		UGameEngine::DetermineGameWindowResolution(SizeX, SizeY, FittedMode, true, WindowViewport->GetCurrentMonitorIndex());
		Resolution = FIntPoint(SizeX, SizeY);
	}
	GameSettings->SetScreenResolution(Resolution);
	GameSettings->SetFullscreenMode(WindowMode);
	GameSettings->ApplySettings(false); // also saves GameUserSettings.ini, so the next start uses this window
}

void ARuePlayerController::OnSettings(const FInputActionValue&)
{
	ToggleSettingsPanel();
}

FString ARuePlayerController::KeyName(FName Action) const
{
	return URueUserSettingsSubsystem::GetOrDefault(GetGameInstance()).KeyName(Action);
}

void ARuePlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (Overlay.IsValid() && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(Overlay.ToSharedRef());
	}
	Overlay.Reset();
	Super::EndPlay(EndPlayReason);
}

void ARuePlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);
	ApplyUserSettings();
	if (bInitialViewSet)
	{
		const double Now = FPlatformTime::Seconds();
		if (Now >= NextSystemEntryCheckS)
		{
			NextSystemEntryCheckS = Now + 0.25;
			UpdateSystemEntry();
		}
		return;
	}
	ARueExplorerPawn* Explorer = GetExplorerPawn();
	URueSimulationSubsystem* Simulation = GetWorld()->GetSubsystem<URueSimulationSubsystem>();
	if (!Explorer || !Simulation || Simulation->GetEphemeris().Num() == 0)
	{
		return;
	}
	SetOpeningView();
	bInitialViewSet = true;
}

void ARuePlayerController::SetOpeningView()
{
	ARueExplorerPawn* Explorer = GetExplorerPawn();
	URueSimulationSubsystem* Simulation = GetWorld()->GetSubsystem<URueSimulationSubsystem>();
	if (!Explorer || !Simulation || Simulation->GetEphemeris().Num() == 0)
	{
		return;
	}
	const FRueEphemeris& Ephemeris = Simulation->GetEphemeris();
	const TArray<FRueBodyState>& States = Simulation->GetStates();
	FRueObjectId Earth;
	FRueObjectId::TryParse(TEXT("earth"), Earth);
	if (const FRueBodyState* EarthState = Simulation->FindState(Earth))
	{
		// Solar system: Earth, lit side towards the camera, Moon's orbit in view.
		const FVector3d ToSun = -EarthState->PositionM;
		Explorer->SnapToFocus(Earth, 6.0e7, FMath::Atan2(ToSun.Y, ToSun.X) + 0.75, 0.32);
		SelectObject(Earth);
		return;
	}
	// Any other system: the primary star from above, framing every orbit.
	const int32 Star = FMath::Max(0, Ephemeris.GetPrimaryStarIndex());
	double ExtentM = 0.0;
	for (const FRueBodyState& State : States)
	{
		ExtentM = FMath::Max(ExtentM, (State.PositionM - States[Star].PositionM).Size());
	}
	const double StarRadiusM = Ephemeris.GetRecord(Star).MeanRadiusM.Get(7.0e8);
	Explorer->SnapToFocus(Ephemeris.GetRecord(Star).Id, FMath::Max(ExtentM * 2.5, StarRadiusM * 20.0), 0.6, 0.55);
	SelectObject(Ephemeris.GetRecord(Star).Id);
}

ARueExplorerPawn* ARuePlayerController::GetExplorerPawn() const
{
	return Cast<ARueExplorerPawn>(GetPawn());
}

ARueSystemView* ARuePlayerController::GetSystemView() const
{
	if (!CachedSystemView.IsValid() && GetWorld())
	{
		for (TActorIterator<ARueSystemView> It(GetWorld()); It; ++It)
		{
			CachedSystemView = *It;
			break;
		}
	}
	return CachedSystemView.Get();
}

bool ARuePlayerController::SelectObject(const FRueObjectId& Id)
{
	URueSelectionSubsystem* Selection = GetWorld()->GetSubsystem<URueSelectionSubsystem>();
	FString Error;
	if (!Selection || !Selection->Select(Id, &Error))
	{
		UE_LOG(LogRue, Warning, TEXT("Select failed: %s"), *Error);
		return false;
	}
	return true;
}

void ARuePlayerController::ClearSelection()
{
	if (URueSelectionSubsystem* Selection = GetWorld()->GetSubsystem<URueSelectionSubsystem>())
	{
		Selection->ClearSelection();
	}
}

FRueObjectId ARuePlayerController::GetSelectedId() const
{
	const URueSelectionSubsystem* Selection = GetWorld() ? GetWorld()->GetSubsystem<URueSelectionSubsystem>() : nullptr;
	return Selection ? Selection->GetSelected() : FRueObjectId();
}

void ARuePlayerController::RevalidateSelection()
{
	const URueUniverseSubsystem* Universe = GetGameInstance() ? GetGameInstance()->GetSubsystem<URueUniverseSubsystem>() : nullptr;
	const FRueObjectId Selected = GetSelectedId();
	if (!Universe || !Selected.IsValid() || Universe->IsKnownObject(Selected))
	{
		return;
	}
	// The star body of a galaxy-star system ("<star id>.star", see VisitGalaxyStar) stays selected as that galaxy star,
	// which every system can show. A stale ID would read "No selection" in the inspector, leave F without a target and
	// make a save that warns when it is loaded.
	FString StarText = Selected.ToString();
	FRueObjectId Star;
	if (StarText.RemoveFromEnd(TEXT(".star"), ESearchCase::CaseSensitive) && FRueObjectId::TryParse(StarText, Star) && Universe->IsKnownObject(Star)
		&& SelectObject(Star))
	{
		return;
	}
	ClearSelection();
}

void ARuePlayerController::FocusOn(const FRueObjectId& Id)
{
	LeaveMapViews(); // flying to a body leaves the maps without restoring the old view
	if (ARueExplorerPawn* Explorer = GetExplorerPawn())
	{
		Explorer->FocusOn(Id);
	}
}

void ARuePlayerController::FocusSelected()
{
	const FRueObjectId Selected = GetSelectedId();
	if (Selected.IsValid())
	{
		FocusOn(Selected);
	}
}

void ARuePlayerController::ApplyTimeControl(ERueTimeControl Control)
{
	URueClockSubsystem* Clock = GetWorld()->GetSubsystem<URueClockSubsystem>();
	if (!Clock)
	{
		return;
	}
	switch (Control)
	{
	case ERueTimeControl::TogglePause: Clock->ApplyControl(TEXT("TogglePause"), [](FRueSimulationClock& C) { C.TogglePause(); return ERueClockResult::Ok; }); break;
	case ERueTimeControl::Slower: Clock->ApplyControl(TEXT("Slower"), [](FRueSimulationClock& C) { return C.Slower(); }); break;
	case ERueTimeControl::Faster: Clock->ApplyControl(TEXT("Faster"), [](FRueSimulationClock& C) { return C.Faster(); }); break;
	case ERueTimeControl::Reverse: Clock->ApplyControl(TEXT("Reverse"), [](FRueSimulationClock& C) { return C.ReverseDirection(); }); break;
	case ERueTimeControl::Reset: Clock->ApplyControl(TEXT("Reset"), [](FRueSimulationClock& C) { C.ResetToScenarioStart(); return ERueClockResult::Ok; }); break;
	case ERueTimeControl::StepBackDay: Clock->ApplyControl(TEXT("Step"), [](FRueSimulationClock& C) { return C.Step(-86400.0); }); break;
	case ERueTimeControl::StepForwardDay: Clock->ApplyControl(TEXT("Step"), [](FRueSimulationClock& C) { return C.Step(86400.0); }); break;
	case ERueTimeControl::RealTime: Clock->ApplyControl(TEXT("RealTime"), [](FRueSimulationClock& C) { return C.SetRate(1.0); }); break;
	}
}

void ARuePlayerController::ToggleOrbits()
{
	if (ARueSystemView* View = GetSystemView())
	{
		View->SetOrbitsVisible(!View->AreOrbitsVisible());
		OrbitLineChoices.Reset(); // every line follows the global toggle again
	}
}

bool ARuePlayerController::AreOrbitsVisible() const
{
	const ARueSystemView* View = GetSystemView();
	return View && View->AreOrbitsVisible();
}

void ARuePlayerController::ToggleOrbitOf(const FRueObjectId& Id)
{
	if (Id.IsValid())
	{
		OrbitLineChoices.Toggle(Id, AreOrbitsVisible(), GetActiveCatalogRevision());
	}
}

bool ARuePlayerController::IsOrbitShown(const FRueObjectId& Id) const
{
	// Choices made in another star system no longer apply (FRueOrbitLineChoices): IDs of a system left and come back to
	// are the same, its lines follow the global toggle again.
	return OrbitLineChoices.IsShown(Id, AreOrbitsVisible(), GetActiveCatalogRevision());
}

uint32 ARuePlayerController::GetActiveCatalogRevision() const
{
	const UGameInstance* GameInstance = GetGameInstance();
	const URueUniverseSubsystem* Universe = GameInstance ? GameInstance->GetSubsystem<URueUniverseSubsystem>() : nullptr;
	return Universe ? Universe->GetCatalog().GetRevision() : 0;
}

void ARuePlayerController::ToggleUi()
{
	bUiVisible = !bUiVisible;
	if (Overlay.IsValid())
	{
		Overlay->SetVisibility(bUiVisible ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed);
	}
}

void ARuePlayerController::ToggleCameraMode()
{
	LeaveMapViews();
	if (ARueExplorerPawn* Explorer = GetExplorerPawn())
	{
		// Orbit <-> free; from the ship, orbit its reference body.
		Explorer->SetCameraMode(Explorer->GetCameraMode() == ERueCameraMode::Free ? ERueCameraMode::Orbit
			: (Explorer->GetCameraMode() == ERueCameraMode::Ship ? ERueCameraMode::Orbit : ERueCameraMode::Free));
	}
}

FRueObjectId ARuePlayerController::PickAt(const FVector2D& ScreenPosition, double MinRadiusPixels) const
{
	const ARueSystemView* View = GetSystemView();
	if (!View)
	{
		return FRueObjectId();
	}
	double BestDistance = TNumericLimits<double>::Max();
	FRueObjectId Best;
	auto Consider = [&](const FRueObjectId& Id, const FVector& PositionUU, double AngularRadiusRad, double MaxRadiusPixels)
	{
		FVector2D Screen;
		if (!ProjectWorldLocationToScreen(PositionUU, Screen))
		{
			return;
		}
		FVector2D EdgeScreen;
		double RadiusPixels = 0.0;
		const FVector Edge = PositionUU + PlayerCameraManager->GetCameraRotation().Quaternion().GetRightVector()
			* (PositionUU.Size() * FMath::Tan(FMath::Min(AngularRadiusRad, 1.4)));
		if (ProjectWorldLocationToScreen(Edge, EdgeScreen))
		{
			RadiusPixels = FMath::Min((EdgeScreen - Screen).Size(), MaxRadiusPixels);
		}
		const double Distance = (Screen - ScreenPosition).Size();
		if (Distance <= FMath::Max(MinRadiusPixels, RadiusPixels) && Distance < BestDistance)
		{
			BestDistance = Distance;
			Best = Id;
		}
	};
	for (const FRueBodyPlacement& Placement : View->GetPlacements())
	{
		Consider(Placement.Id, Placement.PositionUU, Placement.AngularRadiusRad, TNumericLimits<double>::Max());
	}
	// Galaxy-scale markers (M7). Extended objects are picked within at most 60 px of their centre, so a
	// galaxy filling the screen does not swallow every click.
	if (const ARueGalaxyView* Galaxy = GetGalaxyView())
	{
		for (const FRueGalaxyMarker& Marker : Galaxy->GetMarkers())
		{
			Consider(Marker.Id, Marker.PositionUU, Marker.AngularRadiusRad, 60.0);
		}
	}
	return Best;
}

ARueGalaxyView* ARuePlayerController::GetGalaxyView() const
{
	if (!CachedGalaxyView.IsValid() && GetWorld())
	{
		for (TActorIterator<ARueGalaxyView> It(GetWorld()); It; ++It)
		{
			CachedGalaxyView = *It;
			break;
		}
	}
	return CachedGalaxyView.Get();
}

void ARuePlayerController::OnLook(const FInputActionValue& Value)
{
	if (IsInputKeyDown(EKeys::RightMouseButton))
	{
		if (ARueExplorerPawn* Explorer = GetExplorerPawn())
		{
			FVector2D Delta = Value.Get<FVector2D>();
			Delta.Y *= bInvertLookY ? -1.0 : 1.0; // M9 accessibility
			Explorer->AddLookInput(Delta);
		}
	}
}

void ARuePlayerController::OnLookGamepad(const FInputActionValue& Value)
{
	if (ARueExplorerPawn* Explorer = GetExplorerPawn())
	{
		Explorer->AddLookInput(Value.Get<FVector2D>() * 6.0);
	}
}

void ARuePlayerController::OnZoom(const FInputActionValue& Value)
{
	if (ARueExplorerPawn* Explorer = GetExplorerPawn())
	{
		Explorer->AddZoomInput(Value.Get<float>());
	}
}

void ARuePlayerController::OnMove(const FInputActionValue& Value)
{
	if (ARueExplorerPawn* Explorer = GetExplorerPawn())
	{
		Explorer->AddMoveInput(Value.Get<FVector>());
	}
}

void ARuePlayerController::OnBoostStarted(const FInputActionValue&)
{
	if (ARueExplorerPawn* Explorer = GetExplorerPawn())
	{
		Explorer->SetBoost(true);
	}
}

void ARuePlayerController::OnBoostCompleted(const FInputActionValue&)
{
	if (ARueExplorerPawn* Explorer = GetExplorerPawn())
	{
		Explorer->SetBoost(false);
	}
}

void ARuePlayerController::OnSelect(const FInputActionValue&)
{
	float MouseX = 0.0f, MouseY = 0.0f;
	if (!GetMousePosition(MouseX, MouseY))
	{
		return;
	}
	const FRueObjectId Picked = PickAt(FVector2D(MouseX, MouseY));
	if (!Picked.IsValid())
	{
		return;
	}
	const double Now = FPlatformTime::Seconds();
	if (Picked == LastClickedId && Now - LastClickTimeS < DoubleClickSeconds)
	{
		FocusOn(Picked);
	}
	SelectObject(Picked);
	LastClickedId = Picked;
	LastClickTimeS = Now;
}

FRueObjectId ARuePlayerController::SelectAtViewCentre()
{
	int32 SizeX = 0, SizeY = 0;
	GetViewportSize(SizeX, SizeY);
	if (SizeX <= 0 || SizeY <= 0)
	{
		return FRueObjectId(); // no game window (-nullrhi)
	}
	const FRueObjectId Picked = PickAt(FVector2D(SizeX * 0.5, SizeY * 0.5), GamepadPickRadiusPixels);
	return Picked.IsValid() && SelectObject(Picked) ? Picked : FRueObjectId();
}

void ARuePlayerController::DismissOrDeselect()
{
	// UX_SPECIFICATION.md: "Escape: close modal / clear context according to input priority". With the UI hidden (H)
	// the panel is not drawn, so the selection is cleared.
	if (bSettingsPanelVisible && bUiVisible)
	{
		ToggleSettingsPanel();
		return;
	}
	ClearSelection();
}

void ARuePlayerController::OnSelectCentre(const FInputActionValue&) { SelectAtViewCentre(); }
void ARuePlayerController::OnFocus(const FInputActionValue&) { FocusSelected(); }
void ARuePlayerController::OnClear(const FInputActionValue&) { DismissOrDeselect(); }
void ARuePlayerController::OnPause(const FInputActionValue&) { ApplyTimeControl(ERueTimeControl::TogglePause); }
void ARuePlayerController::OnFaster(const FInputActionValue&) { ApplyTimeControl(ERueTimeControl::Faster); }
void ARuePlayerController::OnSlower(const FInputActionValue&) { ApplyTimeControl(ERueTimeControl::Slower); }
void ARuePlayerController::OnReverse(const FInputActionValue&) { ApplyTimeControl(ERueTimeControl::Reverse); }
void ARuePlayerController::OnToggleUi(const FInputActionValue&) { ToggleUi(); }
void ARuePlayerController::OnToggleOrbits(const FInputActionValue&) { ToggleOrbits(); }
void ARuePlayerController::OnToggleLabels(const FInputActionValue&) { ToggleLabels(); }
void ARuePlayerController::OnToggleMode(const FInputActionValue&) { ToggleCameraMode(); }
void ARuePlayerController::OnToggleDebug(const FInputActionValue&) { ToggleDeveloperOverlay(); }
void ARuePlayerController::OnToggleShip(const FInputActionValue&) { ToggleShip(); }
void ARuePlayerController::OnLand(const FInputActionValue&) { ToggleLanding(); }
void ARuePlayerController::OnBookmark(const FInputActionValue&) { AddBookmark(); }
void ARuePlayerController::OnMap(const FInputActionValue&) { ToggleMapView(); }
void ARuePlayerController::OnQuickSave(const FInputActionValue&) { SaveToSlot(URueExplorationSubsystem::QuickSaveSlot); }
void ARuePlayerController::OnQuickLoad(const FInputActionValue&) { LoadFromSlot(URueExplorationSubsystem::QuickSaveSlot); }
void ARuePlayerController::OnNewSystem(const FInputActionValue&) { GenerateSystem(); }
void ARuePlayerController::OnHomeSystem(const FInputActionValue&) { ReturnToSol(); }

void ARuePlayerController::OnRoll(const FInputActionValue& Value)
{
	if (ARueExplorerPawn* Explorer = GetExplorerPawn())
	{
		Explorer->AddRollInput(Value.Get<float>());
	}
}

// --- M5 exploration ---------------------------------------------------------------------------

URueExplorationSubsystem* ARuePlayerController::GetExploration() const
{
	return GetWorld() ? GetWorld()->GetSubsystem<URueExplorationSubsystem>() : nullptr;
}

void ARuePlayerController::ToggleShip()
{
	ARueExplorerPawn* Explorer = GetExplorerPawn();
	URueExplorationSubsystem* Exploration = GetExploration();
	if (!Explorer || !Exploration)
	{
		return;
	}
	LeaveMapViews();
	if (Explorer->IsShipActive())
	{
		Explorer->ExitShip();
		Exploration->PostMessage(Explorer->GetShipState().Phase == ERueShipPhase::Landed
			? FString::Printf(TEXT("Left the ship: free camera (W A S D to move). Near the ship, press %s to get back in."), *KeyName(ToggleShipName))
			: FString::Printf(TEXT("Left the ship: free camera (%s: orbit camera)."), *KeyName(ToggleModeName)));
		return;
	}
	FString Message;
	const bool bEntered = Explorer->EnterShip(&Message);
	Exploration->PostMessage(Message, !bEntered);
}

void ARuePlayerController::ToggleLanding()
{
	ARueExplorerPawn* Explorer = GetExplorerPawn();
	URueExplorationSubsystem* Exploration = GetExploration();
	if (Explorer && Exploration)
	{
		const ERueShipPhase Before = Explorer->GetShipState().Phase;
		const FString Message = Explorer->ToggleLanding();
		Exploration->PostMessage(Message, Explorer->IsShipActive() && Before == ERueShipPhase::Flying && Explorer->GetShipState().Phase == ERueShipPhase::Flying);
	}
}

void ARuePlayerController::ToggleMapView()
{
	ARueExplorerPawn* Explorer = GetExplorerPawn();
	URueExplorationSubsystem* Exploration = GetExploration();
	URueSimulationSubsystem* Simulation = GetWorld()->GetSubsystem<URueSimulationSubsystem>();
	if (!Explorer || !Exploration || !Simulation || Simulation->GetStates().IsEmpty())
	{
		return;
	}
	if (bMapView)
	{
		bMapView = false;
		FString Error;
		if (Explorer->ApplyView(PreMapView, &Error))
		{
			Exploration->PostMessage(TEXT("Back to the 3D view."));
		}
		else
		{
			Exploration->PostMessage(Error, true);
		}
		return;
	}
	// From the galaxy map the system map replaces it: a second M returns to the view from before both maps.
	PreMapView = bGalaxyMap ? PreGalaxyMapView : Explorer->CaptureView();
	const FRueEphemeris& Ephemeris = Simulation->GetEphemeris();
	const TArray<FRueBodyState>& States = Simulation->GetStates();
	const int32 Star = FMath::Max(0, Ephemeris.GetPrimaryStarIndex());
	double ExtentM = 0.0;
	for (const FRueBodyState& State : States)
	{
		ExtentM = FMath::Max(ExtentM, (State.PositionM - States[Star].PositionM).Size());
	}
	// Look straight down on the ecliptic from 2.2 x the outermost body's distance.
	Explorer->SnapToFocus(Ephemeris.GetRecord(Star).Id, FMath::Max(ExtentM * 2.2, 1.0e9), Explorer->GetOrbitAzimuthRad(), 1.5);
	bMapView = true;
	bGalaxyMap = false;
	Exploration->PostMessage(FString::Printf(TEXT("System map (selection kept). %s returns to the 3D view; %s or double-click flies to a body."),
		*KeyName(MapName), *KeyName(FocusName)));
}

int32 ARuePlayerController::AddBookmark(const FString& Name)
{
	URueExplorationSubsystem* Exploration = GetExploration();
	if (!Exploration)
	{
		return INDEX_NONE;
	}
	FString Label = Name;
	if (Label.IsEmpty())
	{
		// Default: named after the body the stored view is anchored to (F120): the orbit camera's focus, the ship's reference
		// body, or in free flight and during a fly-to the nearest body (ARueExplorerPawn::CaptureView), not the focus left behind.
		const ARueExplorerPawn* Explorer = GetExplorerPawn();
		URueSimulationSubsystem* Simulation = GetWorld()->GetSubsystem<URueSimulationSubsystem>();
		if (Explorer && Simulation)
		{
			const FRueObjectId Anchor = Explorer->CaptureView().AnchorId;
			const int32 Index = Simulation->GetEphemeris().FindIndex(Anchor);
			const URueUniverseSubsystem* Universe = GetGameInstance() ? GetGameInstance()->GetSubsystem<URueUniverseSubsystem>() : nullptr;
			FRueGalaxyStar Star;
			if (Index != INDEX_NONE)
			{
				Label = FString::Printf(TEXT("%s%s"), *Simulation->GetEphemeris().GetRecord(Index).Name,
					Explorer->IsShipActive() ? TEXT(" (ship)") : TEXT(""));
			}
			else if (const FRueCelestialBodyRecord* Record = Universe ? Universe->FindRecordAnywhere(Anchor) : nullptr)
			{
				Label = Record->Name; // deep-sky object (M7)
			}
			else if (Universe && Universe->FindGalaxyStar(Anchor, Star))
			{
				Label = Star.Name; // galaxy star (M7)
			}
		}
	}
	return Exploration->AddBookmark(Label);
}

int32 ARuePlayerController::BookmarkObject(const FRueObjectId& Id, const FString& Name)
{
	URueExplorationSubsystem* Exploration = GetExploration();
	const ARueExplorerPawn* Explorer = GetExplorerPawn();
	if (!Exploration || !Explorer)
	{
		return INDEX_NONE;
	}
	FRueSavedView View;
	if (!Explorer->MakeOrbitViewOf(Id, View))
	{
		Exploration->PostMessage(FString::Printf(TEXT("Cannot bookmark '%s': it cannot be placed from here."), *Id.ToString()), true);
		return INDEX_NONE;
	}
	return Exploration->AddBookmarkView(Name, View);
}

void ARuePlayerController::GoToBookmark(int32 Index)
{
	// A failed jump changes nothing (the exploration subsystem undoes a system switch), so the maps stay too.
	URueExplorationSubsystem* Exploration = GetExploration();
	if (Exploration && Exploration->GoToBookmark(Index))
	{
		LeaveMapViews();
		RevalidateSelection(); // the bookmark may lie in another star system
	}
}

void ARuePlayerController::RemoveBookmark(int32 Index)
{
	if (URueExplorationSubsystem* Exploration = GetExploration())
	{
		Exploration->RemoveBookmark(Index);
	}
}

bool ARuePlayerController::SaveToSlot(const FString& Slot)
{
	URueExplorationSubsystem* Exploration = GetExploration();
	return Exploration && Exploration->SaveToSlot(Slot);
}

bool ARuePlayerController::LoadFromSlot(const FString& Slot)
{
	URueExplorationSubsystem* Exploration = GetExploration();
	if (!Exploration || !Exploration->LoadFromSlot(Slot))
	{
		return false;
	}
	LeaveMapViews();
	return true;
}

// --- M6 procedural systems --------------------------------------------------------------------

bool ARuePlayerController::GenerateSystem(TOptional<uint64> Seed)
{
	URueUniverseSubsystem* Universe = GetGameInstance() ? GetGameInstance()->GetSubsystem<URueUniverseSubsystem>() : nullptr;
	URueExplorationSubsystem* Exploration = GetExploration();
	ARueExplorerPawn* Explorer = GetExplorerPawn();
	if (!Universe || !Exploration || !Explorer)
	{
		return false;
	}
	// M7: without a seed, visit a random star of the procedural galaxy near the camera.
	const FRueGalaxyModel* Model = Universe->GetGalaxyModel();
	if (!Seed.IsSet() && Model)
	{
		// A random galaxy star within 50 pc (RandomStarNear: small probe spheres where stars are dense, the whole sphere
		// where they are sparse). Listing every star of the sphere here took seconds, and millions of stars in the bulge (F8).
		const uint64 PickSeed = FRueRandom::Mix(FPlatformTime::Cycles64() ^ static_cast<uint64>(FDateTime::UtcNow().GetTicks()));
		const FRueObjectId ActiveStarId = Universe->GetActiveGalaxyStar().IsSet() ? Universe->GetActiveGalaxyStar()->Id : FRueObjectId();
		FRueGalaxyStar Chosen;
		if (Model->RandomStarNear(Universe->SystemToGalactocentricPc(Explorer->GetCameraPositionM()), NewSystemSearchRadiusPc, PickSeed, Chosen, ActiveStarId))
		{
			if (!VisitGalaxyStar(Chosen.Id, false))
			{
				return false;
			}
			ClearSelection();
			SetOpeningView();
			return true;
		}
	}
	// A fresh seed from the wall clock when none is given; the seed is shown and saved, so the system can be revisited.
	const uint64 ChosenSeed = Seed.IsSet() ? *Seed : FRueRandom::Mix(FPlatformTime::Cycles64() ^ static_cast<uint64>(FDateTime::UtcNow().GetTicks()));
	FString Error;
	if (Explorer->IsShipActive())
	{
		Explorer->ExitShip();
	}
	if (!Universe->ActivateProceduralSystem(ChosenSeed, &Error))
	{
		Exploration->PostMessage(Error, true);
		return false;
	}
	LeaveMapViews();
	ClearSelection();
	SetOpeningView();
	const FRueObjectId Selected = GetSelectedId();
	const FRueCelestialBodyRecord* Star = Universe->GetCatalog().FindById(Selected);
	Exploration->PostMessage(FString::Printf(TEXT("Procedural system %s (seed %llu): %d objects. Generated from documented assumptions - not an observed system."),
		*Rue::Procedural::SystemName(ChosenSeed), ChosenSeed, Universe->GetCatalog().NumObjects()));
	return Star != nullptr;
}

bool ARuePlayerController::ReturnToSol()
{
	URueUniverseSubsystem* Universe = GetGameInstance() ? GetGameInstance()->GetSubsystem<URueUniverseSubsystem>() : nullptr;
	URueExplorationSubsystem* Exploration = GetExploration();
	ARueExplorerPawn* Explorer = GetExplorerPawn();
	if (!Universe || !Exploration || !Explorer)
	{
		return false;
	}
	if (Explorer->IsShipActive())
	{
		Explorer->ExitShip();
	}
	if (!Universe->ActivateStartupSystem())
	{
		Exploration->PostMessage(TEXT("The solar-system catalog could not be loaded (see the log)."), true);
		return false;
	}
	LeaveMapViews();
	ClearSelection();
	SetOpeningView();
	Exploration->PostMessage(TEXT("Back in the solar system."));
	return true;
}

// --- M7 galaxy scale --------------------------------------------------------------------------

FVector3d ARuePlayerController::FrameShiftSince(const FVector3d& PreviousOriginPc) const
{
	const URueUniverseSubsystem* Universe = GetGameInstance() ? GetGameInstance()->GetSubsystem<URueUniverseSubsystem>() : nullptr;
	// A point at the previous origin, expressed in the new frame: every old position moves by this.
	return Universe ? Universe->GalactocentricPcToSystemM(PreviousOriginPc) : FVector3d::ZeroVector;
}

bool ARuePlayerController::VisitGalaxyStar(const FRueObjectId& StarId, bool bFlyTo)
{
	URueUniverseSubsystem* Universe = GetGameInstance() ? GetGameInstance()->GetSubsystem<URueUniverseSubsystem>() : nullptr;
	URueExplorationSubsystem* Exploration = GetExploration();
	ARueExplorerPawn* Explorer = GetExplorerPawn();
	if (!Universe || !Exploration || !Explorer)
	{
		return false;
	}
	FRueObjectId StarBody;
	FRueObjectId::TryParse(StarId.ToString() + TEXT(".star"), StarBody);
	if (Universe->GetActiveGalaxyStar().IsSet() && Universe->GetActiveGalaxyStar()->Id == StarId)
	{
		if (bFlyTo)
		{
			SelectObject(StarBody);
			FocusOn(StarBody);
		}
		return true;
	}
	const FVector3d PreviousOriginPc = Universe->GetActiveSystemOriginPc();
	const bool bWasSelected = GetSelectedId() == StarId;
	if (Explorer->IsShipActive())
	{
		Explorer->ExitShip();
	}
	FString Error;
	if (!Universe->ActivateGalaxyStarSystem(StarId, &Error))
	{
		Exploration->PostMessage(Error, true);
		return false;
	}
	// Same place in the galaxy, new frame: the camera does not jump.
	Explorer->ShiftFrame(FrameShiftSince(PreviousOriginPc));
	if (!Explorer->CanLocate(Explorer->GetFocusId()) && Explorer->GetCameraMode() == ERueCameraMode::Orbit && !Explorer->IsTransitioning())
	{
		Explorer->SetCameraMode(ERueCameraMode::Free); // the old focus belonged to the previous system
	}
	LeaveMapViews();
	if (bWasSelected || bFlyTo)
	{
		SelectObject(StarBody);
	}
	RevalidateSelection(); // a body of the system just left is no longer selectable
	if (bFlyTo)
	{
		FocusOn(StarBody);
	}
	Exploration->PostMessage(FString::Printf(TEXT("Entered %s: a procedural star system of the procedural Milky Way (not observed), %d objects."),
		*Universe->GetActiveSystemName(), Universe->GetCatalog().NumObjects()));
	return true;
}

void ARuePlayerController::UpdateSystemEntry()
{
	URueUniverseSubsystem* Universe = GetGameInstance() ? GetGameInstance()->GetSubsystem<URueUniverseSubsystem>() : nullptr;
	ARueExplorerPawn* Explorer = GetExplorerPawn();
	const ARueGalaxyView* Galaxy = GetGalaxyView();
	// Not during a fly-to: a flight that starts inside another system (e.g. visiting a star from Earth)
	// would otherwise switch back on the first check. Entry is re-checked on arrival.
	if (!Universe || !Explorer || !Galaxy || !Universe->GetGalaxyModel() || Explorer->IsShipActive() || Explorer->IsTransitioning())
	{
		return;
	}
	const FVector3d Camera = Explorer->GetCameraPositionM();
	const double FromActiveM = Camera.Size(); // the active system's star sits at its origin
	// A galaxy star closer than the active system's star, within the entry distance.
	const FRueObjectId& NearestId = Galaxy->GetNearestStarId();
	const double NearestM = Galaxy->GetNearestStarDistancePc() * Rue::Units::MetersPerParsec;
	const bool bAlreadyActive = Universe->GetActiveGalaxyStar().IsSet() && Universe->GetActiveGalaxyStar()->Id == NearestId;
	if (NearestId.IsValid() && NearestM > 0.0 && NearestM < SystemEntryDistanceM && NearestM < FromActiveM && !bAlreadyActive)
	{
		VisitGalaxyStar(NearestId, false);
		return;
	}
	// The Sun, when another system is loaded.
	if (Universe->GetActiveProceduralSeed().IsSet())
	{
		FVector3d SunM;
		double RadiusM = 0.0;
		if (Universe->LocateGalaxyObject(Universe->GetHomeStarId(), SunM, RadiusM))
		{
			const double ToSun = (SunM - Camera).Size();
			if (ToSun < SystemEntryDistanceM && ToSun < FromActiveM)
			{
				const FVector3d PreviousOriginPc = Universe->GetActiveSystemOriginPc();
				UE_LOG(LogRue, Log, TEXT("System entry: camera %.4g au from the Sun, %.4g au from the active star (%s)"), ToSun / 1.495978707e11, FromActiveM / 1.495978707e11,
					*Universe->GetActiveSystemName());
				if (Universe->ActivateStartupSystem())
				{
					Explorer->ShiftFrame(FrameShiftSince(PreviousOriginPc));
					if (!Explorer->CanLocate(Explorer->GetFocusId()) && Explorer->GetCameraMode() == ERueCameraMode::Orbit && !Explorer->IsTransitioning())
					{
						Explorer->SetCameraMode(ERueCameraMode::Free);
					}
					LeaveMapViews();
					RevalidateSelection(); // a body of the system just left is no longer selectable
					if (URueExplorationSubsystem* Exploration = GetExploration())
					{
						Exploration->PostMessage(TEXT("Entered the solar system."));
					}
				}
			}
		}
	}
}

void ARuePlayerController::ToggleGravityMode()
{
	URueSimulationSubsystem* Simulation = GetWorld()->GetSubsystem<URueSimulationSubsystem>();
	URueExplorationSubsystem* Exploration = GetExploration();
	if (!Simulation || !Exploration)
	{
		return;
	}
	// The mode is a user setting (M9): it persists and is applied through ApplyUserSettings.
	URueUserSettingsSubsystem* Settings = GetGameInstance() ? GetGameInstance()->GetSubsystem<URueUserSettingsSubsystem>() : nullptr;
	auto Store = [this, Settings, Simulation](bool bNBody)
	{
		if (Settings)
		{
			FRueUserSettings Copy = Settings->Get();
			Copy.bNBodyGravity = bNBody;
			Settings->Set(Copy);
			ApplyUserSettings();
		}
		else
		{
			Simulation->SetGravityMode(bNBody ? ERueGravityMode::NBody : ERueGravityMode::Kepler);
		}
	};
	if (Simulation->GetGravityMode() == ERueGravityMode::NBody)
	{
		Store(false);
		Exploration->PostMessage(TEXT("Gravity: Kepler orbits (two-body, from the catalog elements)."));
		return;
	}
	if (!Simulation->IsNBodyAvailable())
	{
		Exploration->PostMessage(TEXT("N-body needs sourced state vectors; this system has none (procedural systems use Kepler orbits)."), true);
		return;
	}
	Store(true);
	Exploration->PostMessage(FString::Printf(TEXT("Gravity: N-body (%d bodies integrated together, 1500-2500 AD)."), Simulation->GetNBody().GetGravitationalParameters().Num()));
}

void ARuePlayerController::GoToEclipse(const FRueEclipse& Eclipse)
{
	URueSimulationSubsystem* Simulation = GetWorld()->GetSubsystem<URueSimulationSubsystem>();
	URueClockSubsystem* Clock = GetWorld()->GetSubsystem<URueClockSubsystem>();
	ARueExplorerPawn* Explorer = GetExplorerPawn();
	if (!Simulation || !Clock || !Explorer || !Simulation->GetEclipseSource().IsValid())
	{
		return;
	}
	const FRueEclipseSource& Source = Simulation->GetEclipseSource();
	const double Time = Eclipse.GreatestSecondsSinceJ2000;
	Clock->ApplyControl(TEXT("GoToEclipse"), [Time](FRueSimulationClock& C) { C.Pause(); return C.SetSecondsSinceJ2000(Time); });
	FVector3d Sun, Moon;
	if (!Source.GetApparentPositions(Time, Sun, Moon))
	{
		return;
	}
	LeaveMapViews();
	// Frame from the Sun's side of Earth (solar: the shadow near the disc centre) or Earth's side of the Moon (lunar), a little off the axis.
	const bool bSolar = Eclipse.Kind == ERueEclipseKind::Solar;
	const FRueObjectId Anchor = bSolar ? Source.GetPlanetId() : Source.GetMoonId();
	const FVector3d Toward = bSolar ? Sun.GetSafeNormal() : -Moon.GetSafeNormal();
	FRueSavedView View;
	View.Mode = ERueSavedViewMode::Orbit;
	View.AnchorId = Anchor;
	View.OrbitDistanceM = bSolar ? 4.0 * Source.GetBodies().EarthEquatorialRadiusM : 6.0 * Source.GetBodies().MoonRadiusM;
	View.OrbitAzimuthRad = FMath::Atan2(Toward.Y, Toward.X) + FMath::DegreesToRadians(bSolar ? 12.0 : 25.0);
	View.OrbitElevationRad = FMath::Asin(FMath::Clamp(Toward.Z, -1.0, 1.0)) + FMath::DegreesToRadians(bSolar ? 6.0 : 10.0);
	// "Go" changes time and framing only: ApplyView sets the movement speed from the view, so it carries the current one
	// (the user's setting or the mouse wheel), not the struct's default of 1.
	View.SpeedMultiplier = Explorer->MoveSpeedMultiplier;
	SelectObject(Anchor);
	Explorer->ApplyView(View);
	if (URueExplorationSubsystem* Exploration = GetExploration())
	{
		Exploration->PostMessage(FString::Printf(TEXT("%s %s eclipse, greatest at %s (paused)."), LexToString(Eclipse.Type),
			bSolar ? TEXT("solar") : TEXT("lunar"), *FRueSimulationClock::FormatTdbCalendar(Time)));
	}
}

void ARuePlayerController::ToggleGalaxyMap()
{
	URueUniverseSubsystem* Universe = GetGameInstance() ? GetGameInstance()->GetSubsystem<URueUniverseSubsystem>() : nullptr;
	URueExplorationSubsystem* Exploration = GetExploration();
	ARueExplorerPawn* Explorer = GetExplorerPawn();
	if (!Universe || !Exploration || !Explorer || !Universe->GetGalacticFrame().IsValid())
	{
		return;
	}
	if (bGalaxyMap)
	{
		bGalaxyMap = false;
		FString Error;
		const bool bRestored = Universe->EnsureObjectLoaded(PreGalaxyMapView.AnchorId, &Error) && Explorer->ApplyView(PreGalaxyMapView, &Error);
		RevalidateSelection(); // EnsureObjectLoaded can change the star system
		if (bRestored)
		{
			Exploration->PostMessage(TEXT("Back to the previous view."));
		}
		else
		{
			Exploration->PostMessage(Error, true);
		}
		return;
	}
	if (Explorer->IsShipActive())
	{
		Explorer->ExitShip();
	}
	// From the system map the galaxy map replaces it: the second N returns to the view from before both maps.
	PreGalaxyMapView = bMapView ? PreMapView : Explorer->CaptureView();
	FRueObjectId Home;
	FRueObjectId::TryParse(Rue::Galaxy::HomeGalaxyId, Home);
	// Look down on the disc from the Galactic north pole (its direction in the system's ecliptic axes).
	const FVector3d Pole = Universe->GetGalacticFrame().GetEclipticToGalactocentric().ApplyInverse(FVector3d(0.0, 0.0, 1.0));
	Explorer->SnapToFocus(Home, GalaxyMapDistancePc * Rue::Units::MetersPerParsec, FMath::Atan2(Pole.Y, Pole.X), FMath::Asin(FMath::Clamp(Pole.Z, -1.0, 1.0)));
	bGalaxyMap = true;
	bMapView = false;
	Exploration->PostMessage(FString::Printf(TEXT("Galaxy map: the Milky Way face-on from 45 kpc above its north pole. Its stars are a procedural model, not a catalog; %s returns."),
		*KeyName(GalaxyMapName)));
}

FString ARuePlayerController::GetScaleBandName() const
{
	const URueUniverseSubsystem* Universe = GetGameInstance() ? GetGameInstance()->GetSubsystem<URueUniverseSubsystem>() : nullptr;
	const ARueExplorerPawn* Explorer = GetExplorerPawn();
	if (!Universe || !Explorer)
	{
		return FString();
	}
	const FVector3d Camera = Explorer->GetCameraPositionM();
	const double FromSystemM = Camera.Size();
	if (FromSystemM < 200.0 * Rue::Units::MetersPerAstronomicalUnit)
	{
		// Below the mean sphere counts as near the planet: terrain can lie kilometres below it (M13 relief).
		return Explorer->HasFocusBody() && Explorer->GetAltitudeAboveFocusM() < 1.0e8 ? TEXT("Planet approach") : TEXT("Stellar system");
	}
	// Galactocentric distance decides the outer bands (the Milky Way's halo and satellites lie within ~100 kpc).
	const double FromCentrePc = Universe->SystemToGalactocentricPc(Camera).Size();
	if (FromCentrePc < 100000.0)
	{
		return FromSystemM < 1000.0 * Rue::Units::MetersPerParsec ? TEXT("Interstellar neighbourhood") : TEXT("Galaxy");
	}
	return FromCentrePc < 1.5e6 ? TEXT("Local Group") : TEXT("Extragalactic");
}

void ARuePlayerController::OnGalaxyMap(const FInputActionValue&) { ToggleGalaxyMap(); }