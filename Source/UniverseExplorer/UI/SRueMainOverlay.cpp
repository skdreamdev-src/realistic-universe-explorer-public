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
#include "HAL/PlatformTime.h"
#include "Misc/Paths.h"
#include "Rendering/RueGalaxyView.h"
#include "Simulation/RueEclipses.h"
#include "Simulation/RueSimulationSubsystem.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateTypes.h"
#include "UI/RueFormat.h"
#include "UI/RueInspectorModel.h"
#include "Procedural/RueStarSystemGenerator.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/Layout/SWrapBox.h"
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

	/** The world clock's simulation time (s since J2000 TDB), unset without a world. */
	TOptional<double> SimulationSecondsOf(const TWeakObjectPtr<ARuePlayerController>& Controller)
	{
		UWorld* World = WorldOf(Controller);
		const URueClockSubsystem* Clock = World ? World->GetSubsystem<URueClockSubsystem>() : nullptr;
		return Clock ? TOptional<double>(Clock->GetClock().GetSecondsSinceJ2000()) : TOptional<double>();
	}

	/** Text with its spaces made no-break spaces (U+00A0): a line that wraps never breaks inside it. */
	FString KeepTogether(const FString& Text)
	{
		return Text.Replace(TEXT(" "), *FString::ChrN(1, static_cast<TCHAR>(0x00A0)));
	}

	/**
	 * The width (Slate units) text built now into Panel wraps at from its first frame: the panel's width in the last frame,
	 * or Widest before it was first laid out. Automatic wrapping alone learns the width only when the text is first painted
	 * (FSlateTextBlockLayout::CalculateWrappingWidth), so new text would be laid out on one line for a frame, cut at the
	 * panel's edge, and the rows below it would jump. Once painted, text wraps at the smaller of this width and its own, so
	 * a width that is too large costs at most that first frame.
	 */
	float WrapWidthIn(const TSharedPtr<SWidget>& Panel, float Widest)
	{
		const float LaidOut = Panel.IsValid() ? Panel->GetTickSpaceGeometry().GetLocalSize().X : 0.0f;
		return LaidOut >= 1.0f ? LaidOut : Widest;
	}

	/** Content padding of a search result's button (SButton's default, spelled out: the results' text width depends on it). */
	constexpr float SearchResultPaddingX = 4.0f;
	constexpr float SearchResultPaddingY = 2.0f;

	/** Seconds a message stays on screen. */
	constexpr double MessageSeconds = 5.0;

	constexpr double SecondsPerDay = 86400.0;
	/** EVENTS tab (ADR-026): a year before to three years after the simulation date, re-centred when the date has moved 180 days. */
	constexpr double EventWindowBeforeS = 365.25 * SecondsPerDay;
	constexpr double EventWindowAfterS = 3.0 * 365.25 * SecondsPerDay;
	constexpr double EventWindowSlackS = 180.0 * SecondsPerDay;
	/**
	 * Game-thread time per frame for the EVENTS tab's eclipse search and ground circumstances; each frame still makes one
	 * step (a search chunk, about 1 ms, or one eclipse's ground circumstances, a few ms when not cached).
	 */
	constexpr double EventWorkBudgetS = 0.003;
	constexpr double EclipseChunkSeconds = FRueEclipseSearchCache::ChunkDays * SecondsPerDay;
}

FString Rue::Overlay::RelativeDaysText(double EventSecondsSinceJ2000, double NowSecondsSinceJ2000)
{
	const double Days = (EventSecondsSinceJ2000 - NowSecondsSinceJ2000) / SecondsPerDay;
	if (!FMath::IsFinite(Days))
	{
		return FString();
	}
	return FMath::Abs(Days) < 1.0 ? FString(TEXT("today")) : Days > 0.0 ? FString::Printf(TEXT("in %.0f d"), Days) : FString::Printf(TEXT("%.0f d ago"), -Days);
}

bool Rue::Overlay::IsCaptureCancelKey(FName Action, const FKey& Key)
{
	// Deselect's default key is Escape: cancelling on Escape there would leave no way to give it back from the panel.
	return Key == EKeys::Escape && FRueUserSettings::DefaultKey(Action) != EKeys::Escape;
}

float Rue::Overlay::SidePanelScale(float TextScale)
{
	return FMath::IsFinite(TextScale) ? 1.0f + 0.5f * FMath::Max(0.0f, TextScale - 1.0f) : 1.0f;
}

float Rue::Overlay::PopupTop(float TopBarBottom)
{
	// 64 is where the search results and the message line have always started at 100 % text (the top bar ends near 59).
	return FMath::IsFinite(TopBarBottom) ? FMath::Max(64.0f, TopBarBottom + 4.0f) : 64.0f;
}

float Rue::Overlay::PanelTop(float PopupTopValue, float TextScale)
{
	// 92 as at 100 % text; below that, room for the message line (about 30 at 100 % text) under the top bar.
	const float Popup = FMath::IsFinite(PopupTopValue) ? PopupTopValue : 64.0f;
	const float Scale = FMath::IsFinite(TextScale) ? TextScale : 1.0f;
	return FMath::Max(92.0f, Popup + 28.0f * Scale);
}

FString Rue::Overlay::ShipStatusText(const FString& Phase, const FString& NearName, const FString& AltitudeText, const FString& SpeedText,
	bool bAboveTerrain, double GroundElevationM, const FString& GroundModel)
{
	FString Text = FString::Printf(TEXT("Ship (assisted flight) · %s · near %s · altitude %s%s · speed %s"), *Phase, *NearName, *AltitudeText,
		bAboveTerrain ? TEXT(" above the terrain") : TEXT(""), *SpeedText);
	if (bAboveTerrain)
	{
		// M13: over a body with relief the altitude is above the terrain, whose elevation is shown with its model.
		Text += FString::Printf(TEXT(" · ground %.0f m (%s)"), GroundElevationM, *GroundModel);
	}
	return Text;
}

bool FRueEclipseSearchCache::ClipToSource(const FRueEclipseSource& Source, double& FromSecondsSinceJ2000, double& ToSecondsSinceJ2000)
{
	if (!Source.IsValid() || !FMath::IsFinite(FromSecondsSinceJ2000) || !FMath::IsFinite(ToSecondsSinceJ2000))
	{
		return false;
	}
	FromSecondsSinceJ2000 = FMath::Max(FromSecondsSinceJ2000, Source.GetValidFromSecondsSinceJ2000());
	ToSecondsSinceJ2000 = FMath::Min(ToSecondsSinceJ2000, Source.GetValidToSecondsSinceJ2000());
	return FromSecondsSinceJ2000 <= ToSecondsSinceJ2000;
}

bool FRueEclipseSearchCache::SearchNextChunk(const FRueEclipseSource& Source, double FromSecondsSinceJ2000, double ToSecondsSinceJ2000)
{
	if (!ClipToSource(Source, FromSecondsSinceJ2000, ToSecondsSinceJ2000))
	{
		return false;
	}
	const int64 LastChunk = FMath::FloorToInt64(ToSecondsSinceJ2000 / EclipseChunkSeconds);
	for (int64 Chunk = FMath::FloorToInt64(FromSecondsSinceJ2000 / EclipseChunkSeconds); Chunk <= LastChunk; ++Chunk)
	{
		if (Chunks.Contains(Chunk))
		{
			continue;
		}
		const double ChunkFromS = static_cast<double>(Chunk) * EclipseChunkSeconds;
		const double ChunkToS = ChunkFromS + EclipseChunkSeconds;
		// Find samples whole days from ChunkFromS - 1 d, instants every chunk shares; positions fail (samples are skipped)
		// outside the Moon table, and Collect clips to the valid span as FRueEclipseSource::Find does.
		TArray<FRueEclipse> Found = Rue::Eclipses::Find(ChunkFromS, ChunkToS,
			[&Source](double TimeS, FVector3d& OutSunM, FVector3d& OutMoonM) { return Source.GetApparentPositions(TimeS, OutSunM, OutMoonM); },
			Source.GetBodies());
		// Half-open chunks: an instant on the boundary belongs to the next chunk, whose search finds it identically.
		Found.RemoveAll([ChunkToS](const FRueEclipse& Eclipse) { return Eclipse.GreatestSecondsSinceJ2000 >= ChunkToS; });
		Chunks.Add(Chunk, MoveTemp(Found));
		return true;
	}
	return false;
}

TArray<FRueEclipse> FRueEclipseSearchCache::Collect(const FRueEclipseSource& Source, double FromSecondsSinceJ2000, double ToSecondsSinceJ2000) const
{
	TArray<FRueEclipse> Out;
	if (!ClipToSource(Source, FromSecondsSinceJ2000, ToSecondsSinceJ2000))
	{
		return Out;
	}
	const int64 LastChunk = FMath::FloorToInt64(ToSecondsSinceJ2000 / EclipseChunkSeconds);
	for (int64 Chunk = FMath::FloorToInt64(FromSecondsSinceJ2000 / EclipseChunkSeconds); Chunk <= LastChunk; ++Chunk)
	{
		if (const TArray<FRueEclipse>* Found = Chunks.Find(Chunk))
		{
			for (const FRueEclipse& Eclipse : *Found)
			{
				if (Eclipse.GreatestSecondsSinceJ2000 >= FromSecondsSinceJ2000 && Eclipse.GreatestSecondsSinceJ2000 <= ToSecondsSinceJ2000)
				{
					Out.Add(Eclipse);
				}
			}
		}
	}
	return Out;
}

FSlateFontInfo SRueMainOverlay::Font(int32 Size, bool bBold) const
{
	return FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", FMath::RoundToInt(Size * TextScale));
}

TSharedRef<SWidget> SRueMainOverlay::MakePanel(TSharedRef<SWidget> Content, FName PanelTag)
{
	// A left click or double-click on a panel's background or text stops here. Unhandled, it would bubble up to the game
	// viewport (FInputModeGameAndUI captures the mouse during any press), which would select, or on a double-click fly to,
	// whatever lies behind the panel (UX_SPECIFICATION: no accidental movement while interacting with UI). Buttons, the
	// search box and scroll bars handle their own clicks first; the right button (orbit drag) and the wheel still pass.
	auto ConsumeLeftClick = [](const FGeometry&, const FPointerEvent& MouseEvent)
	{
		return MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton ? FReply::Handled() : FReply::Unhandled();
	};
	return SNew(SBorder).Tag(PanelTag).BorderImage(&PanelBrush).Padding(FMargin(10.0f, 8.0f))
		.OnMouseButtonDown_Lambda(ConsumeLeftClick)
		.OnMouseDoubleClick_Lambda(ConsumeLeftClick)
		[Content];
}

TSharedRef<SWidget> SRueMainOverlay::MakeButton(const TAttribute<FText>& Label, TFunction<void()> OnClick, const TAttribute<FText>& ToolTip)
{
	return SNew(SButton)
		.IsFocusable(false)
		.ButtonColorAndOpacity(ButtonColor)
		.ToolTipText(ToolTip)
		.ContentPadding(FMargin(8.0f, 3.0f))
		.OnClicked_Lambda([OnClick]() { OnClick(); return FReply::Handled(); })
		[
			// A button stretched across a panel ("+ Bookmark this view") ends its label with an ellipsis when large text
			// does not fit; buttons sized to their label are never shortened.
			SNew(STextBlock).Text(Label).Font(Font(10)).ColorAndOpacity(TextColor).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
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
	CaptureStatus = Rue::Overlay::IsCaptureCancelKey(Action, EKeys::Escape)
		? FString::Printf(TEXT("Press the new key for %s (Esc cancels)."), *FRueUserSettings::ActionLabel(Action))
		: FString::Printf(TEXT("Press the new key for %s (Esc restores its default key; click its button again to cancel)."), *FRueUserSettings::ActionLabel(Action));
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().SetKeyboardFocus(SharedThis(this), EFocusCause::SetDirectly);
	}
}

void SRueMainOverlay::ClickKeyButton(FName Action)
{
	// A second click cancels: for Deselect, whose default key is Escape, Escape is taken as the key.
	if (!Action.IsNone() && CapturingAction == Action)
	{
		EndKeyCapture(TEXT("Rebinding cancelled."));
	}
	else
	{
		BeginKeyCapture(Action);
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
	if (Rue::Overlay::IsCaptureCancelKey(CapturingAction, Key))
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
	// Sizes that follow the text size (as at 100 % up to it): the side panels, the search box and its results widen with
	// large text, and rows of buttons wrap inside the panels' content (their padding is 10 a side; the inspector scrolls, so
	// its buttons also leave room for its scroll bar, 8 wide with 2 on each side, and 2 to spare).
	const float SideScale = Rue::Overlay::SidePanelScale(TextScale);
	const float LeftPanelWidth = 250.0f * SideScale;
	const float InspectorWidth = 380.0f * SideScale;
	const float SearchResultsWidth = 300.0f * SideScale;
	LeftContentWidth = LeftPanelWidth - 20.0f;
	InspectorContentWidth = InspectorWidth - 20.0f;
	InspectorActionsWidth = InspectorContentWidth - 14.0f;
	// A search result's text lies inside its button's content padding and the padding of the button's style (SButton's default).
	SearchResultTextWidth = SearchResultsWidth - 2.0f * SearchResultPaddingX
		- FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("Button").NormalPadding.GetTotalSpaceAlong<Orient_Horizontal>();

	// F110: the camera line, on one line. When large text makes it longer than the bar it ends with an ellipsis (it is clipped
	// to its slot, so the date column stays readable), and then the whole line is its tooltip.
	const TSharedRef<STextBlock> StatusLine = SNew(STextBlock).Font(Font(11, true)).ColorAndOpacity(TextColor).Text(this, &SRueMainOverlay::GetSelectionText)
		.OverflowPolicy(ETextOverflowPolicy::Ellipsis);
	StatusLine->SetToolTipText(TAttribute<FText>::CreateLambda([this, WeakLine = TWeakPtr<STextBlock>(StatusLine)]()
	{
		const TSharedPtr<STextBlock> Line = WeakLine.Pin();
		const bool bShortened = Line.IsValid() && Line->GetDesiredSize().X > Line->GetTickSpaceGeometry().GetLocalSize().X + 1.0f;
		return bShortened ? GetSelectionText() : FText::GetEmpty();
	}));

	// Top bar: search, selection, simulation date.
	TopBar = MakePanel(
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
		[
			SNew(SBox).WidthOverride(260.0f * SideScale)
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
			StatusLine
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Font(Font(12, true)).ColorAndOpacity(TextColor).Text(this, &SRueMainOverlay::GetDateText)]
			+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Font(Font(9)).ColorAndOpacity(SecondaryText)
				.Text(this, &SRueMainOverlay::GetTimeScaleText)]
		],
		TEXT("Rue.Overlay.TopBar"));

	ChildSlot
	[
		SNew(SOverlay)
		// The two bars and, between them, everything else: below the top bar however tall large text makes it (at 100 % text
		// exactly where it always was) and above the bottom bar however many lines its rows wrap onto, so no panel is drawn
		// under a bar or a bar under a panel.
		+ SOverlay::Slot()
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(10.0f, 10.0f, 10.0f, 0.0f)
			[
				TopBar.ToSharedRef()
			]
			+ SVerticalBox::Slot().FillHeight(1.0f)
			[
				SNew(SOverlay)
				// Message line (save/load results, discoveries, ship events).
				+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Top)
					.Padding(TAttribute<FMargin>::CreateLambda([this]() { return FMargin(0.0f, GetPopupGap(), 0.0f, 0.0f); }))
				[
					SNew(SBorder).BorderImage(&PanelBrush).Padding(FMargin(12.0f, 6.0f)).Visibility(this, &SRueMainOverlay::GetMessageVisibility)
					[
						SNew(STextBlock).Font(Font(11, true)).Text(this, &SRueMainOverlay::GetMessageText).ColorAndOpacity(this, &SRueMainOverlay::GetMessageColor)
					]
				]
				// Left: objects / bookmarks / discovery log / events.
				+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top)
					.Padding(TAttribute<FMargin>::CreateLambda([this]() { return FMargin(10.0f, GetPanelGap(), 0.0f, 0.0f); }))
				[
					SNew(SBox).Tag(TEXT("Rue.Overlay.LeftPanel")).WidthOverride(LeftPanelWidth).MaxDesiredHeight(560.0f * SideScale)
					[
						MakePanel(
							SNew(SVerticalBox)
							// F111: the tabs, and the buttons below them, wrap onto another line inside the panel instead of being
							// drawn past its edge, over the view.
							+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
							[
								SNew(SWrapBox).Tag(TEXT("Rue.Overlay.Tabs")).PreferredSize(LeftContentWidth)
								+ SWrapBox::Slot()[MakeTab(LOCTEXT("Objects", "OBJECTS"), 0)]
								+ SWrapBox::Slot()[MakeTab(LOCTEXT("Bookmarks", "BOOKMARKS"), 1)]
								+ SWrapBox::Slot()[MakeTab(LOCTEXT("Log", "LOG"), 2)]
								+ SWrapBox::Slot()[MakeTab(LOCTEXT("Events", "EVENTS"), 3)]
							]
							+ SVerticalBox::Slot().FillHeight(1.0f)
							[
								SAssignNew(LeftPanel, SWidgetSwitcher)
								+ SWidgetSwitcher::Slot()
								[
									SNew(SVerticalBox)
									+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)
									[
										SNew(SWrapBox).Tag(TEXT("Rue.Overlay.SystemButtons")).PreferredSize(LeftContentWidth).InnerSlotPadding(FVector2D(4.0f, 4.0f))
										+ SWrapBox::Slot()
										[MakeButton(LOCTEXT("NewSystem", "New system"), [Weak]() { if (Weak.IsValid()) { Weak->GenerateSystem(); } }, KeyTip(TEXT("NewSystem"), LOCTEXT("NewSystemTip", "visit a random procedural star within 50 pc (not observed)")))]
										+ SWrapBox::Slot()
										[MakeButton(LOCTEXT("HomeSystem", "Sol"), [Weak]() { if (Weak.IsValid()) { Weak->ReturnToSol(); } }, KeyTip(TEXT("HomeSystem"), LOCTEXT("HomeSystemTip", "back to the solar system")))]
										+ SWrapBox::Slot()
										[MakeButton(LOCTEXT("GalaxyMap", "Galaxy"), [Weak]() { if (Weak.IsValid()) { Weak->ToggleGalaxyMap(); } }, KeyTip(TEXT("GalaxyMap"), LOCTEXT("GalaxyMapTip", "galaxy map (the Milky Way face-on)")))]
									]
									+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)
									[SNew(STextBlock).Font(Font(9)).ColorAndOpacity(AlertAmber).AutoWrapText(true).Text(this, &SRueMainOverlay::GetSystemText)]
									+ SVerticalBox::Slot().FillHeight(1.0f)[SAssignNew(ObjectsScroll, SScrollBox) + SScrollBox::Slot()[SAssignNew(ObjectList, SVerticalBox)]]
								]
								+ SWidgetSwitcher::Slot()
								[
									SNew(SVerticalBox)
									+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)
									[MakeButton(LOCTEXT("AddBookmark", "+ Bookmark this view"), [Weak]() { if (Weak.IsValid()) { Weak->AddBookmark(); } }, KeyTip(TEXT("Bookmark")))]
									+ SVerticalBox::Slot().FillHeight(1.0f)[SAssignNew(BookmarksScroll, SScrollBox) + SScrollBox::Slot()[SAssignNew(BookmarkList, SVerticalBox)]]
								]
								+ SWidgetSwitcher::Slot()[SAssignNew(LogScroll, SScrollBox) + SScrollBox::Slot()[SAssignNew(DiscoveryList, SVerticalBox)]]
								+ SWidgetSwitcher::Slot()
								[
									SAssignNew(EventsScroll, SScrollBox)
									// The window is searched a little each frame and the previous rows stay up meanwhile; this says so
									// when there are no rows yet or the search has run for a while (time running fast), not for the
									// few frames a moved window usually takes, so the rows do not jump.
									+ SScrollBox::Slot().Padding(0, 0, 0, 4)
									[
										SNew(STextBlock).Font(Font(9)).ColorAndOpacity(NebulaCyan).AutoWrapText(true)
										.Text(LOCTEXT("EventsSearching", "Searching eclipses from a year before to three years after the simulation date..."))
										.Visibility_Lambda([this]()
										{
											const bool bShow = bEventWindowPending
												&& (!EventList.IsValid() || EventList->NumSlots() == 0 || FPlatformTime::Seconds() - EventPendingSinceS > 0.5);
											return bShow ? EVisibility::Visible : EVisibility::Collapsed;
										})
									]
									+ SScrollBox::Slot()[SAssignNew(EventList, SVerticalBox)]
								]
							])
					]
				]
				// Right: inspector.
				+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top)
					.Padding(TAttribute<FMargin>::CreateLambda([this]() { return FMargin(0.0f, GetPanelGap(), 10.0f, 0.0f); }))
				[
					SNew(SBox).Tag(TEXT("Rue.Overlay.Inspector")).WidthOverride(InspectorWidth).MaxDesiredHeight(620.0f * SideScale)
					[
						MakePanel(SAssignNew(InspectorScroll, SScrollBox) + SScrollBox::Slot()
						[
							SAssignNew(Inspector, SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight()[SAssignNew(InspectorShip, SVerticalBox)]
							+ SVerticalBox::Slot().AutoHeight()[SAssignNew(InspectorHeader, SVerticalBox)]
							+ SVerticalBox::Slot().AutoHeight()[SAssignNew(InspectorRows, SVerticalBox)]
						])
					]
				]
				// F113: the developer overlay (F3) while the UI is shown: beside the OBJECTS panel and above the panels, in their
				// text size and contrast (it was canvas text drawn under the OBJECTS panel). With the UI hidden the HUD draws it.
				+ SOverlay::Slot().ZOrder(1).HAlign(HAlign_Left).VAlign(VAlign_Top)
					.Padding(TAttribute<FMargin>::CreateLambda([this, LeftPanelWidth, InspectorWidth]()
					{
						return FMargin(LeftPanelWidth + 22.0f, GetPanelGap(), InspectorWidth + 22.0f, 0.0f);
					}))
				[
					SNew(SBorder).Tag(TEXT("Rue.Overlay.DeveloperPanel")).BorderImage(&PanelBrush).Padding(FMargin(10.0f, 6.0f))
					.Visibility_Lambda([this]() { return IsDeveloperOverlayShown() ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
					[
						SNew(STextBlock).Font(Font(10)).ColorAndOpacity(TextColor).AutoWrapText(true).Text(this, &SRueMainOverlay::GetDeveloperOverlayText)
					]
				]
			]
			// Bottom: time controls, scale disclosure, hints.
			+ SVerticalBox::Slot().AutoHeight().Padding(10.0f)
			[
				MakePanel(
					SNew(SVerticalBox)
					// F108: both rows of buttons wrap at the bar's width (large text, narrow windows) instead of pushing their last
					// buttons past the window's edge; the right-hand group keeps to the right of whichever line it is on. 1880 is the
					// bar's inner width in a 16:9 window (1920 less 2 x 10 margin and 2 x 10 padding) until the rows' first layout
					// gives the real one (a rebuild takes the previous overlay's, CarryOverUiState).
					+ SVerticalBox::Slot().AutoHeight()
					[
						SAssignNew(TimeControlsRow, SWrapBox).UseAllottedSize(true).PreferredSize(1880.0f)
						+ SWrapBox::Slot().Padding(2.0f)[MakeButton(LOCTEXT("Reset", "Reset"), Time(ERueTimeControl::Reset), LOCTEXT("ResetTip", "Back to the scenario start date"))]
						+ SWrapBox::Slot().Padding(2.0f)[MakeButton(LOCTEXT("StepBack", "-1 d"), Time(ERueTimeControl::StepBackDay))]
						+ SWrapBox::Slot().Padding(2.0f)[MakeButton(LOCTEXT("Slower", "<< Slower"), Time(ERueTimeControl::Slower), KeyTip(TEXT("Slower")))]
						+ SWrapBox::Slot().Padding(2.0f)[MakeButton(LOCTEXT("Pause", "Pause / Play"), Time(ERueTimeControl::TogglePause), KeyTip(TEXT("Pause")))]
						+ SWrapBox::Slot().Padding(2.0f)[MakeButton(LOCTEXT("Faster", "Faster >>"), Time(ERueTimeControl::Faster), KeyTip(TEXT("Faster")))]
						+ SWrapBox::Slot().Padding(2.0f)[MakeButton(LOCTEXT("StepFwd", "+1 d"), Time(ERueTimeControl::StepForwardDay))]
						+ SWrapBox::Slot().Padding(2.0f)[MakeButton(LOCTEXT("Reverse", "Reverse"), Time(ERueTimeControl::Reverse), KeyTip(TEXT("Reverse")))]
						+ SWrapBox::Slot().Padding(2.0f)[MakeButton(LOCTEXT("RealTime", "Real time"), Time(ERueTimeControl::RealTime))]
						+ SWrapBox::Slot().Padding(12.0f, 0.0f).VAlign(VAlign_Center)
						[SNew(STextBlock).Font(Font(11, true)).ColorAndOpacity(TextColor).Text(this, &SRueMainOverlay::GetRateText)]
						+ SWrapBox::Slot().FillEmptySpace(true).HAlign(HAlign_Right)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().AutoWidth().Padding(2)[MakeButton(LOCTEXT("SettingsBtn", "Settings"), [Weak]() { if (Weak.IsValid()) { Weak->ToggleSettingsPanel(); } },
								KeyTip(TEXT("Settings"), LOCTEXT("SettingsTip", "text size, contrast, sensitivity, speed, quality, display and gravity mode, keys")))]
							+ SHorizontalBox::Slot().AutoWidth().Padding(2)[MakeButton(LOCTEXT("Gravity", "Gravity mode"), [Weak]() { if (Weak.IsValid()) { Weak->ToggleGravityMode(); } },
								LOCTEXT("GravityTip", "Kepler orbits or selective N-body (Sun, planets and the Moon integrated together)"))]
							+ SHorizontalBox::Slot().AutoWidth().Padding(2)[MakeButton(LOCTEXT("Orbits", "Orbits"), [Weak]() { if (Weak.IsValid()) { Weak->ToggleOrbits(); } }, KeyTip(TEXT("ToggleOrbits")))]
							+ SHorizontalBox::Slot().AutoWidth().Padding(2)[MakeButton(LOCTEXT("Labels", "Labels"), [Weak]() { if (Weak.IsValid()) { Weak->ToggleLabels(); } }, KeyTip(TEXT("ToggleLabels")))]
						]
					]
					// Exploration (M5): camera modes, map, ship, landing, bookmarks, save / load.
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
					[
						SAssignNew(ExplorationRow, SWrapBox).UseAllottedSize(true).PreferredSize(1880.0f)
						+ SWrapBox::Slot().Padding(2.0f)[MakeButton(LOCTEXT("Mode", "Orbit / Free"), [Weak]() { if (Weak.IsValid()) { Weak->ToggleCameraMode(); } }, KeyTip(TEXT("ToggleMode")))]
						+ SWrapBox::Slot().Padding(2.0f)[MakeButton(LOCTEXT("Map", "System map"), [Weak]() { if (Weak.IsValid()) { Weak->ToggleMapView(); } }, KeyTip(TEXT("Map")))]
						+ SWrapBox::Slot().Padding(2.0f)[MakeButton(LOCTEXT("Ship", "Ship"), [Weak]() { if (Weak.IsValid()) { Weak->ToggleShip(); } }, KeyTip(TEXT("ToggleShip")))]
						+ SWrapBox::Slot().Padding(2.0f)[MakeButton(LOCTEXT("Land", "Land / Lift-off"), [Weak]() { if (Weak.IsValid()) { Weak->ToggleLanding(); } }, KeyTip(TEXT("Land")))]
						+ SWrapBox::Slot().Padding(2.0f)[MakeButton(LOCTEXT("BookmarkBtn", "Bookmark"), [Weak]() { if (Weak.IsValid()) { Weak->AddBookmark(); } }, KeyTip(TEXT("Bookmark")))]
						+ SWrapBox::Slot().FillEmptySpace(true).HAlign(HAlign_Right)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().AutoWidth().Padding(2)[MakeButton(LOCTEXT("Save", "Quick save"), [Weak]() { if (Weak.IsValid()) { Weak->SaveToSlot(URueExplorationSubsystem::QuickSaveSlot); } }, KeyTip(TEXT("QuickSave")))]
							+ SHorizontalBox::Slot().AutoWidth().Padding(2)[MakeButton(LOCTEXT("Load", "Quick load"), [Weak]() { if (Weak.IsValid()) { Weak->LoadFromSlot(URueExplorationSubsystem::QuickSaveSlot); } }, KeyTip(TEXT("QuickLoad")))]
						]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)
					[SNew(STextBlock).Font(Font(10)).ColorAndOpacity(AlertAmber).AutoWrapText(true).Text(this, &SRueMainOverlay::GetScaleText)]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
					[
						SNew(STextBlock).Font(Font(9)).ColorAndOpacity(SecondaryText).AutoWrapText(true)
						.Text(this, &SRueMainOverlay::GetHintsText)
					],
					TEXT("Rue.Overlay.BottomBar"))
			]
		]
		// M9: settings panel (centre), drawn above the panels and the bottom bar (F109: they covered its right edge and its last
		// rows at large text sizes). As large as before; it fits the window at every text size and its rows scroll.
		+ SOverlay::Slot().ZOrder(1).HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(10.0f)
		[
			SNew(SBox).Tag(TEXT("Rue.Overlay.SettingsPanel")).WidthOverride(620.0f * TextScale).MaxDesiredHeight(660.0f)
			.Visibility(this, &SRueMainOverlay::GetSettingsVisibility)[MakeSettingsPanel()]
		]
		// Search results: just below the top bar, drawn above everything (F68: under the OBJECTS panel, which took their clicks,
		// only the first result could be seen and clicked).
		+ SOverlay::Slot().ZOrder(2).HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(FMargin(20.0f, 0.0f, 0.0f, 0.0f))
		[
			SNew(SVerticalBox).Tag(TEXT("Rue.Overlay.SearchLayer"))
			// As tall as the space above the results; the top bar is measured earlier in the same layout pass.
			+ SVerticalBox::Slot().AutoHeight()[SNew(SBox).HeightOverride_Lambda([this]() { return FOptionalSize(Rue::Overlay::PopupTop(GetTopBarBottom())); })]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SBox).Tag(TEXT("Rue.Overlay.SearchResults")).WidthOverride(SearchResultsWidth).Visibility(this, &SRueMainOverlay::GetSearchResultsVisibility)
				[
					SAssignNew(SearchResults, SVerticalBox)
				]
			]
		]
	];
	RebuildObjectList();
	RebuildInspector();
	RebuildLogLists();
}

EVisibility SRueMainOverlay::GetSettingsVisibility() const
{
	const bool bShown = Controller.IsValid() ? Controller->IsSettingsPanelVisible() : bPanelsShownForTesting;
	return bShown ? EVisibility::Visible : EVisibility::Collapsed;
}

float SRueMainOverlay::GetTopBarBottom() const
{
	// 10: the top bar's slot padding above it.
	return TopBar.IsValid() ? 10.0f + TopBar->GetDesiredSize().Y : 0.0f;
}

float SRueMainOverlay::GetPopupGap() const
{
	const float TopBarBottom = GetTopBarBottom();
	return Rue::Overlay::PopupTop(TopBarBottom) - TopBarBottom;
}

float SRueMainOverlay::GetPanelGap() const
{
	const float TopBarBottom = GetTopBarBottom();
	return Rue::Overlay::PanelTop(Rue::Overlay::PopupTop(TopBarBottom), TextScale) - TopBarBottom;
}

EVisibility SRueMainOverlay::GetSearchResultsVisibility() const
{
	const bool bTyping = SearchBox.IsValid() && SearchBox->HasKeyboardFocus();
	const bool bPointedAt = SearchResults.IsValid() && SearchResults->IsHovered();
	return bTyping || bPointedAt || bPanelsShownForTesting ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
}

bool SRueMainOverlay::IsDeveloperOverlayShown() const
{
	return Controller.IsValid() ? Controller->IsDeveloperOverlayVisible() : bPanelsShownForTesting;
}

FText SRueMainOverlay::GetDeveloperOverlayText() const
{
	return FText::FromString(FString::Join(Rue::Debug::BuildOverlayLines(Rue::Debug::CaptureSnapshot(WorldOf(Controller))), TEXT("\n")));
}

void SRueMainOverlay::SetLeftTab(int32 Tab)
{
	LeftTab = FMath::Clamp(Tab, 0, 3);
	if (LeftPanel.IsValid())
	{
		LeftPanel->SetActiveWidgetIndex(LeftTab);
	}
}

void SRueMainOverlay::SearchFor(const FString& Query)
{
	if (!SearchBox.IsValid())
	{
		return;
	}
	SearchBox->SetText(FText::FromString(Query));
	RebuildSearchResults(Query); // SetText reports a change of text only (a repeated query lists again)
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().SetKeyboardFocus(SearchBox, EFocusCause::SetDirectly);
	}
}

FRueOverlayUiState SRueMainOverlay::GetUiState() const
{
	auto Offset = [](const TSharedPtr<SScrollBox>& Box) { return Box.IsValid() ? Box->GetScrollOffset() : 0.0f; };
	FRueOverlayUiState State;
	State.LeftTab = LeftTab;
	State.SearchText = SearchBox.IsValid() ? SearchBox->GetText().ToString() : FString();
	State.CapturingAction = CapturingAction;
	State.CaptureStatus = CaptureStatus;
	State.ObjectsScrollOffset = Offset(ObjectsScroll);
	State.BookmarksScrollOffset = Offset(BookmarksScroll);
	State.LogScrollOffset = Offset(LogScroll);
	State.EventsScrollOffset = Offset(EventsScroll);
	State.InspectorScrollOffset = Offset(InspectorScroll);
	State.SettingsScrollOffset = Offset(SettingsScroll);
	State.TextScale = TextScale;
	return State;
}

void SRueMainOverlay::RestoreUiState(const FRueOverlayUiState& State)
{
	SetLeftTab(State.LeftTab);
	if (SearchBox.IsValid())
	{
		SearchBox->SetText(FText::FromString(State.SearchText));
		RebuildSearchResults(State.SearchText); // listed again, shown when the box has the focus (GetSearchResultsVisibility)
	}
	if (!State.CapturingAction.IsNone())
	{
		BeginKeyCapture(State.CapturingAction); // its prompt again, with the keyboard focus on this overlay
	}
	else
	{
		EndKeyCapture(State.CaptureStatus); // the state's status line; a capture in progress here ends without a new key
	}
	// The lists' content grows about in proportion to the text size; a list filled later (EVENTS) scrolls there once it is.
	// Every offset is applied, 0 too (a default state scrolls each list back to its top); one past the end shows the end.
	const float Ratio = FMath::IsFinite(State.TextScale) && State.TextScale > 0.0f ? TextScale / State.TextScale : 1.0f;
	auto Scroll = [Ratio](const TSharedPtr<SScrollBox>& Box, float Offset)
	{
		if (Box.IsValid() && FMath::IsFinite(Offset))
		{
			Box->SetScrollOffset(FMath::Max(0.0f, Offset * Ratio));
		}
	};
	Scroll(ObjectsScroll, State.ObjectsScrollOffset);
	Scroll(BookmarksScroll, State.BookmarksScrollOffset);
	Scroll(LogScroll, State.LogScrollOffset);
	Scroll(EventsScroll, State.EventsScrollOffset);
	Scroll(InspectorScroll, State.InspectorScrollOffset);
	Scroll(SettingsScroll, State.SettingsScrollOffset);
}

void SRueMainOverlay::CarryOverUiState(SRueMainOverlay& Previous)
{
	// The EVENTS tab's eclipses do not depend on the text size or the contrast: its rows are built again from them at once,
	// and a window still being searched goes on where it was.
	EventWindowCentreS = Previous.EventWindowCentreS;
	EventCatalogRevision = Previous.EventCatalogRevision;
	EventSearch = MoveTemp(Previous.EventSearch);
	bEventWindowPending = Previous.bEventWindowPending;
	EventPendingSinceS = Previous.EventPendingSinceS;
	bEventEclipsesCollected = Previous.bEventEclipsesCollected;
	EventEclipses = MoveTemp(Previous.EventEclipses);
	EventGroundsDone = Previous.EventGroundsDone;
	ListClicks = Previous.ListClicks;
	if (!bEventWindowPending && EventWindowCentreS != TNumericLimits<double>::Lowest())
	{
		RebuildEventList();
	}
	// The bottom rows wrap at the bar's width, which the text size does not change: from the first frame on, not only once
	// they have been laid out.
	auto KeepWrapWidth = [](const TSharedPtr<SWrapBox>& Row, const TSharedPtr<SWrapBox>& PreviousRow)
	{
		const float Width = PreviousRow.IsValid() ? PreviousRow->GetTickSpaceGeometry().GetLocalSize().X : 0.0f;
		if (Row.IsValid() && Width >= 1.0f)
		{
			Row->SetWrapSize(Width);
		}
	};
	KeepWrapWidth(TimeControlsRow, Previous.TimeControlsRow);
	KeepWrapWidth(ExplorationRow, Previous.ExplorationRow);
	const bool bSearchFocused = Previous.SearchBox.IsValid() && Previous.SearchBox->HasKeyboardFocus();
	RestoreUiState(Previous.GetUiState());
	if (bSearchFocused && SearchBox.IsValid() && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().SetKeyboardFocus(SearchBox, EFocusCause::SetDirectly);
	}
}

void SRueMainOverlay::ShowAllPanelsForTesting(const FString& InspectorTitle)
{
	bPanelsShownForTesting = true;
	if (InspectorHeader.IsValid())
	{
		InspectorHeaderKey = TEXT("testing");
		BuildInspectorHeader(FRueObjectId(), InspectorTitle,
			TEXT("Star · procedural · home · a subtitle long enough to wrap onto more lines in the inspector at every text size the settings offer"),
			true, true, true, true);
	}
	if (SearchResults.IsValid())
	{
		SearchResults->ClearChildren();
		AddSearchResult(FRueObjectId(), InspectorTitle,
			TEXT("Galaxy · catalog.testing-layout · in the Local Group · a detail line long enough to wrap in the results at every text size"));
	}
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
		// F74: names the panel's key now; live, because the panel stays open while its keys are rebound.
		+ SHorizontalBox::Slot().AutoWidth()[MakeButton(TAttribute<FText>::CreateLambda([this]() { return FText::Format(LOCTEXT("CloseSettingsKey", "Close ({0})"), KeyName(TEXT("Settings"))); }),
			[this]() { if (Controller.IsValid()) { Controller->ToggleSettingsPanel(); } })]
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
		// F48: the chevron marks the mode in effect (a fresh install opens borderless; Alt+Enter, F11 and -windowed set it
		// too), and a pick applies even when it already is the stored choice.
		return Choice(Label,
			[this, Current, Mode]() { return Controller.IsValid() ? Controller->GetWindowDisplayMode() == Mode : Current().DisplayMode == Mode; },
			[this, Mode]() { if (Controller.IsValid()) { Controller->SetDisplayMode(Mode); } });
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
						.ToolTipText(LOCTEXT("ChangeKeyTip", "Change this key: click, then press the new key (Esc or a second click cancels; for Deselect, Esc restores its default key)"))
						.OnClicked_Lambda([this, Action]() { ClickKeyButton(Action); return FReply::Handled(); })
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
	return MakePanel(SAssignNew(SettingsScroll, SScrollBox) + SScrollBox::Slot()[Rows]);
}

TSharedRef<SWidget> SRueMainOverlay::MakeTab(const FText& Label, int32 Index)
{
	return SNew(SButton)
		.IsFocusable(false)
		.ButtonColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.0f))
		.ContentPadding(FMargin(4.0f, 1.0f))
		.OnClicked_Lambda([this, Index]()
		{
			SetLeftTab(Index);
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
		// F74: names the bookmark key now; live, because a rebinding does not rebuild this list.
		BookmarkList->AddSlot().AutoHeight()[SNew(STextBlock).Font(Font(9)).ColorAndOpacity(SecondaryText).WrapTextAt(WrapWidthIn(BookmarkList, LeftContentWidth)).AutoWrapText(true)
			.Text_Lambda([this]() { return FText::Format(LOCTEXT("NoBookmarksKey", "No bookmarks yet. {0} saves the current view; it is kept in saves."), KeyName(TEXT("Bookmark"))); })];
	}
	for (int32 Index = 0; Index < Log.Bookmarks.Num(); ++Index)
	{
		// F111: a name too long for the panel ends with an ellipsis; the tooltip starts with the whole name.
		BookmarkList->AddSlot().AutoHeight().Padding(0, 1)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f)
			[
				SNew(SButton).IsFocusable(false).ButtonColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.0f)).ContentPadding(FMargin(4.0f, 2.0f))
				.ToolTipText(FText::FromString(FString::Printf(TEXT("%s: %s view, made at %s"), *Log.Bookmarks[Index].Name, Rue::Save::ViewModeName(Log.Bookmarks[Index].View.Mode),
					*FRueSimulationClock::FormatTdbCalendar(Log.Bookmarks[Index].CreatedAtSecondsSinceJ2000))))
				.OnClicked_Lambda([Weak, Index]() { if (Weak.IsValid()) { Weak->GoToBookmark(Index); } return FReply::Handled(); })
				[SNew(STextBlock).Font(Font(11)).ColorAndOpacity(TextColor).OverflowPolicy(ETextOverflowPolicy::Ellipsis).Text(FText::FromString(Log.Bookmarks[Index].Name))]
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[MakeButton(LOCTEXT("RemoveBookmark", "x"), [Weak, Index]() { if (Weak.IsValid()) { Weak->RemoveBookmark(Index); } }, LOCTEXT("RemoveBookmarkTip", "Remove this bookmark"))]
		];
	}

	DiscoveryList->ClearChildren();
	DiscoveryList->AddSlot().AutoHeight().Padding(0, 0, 0, 4)[SNew(STextBlock).Font(Font(9)).ColorAndOpacity(SecondaryText).WrapTextAt(WrapWidthIn(DiscoveryList, LeftContentWidth)).AutoWrapText(true)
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
			.ToolTipText(FText::FromString(Name)) // F111: the whole name, when it ends with an ellipsis
			.OnClicked_Lambda([this, Id]() { SelectAndFocus(Id); return FReply::Handled(); })
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Font(Font(11)).ColorAndOpacity(TextColor).OverflowPolicy(ETextOverflowPolicy::Ellipsis).Text(FText::FromString(Name))]
				+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Font(Font(8)).ColorAndOpacity(SecondaryText)
					.Text(FText::FromString(FRueSimulationClock::FormatTdbCalendar(Discovery.FirstVisitSecondsSinceJ2000).Left(10)))]
			]
		];
	}
}

void SRueMainOverlay::BeginEventWindow(double CentreSecondsSinceJ2000)
{
	if (!bEventWindowPending)
	{
		EventPendingSinceS = FPlatformTime::Seconds();
	}
	EventWindowCentreS = CentreSecondsSinceJ2000;
	bEventWindowPending = true;
	bEventEclipsesCollected = false;
	EventEclipses.Reset();
	EventGroundsDone = 0;
}

void SRueMainOverlay::UpdateEventList()
{
	UWorld* World = WorldOf(Controller);
	const URueClockSubsystem* Clock = World ? World->GetSubsystem<URueClockSubsystem>() : nullptr;
	URueSimulationSubsystem* Simulation = SimulationOf(Controller);
	if (!EventList.IsValid() || !Clock || !Simulation)
	{
		return;
	}
	const FRueEclipseSource& Source = Simulation->GetEclipseSource(); // brings the simulation up to date with the catalog first
	const double NowS = Clock->GetClock().GetSecondsSinceJ2000();
	if (Simulation->GetCatalogRevision() != EventCatalogRevision)
	{
		// Another system: nothing searched or shown belongs to it.
		EventCatalogRevision = Simulation->GetCatalogRevision();
		EventSearch.Reset();
		EventList->ClearChildren();
		BeginEventWindow(NowS);
	}
	else if (FMath::Abs(NowS - EventWindowCentreS) > EventWindowSlackS)
	{
		BeginEventWindow(NowS); // the current rows stay up until the new window is complete
	}
	if (!bEventWindowPending)
	{
		return;
	}
	if (!Source.IsValid())
	{
		bEventWindowPending = false;
		RebuildEventList(); // says why there is nothing to show
		return;
	}
	// Searching a whole window takes about 4,400 Sun and Moon evaluations (tens of ms), and the ground circumstances of
	// an uncached central eclipse several ms: one step after another (at least one per frame) within the frame's budget.
	const double FromS = EventWindowCentreS - EventWindowBeforeS;
	const double ToS = EventWindowCentreS + EventWindowAfterS;
	const double DeadlineS = FPlatformTime::Seconds() + EventWorkBudgetS;
	bool bSearchedThisFrame = false;
	for (int32 Step = 0; Step == 0 || FPlatformTime::Seconds() < DeadlineS; ++Step)
	{
		if (EventSearch.SearchNextChunk(Source, FromS, ToS))
		{
			bSearchedThisFrame = true;
			continue;
		}
		if (!bEventEclipsesCollected)
		{
			EventEclipses = EventSearch.Collect(Source, FromS, ToS);
			bEventEclipsesCollected = true;
			EventGroundsDone = 0;
		}
		if (EventGroundsDone < EventEclipses.Num())
		{
			if (bSearchedThisFrame)
			{
				return; // the ground circumstances start in a frame of their own, not on top of search steps
			}
			const FRueEclipse& Eclipse = EventEclipses[EventGroundsDone++];
			if (Eclipse.Kind == ERueEclipseKind::Solar)
			{
				Simulation->GetSolarEclipseGround(Eclipse); // computed once, then cached by the simulation
			}
			continue;
		}
		bEventWindowPending = false;
		RebuildEventList();
		return;
	}
}

void SRueMainOverlay::RebuildEventList()
{
	URueSimulationSubsystem* Simulation = SimulationOf(Controller);
	const URueUniverseSubsystem* Universe = UniverseOf(Controller);
	if (!EventList.IsValid() || !Simulation || !Universe)
	{
		return;
	}
	EventList->ClearChildren();
	const FRueEclipseSource& Source = Simulation->GetEclipseSource();
	// The rows are new for each window: their text wraps at the list's width from the first frame (WrapWidthIn), beside the
	// Go button in a row (all Go buttons are alike: one is measured).
	const float ListWidth = WrapWidthIn(EventList, LeftContentWidth);
	const TSharedRef<SWidget> GoMeasure = MakeButton(LOCTEXT("GoEvent", "Go"), []() {});
	GoMeasure->SlatePrepass(GetPrepassLayoutScaleMultiplier());
	const float RowTextWidth = FMath::Max(1.0f, ListWidth - GoMeasure->GetDesiredSize().X);
	auto Note = [this, ListWidth](const FText& Text)
	{
		EventList->AddSlot().AutoHeight().Padding(0, 0, 0, 4)[SNew(STextBlock).Font(Font(9)).ColorAndOpacity(SecondaryText).WrapTextAt(ListWidth).AutoWrapText(true).Text(Text)];
	};
	if (!Source.IsValid())
	{
		Note(LOCTEXT("NoEclipseSource", "Eclipse predictions need a tabulated Moon (JPL Horizons, Solar System only)."));
		return;
	}
	Note(FText::FromString(FString::Printf(TEXT("Eclipses from a year before to three years after the simulation date. Moon: JPL Horizons table (%s to %s); NASA 2021-2030 reproduced to < 1 min."),
		*FRueSimulationClock::FormatTdbCalendar(Source.GetValidFromSecondsSinceJ2000()).Left(4), *FRueSimulationClock::FormatTdbCalendar(Source.GetValidToSecondsSinceJ2000()).Left(4))));
	if (EventEclipses.IsEmpty())
	{
		Note(LOCTEXT("NoEclipses", "None in this window (predictions exist 1950-2050 only)."));
		return;
	}
	TWeakObjectPtr<ARuePlayerController> Weak = Controller;
	for (const FRueEclipse& Eclipse : EventEclipses)
	{
		const double GreatestS = Eclipse.GreatestSecondsSinceJ2000;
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
		// The date and circumstances are fixed; "in N d" / "today" / "N d ago" and the past / upcoming colour are worked out
		// from the clock on every paint: the rows are rebuilt only when the window moves (the date 180 days from its centre),
		// while time runs or Go jumps to an eclipse in between.
		// Non-breaking spaces inside each field: a wrapped detail line (F107) breaks at the separators, not inside a value.
		const FString Detail = FString::Printf(TEXT("%s  ·  %s"), *KeepTogether(Universe->GetLeapSeconds().FormatUtc(GreatestS).Left(16)),
			*KeepTogether(Eclipse.Kind == ERueEclipseKind::Solar ? FString::Printf(TEXT("gamma %.3f"), Eclipse.Gamma) : FString::Printf(TEXT("umbral mag. %.2f"), Eclipse.Magnitude)));
		EventList->AddSlot().AutoHeight().Padding(0, 1)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
			[
				SNew(SVerticalBox)
				// F107: the title and the detail line wrap (like the ground line) inside the column beside Go, so the value and
				// the countdown are never cut off, at any text size.
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock).Font(Font(11)).WrapTextAt(RowTextWidth).AutoWrapText(true).Text(FText::FromString(Title))
					.ColorAndOpacity_Lambda([Weak, GreatestS]()
					{
						const TOptional<double> ClockS = SimulationSecondsOf(Weak);
						return FSlateColor(ClockS.IsSet() && GreatestS < *ClockS ? SecondaryText : TextColor);
					})
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock).Font(Font(8)).ColorAndOpacity(SecondaryText).WrapTextAt(RowTextWidth).AutoWrapText(true)
					.Text_Lambda([Weak, GreatestS, Detail]()
					{
						const TOptional<double> ClockS = SimulationSecondsOf(Weak);
						return FText::FromString(ClockS.IsSet()
							? FString::Printf(TEXT("%s  ·  %s"), *Detail, *KeepTogether(Rue::Overlay::RelativeDaysText(GreatestS, *ClockS))) : Detail);
					})
				]
				+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Font(Font(8)).ColorAndOpacity(SecondaryText).WrapTextAt(RowTextWidth).AutoWrapText(true)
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
		UpdateEventList();
	}
	const FRueObjectId Selected = Controller.IsValid() ? Controller->GetSelectedId() : FRueObjectId();
	if (Selected != InspectorShownId || InCurrentTime >= InspectorRefreshAt)
	{
		RebuildInspector(); // the live rows; the header and its buttons only when they change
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

void SRueMainOverlay::ClickListEntry(const FRueObjectId& Id)
{
	// As in the 3D view (and the guide and hint line): a click selects, so a body's data can be read without leaving the
	// current view; a second click on the same row (or a double click) flies there, as F does.
	const bool bSecondClick = ListClicks.Click(Id, FPlatformTime::Seconds());
	if (Controller.IsValid() && Controller->SelectObject(Id) && bSecondClick)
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
		// F111: a name too long for the panel ends with an ellipsis (it was cut mid-word); the tooltip is the whole name.
		ObjectList->AddSlot().AutoHeight().Padding(FMargin(Indent, 1.0f, 0.0f, 1.0f))
		[
			SNew(SButton)
			.IsFocusable(false)
			.ButtonColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.0f))
			.ContentPadding(FMargin(4.0f, 2.0f))
			.ToolTipText(FText::FromString(Name))
			.OnClicked_Lambda([this, Id]() { ClickListEntry(Id); return FReply::Handled(); })
			[
				SNew(STextBlock).Font(Font(11)).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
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
	if (!InspectorShip.IsValid() || !InspectorHeader.IsValid() || !InspectorRows.IsValid() || !Simulation || !Universe)
	{
		return;
	}
	InspectorShownId = Controller.IsValid() ? Controller->GetSelectedId() : FRueObjectId();
	InspectorShip->ClearChildren();
	InspectorRows->ClearChildren();
	// The rows are new every 0.25 s: their text wraps from the first frame at the inspector's width in the last frame, beside
	// its scroll bar or not (WrapWidthIn), in the label (42 %) and value (58 %) columns.
	const float RowsWidth = WrapWidthIn(Inspector, InspectorContentWidth);
	const float LabelWidth = 0.42f * RowsWidth;
	const float ValueWidth = 0.58f * RowsWidth;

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
			Model.Notices.Add(FString::Printf(TEXT("The solar system is not loaded. Sol (%s) returns to Earth; flying within ~2,000 au of the Sun enters the system."),
				*KeyName(TEXT("HomeSystem")).ToString())); // F74: the key now (the notices are rebuilt with the rows)
			bKnown = true;
			bHome = true;
		}
	}

	// M9: the ship panel (design boards' specification) while flying the spacecraft.
	if (Pawn && Pawn->IsShipActive())
	{
		const double SpeedMPerS = Pawn->GetShipState().VelocityMPerS.Size();
		InspectorShip->AddSlot().AutoHeight().Padding(0, 0, 0, 2)[SNew(STextBlock).Font(Font(10, true)).ColorAndOpacity(NebulaCyan).Text(LOCTEXT("ShipPanel", "YOUR SHIP · EXPLORER V003 (FICTIONAL)"))];
		const TPair<FString, FString> ShipRows[] = {
			{ TEXT("Size"), TEXT("28.5 × 18.2 × 6.7 m") },
			{ TEXT("Mass (design figure)"), TEXT("120 t; assisted flight has no mass model") },
			{ TEXT("Crew (design figure)"), TEXT("4–6") },
			{ TEXT("Speed cap"), TEXT("0.35 c (assisted flight)") },
			{ TEXT("Speed now"), FString::Printf(TEXT("%s (%.4f c)"), *Rue::Format::Speed(SpeedMPerS), SpeedMPerS / 299792458.0) },
		};
		for (const TPair<FString, FString>& Row : ShipRows)
		{
			InspectorShip->AddSlot().AutoHeight().Padding(0, 1)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(0.42f)[SNew(STextBlock).Font(Font(9)).ColorAndOpacity(SecondaryText).Text(FText::FromString(Row.Key))]
				+ SHorizontalBox::Slot().FillWidth(0.58f)[SNew(STextBlock).Font(Font(10)).ColorAndOpacity(TextColor).WrapTextAt(ValueWidth).AutoWrapText(true).Text(FText::FromString(Row.Value))]
			];
		}
		InspectorShip->AddSlot().AutoHeight().Padding(0, 0, 0, 10)[SNew(SBox).HeightOverride(1.0f)];
	}

	// F120: a body with an orbit line (a catalog orbit around a parent of the loaded system) gets the spec's "show orbit".
	const bool bOrbitLine = Index != INDEX_NONE && Ephemeris.GetRecord(Index).Orbit.IsSet() && Ephemeris.GetParentIndex(Index) != INDEX_NONE;

	// The header (title, subtitle, action buttons) is rebuilt only when what it shows changes. The rows below are rebuilt
	// four times a second for their live values; recreating the buttons with them would lose every click whose press and
	// release straddle a rebuild (an SButton fires only on the widget that was pressed) and reset hover and tooltips.
	const FString HeaderKey = FString::Printf(TEXT("%s|%d|%d|%d|%d|%s|%s"), *InspectorShownId.ToString(), bKnown ? 1 : 0, bVisitable ? 1 : 0, bHome ? 1 : 0,
		bOrbitLine ? 1 : 0, *Model.Title, *Model.Subtitle);
	if (!HeaderKey.Equals(InspectorHeaderKey, ESearchCase::CaseSensitive))
	{
		InspectorHeaderKey = HeaderKey;
		BuildInspectorHeader(InspectorShownId, Model.Title, Model.Subtitle, bKnown, bVisitable, bHome, bOrbitLine);
	}
	if (!bKnown)
	{
		return;
	}

	for (const FString& Notice : Model.Notices)
	{
		InspectorRows->AddSlot().AutoHeight().Padding(0, 1)[SNew(STextBlock).Font(Font(9)).ColorAndOpacity(AlertAmber).WrapTextAt(RowsWidth).AutoWrapText(true).Text(FText::FromString(TEXT("Note: ") + Notice))];
	}
	for (const FRueInspectorSection& Section : Model.Sections)
	{
		InspectorRows->AddSlot().AutoHeight().Padding(0, 8, 0, 2)[SNew(STextBlock).Font(Font(10, true)).ColorAndOpacity(NebulaCyan).Text(FText::FromString(Section.Title.ToUpper()))];
		for (const FRueInspectorRow& Row : Section.Rows)
		{
			InspectorRows->AddSlot().AutoHeight().Padding(0, 1)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(0.42f)[SNew(STextBlock).Font(Font(9)).ColorAndOpacity(SecondaryText).WrapTextAt(LabelWidth).AutoWrapText(true).Text(FText::FromString(Row.Label))]
				+ SHorizontalBox::Slot().FillWidth(0.58f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Font(Font(10)).ColorAndOpacity(TextColor).WrapTextAt(ValueWidth).AutoWrapText(true).Text(FText::FromString(Row.Value))]
					+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Font(Font(8)).ColorAndOpacity(NebulaCyan).Text(FText::FromString(Row.Classification))
						.Visibility(Row.Classification.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible)]
				]
			];
		}
	}
}

void SRueMainOverlay::BuildInspectorHeader(const FRueObjectId& Id, const FString& Title, const FString& Subtitle, bool bKnown, bool bVisitable, bool bHome, bool bOrbitLine)
{
	if (!InspectorHeader.IsValid())
	{
		return;
	}
	++InspectorHeaderBuilds;
	InspectorHeader->ClearChildren();
	// Long names (a galaxy at large text) wrap instead of being cut at the panel's edge, at the action buttons' width from
	// the header's first frame (the header is new with each selection; automatic wrapping alone would wait for its paint).
	InspectorHeader->AddSlot().AutoHeight()[SNew(STextBlock).Font(Font(16, true)).ColorAndOpacity(TextColor)
		.WrapTextAt(InspectorActionsWidth).AutoWrapText(true).Text(FText::FromString(Title))];
	InspectorHeader->AddSlot().AutoHeight().Padding(0, 0, 0, 6)[SNew(STextBlock).Tag(TEXT("Rue.Overlay.InspectorSubtitle")).Font(Font(10)).ColorAndOpacity(NebulaCyan)
		.WrapTextAt(InspectorActionsWidth).AutoWrapText(true).Text(FText::FromString(Subtitle))];
	if (!bKnown)
	{
		// Without a selection there are no rows, so no scroll bar: the hint wraps at the whole content width, as it always has.
		InspectorHeader->AddSlot().AutoHeight()[SNew(STextBlock).Font(Font(10)).ColorAndOpacity(SecondaryText).WrapTextAt(InspectorContentWidth).AutoWrapText(true)
			.Text(LOCTEXT("NoSelection", "Click a body, pick one from the list, or search by name or stable ID."))];
		return;
	}
	TWeakObjectPtr<ARuePlayerController> Weak = Controller;
	// F106: the buttons wrap onto further lines at a fixed width inside the inspector (beside its scroll bar), so each one is
	// seen and can be clicked at every text size; in one row the fourth (Show orbit, Visit system or Sol) ran past the
	// panel's clipped edge. A fixed width, not the allotted one, so a new header is laid out right in its first frame.
	// F120: the bookmark is a view of this object (its name, anchored to it), made without moving the camera: before, it
	// stored the current camera view, anchored elsewhere whenever this object was only selected, under this name.
	TSharedRef<SWrapBox> Buttons = SNew(SWrapBox).Tag(TEXT("Rue.Overlay.InspectorActions")).PreferredSize(InspectorActionsWidth).InnerSlotPadding(FVector2D(4.0f, 4.0f))
		+ SWrapBox::Slot()[MakeButton(LOCTEXT("Focus", "Focus"), [Weak, Id]() { if (Weak.IsValid()) { Weak->FocusOn(Id); } }, KeyTip(TEXT("Focus")))]
		+ SWrapBox::Slot()[MakeButton(LOCTEXT("Deselect", "Deselect"), [Weak]() { if (Weak.IsValid()) { Weak->ClearSelection(); } }, KeyTip(TEXT("Clear")))]
		+ SWrapBox::Slot()[MakeButton(LOCTEXT("BookmarkObject", "Bookmark"), [Weak, Id, Name = Title]() { if (Weak.IsValid()) { Weak->BookmarkObject(Id, Name); } },
			LOCTEXT("BookmarkObjectTip", "Bookmarks this object under its name, as Focus frames it (the current view when it is the focus), without moving the camera"))];
	if (bOrbitLine)
	{
		// F120: this body's orbit line, also while the lines are off (O); its label says what a click does now.
		Buttons->AddSlot()[MakeButton(
			TAttribute<FText>::CreateLambda([Weak, Id]() { return Weak.IsValid() && Weak->IsOrbitShown(Id) ? LOCTEXT("HideOrbit", "Hide orbit") : LOCTEXT("ShowOrbit", "Show orbit"); }),
			[Weak, Id]() { if (Weak.IsValid()) { Weak->ToggleOrbitOf(Id); } },
			TAttribute<FText>::CreateLambda([this]() { return FText::Format(LOCTEXT("OrbitLineTip", "Shows or hides this body's orbit line, whatever the orbit lines ({0} / Orbits) show; {0} sets all lines again"),
				KeyName(TEXT("ToggleOrbits"))); }))];
	}
	if (bVisitable)
	{
		Buttons->AddSlot()[MakeButton(LOCTEXT("Visit", "Visit system"), [Weak, Id]() { if (Weak.IsValid()) { Weak->VisitGalaxyStar(Id, true); } },
			LOCTEXT("VisitTip", "Load this star's procedural system and fly to it"))];
	}
	if (bHome)
	{
		Buttons->AddSlot()[MakeButton(LOCTEXT("GoHome", "Sol"), [Weak]() { if (Weak.IsValid()) { Weak->ReturnToSol(); } }, KeyTip(TEXT("HomeSystem")))];
	}
	InspectorHeader->AddSlot().AutoHeight().Padding(0, 0, 0, 8)[Buttons];
}

void SRueMainOverlay::RebuildSearchResults(const FString& Query)
{
	const URueUniverseSubsystem* Universe = UniverseOf(Controller);
	if (!SearchResults.IsValid() || !Universe)
	{
		return;
	}
	SearchResults->ClearChildren();
	if (Query.TrimStartAndEnd().IsEmpty())
	{
		return; // a blank box lists nothing (Enter and a picked result clear it, which comes back here)
	}
	for (const FRueSearchResult& Result : Universe->SearchObjects(Query, GetShownGalaxyStars(), 8))
	{
		AddSearchResult(Result.Id, Result.Name, FString::Printf(TEXT("%s%s · %s%s"), *Rue::Format::ObjectType(Result.ObjectType),
			Result.Classification == ERueClassification::Procedural ? TEXT(" (procedural)") : TEXT(""), *Result.Id.ToString(),
			Result.ParentName.IsEmpty() ? TEXT("") : *FString::Printf(TEXT(" · in %s"), *Result.ParentName)));
	}
}

void SRueMainOverlay::AddSearchResult(const FRueObjectId& Id, const FString& Name, const FString& Detail)
{
	if (!SearchResults.IsValid())
	{
		return;
	}
	SearchResults->AddSlot().AutoHeight()
	[
		SNew(SButton)
		.IsFocusable(false)
		.ButtonColorAndOpacity(FLinearColor(0.03f, 0.07f, 0.16f, 0.96f))
		.ContentPadding(FMargin(SearchResultPaddingX, SearchResultPaddingY))
		.OnClicked_Lambda([this, Id]()
		{
			SelectAndFocus(Id);
			SearchBox->SetText(FText::GetEmpty());
			SearchResults->ClearChildren();
			FSlateApplication::Get().SetAllUserFocusToGameViewport();
			return FReply::Handled();
		})
		[
			// Both lines wrap within the list's width, from the first frame (the rows are new with every keystroke): the
			// detail (type, stable ID, parent) tells duplicate names apart.
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Font(Font(11, true)).ColorAndOpacity(TextColor)
				.WrapTextAt(SearchResultTextWidth).AutoWrapText(true).Text(FText::FromString(Name))]
			+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Tag(TEXT("Rue.Overlay.SearchResultDetail")).Font(Font(9)).ColorAndOpacity(SecondaryText)
				.WrapTextAt(SearchResultTextWidth).AutoWrapText(true).Text(FText::FromString(Detail))]
		]
	];
}

void SRueMainOverlay::OnSearchCommitted(const FText& Text, ETextCommit::Type CommitType)
{
	if (CommitType == ETextCommit::OnEnter)
	{
		const FString Query = Text.ToString().TrimStartAndEnd();
		const URueUniverseSubsystem* Universe = UniverseOf(Controller);
		if (Universe && !Query.IsEmpty())
		{
			const TArray<FRueSearchResult> Results = Universe->SearchObjects(Query, GetShownGalaxyStars(), 1);
			if (!Results.IsEmpty())
			{
				SelectAndFocus(Results[0].Id);
			}
			else if (URueExplorationSubsystem* Exploration = ExplorationOf(Controller))
			{
				// Say so instead of clearing the box without a word.
				Exploration->PostMessage(FString::Printf(TEXT("No object matches '%s' (search by name, designation or stable ID)."), *Query), true);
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

TArray<FRueSearchResult> SRueMainOverlay::GetShownGalaxyStars() const
{
	TArray<FRueSearchResult> Shown;
	const URueUniverseSubsystem* Universe = UniverseOf(Controller);
	if (!Controller.IsValid() || !Universe)
	{
		return Shown;
	}
	auto IsListed = [&Shown](const FRueObjectId& StarId)
	{
		return Shown.ContainsByPredicate([&StarId](const FRueSearchResult& Listed) { return Listed.Id == StarId; });
	};
	auto AddShown = [&Shown](const FRueObjectId& StarId, const FString& StarName)
	{
		FRueSearchResult& Entry = Shown.AddDefaulted_GetRef();
		Entry.Id = StarId;
		Entry.Name = StarName;
	};
	// Procedural galaxy stars are in no catalog and are generated per cell, so only those on screen can be found by name.
	// The markers carry the names they show (the galaxy view looks their stars up), so a keystroke generates nothing.
	if (const ARueGalaxyView* Galaxy = Controller->GetGalaxyView())
	{
		for (const FRueGalaxyMarker& Marker : Galaxy->GetMarkers())
		{
			if (!Marker.bDeepSky && Universe->IsGalaxyStarOrSystemId(Marker.Id) && !IsListed(Marker.Id))
			{
				AddShown(Marker.Id, Marker.Name);
			}
		}
	}
	// The focus and the selection need not have a marker; the top bar and the inspector look them up already (cached).
	const ARueExplorerPawn* Pawn = Controller->GetExplorerPawn();
	const FRueObjectId OnScreen[] = { Pawn ? Pawn->GetFocusId() : FRueObjectId(), Controller->GetSelectedId() };
	for (const FRueObjectId& StarId : OnScreen)
	{
		FRueGalaxyStar Star;
		if (StarId.IsValid() && Universe->IsGalaxyStarOrSystemId(StarId) && !IsListed(StarId) && Universe->FindGalaxyStar(StarId, Star))
		{
			AddShown(Star.Id, Star.Name);
		}
	}
	return Shown;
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
		const bool bAboveTerrain = Pawn->GetShipGroundElevation(GroundM, GroundModel);
		const double SpeedMPerS = Ship.VelocityMPerS.Size();
		const FString SpeedText = Rue::Format::Speed(SpeedMPerS) + (SpeedMPerS > 2.99792458e5 ? FString::Printf(TEXT(" (%.3f c)"), SpeedMPerS / 299792458.0) : FString());
		return FText::FromString(Rue::Overlay::ShipStatusText(Phase, Reference != INDEX_NONE ? Ephemeris.GetRecord(Reference).Name : FString(TEXT("?")),
			Rue::Format::Distance(Pawn->GetShipAltitudeM()), SpeedText, bAboveTerrain, GroundM, GroundModel));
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
	// Galaxies and nebulae have no surface: show the distance to their centre instead of an altitude. It is measured from
	// the camera in every mode, as the inspector does: the orbit distance is only the orbit camera's parameter, stale in
	// free flight, during a flight to another object and after a free view is restored.
	const URueUniverseSubsystem* Universe = UniverseOf(Controller);
	if (Universe && Universe->GetGalaxyCatalog().FindById(Pawn->GetFocusId()))
	{
		FVector3d CentreM;
		double RadiusM = 0.0;
		const FString DistanceText = Universe->LocateGalaxyObject(Pawn->GetFocusId(), CentreM, RadiusM)
			? Rue::Format::Distance((CentreM - Pawn->GetCameraPositionM()).Size()) : FString(TEXT("unknown"));
		return FText::FromString(FString::Printf(TEXT("%s · %s · focus %s · distance %s"), *Mode, *Band, *FocusName, *DistanceText));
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
