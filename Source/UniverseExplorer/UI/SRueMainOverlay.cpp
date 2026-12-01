#include "UI/SRueMainOverlay.h"

#include "Core/RueClockSubsystem.h"
#include "Core/RueUserSettings.h"
#include "Core/RueUniverseSubsystem.h"
#include "Developer/RueDebugOverlay.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Exploration/RueExplorationSubsystem.h"
#include "Exploration/RueExplorerPawn.h"
#include "Exploration/RuePlayerController.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/Paths.h"
#include "Simulation/RueEclipses.h"
#include "Simulation/RueSimulationSubsystem.h"
#include "Styling/CoreStyle.h"
#include "UI/RueFormat.h"
#include "UI/RueInspectorModel.h"
#include "Procedural/RueStarSystemGenerator.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "RueMainOverlay"

namespace
{
	// Palette (UX_SPECIFICATION.md); Construct switches to the high-contrast set (M9 accessibility).
	FLinearColor TextColor = FLinearColor(FColor(0xE8, 0xF0, 0xFA));
	FLinearColor SecondaryText = FLinearColor(FColor(0x9E, 0xAD, 0xC2));
	FLinearColor NebulaCyan = FLinearColor(FColor(0x4C, 0xC9, 0xF0));
	FLinearColor AlertAmber = FLinearColor(FColor(0xF2, 0xB8, 0x4B));
	FLinearColor ButtonColor = FLinearColor(0.06f, 0.14f, 0.28f, 0.95f);

	void UsePalette(bool bHighContrast)
	{
		TextColor = bHighContrast ? FLinearColor::White : FLinearColor(FColor(0xE8, 0xF0, 0xFA));
		SecondaryText = bHighContrast ? FLinearColor(FColor(0xDD, 0xE3, 0xEA)) : FLinearColor(FColor(0x9E, 0xAD, 0xC2));
		NebulaCyan = bHighContrast ? FLinearColor(FColor(0x7F, 0xE6, 0xFF)) : FLinearColor(FColor(0x4C, 0xC9, 0xF0));
		AlertAmber = bHighContrast ? FLinearColor(FColor(0xFF, 0xD0, 0x5C)) : FLinearColor(FColor(0xF2, 0xB8, 0x4B));
		ButtonColor = bHighContrast ? FLinearColor(0.0f, 0.22f, 0.45f, 1.0f) : FLinearColor(0.06f, 0.14f, 0.28f, 0.95f);
	}

	URueUserSettingsSubsystem* UserSettingsOf(const TWeakObjectPtr<ARuePlayerController>& Controller)
	{
		UWorld* World = Controller.IsValid() ? Controller->GetWorld() : nullptr;
		UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
		return GameInstance ? GameInstance->GetSubsystem<URueUserSettingsSubsystem>() : nullptr;
	}

	UWorld* WorldOf(const TWeakObjectPtr<ARuePlayerController>& Controller)
	{
		return Controller.IsValid() ? Controller->GetWorld() : nullptr;
	}

	URueSimulationSubsystem* SimulationOf(const TWeakObjectPtr<ARuePlayerController>& Controller)
	{
		UWorld* World = WorldOf(Controller);
		return World ? World->GetSubsystem<URueSimulationSubsystem>() : nullptr;
	}

	const URueUniverseSubsystem* UniverseOf(const TWeakObjectPtr<ARuePlayerController>& Controller)
	{
		UWorld* World = WorldOf(Controller);
		const UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
		return GameInstance ? GameInstance->GetSubsystem<URueUniverseSubsystem>() : nullptr;
	}

	URueExplorationSubsystem* ExplorationOf(const TWeakObjectPtr<ARuePlayerController>& Controller)
	{
		UWorld* World = WorldOf(Controller);
		return World ? World->GetSubsystem<URueExplorationSubsystem>() : nullptr;
	}

	/** Seconds a message stays on screen. */
	constexpr double MessageSeconds = 5.0;
}

FSlateFontInfo SRueMainOverlay::Font(int32 Size, bool bBold) const
{
	return FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", FMath::RoundToInt(Size * TextScale));
}

TSharedRef<SWidget> SRueMainOverlay::MakePanel(TSharedRef<SWidget> Content)
{
	return SNew(SBorder).BorderImage(&PanelBrush).Padding(FMargin(10.0f, 8.0f))[Content];
}

TSharedRef<SWidget> SRueMainOverlay::MakeButton(const FText& Label, TFunction<void()> OnClick, const TAttribute<FText>& ToolTip)
{
	return SNew(SButton)
		.IsFocusable(false)
		.ButtonColorAndOpacity(ButtonColor)
		.ToolTipText(ToolTip)
		.ContentPadding(FMargin(8.0f, 3.0f))
		.OnClicked_Lambda([OnClick]() { OnClick(); return FReply::Handled(); })
		[
			SNew(STextBlock).Text(Label).Font(Font(10)).ColorAndOpacity(TextColor)
		];
}

FText SRueMainOverlay::KeyName(FName Action) const
{
	const URueUserSettingsSubsystem* Subsystem = UserSettingsOf(Controller);
	const FKey Key = Subsystem ? Subsystem->Get().KeyFor(Action) : FRueUserSettings::DefaultKey(Action);
	return Key.GetDisplayName();
}

TAttribute<FText> SRueMainOverlay::KeyTip(const TCHAR* Action, const FText& What) const
{
	const FName ActionName(Action);
	return TAttribute<FText>::CreateLambda([this, ActionName, What]()
	{
		return What.IsEmpty() ? KeyName(ActionName) : FText::Format(LOCTEXT("KeyTipFormat", "{0}: {1}"), KeyName(ActionName), What);
	});
}

FText SRueMainOverlay::GetHintsText() const
{
	auto K = [this](const TCHAR* Action) { return KeyName(FName(Action)).ToString(); };
	return FText::FromString(FString::Printf(
		TEXT("RMB drag: orbit / look / steer  \u00B7  Wheel: zoom or speed  \u00B7  Click: select, double-click: focus  \u00B7  %s: focus  \u00B7  %s: free camera  \u00B7  %s: ship (WASD/QE, Z/C roll, %s)  \u00B7  %s: land  \u00B7  %s: system map  \u00B7  %s: galaxy map  \u00B7  %s: new system  \u00B7  %s: Sol  \u00B7  %s: bookmark  \u00B7  %s / %s: save / load  \u00B7  %s: pause  \u00B7  %s / %s: slower / faster  \u00B7  %s: reverse  \u00B7  %s: hide UI  \u00B7  %s: developer overlay  \u00B7  %s: settings and keys"),
		*K(TEXT("Focus")), *K(TEXT("ToggleMode")), *K(TEXT("ToggleShip")), *K(TEXT("Boost")), *K(TEXT("Land")), *K(TEXT("Map")), *K(TEXT("GalaxyMap")),
		*K(TEXT("NewSystem")), *K(TEXT("HomeSystem")), *K(TEXT("Bookmark")), *K(TEXT("QuickSave")), *K(TEXT("QuickLoad")), *K(TEXT("Pause")),
		*K(TEXT("Slower")), *K(TEXT("Faster")), *K(TEXT("Reverse")), *K(TEXT("ToggleUi")), *K(TEXT("ToggleDebug")), *K(TEXT("Settings"))));
}

void SRueMainOverlay::BeginKeyCapture(FName Action)
{
	CapturingAction = Action;
	CaptureStatus = FString::Printf(TEXT("Press the new key for %s (Esc cancels)."), *FRueUserSettings::ActionLabel(Action));
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().SetKeyboardFocus(SharedThis(this), EFocusCause::SetDirectly);
	}
}

void SRueMainOverlay::EndKeyCapture(const FString& Status)
{
	CapturingAction = NAME_None;
	CaptureStatus = Status;
	if (FSlateApplication::IsInitialized() && HasKeyboardFocus())
	{
		FSlateApplication::Get().SetAllUserFocusToGameViewport();
	}
}

void SRueMainOverlay::HandleCapturedKey(const FKey& Key)
{
	if (CapturingAction.IsNone())
	{
		return;
	}
	if (Key == EKeys::Escape)
	{
		EndKeyCapture(TEXT("Rebinding cancelled."));
		return;
	}
	const FName Action = CapturingAction;
	const FString Error = Controller.IsValid() ? Controller->RebindKey(Action, Key) : FString(TEXT("no player controller"));
	EndKeyCapture(Error.IsEmpty() ? FString::Printf(TEXT("%s is now on %s."), *FRueUserSettings::ActionLabel(Action), *Key.GetDisplayName().ToString())
		: FString::Printf(TEXT("Not changed: %s."), *Error));
}

FReply SRueMainOverlay::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	if (CapturingAction.IsNone())
	{
		return FReply::Unhandled();
	}
	HandleCapturedKey(InKeyEvent.GetKey());
	return FReply::Handled(); // the key is not also delivered to the game
}

void SRueMainOverlay::Construct(const FArguments& InArgs)
{
	Controller = InArgs._Controller;
	TextScale = FMath::Clamp(InArgs._TextScale, FRueUserSettings::MinUiScale, FRueUserSettings::MaxUiScale);
	UsePalette(InArgs._HighContrast);
	PanelBrush = FSlateColorBrush(InArgs._HighContrast ? FLinearColor(0.0f, 0.0f, 0.0f, 0.97f) : FLinearColor(0.008f, 0.016f, 0.04f, 0.80f));
	TWeakObjectPtr<ARuePlayerController> Weak = Controller;
	auto Time = [Weak](ERueTimeControl Control) { return [Weak, Control]() { if (Weak.IsValid()) { Weak->ApplyTimeControl(Control); } }; };

	ChildSlot
	[
		SNew(SOverlay)
		// Top bar: search, selection, simulation date.
		+ SOverlay::Slot().HAlign(HAlign_Fill).VAlign(VAlign_Top).Padding(10.0f)
		[
			MakePanel(
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					SNew(SBox).WidthOverride(260.0f)
					[
						SAssignNew(SearchBox, SEditableTextBox)
						.Font(Font(11))
						.HintText(LOCTEXT("SearchHint", "Search name or ID (Enter: focus)"))
						.OnTextChanged_Lambda([this](const FText& Text) { RebuildSearchResults(Text.ToString()); })
						.OnTextCommitted(this, &SRueMainOverlay::OnSearchCommitted)
					]
				]
				+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center).Padding(16.0f, 0.0f)
				[
					SNew(STextBlock).Font(Font(11, true)).ColorAndOpacity(TextColor).Text(this, &SRueMainOverlay::GetSelectionText)
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Font(Font(12, true)).ColorAndOpacity(TextColor).Text(this, &SRueMainOverlay::GetDateText)]
					+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Font(Font(9)).ColorAndOpacity(SecondaryText)
						.Text(this, &SRueMainOverlay::GetTimeScaleText)]
				])
		]
		// Search results dropdown.
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(FMargin(20.0f, 64.0f, 0.0f, 0.0f))
		[
			SNew(SBox).WidthOverride(300.0f)[SAssignNew(SearchResults, SVerticalBox)]
		]
		// Message line (save/load results, discoveries, ship events).
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Top).Padding(FMargin(0.0f, 64.0f, 0.0f, 0.0f))
		[
			SNew(SBorder).BorderImage(&PanelBrush).Padding(FMargin(12.0f, 6.0f)).Visibility(this, &SRueMainOverlay::GetMessageVisibility)
			[
				SNew(STextBlock).Font(Font(11, true)).Text(this, &SRueMainOverlay::GetMessageText).ColorAndOpacity(this, &SRueMainOverlay::GetMessageColor)
			]
		]
		// Left: objects / bookmarks / discovery log.
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(FMargin(10.0f, 92.0f, 0.0f, 0.0f))
		[
			SNew(SBox).WidthOverride(250.0f).MaxDesiredHeight(560.0f)
			[
				MakePanel(
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth()[MakeTab(LOCTEXT("Objects", "OBJECTS"), 0)]
						+ SHorizontalBox::Slot().AutoWidth()[MakeTab(LOCTEXT("Bookmarks", "BOOKMARKS"), 1)]
						+ SHorizontalBox::Slot().AutoWidth()[MakeTab(LOCTEXT("Log", "LOG"), 2)]
						+ SHorizontalBox::Slot().AutoWidth()[MakeTab(LOCTEXT("Events", "EVENTS"), 3)]
					]
					+ SVerticalBox::Slot().FillHeight(1.0f)
					[
						SAssignNew(LeftPanel, SWidgetSwitcher)
						+ SWidgetSwitcher::Slot()
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)
							[
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
								[MakeButton(LOCTEXT("NewSystem", "New system"), [Weak]() { if (Weak.IsValid()) { Weak->GenerateSystem(); } }, KeyTip(TEXT("NewSystem"), LOCTEXT("NewSystemTip", "visit a random procedural star within 50 pc (not observed)")))]
								+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
								[MakeButton(LOCTEXT("HomeSystem", "Sol"), [Weak]() { if (Weak.IsValid()) { Weak->ReturnToSol(); } }, KeyTip(TEXT("HomeSystem"), LOCTEXT("HomeSystemTip", "back to the solar system")))]
								+ SHorizontalBox::Slot().AutoWidth()
								[MakeButton(LOCTEXT("GalaxyMap", "Galaxy"), [Weak]() { if (Weak.IsValid()) { Weak->ToggleGalaxyMap(); } }, KeyTip(TEXT("GalaxyMap"), LOCTEXT("GalaxyMapTip", "galaxy map (the Milky Way face-on)")))]
							]
							+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)
							[SNew(STextBlock).Font(Font(9)).ColorAndOpacity(AlertAmber).AutoWrapText(true).Text(this, &SRueMainOverlay::GetSystemText)]
							+ SVerticalBox::Slot().FillHeight(1.0f)[SNew(SScrollBox) + SScrollBox::Slot()[SAssignNew(ObjectList, SVerticalBox)]]
						]
						+ SWidgetSwitcher::Slot()
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)
							[MakeButton(LOCTEXT("AddBookmark", "+ Bookmark this view"), [Weak]() { if (Weak.IsValid()) { Weak->AddBookmark(); } }, KeyTip(TEXT("Bookmark")))]
							+ SVerticalBox::Slot().FillHeight(1.0f)[SNew(SScrollBox) + SScrollBox::Slot()[SAssignNew(BookmarkList, SVerticalBox)]]
						]
						+ SWidgetSwitcher::Slot()[SNew(SScrollBox) + SScrollBox::Slot()[SAssignNew(DiscoveryList, SVerticalBox)]]
						+ SWidgetSwitcher::Slot()[SNew(SScrollBox) + SScrollBox::Slot()[SAssignNew(EventList, SVerticalBox)]]
					])
			]
		]
		// M9: settings panel (centre).
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
		[
			SNew(SBox).WidthOverride(620.0f * TextScale).MaxDesiredHeight(660.0f).Visibility(this, &SRueMainOverlay::GetSettingsVisibility)[MakeSettingsPanel()]
		]
		// Right: inspector.
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(FMargin(0.0f, 92.0f, 10.0f, 0.0f))
		[
			SNew(SBox).WidthOverride(380.0f).MaxDesiredHeight(620.0f)
			[
				MakePanel(SNew(SScrollBox) + SScrollBox::Slot()[SAssignNew(Inspector, SVerticalBox)])
			]
		]
		// Bottom: time controls, scale disclosure, hints.
		+ SOverlay::Slot().HAlign(HAlign_Fill).VAlign(VAlign_Bottom).Padding(10.0f)
		[
			MakePanel(
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(2)[MakeButton(LOCTEXT("Reset", "Reset"), Time(ERueTimeControl::Reset), LOCTEXT("ResetTip", "Back to the scenario start date"))]
					+ SHorizontalBox::Slot().AutoWidth().Padding(2)[MakeButton(LOCTEXT("StepBack", "-1 d"), Time(ERueTimeControl::StepBackDay))]
					+ SHorizontalBox::Slot().AutoWidth().Padding(2)[MakeButton(LOCTEXT("Slower", "<< Slower"), Time(ERueTimeControl::Slower), KeyTip(TEXT("Slower")))]
					+ SHorizontalBox::Slot().AutoWidth().Padding(2)[MakeButton(LOCTEXT("Pause", "Pause / Play"), Time(ERueTimeControl::TogglePause), KeyTip(TEXT("Pause")))]
					+ SHorizontalBox::Slot().AutoWidth().Padding(2)[MakeButton(LOCTEXT("Faster", "Faster >>"), Time(ERueTimeControl::Faster), KeyTip(TEXT("Faster")))]
					+ SHorizontalBox::Slot().AutoWidth().Padding(2)[MakeButton(LOCTEXT("StepFwd", "+1 d"), Time(ERueTimeControl::StepForwardDay))]
					+ SHorizontalBox::Slot().AutoWidth().Padding(2)[MakeButton(LOCTEXT("Reverse", "Reverse"), Time(ERueTimeControl::Reverse), KeyTip(TEXT("Reverse")))]
					+ SHorizontalBox::Slot().AutoWidth().Padding(2)[MakeButton(LOCTEXT("RealTime", "Real time"), Time(ERueTimeControl::RealTime))]
					+ SHorizontalBox::Slot().AutoWidth().Padding(12, 0).VAlign(VAlign_Center)
					[SNew(STextBlock).Font(Font(11, true)).ColorAndOpacity(TextColor).Text(this, &SRueMainOverlay::GetRateText)]
					+ SHorizontalBox::Slot().FillWidth(1.0f)
					+ SHorizontalBox::Slot().AutoWidth().Padding(2)[MakeButton(LOCTEXT("SettingsBtn", "Settings"), [Weak]() { if (Weak.IsValid()) { Weak->ToggleSettingsPanel(); } },
						KeyTip(TEXT("Settings"), LOCTEXT("SettingsTip", "text size, contrast, sensitivity, speed, quality, display and gravity mode, keys")))]
					+ SHorizontalBox::Slot().AutoWidth().Padding(2)[MakeButton(LOCTEXT("Gravity", "Gravity mode"), [Weak]() { if (Weak.IsValid()) { Weak->ToggleGravityMode(); } },
						LOCTEXT("GravityTip", "Kepler orbits or selective N-body (Sun, planets and the Moon integrated together)"))]
					+ SHorizontalBox::Slot().AutoWidth().Padding(2)[MakeButton(LOCTEXT("Orbits", "Orbits"), [Weak]() { if (Weak.IsValid()) { Weak->ToggleOrbits(); } }, KeyTip(TEXT("ToggleOrbits")))]
					+ SHorizontalBox::Slot().AutoWidth().Padding(2)[MakeButton(LOCTEXT("Labels", "Labels"), [Weak]() { if (Weak.IsValid()) { Weak->ToggleLabels(); } }, KeyTip(TEXT("ToggleLabels")))]
				]
				// Exploration (M5): camera modes, map, ship, landing, bookmarks, save / load.
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(2)[MakeButton(LOCTEXT("Mode", "Orbit / Free"), [Weak]() { if (Weak.IsValid()) { Weak->ToggleCameraMode(); } }, KeyTip(TEXT("ToggleMode")))]
					+ SHorizontalBox::Slot().AutoWidth().Padding(2)[MakeButton(LOCTEXT("Map", "System map"), [Weak]() { if (Weak.IsValid()) { Weak->ToggleMapView(); } }, KeyTip(TEXT("Map")))]
					+ SHorizontalBox::Slot().AutoWidth().Padding(2)[MakeButton(LOCTEXT("Ship", "Ship"), [Weak]() { if (Weak.IsValid()) { Weak->ToggleShip(); } }, KeyTip(TEXT("ToggleShip")))]
					+ SHorizontalBox::Slot().AutoWidth().Padding(2)[MakeButton(LOCTEXT("Land", "Land / Lift-off"), [Weak]() { if (Weak.IsValid()) { Weak->ToggleLanding(); } }, KeyTip(TEXT("Land")))]
					+ SHorizontalBox::Slot().AutoWidth().Padding(2)[MakeButton(LOCTEXT("BookmarkBtn", "Bookmark"), [Weak]() { if (Weak.IsValid()) { Weak->AddBookmark(); } }, KeyTip(TEXT("Bookmark")))]
					+ SHorizontalBox::Slot().FillWidth(1.0f)
					+ SHorizontalBox::Slot().AutoWidth().Padding(2)[MakeButton(LOCTEXT("Save", "Quick save"), [Weak]() { if (Weak.IsValid()) { Weak->SaveToSlot(URueExplorationSubsystem::QuickSaveSlot); } }, KeyTip(TEXT("QuickSave")))]
					+ SHorizontalBox::Slot().AutoWidth().Padding(2)[MakeButton(LOCTEXT("Load", "Quick load"), [Weak]() { if (Weak.IsValid()) { Weak->LoadFromSlot(URueExplorationSubsystem::QuickSaveSlot); } }, KeyTip(TEXT("QuickLoad")))]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)
				[SNew(STextBlock).Font(Font(10)).ColorAndOpacity(AlertAmber).AutoWrapText(true).Text(this, &SRueMainOverlay::GetScaleText)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
				[
					SNew(STextBlock).Font(Font(9)).ColorAndOpacity(SecondaryText).AutoWrapText(true)
					.Text(this, &SRueMainOverlay::GetHintsText)
				])
		]
	];
	RebuildObjectList();
	RebuildInspector();
	RebuildLogLists();
}

EVisibility SRueMainOverlay::GetSettingsVisibility() const
{
	return Controller.IsValid() && Controller->IsSettingsPanelVisible() ? EVisibility::Visible : EVisibility::Collapsed;
}

void SRueMainOverlay::ChangeSettings(TFunctionRef<void(FRueUserSettings&)> Edit)
{
	if (URueUserSettingsSubsystem* Settings = UserSettingsOf(Controller))
	{
		FRueUserSettings Copy = Settings->Get();
		Edit(Copy);
		Settings->Set(Copy);
	}
}

FText SRueMainOverlay::GetSettingsText(int32 Row) const
{
	const URueUserSettingsSubsystem* Subsystem = UserSettingsOf(Controller);
	if (!Subsystem)
	{
		return FText::GetEmpty();
	}
	const FRueUserSettings& S = Subsystem->Get();
	switch (Row)
	{
	case 0: return FText::FromString(FString::Printf(TEXT("%.0f %%"), S.UiScale * 100.0f));
	case 1: return FText::FromString(S.bHighContrast ? TEXT("On") : TEXT("Off"));
	case 2: return FText::FromString(FString::Printf(TEXT("%.2f x"), S.LookSensitivity));
	case 3: return FText::FromString(S.bInvertLookY ? TEXT("On") : TEXT("Off"));
	case 4: return FText::FromString(FString::Printf(TEXT("%.2f x"), S.MovementSpeed));
	default: return FText::GetEmpty();
	}
}

TSharedRef<SWidget> SRueMainOverlay::MakeSettingsPanel()
{
	TSharedRef<SVerticalBox> Rows = SNew(SVerticalBox);
	auto Header = [this](const FText& Text) { return SNew(STextBlock).Font(Font(10, true)).ColorAndOpacity(NebulaCyan).Text(Text); };
	auto Row = [this, &Rows](const FText& Label, TSharedRef<SWidget> Controls)
	{
		Rows->AddSlot().AutoHeight().Padding(0, 3)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[SNew(STextBlock).Font(Font(11)).ColorAndOpacity(TextColor).Text(Label)]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Controls]
		];
	};
	auto Stepper = [this](int32 TextRow, TFunction<void()> Down, TFunction<void()> Up)
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(2, 0)[MakeButton(FText::FromString(TEXT("-")), Down)]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8, 0)
			[
				SNew(SBox).MinDesiredWidth(70.0f * TextScale)
				[SNew(STextBlock).Font(Font(11, true)).ColorAndOpacity(TextColor).Justification(ETextJustify::Center).Text_Lambda([this, TextRow]() { return GetSettingsText(TextRow); })]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(2, 0)[MakeButton(FText::FromString(TEXT("+")), Up)];
	};
	auto Toggle = [this](int32 TextRow, TFunction<void()> Flip)
	{
		// The state is spelled out ("On" / "Off"), never shown by colour alone.
		return SNew(SButton).IsFocusable(false).ButtonColorAndOpacity(ButtonColor).ContentPadding(FMargin(10.0f, 3.0f))
			.OnClicked_Lambda([Flip]() { Flip(); return FReply::Handled(); })
			[SNew(STextBlock).Font(Font(11, true)).ColorAndOpacity(TextColor).Text_Lambda([this, TextRow]() { return GetSettingsText(TextRow); })];
	};
	auto Choice = [this](const FText& Label, TFunction<bool()> IsActive, TFunction<void()> Pick)
	{
		return SNew(SButton).IsFocusable(false).ButtonColorAndOpacity(ButtonColor).ContentPadding(FMargin(8.0f, 3.0f))
			.OnClicked_Lambda([Pick]() { Pick(); return FReply::Handled(); })
			[
				SNew(STextBlock).Font(Font(10, true))
				.Text_Lambda([IsActive, Label]() { return IsActive() ? FText::Format(LOCTEXT("ActiveChoice", "› {0}"), Label) : Label; })
				.ColorAndOpacity_Lambda([this, IsActive]() { return FSlateColor(IsActive() ? NebulaCyan : TextColor); })
			];
	};
	auto Current = [this]() -> FRueUserSettings
	{
		const URueUserSettingsSubsystem* Subsystem = UserSettingsOf(Controller);
		return Subsystem ? Subsystem->Get() : FRueUserSettings();
	};
	auto Clamp = [](float Value, float Min, float Max) { return FMath::Clamp(Value, Min, Max); };

	Rows->AddSlot().AutoHeight().Padding(0, 0, 0, 6)
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[SNew(STextBlock).Font(Font(13, true)).ColorAndOpacity(TextColor).Text(LOCTEXT("SettingsTitle", "SETTINGS"))]
		+ SHorizontalBox::Slot().AutoWidth()[MakeButton(LOCTEXT("CloseSettings", "Close (F10)"), [this]() { if (Controller.IsValid()) { Controller->ToggleSettingsPanel(); } })]
	];
	Rows->AddSlot().AutoHeight().Padding(0, 4, 0, 2)[Header(LOCTEXT("Accessibility", "ACCESSIBILITY"))];
	Row(LOCTEXT("TextSize", "Text size"), Stepper(0,
		[this, Clamp]() { ChangeSettings([&](FRueUserSettings& S) { S.UiScale = Clamp(S.UiScale - 0.125f, FRueUserSettings::MinUiScale, FRueUserSettings::MaxUiScale); }); },
		[this, Clamp]() { ChangeSettings([&](FRueUserSettings& S) { S.UiScale = Clamp(S.UiScale + 0.125f, FRueUserSettings::MinUiScale, FRueUserSettings::MaxUiScale); }); }));
	Row(LOCTEXT("Contrast", "High contrast"), Toggle(1, [this]() { ChangeSettings([](FRueUserSettings& S) { S.bHighContrast = !S.bHighContrast; }); }));
	Row(LOCTEXT("LookSensitivity", "Look sensitivity"), Stepper(2,
		[this, Clamp]() { ChangeSettings([&](FRueUserSettings& S) { S.LookSensitivity = Clamp(S.LookSensitivity / 1.25f, FRueUserSettings::MinMultiplier, FRueUserSettings::MaxMultiplier); }); },
		[this, Clamp]() { ChangeSettings([&](FRueUserSettings& S) { S.LookSensitivity = Clamp(S.LookSensitivity * 1.25f, FRueUserSettings::MinMultiplier, FRueUserSettings::MaxMultiplier); }); }));
	Row(LOCTEXT("InvertY", "Invert vertical look"), Toggle(3, [this]() { ChangeSettings([](FRueUserSettings& S) { S.bInvertLookY = !S.bInvertLookY; }); }));
	Row(LOCTEXT("MoveSpeed", "Movement speed"), Stepper(4,
		[this, Clamp]() { ChangeSettings([&](FRueUserSettings& S) { S.MovementSpeed = Clamp(S.MovementSpeed / 1.25f, FRueUserSettings::MinMultiplier, FRueUserSettings::MaxMultiplier); }); },
		[this, Clamp]() { ChangeSettings([&](FRueUserSettings& S) { S.MovementSpeed = Clamp(S.MovementSpeed * 1.25f, FRueUserSettings::MinMultiplier, FRueUserSettings::MaxMultiplier); }); }));
	Rows->AddSlot().AutoHeight().Padding(0, 8, 0, 2)[Header(LOCTEXT("Display", "DISPLAY AND SIMULATION"))];
	auto QualityChoice = [=, this](const FText& Label, ERueQualityLevel Level)
	{
		return Choice(Label, [Current, Level]() { return Current().Quality == Level; }, [this, Level]() { ChangeSettings([Level](FRueUserSettings& S) { S.Quality = Level; }); });
	};
	Row(LOCTEXT("Quality", "Quality"), SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().Padding(2, 0)[QualityChoice(LOCTEXT("QLow", "Low"), ERueQualityLevel::Low)]
		+ SHorizontalBox::Slot().AutoWidth().Padding(2, 0)[QualityChoice(LOCTEXT("QMedium", "Medium"), ERueQualityLevel::Medium)]
		+ SHorizontalBox::Slot().AutoWidth().Padding(2, 0)[QualityChoice(LOCTEXT("QHigh", "High"), ERueQualityLevel::High)]);
	auto DisplayChoice = [=, this](const FText& Label, ERueDisplayMode Mode)
	{
		return Choice(Label, [Current, Mode]() { return Current().DisplayMode == Mode; }, [this, Mode]() { ChangeSettings([Mode](FRueUserSettings& S) { S.DisplayMode = Mode; }); });
	};
	Row(LOCTEXT("DisplayMode", "Display mode"), SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().Padding(2, 0)[DisplayChoice(LOCTEXT("DWindowed", "Windowed"), ERueDisplayMode::Windowed)]
		+ SHorizontalBox::Slot().AutoWidth().Padding(2, 0)[DisplayChoice(LOCTEXT("DBorderless", "Borderless"), ERueDisplayMode::Borderless)]
		+ SHorizontalBox::Slot().AutoWidth().Padding(2, 0)[DisplayChoice(LOCTEXT("DFullscreen", "Fullscreen"), ERueDisplayMode::Fullscreen)]);
	Row(LOCTEXT("Brightness", "Brightness"), SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().Padding(2, 0)[Choice(LOCTEXT("BEnhanced", "Enhanced visibility"), [Current]() { return Current().bEnhancedVisibility; },
			[this]() { ChangeSettings([](FRueUserSettings& S) { S.bEnhancedVisibility = true; }); })]
		+ SHorizontalBox::Slot().AutoWidth().Padding(2, 0)[Choice(LOCTEXT("BRealistic", "Realistic"), [Current]() { return !Current().bEnhancedVisibility; },
			[this]() { ChangeSettings([](FRueUserSettings& S) { S.bEnhancedVisibility = false; }); })]);
	Row(LOCTEXT("GravitySetting", "Gravity"), SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().Padding(2, 0)[Choice(LOCTEXT("GKepler", "Kepler"), [Current]() { return !Current().bNBodyGravity; },
			[this]() { ChangeSettings([](FRueUserSettings& S) { S.bNBodyGravity = false; }); })]
		+ SHorizontalBox::Slot().AutoWidth().Padding(2, 0)[Choice(LOCTEXT("GNBody", "N-body"), [Current]() { return Current().bNBodyGravity; },
			[this]() { ChangeSettings([](FRueUserSettings& S) { S.bNBodyGravity = true; }); })]);
	// M10: in-app key rebinding. Two columns of actions; "Change" waits for the next key press.
	Rows->AddSlot().AutoHeight().Padding(0, 8, 0, 2)
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)[Header(LOCTEXT("Keys", "KEYBOARD"))]
		+ SHorizontalBox::Slot().AutoWidth().Padding(2, 0)[MakeButton(LOCTEXT("ResetKeys", "Reset keys"), [this]()
			{
				EndKeyCapture(TEXT("Default keys restored."));
				ChangeSettings([](FRueUserSettings& S) { S.ResetKeyBindings(); });
			}, LOCTEXT("ResetKeysTip", "Every action back to its default key"))]
		+ SHorizontalBox::Slot().AutoWidth().Padding(2, 0)[MakeButton(LOCTEXT("ResetAll", "Reset all settings"), [this]()
			{
				EndKeyCapture(TEXT("All settings restored to their defaults."));
				ChangeSettings([](FRueUserSettings& S) { S = FRueUserSettings(); });
			}, LOCTEXT("ResetAllTip", "Text size, contrast, sensitivity, speed, quality, display, brightness, gravity and keys back to their defaults"))]
	];
	Rows->AddSlot().AutoHeight().Padding(0, 0, 0, 4)
	[
		SNew(STextBlock).Font(Font(9)).ColorAndOpacity(SecondaryText).AutoWrapText(true)
		.Text(LOCTEXT("KeysNote", "Movement (WASD/QE), roll (Z/C), the mouse and the gamepad are fixed. A key already in use must be freed first."))
	];
	Rows->AddSlot().AutoHeight().Padding(0, 0, 0, 4)
	[
		SNew(STextBlock).Font(Font(10, true)).AutoWrapText(true)
		.Text_Lambda([this]() { return FText::FromString(CaptureStatus); })
		.ColorAndOpacity_Lambda([this]() { return FSlateColor(CaptureStatus.StartsWith(TEXT("Not changed")) ? AlertAmber : NebulaCyan); })
		.Visibility_Lambda([this]() { return CaptureStatus.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible; })
	];
	const TConstArrayView<FName> Remappable = FRueUserSettings::RemappableActions();
	TSharedRef<SHorizontalBox> Columns = SNew(SHorizontalBox);
	const int32 PerColumn = (Remappable.Num() + 1) / 2;
	for (int32 Column = 0; Column < 2; ++Column)
	{
		TSharedRef<SVerticalBox> List = SNew(SVerticalBox);
		for (int32 Index = Column * PerColumn; Index < FMath::Min(Remappable.Num(), (Column + 1) * PerColumn); ++Index)
		{
			const FName Action = Remappable[Index];
			List->AddSlot().AutoHeight().Padding(0, 1)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
				[SNew(STextBlock).Font(Font(10)).ColorAndOpacity(TextColor).Text(FText::FromString(FRueUserSettings::ActionLabel(Action)))]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4, 0)
				[
					SNew(SBox).MinDesiredWidth(74.0f * TextScale)
					[
						SNew(SButton).IsFocusable(false).ButtonColorAndOpacity(ButtonColor).ContentPadding(FMargin(6.0f, 2.0f))
						.ToolTipText(LOCTEXT("ChangeKeyTip", "Change this key: click, then press the new key (Esc cancels)"))
						.OnClicked_Lambda([this, Action]() { BeginKeyCapture(Action); return FReply::Handled(); })
						[
							// While waiting, the button says so in words (not only by colour).
							SNew(STextBlock).Font(Font(10, true)).Justification(ETextJustify::Center)
							.Text_Lambda([this, Action]() { return CapturingAction == Action ? LOCTEXT("PressKey", "press a key") : KeyName(Action); })
							.ColorAndOpacity_Lambda([this, Action]() { return FSlateColor(CapturingAction == Action ? AlertAmber : TextColor); })
						]
					]
				]
			];
		}
		Columns->AddSlot().FillWidth(1.0f).Padding(Column == 0 ? FMargin(0, 0, 10, 0) : FMargin(10, 0, 0, 0))[List];
	}
	Rows->AddSlot().AutoHeight()[Columns];

	const URueUserSettingsSubsystem* Subsystem = UserSettingsOf(Controller);
	FString Notes = FString::Printf(TEXT("Saved automatically to %s (keys too, under \"keyBindings\")."),
		*(TEXT("Saved/") + FPaths::GetCleanFilename(Subsystem ? Subsystem->GetFilePath() : FString(TEXT("rue_user_settings.json")))));
	if (Subsystem && !Subsystem->GetLoadWarnings().IsEmpty())
	{
		Notes += TEXT("\nProblems in the file (defaults used): ") + FString::Join(Subsystem->GetLoadWarnings(), TEXT("; "));
	}
	Rows->AddSlot().AutoHeight().Padding(0, 10, 0, 0)[SNew(STextBlock).Font(Font(9)).ColorAndOpacity(SecondaryText).AutoWrapText(true).Text(FText::FromString(Notes))];
	return MakePanel(SNew(SScrollBox) + SScrollBox::Slot()[Rows]);
}

TSharedRef<SWidget> SRueMainOverlay::MakeTab(const FText& Label, int32 Index)
{
	return SNew(SButton)
		.IsFocusable(false)
		.ButtonColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.0f))
		.ContentPadding(FMargin(4.0f, 1.0f))
		.OnClicked_Lambda([this, Index]()
		{
			LeftTab = Index;
			if (LeftPanel.IsValid())
			{
				LeftPanel->SetActiveWidgetIndex(Index);
			}
			return FReply::Handled();
		})
		[
			// The active tab is marked by a chevron as well as by colour (colour is never the only indicator).
			SNew(STextBlock).Font(Font(10, true))
			.Text_Lambda([this, Index, Label]() { return LeftTab == Index ? FText::Format(LOCTEXT("ActiveTab", "› {0}"), Label) : Label; })
			.ColorAndOpacity_Lambda([this, Index]() { return FSlateColor(LeftTab == Index ? NebulaCyan : SecondaryText); })
		];
}

void SRueMainOverlay::RebuildLogLists()
{
	URueExplorationSubsystem* Exploration = ExplorationOf(Controller);
	URueSimulationSubsystem* Simulation = SimulationOf(Controller);
	if (!Exploration || !Simulation || !BookmarkList.IsValid() || !DiscoveryList.IsValid())
	{
		return;
	}
	ShownLogRevision = Exploration->GetLogRevision();
	const FRueExplorationLog& Log = Exploration->GetLog();
	TWeakObjectPtr<ARuePlayerController> Weak = Controller;

	BookmarkList->ClearChildren();
	if (Log.Bookmarks.IsEmpty())
	{
		BookmarkList->AddSlot().AutoHeight()[SNew(STextBlock).Font(Font(9)).ColorAndOpacity(SecondaryText).AutoWrapText(true)
			.Text(LOCTEXT("NoBookmarks", "No bookmarks yet. B saves the current view; it is kept in saves."))];
	}
	for (int32 Index = 0; Index < Log.Bookmarks.Num(); ++Index)
	{
		BookmarkList->AddSlot().AutoHeight().Padding(0, 1)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f)
			[
				SNew(SButton).IsFocusable(false).ButtonColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.0f)).ContentPadding(FMargin(4.0f, 2.0f))
				.ToolTipText(FText::FromString(FString::Printf(TEXT("%s view, made at %s"), Rue::Save::ViewModeName(Log.Bookmarks[Index].View.Mode),
					*FRueSimulationClock::FormatTdbCalendar(Log.Bookmarks[Index].CreatedAtSecondsSinceJ2000))))
				.OnClicked_Lambda([Weak, Index]() { if (Weak.IsValid()) { Weak->GoToBookmark(Index); } return FReply::Handled(); })
				[SNew(STextBlock).Font(Font(11)).ColorAndOpacity(TextColor).Text(FText::FromString(Log.Bookmarks[Index].Name))]
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[MakeButton(LOCTEXT("RemoveBookmark", "x"), [Weak, Index]() { if (Weak.IsValid()) { Weak->RemoveBookmark(Index); } }, LOCTEXT("RemoveBookmarkTip", "Remove this bookmark"))]
		];
	}

	DiscoveryList->ClearChildren();
	DiscoveryList->AddSlot().AutoHeight().Padding(0, 0, 0, 4)[SNew(STextBlock).Font(Font(9)).ColorAndOpacity(SecondaryText).AutoWrapText(true)
		.Text(FText::FromString(FString::Printf(TEXT("%d visited (within %.0f radii). Simulation date of the first visit:"),
			Log.Discoveries.Num(), Exploration->DiscoveryRadiusFactor)))];
	const FRueEphemeris& Ephemeris = Simulation->GetEphemeris();
	for (const FRueDiscovery& Discovery : Log.Discoveries)
	{
		const int32 Index = Ephemeris.FindIndex(Discovery.Id);
		const FString Name = Index != INDEX_NONE ? Ephemeris.GetRecord(Index).Name : Discovery.Id.ToString() + TEXT(" (not loaded)");
		const FRueObjectId Id = Discovery.Id;
		DiscoveryList->AddSlot().AutoHeight().Padding(0, 1)
		[
			SNew(SButton).IsFocusable(false).ButtonColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.0f)).ContentPadding(FMargin(4.0f, 2.0f))
			.IsEnabled(Index != INDEX_NONE)
			.OnClicked_Lambda([this, Id]() { SelectAndFocus(Id); return FReply::Handled(); })
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Font(Font(11)).ColorAndOpacity(TextColor).Text(FText::FromString(Name))]
				+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Font(Font(8)).ColorAndOpacity(SecondaryText)
					.Text(FText::FromString(FRueSimulationClock::FormatTdbCalendar(Discovery.FirstVisitSecondsSinceJ2000).Left(10)))]
			]
		];
	}
}

void SRueMainOverlay::RebuildEventList()
{
	UWorld* World = WorldOf(Controller);
	const URueClockSubsystem* Clock = World ? World->GetSubsystem<URueClockSubsystem>() : nullptr;
	URueSimulationSubsystem* Simulation = SimulationOf(Controller);
	const URueUniverseSubsystem* Universe = UniverseOf(Controller);
	if (!EventList.IsValid() || !Clock || !Simulation || !Universe)
	{
		return;
	}
	const double Now = Clock->GetClock().GetSecondsSinceJ2000();
	EventWindowCentreS = Now;
	EventCatalogRevision = Simulation->GetCatalogRevision();
	EventList->ClearChildren();
	const FRueEclipseSource& Source = Simulation->GetEclipseSource();
	auto Note = [this](const FText& Text)
	{
		EventList->AddSlot().AutoHeight().Padding(0, 0, 0, 4)[SNew(STextBlock).Font(Font(9)).ColorAndOpacity(SecondaryText).AutoWrapText(true).Text(Text)];
	};
	if (!Source.IsValid())
	{
		Note(LOCTEXT("NoEclipseSource", "Eclipse predictions need a tabulated Moon (JPL Horizons, Solar System only)."));
		return;
	}
	const double Year = 365.25 * 86400.0;
	const TArray<FRueEclipse> Eclipses = Source.Find(Now - Year, Now + 3.0 * Year);
	Note(FText::FromString(FString::Printf(TEXT("Eclipses from a year before to three years after the simulation date. Moon: JPL Horizons table (%s to %s); NASA 2021-2030 reproduced to < 1 min."),
		*FRueSimulationClock::FormatTdbCalendar(Source.GetValidFromSecondsSinceJ2000()).Left(4), *FRueSimulationClock::FormatTdbCalendar(Source.GetValidToSecondsSinceJ2000()).Left(4))));
	if (Eclipses.IsEmpty())
	{
		Note(LOCTEXT("NoEclipses", "None in this window (predictions exist 1950-2050 only)."));
		return;
	}
	TWeakObjectPtr<ARuePlayerController> Weak = Controller;
	for (const FRueEclipse& Eclipse : Eclipses)
	{
		const double Days = (Eclipse.GreatestSecondsSinceJ2000 - Now) / 86400.0;
		const FString When = FMath::Abs(Days) < 1.0 ? FString(TEXT("today")) : Days > 0.0 ? FString::Printf(TEXT("in %.0f d"), Days) : FString::Printf(TEXT("%.0f d ago"), -Days);
		const FString Title = FString::Printf(TEXT("%s %s"), LexToString(Eclipse.Type), Eclipse.Kind == ERueEclipseKind::Solar ? TEXT("solar") : TEXT("lunar"));
		// M10: where a solar eclipse is seen on the ground (greatest eclipse; for central eclipses the duration and path width).
		FString Ground;
		if (Eclipse.Kind == ERueEclipseKind::Solar)
		{
			const FRueSolarEclipseGround& G = Simulation->GetSolarEclipseGround(Eclipse);
			auto Coordinate = [](double Rad, const TCHAR* Positive, const TCHAR* Negative)
			{
				return FString::Printf(TEXT("%.1f°%s"), FMath::Abs(FMath::RadiansToDegrees(Rad)), Rad >= 0.0 ? Positive : Negative);
			};
			if (!G.bValid)
			{
				Ground = TEXT("Ground track: needs UTC (1972 onward)");
			}
			else if (G.bCentral)
			{
				const int32 Seconds = FMath::RoundToInt(G.CentralDurationS);
				Ground = FString::Printf(TEXT("Greatest at %s %s, Sun %.0f° up  ·  %dm%02ds  ·  path %.0f km%s"),
					*Coordinate(G.LatitudeRad, TEXT("N"), TEXT("S")), *Coordinate(G.LongitudeRad, TEXT("E"), TEXT("W")), FMath::RadiansToDegrees(G.SunAltitudeRad),
					Seconds / 60, Seconds % 60, G.PathWidthM / 1000.0, G.bEstimatedUt1 ? TEXT(" (estimated UT1)") : TEXT(""));
			}
			else
			{
				Ground = FString::Printf(TEXT("Greatest at %s %s (Sun on the horizon)  ·  magnitude %.3f%s"),
					*Coordinate(G.LatitudeRad, TEXT("N"), TEXT("S")), *Coordinate(G.LongitudeRad, TEXT("E"), TEXT("W")), G.Magnitude,
					G.bEstimatedUt1 ? TEXT(" (estimated UT1)") : TEXT(""));
			}
		}
		const FString Detail = Eclipse.Kind == ERueEclipseKind::Solar
			? FString::Printf(TEXT("%s  ·  gamma %.3f  ·  %s"), *Universe->GetLeapSeconds().FormatUtc(Eclipse.GreatestSecondsSinceJ2000).Left(16), Eclipse.Gamma, *When)
			: FString::Printf(TEXT("%s  ·  umbral mag. %.2f  ·  %s"), *Universe->GetLeapSeconds().FormatUtc(Eclipse.GreatestSecondsSinceJ2000).Left(16), Eclipse.Magnitude, *When);
		EventList->AddSlot().AutoHeight().Padding(0, 1)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Font(Font(11)).ColorAndOpacity(Days < 0.0 ? SecondaryText : TextColor).Text(FText::FromString(Title))]
				+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Font(Font(8)).ColorAndOpacity(SecondaryText).Text(FText::FromString(Detail))]
				+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Font(Font(8)).ColorAndOpacity(SecondaryText).AutoWrapText(true)
					.Visibility(Ground.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible).Text(FText::FromString(Ground))]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[MakeButton(LOCTEXT("GoEvent", "Go"), [Weak, Eclipse]() { if (Weak.IsValid()) { Weak->GoToEclipse(Eclipse); } },
				LOCTEXT("GoEventTip", "Jump to the greatest eclipse (time paused) and frame it; a central eclipse's path is drawn on Earth"))]
		];
	}
}

FText SRueMainOverlay::GetMessageText() const
{
	const URueExplorationSubsystem* Exploration = ExplorationOf(Controller);
	if (!Exploration)
	{
		return FText::GetEmpty();
	}
	// Warnings carry a text prefix too, so colour is not the only signal.
	return FText::FromString((Exploration->IsMessageWarning() ? TEXT("Warning: ") : TEXT("")) + Exploration->GetMessage());
}

FSlateColor SRueMainOverlay::GetMessageColor() const
{
	const URueExplorationSubsystem* Exploration = ExplorationOf(Controller);
	return FSlateColor(Exploration && Exploration->IsMessageWarning() ? AlertAmber : NebulaCyan);
}

EVisibility SRueMainOverlay::GetMessageVisibility() const
{
	const URueExplorationSubsystem* Exploration = ExplorationOf(Controller);
	const bool bRecent = Exploration && !Exploration->GetMessage().IsEmpty() && FPlatformTime::Seconds() - Exploration->GetMessageTimeS() < MessageSeconds;
	return bRecent ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
}

void SRueMainOverlay::SetTextScale(float Scale)
{
	TextScale = FMath::Clamp(Scale, 0.75f, 2.0f);
}

void SRueMainOverlay::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
	if (!CapturingAction.IsNone() && !(Controller.IsValid() && Controller->IsSettingsPanelVisible()))
	{
		EndKeyCapture(FString()); // the panel was closed while waiting for a key
	}
	if (URueSimulationSubsystem* Simulation = SimulationOf(Controller))
	{
		if (Simulation->GetCatalogRevision() != ObjectListRevision)
		{
			RebuildObjectList();
			ShownLogRevision = MAX_uint32; // names in the log come from the catalog
		}
	}
	if (const URueExplorationSubsystem* Exploration = ExplorationOf(Controller))
	{
		if (Exploration->GetLogRevision() != ShownLogRevision)
		{
			RebuildLogLists();
		}
	}
	if (LeftTab == 3)
	{
		UWorld* World = WorldOf(Controller);
		const URueClockSubsystem* Clock = World ? World->GetSubsystem<URueClockSubsystem>() : nullptr;
		URueSimulationSubsystem* Simulation = SimulationOf(Controller);
		if (Clock && Simulation && (Simulation->GetCatalogRevision() != EventCatalogRevision
			|| FMath::Abs(Clock->GetClock().GetSecondsSinceJ2000() - EventWindowCentreS) > 180.0 * 86400.0))
		{
			RebuildEventList();
		}
	}
	const FRueObjectId Selected = Controller.IsValid() ? Controller->GetSelectedId() : FRueObjectId();
	if (Selected != InspectorShownId || InCurrentTime >= InspectorRefreshAt)
	{
		RebuildInspector();
		InspectorRefreshAt = InCurrentTime + 0.25; // live values (distance, speed) change with time
		// The rows are rebuilt during Tick, after this frame's layout prepass: measure them now, or this frame would
		// arrange them with zero desired sizes (all rows drawn on top of each other, a flicker four times a second).
		if (Inspector.IsValid())
		{
			Inspector->SlatePrepass(GetPrepassLayoutScaleMultiplier());
		}
	}
}

void SRueMainOverlay::SelectAndFocus(const FRueObjectId& Id)
{
	if (Controller.IsValid() && Controller->SelectObject(Id))
	{
		Controller->FocusOn(Id);
	}
}

void SRueMainOverlay::RebuildObjectList()
{
	URueSimulationSubsystem* Simulation = SimulationOf(Controller);
	if (!ObjectList.IsValid() || !Simulation)
	{
		return;
	}
	ObjectList->ClearChildren();
	const FRueEphemeris& Ephemeris = Simulation->GetEphemeris();
	ObjectListRevision = Simulation->GetCatalogRevision();

	// Depth-first order so moons follow their planet.
	TArray<int32> Order;
	TFunction<void(int32)> Visit = [&](int32 Parent)
	{
		for (int32 Index = 0; Index < Ephemeris.Num(); ++Index)
		{
			if (Ephemeris.GetParentIndex(Index) == Parent)
			{
				Order.Add(Index);
				Visit(Index);
			}
		}
	};
	Visit(INDEX_NONE);

	auto AddEntry = [this](const FRueObjectId& Id, const FString& Name, float Indent)
	{
		TWeakObjectPtr<ARuePlayerController> Weak = Controller;
		ObjectList->AddSlot().AutoHeight().Padding(FMargin(Indent, 1.0f, 0.0f, 1.0f))
		[
			SNew(SButton)
			.IsFocusable(false)
			.ButtonColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.0f))
			.ContentPadding(FMargin(4.0f, 2.0f))
			.OnClicked_Lambda([this, Id]() { SelectAndFocus(Id); return FReply::Handled(); })
			[
				SNew(STextBlock).Font(Font(11))
				.Text(FText::FromString(Name))
				.ColorAndOpacity_Lambda([Weak, Id]() { return FSlateColor(Weak.IsValid() && Weak->GetSelectedId() == Id ? AlertAmber : TextColor); })
			]
		];
	};
	for (const int32 Index : Order)
	{
		const FRueCelestialBodyRecord& Record = Ephemeris.GetRecord(Index);
		AddEntry(Record.Id, Record.Name, 12.0f * Ephemeris.GetDepth(Index));
	}

	// M7: real galaxies, nebulae and clusters (always available), and the Sun while another system is loaded.
	if (const URueUniverseSubsystem* Universe = UniverseOf(Controller))
	{
		if (Universe->GetActiveProceduralSeed().IsSet() && Universe->GetHomeStarId().IsValid())
		{
			AddEntry(Universe->GetHomeStarId(), Universe->GetHomeStarName() + TEXT(" (home)"), 0.0f);
		}
		if (Universe->GetGalaxyCatalog().NumObjects() > 0)
		{
			ObjectList->AddSlot().AutoHeight().Padding(0, 8, 0, 2)[SNew(STextBlock).Font(Font(9, true)).ColorAndOpacity(NebulaCyan).Text(LOCTEXT("DeepSky", "DEEP SKY"))];
			TArray<const FRueCelestialBodyRecord*> NamedStars;
			for (const FRueCelestialBodyRecord* Record : Universe->GetGalaxyCatalog().GetAllObjects())
			{
				if (Record->ObjectType == ERueObjectType::Star)
				{
					if (Record->Photometry.IsSet())
					{
						NamedStars.Add(Record);
					}
					continue;
				}
				AddEntry(Record->Id, Record->Name, 0.0f);
			}
			// M8: the brightest named stars (the rest are found by search).
			if (!NamedStars.IsEmpty())
			{
				NamedStars.Sort([](const FRueCelestialBodyRecord& A, const FRueCelestialBodyRecord& B) { return A.Photometry->Value.ApparentMagnitudeV < B.Photometry->Value.ApparentMagnitudeV; });
				ObjectList->AddSlot().AutoHeight().Padding(0, 8, 0, 2)[SNew(STextBlock).Font(Font(9, true)).ColorAndOpacity(NebulaCyan)
					.Text(FText::FromString(FString::Printf(TEXT("BRIGHTEST STARS (%d named; search for more)"), NamedStars.Num())))];
				for (int32 Index = 0; Index < FMath::Min(15, NamedStars.Num()); ++Index)
				{
					AddEntry(NamedStars[Index]->Id, NamedStars[Index]->Name, 0.0f);
				}
			}
		}
	}
}

void SRueMainOverlay::RebuildInspector()
{
	URueSimulationSubsystem* Simulation = SimulationOf(Controller);
	const URueUniverseSubsystem* Universe = UniverseOf(Controller);
	if (!Inspector.IsValid() || !Simulation || !Universe)
	{
		return;
	}
	InspectorShownId = Controller.IsValid() ? Controller->GetSelectedId() : FRueObjectId();
	Inspector->ClearChildren();

	const FRueEphemeris& Ephemeris = Simulation->GetEphemeris();
	const int32 Index = Ephemeris.FindIndex(InspectorShownId);
	FRueInspectorModel Model = Rue::Inspector::Build(Ephemeris, Simulation->GetStates(), Index,
		Universe->GetCatalog().FindDatasetContaining(InspectorShownId), Simulation->GetStatesTime(), Universe->FindSurfaceMap(InspectorShownId),
		Universe->FindReliefMap(InspectorShownId));

	// M7: deep-sky objects, galaxy stars and the Sun seen from another system.
	bool bKnown = Index != INDEX_NONE;
	bool bVisitable = false;
	bool bHome = false;
	const ARueExplorerPawn* Pawn = Controller.IsValid() ? Controller->GetExplorerPawn() : nullptr;
	const FVector3d CameraM = Pawn ? Pawn->GetCameraPositionM() : FVector3d::ZeroVector;
	FRueGalaxyStar Star;
	FVector3d PositionM;
	double RadiusM = 0.0;
	if (!bKnown && InspectorShownId.IsValid())
	{
		if (const FRueCelestialBodyRecord* Record = Universe->GetGalaxyCatalog().FindById(InspectorShownId))
		{
			const bool bPlaced = Universe->LocateGalaxyObject(InspectorShownId, PositionM, RadiusM);
			Model = Rue::Inspector::BuildDeepSky(*Record, Universe->GetGalaxyCatalog().FindDatasetContaining(InspectorShownId),
				bPlaced ? (PositionM - CameraM).Size() : -1.0, Universe->SystemToGalactocentricPc(PositionM));
			bKnown = true;
		}
		else if (Universe->GetGalaxyModel() && Universe->FindGalaxyStar(InspectorShownId, Star))
		{
			const bool bActive = Universe->GetActiveGalaxyStar().IsSet() && Universe->GetActiveGalaxyStar()->Id == Star.Id;
			const double CameraDistance = (Universe->GalactocentricPcToSystemM(Star.PositionPc) - CameraM).Size();
			Model = Rue::Inspector::BuildGalaxyStar(Star, Universe->GetGalaxyModel()->GetProfile(), CameraDistance,
				(Star.PositionPc - Universe->GetGalacticFrame().GetSunPositionPc()).Size(), bActive);
			bKnown = true;
			bVisitable = !bActive;
		}
		else if (InspectorShownId == Universe->GetHomeStarId() && Universe->LocateGalaxyObject(InspectorShownId, PositionM, RadiusM))
		{
			Model.Title = Universe->GetHomeStarName();
			Model.Subtitle = TEXT("Star · home");
			FRueInspectorSection& Section = Model.Sections.AddDefaulted_GetRef();
			Section.Title = TEXT("Position");
			Section.Rows.Add({ TEXT("Distance from the camera"), Rue::Format::Distance((PositionM - CameraM).Size()), TEXT("approximate") });
			Model.Notices.Add(TEXT("The solar system is not loaded. Sol (Home) returns to Earth; flying within ~2,000 au of the Sun enters the system."));
			bKnown = true;
			bHome = true;
		}
	}

	// M9: the ship panel (design boards' specification) while flying the spacecraft.
	if (Pawn && Pawn->IsShipActive())
	{
		const double SpeedMPerS = Pawn->GetShipState().VelocityMPerS.Size();
		Inspector->AddSlot().AutoHeight().Padding(0, 0, 0, 2)[SNew(STextBlock).Font(Font(10, true)).ColorAndOpacity(NebulaCyan).Text(LOCTEXT("ShipPanel", "YOUR SHIP · EXPLORER V003 (FICTIONAL)"))];
		const TPair<FString, FString> ShipRows[] = {
			{ TEXT("Size"), TEXT("28.5 × 18.2 × 6.7 m") },
			{ TEXT("Mass (design figure)"), TEXT("120 t; assisted flight has no mass model") },
			{ TEXT("Crew (design figure)"), TEXT("4–6") },
			{ TEXT("Speed cap"), TEXT("0.35 c (assisted flight)") },
			{ TEXT("Speed now"), FString::Printf(TEXT("%s (%.4f c)"), *Rue::Format::Speed(SpeedMPerS), SpeedMPerS / 299792458.0) },
		};
		for (const TPair<FString, FString>& Row : ShipRows)
		{
			Inspector->AddSlot().AutoHeight().Padding(0, 1)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(0.42f)[SNew(STextBlock).Font(Font(9)).ColorAndOpacity(SecondaryText).Text(FText::FromString(Row.Key))]
				+ SHorizontalBox::Slot().FillWidth(0.58f)[SNew(STextBlock).Font(Font(10)).ColorAndOpacity(TextColor).AutoWrapText(true).Text(FText::FromString(Row.Value))]
			];
		}
		Inspector->AddSlot().AutoHeight().Padding(0, 0, 0, 10)[SNew(SBox).HeightOverride(1.0f)];
	}
	Inspector->AddSlot().AutoHeight()[SNew(STextBlock).Font(Font(16, true)).ColorAndOpacity(TextColor).Text(FText::FromString(Model.Title))];
	Inspector->AddSlot().AutoHeight().Padding(0, 0, 0, 6)[SNew(STextBlock).Font(Font(10)).ColorAndOpacity(NebulaCyan).Text(FText::FromString(Model.Subtitle))];
	if (!bKnown)
	{
		Inspector->AddSlot().AutoHeight()[SNew(STextBlock).Font(Font(10)).ColorAndOpacity(SecondaryText).AutoWrapText(true)
			.Text(LOCTEXT("NoSelection", "Click a body, pick one from the list, or search by name or stable ID."))];
		return;
	}

	TWeakObjectPtr<ARuePlayerController> Weak = Controller;
	const FRueObjectId Id = InspectorShownId;
	TSharedRef<SHorizontalBox> Buttons = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)[MakeButton(LOCTEXT("Focus", "Focus"), [Weak, Id]() { if (Weak.IsValid()) { Weak->FocusOn(Id); } }, KeyTip(TEXT("Focus")))]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)[MakeButton(LOCTEXT("Deselect", "Deselect"), [Weak]() { if (Weak.IsValid()) { Weak->ClearSelection(); } }, KeyTip(TEXT("Clear")))]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)[MakeButton(LOCTEXT("BookmarkSelected", "Bookmark view"), [Weak, Name = Model.Title]() { if (Weak.IsValid()) { Weak->AddBookmark(Name); } },
			LOCTEXT("BookmarkSelectedTip", "Bookmarks the current camera view under this object's name"))];
	if (bVisitable)
	{
		Buttons->AddSlot().AutoWidth()[MakeButton(LOCTEXT("Visit", "Visit system"), [Weak, Id]() { if (Weak.IsValid()) { Weak->VisitGalaxyStar(Id, true); } },
			LOCTEXT("VisitTip", "Load this star's procedural system and fly to it"))];
	}
	if (bHome)
	{
		Buttons->AddSlot().AutoWidth()[MakeButton(LOCTEXT("GoHome", "Sol"), [Weak]() { if (Weak.IsValid()) { Weak->ReturnToSol(); } }, KeyTip(TEXT("HomeSystem")))];
	}
	Inspector->AddSlot().AutoHeight().Padding(0, 0, 0, 8)[Buttons];

	for (const FString& Notice : Model.Notices)
	{
		Inspector->AddSlot().AutoHeight().Padding(0, 1)[SNew(STextBlock).Font(Font(9)).ColorAndOpacity(AlertAmber).AutoWrapText(true).Text(FText::FromString(TEXT("Note: ") + Notice))];
	}
	for (const FRueInspectorSection& Section : Model.Sections)
	{
		Inspector->AddSlot().AutoHeight().Padding(0, 8, 0, 2)[SNew(STextBlock).Font(Font(10, true)).ColorAndOpacity(NebulaCyan).Text(FText::FromString(Section.Title.ToUpper()))];
		for (const FRueInspectorRow& Row : Section.Rows)
		{
			Inspector->AddSlot().AutoHeight().Padding(0, 1)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(0.42f)[SNew(STextBlock).Font(Font(9)).ColorAndOpacity(SecondaryText).AutoWrapText(true).Text(FText::FromString(Row.Label))]
				+ SHorizontalBox::Slot().FillWidth(0.58f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Font(Font(10)).ColorAndOpacity(TextColor).AutoWrapText(true).Text(FText::FromString(Row.Value))]
					+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Font(Font(8)).ColorAndOpacity(NebulaCyan).Text(FText::FromString(Row.Classification))
						.Visibility(Row.Classification.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible)]
				]
			];
		}
	}
}

void SRueMainOverlay::RebuildSearchResults(const FString& Query)
{
	const URueUniverseSubsystem* Universe = UniverseOf(Controller);
	if (!SearchResults.IsValid() || !Universe)
	{
		return;
	}
	SearchResults->ClearChildren();
	const FRueCatalog* Catalogs[] = { &Universe->GetCatalog(), &Universe->GetGalaxyCatalog() };
	for (const FRueSearchResult& Result : Rue::Search::Run(MakeArrayView(Catalogs), Query, 8))
	{
		const FRueObjectId Id = Result.Id;
		const FString Detail = FString::Printf(TEXT("%s%s · %s%s"), *Rue::Format::ObjectType(Result.ObjectType),
			Result.Classification == ERueClassification::Procedural ? TEXT(" (procedural)") : TEXT(""), *Result.Id.ToString(),
			Result.ParentName.IsEmpty() ? TEXT("") : *FString::Printf(TEXT(" · in %s"), *Result.ParentName));
		SearchResults->AddSlot().AutoHeight()
		[
			SNew(SButton)
			.IsFocusable(false)
			.ButtonColorAndOpacity(FLinearColor(0.03f, 0.07f, 0.16f, 0.96f))
			.OnClicked_Lambda([this, Id]()
			{
				SelectAndFocus(Id);
				SearchBox->SetText(FText::GetEmpty());
				SearchResults->ClearChildren();
				FSlateApplication::Get().SetAllUserFocusToGameViewport();
				return FReply::Handled();
			})
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Font(Font(11, true)).ColorAndOpacity(TextColor).Text(FText::FromString(Result.Name))]
				+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Font(Font(9)).ColorAndOpacity(SecondaryText).Text(FText::FromString(Detail))]
			]
		];
	}
}

void SRueMainOverlay::OnSearchCommitted(const FText& Text, ETextCommit::Type CommitType)
{
	if (CommitType == ETextCommit::OnEnter)
	{
		if (const URueUniverseSubsystem* Universe = UniverseOf(Controller))
		{
			const FRueCatalog* Catalogs[] = { &Universe->GetCatalog(), &Universe->GetGalaxyCatalog() };
			const TArray<FRueSearchResult> Results = Rue::Search::Run(MakeArrayView(Catalogs), Text.ToString(), 1);
			if (!Results.IsEmpty())
			{
				SelectAndFocus(Results[0].Id);
			}
		}
	}
	if (CommitType == ETextCommit::OnEnter || CommitType == ETextCommit::OnCleared)
	{
		SearchBox->SetText(FText::GetEmpty());
		SearchResults->ClearChildren();
		FSlateApplication::Get().SetAllUserFocusToGameViewport();
	}
}

FText SRueMainOverlay::GetDateText() const
{
	UWorld* World = WorldOf(Controller);
	const URueClockSubsystem* Clock = World ? World->GetSubsystem<URueClockSubsystem>() : nullptr;
	if (!Clock)
	{
		return FText::GetEmpty();
	}
	const UGameInstance* GameInstance = World->GetGameInstance();
	const URueUniverseSubsystem* Universe = GameInstance ? GameInstance->GetSubsystem<URueUniverseSubsystem>() : nullptr;
	const double Seconds = Clock->GetClock().GetSecondsSinceJ2000();
	return FText::FromString(Universe ? Universe->GetLeapSeconds().FormatUtc(Seconds) : FRueSimulationClock::FormatTdbCalendar(Seconds));
}

FText SRueMainOverlay::GetTimeScaleText() const
{
	// Second line: the simulation's own time scale, so the UTC line is never mistaken for the local clock.
	UWorld* World = WorldOf(Controller);
	const URueClockSubsystem* Clock = World ? World->GetSubsystem<URueClockSubsystem>() : nullptr;
	const UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	const URueUniverseSubsystem* Universe = GameInstance ? GameInstance->GetSubsystem<URueUniverseSubsystem>() : nullptr;
	FDateTime Utc;
	if (!Clock || !Universe || Universe->GetLeapSeconds().TdbToUtc(Clock->GetClock().GetSecondsSinceJ2000(), Utc) == ERueUtcStatus::BeforeUtc)
	{
		return LOCTEXT("SimTimeNote", "Simulation time (TDB), not your local clock");
	}
	return FText::FromString(FString::Printf(TEXT("Simulation time  |  %s"), *FRueSimulationClock::FormatTdbCalendar(Clock->GetClock().GetSecondsSinceJ2000())));
}

FText SRueMainOverlay::GetRateText() const
{
	UWorld* World = WorldOf(Controller);
	const URueClockSubsystem* Clock = World ? World->GetSubsystem<URueClockSubsystem>() : nullptr;
	if (!Clock)
	{
		return FText::GetEmpty();
	}
	// M8: the gravity model is part of what the clock drives; say when N-body is not what is shown.
	FString Gravity;
	if (URueSimulationSubsystem* Simulation = SimulationOf(Controller))
	{
		if (Simulation->GetGravityMode() == ERueGravityMode::NBody)
		{
			Gravity = Simulation->AreStatesFromNBody() ? TEXT("  ·  Gravity: N-body")
				: Simulation->IsNBodyCatchingUp() ? TEXT("  ·  Gravity: N-body (catching up, Kepler shown)")
				: !Simulation->IsNBodyAvailable() ? TEXT("  ·  Gravity: N-body (not available for this system, Kepler shown)")
				: TEXT("  ·  Gravity: N-body (out of range, Kepler shown)");
		}
		else
		{
			Gravity = TEXT("  ·  Gravity: Kepler");
		}
	}
	return FText::FromString(FString::Printf(TEXT("Rate %s  %s%s"), *Rue::Debug::FormatRate(Clock->GetClock().GetRate()),
		Clock->GetClock().IsPaused() ? TEXT("[PAUSED]") : TEXT(""), *Gravity));
}

FText SRueMainOverlay::GetSelectionText() const
{
	const ARueExplorerPawn* Pawn = Controller.IsValid() ? Controller->GetExplorerPawn() : nullptr;
	URueSimulationSubsystem* Simulation = SimulationOf(Controller);
	if (!Pawn || !Simulation)
	{
		return FText::GetEmpty();
	}
	const FRueEphemeris& Ephemeris = Simulation->GetEphemeris();
	if (Pawn->IsShipActive())
	{
		const FRueShipState& Ship = Pawn->GetShipState();
		const int32 Reference = Ephemeris.FindIndex(Pawn->GetShipReferenceId());
		const TCHAR* Phase = Ship.Phase == ERueShipPhase::Landed ? TEXT("LANDED") : (Ship.Phase == ERueShipPhase::Landing ? TEXT("LANDING AUTOPILOT") : TEXT("flying"));
		// M13: over a body with relief the altitude is above the terrain, whose elevation is shown with its model.
		double GroundM = 0.0;
		FString GroundModel;
		const FString Ground = Pawn->GetShipGroundElevation(GroundM, GroundModel)
			? FString::Printf(TEXT(" above the terrain · ground %.0f m (%s)"), GroundM, *GroundModel) : FString();
		return FText::FromString(FString::Printf(TEXT("Ship (assisted flight) · near %s · altitude %s%s · speed %s · %s"),
			Reference != INDEX_NONE ? *Ephemeris.GetRecord(Reference).Name : TEXT("?"),
			*Rue::Format::Distance(Pawn->GetShipAltitudeM()), *Ground, *(Rue::Format::Speed(Ship.VelocityMPerS.Size())
				+ (Ship.VelocityMPerS.Size() > 2.99792458e5 ? FString::Printf(TEXT(" (%.3f c)"), Ship.VelocityMPerS.Size() / 299792458.0) : FString())), Phase));
	}
	const int32 FocusIndex = Ephemeris.FindIndex(Pawn->GetFocusId());
	const FString Mode = Controller->IsGalaxyMap() ? TEXT("Galaxy map") : (Controller->IsMapView() ? TEXT("System map")
		: (Pawn->GetCameraMode() == ERueCameraMode::Orbit ? TEXT("Orbit camera") : TEXT("Free flight")));
	const FString Band = Controller->GetScaleBandName();
	FString FocusName;
	if (FocusIndex != INDEX_NONE)
	{
		FocusName = Ephemeris.GetRecord(FocusIndex).Name;
	}
	else if (const URueUniverseSubsystem* Universe = UniverseOf(Controller))
	{
		FRueGalaxyStar Star;
		if (const FRueCelestialBodyRecord* Record = Universe->FindRecordAnywhere(Pawn->GetFocusId()))
		{
			FocusName = Record->Name;
		}
		else if (Universe->FindGalaxyStar(Pawn->GetFocusId(), Star))
		{
			FocusName = Star.Name;
		}
		else if (Pawn->GetFocusId() == Universe->GetHomeStarId())
		{
			FocusName = Universe->GetHomeStarName();
		}
	}
	if (FocusName.IsEmpty())
	{
		return FText::FromString(FString::Printf(TEXT("%s · %s"), *Mode, *Band));
	}
	// Galaxies and nebulae have no surface: show the distance to their centre instead of an altitude.
	const URueUniverseSubsystem* Universe = UniverseOf(Controller);
	if (Universe && Universe->GetGalaxyCatalog().FindById(Pawn->GetFocusId()))
	{
		return FText::FromString(FString::Printf(TEXT("%s · %s · focus %s · distance %s"), *Mode, *Band,
			*FocusName, *Rue::Format::Distance(Pawn->GetOrbitDistanceM())));
	}
	return FText::FromString(FString::Printf(TEXT("%s · %s · focus %s · altitude %s"), *Mode, *Band,
		*FocusName, *Rue::Format::Distance(Pawn->GetAltitudeAboveFocusM())));
}

FText SRueMainOverlay::GetScaleText() const
{
	const URueUserSettingsSubsystem* Settings = UserSettingsOf(Controller);
	const bool bEnhanced = !Settings || Settings->Get().bEnhancedVisibility;
	return FText::FromString(FString(TEXT("Scale: sizes and screen positions are true; beyond 100,000 km distances are log-compressed for rendering (angular sizes preserved). "
		"Orbit lines and markers are overlays. Surface colours are illustrative except on bodies with NASA/USGS maps (named in the inspector). Stars brighter than V 6.5 are the Hipparcos catalogue; fainter galaxy stars are a procedural model; "
		"galaxies, nebulae and clusters sit at catalog positions with illustrative imagery. "))
		+ (bEnhanced ? TEXT("Enhanced visibility: galaxy light and nebulae are brightened (Settings > Brightness).")
			: TEXT("Realistic brightness: galaxies and nebulae have the stars' exposure, as faint as they really are.")));
}

FText SRueMainOverlay::GetSystemText() const
{
	UWorld* World = WorldOf(Controller);
	URueUniverseSubsystem* Universe = World && World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<URueUniverseSubsystem>() : nullptr;
	if (!Universe || !Universe->GetActiveProceduralSeed().IsSet())
	{
		return FText::GetEmpty();
	}
	const uint64 Seed = *Universe->GetActiveProceduralSeed();
	if (Universe->GetActiveGalaxyStar().IsSet())
	{
		return FText::FromString(FString::Printf(TEXT("PROCEDURAL system %s (seed %llu), a star of the procedural Milky Way %.1f pc from the Sun: generated, not observed."),
			*Universe->GetActiveSystemName(), Seed, (Universe->GetActiveSystemOriginPc() - Universe->GetGalacticFrame().GetSunPositionPc()).Size()));
	}
	return FText::FromString(FString::Printf(TEXT("PROCEDURAL system %s, seed %llu: generated from documented assumptions, not observed (standalone: shown at the Sun's place in the galaxy)."),
		*Rue::Procedural::SystemName(Seed), Seed));
}

#undef LOCTEXT_NAMESPACE
