#pragma once

#include "CoreMinimal.h"
#include "Brushes/SlateColorBrush.h"
#include "Core/RueObjectId.h"
#include "Widgets/SCompoundWidget.h"

class ARuePlayerController;
struct FRueUserSettings;
class SEditableTextBox;
class SVerticalBox;
class SWidgetSwitcher;

/**
 * Main exploration UI (UX_SPECIFICATION.md "Primary layout"), pure Slate so it needs no assets:
 * top bar (search, selection, simulation date), left panel with tabs (objects, bookmarks,
 * discovery log), right inspector, a message line, bottom time / exploration controls with the
 * scale disclaimer, and a hint line.
 * Buttons are not focusable so keyboard shortcuts keep reaching the game.
 */
class UNIVERSEEXPLORER_API SRueMainOverlay : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SRueMainOverlay) {}
		SLATE_ARGUMENT(TWeakObjectPtr<ARuePlayerController>, Controller)
		/** M9 accessibility: text scale and high-contrast palette (the controller rebuilds the overlay when they change). */
		SLATE_ARGUMENT_DEFAULT(float, TextScale) = 1.0f;
		SLATE_ARGUMENT_DEFAULT(bool, HighContrast) = false;
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

	/** UI text scale (accessibility). */
	void SetTextScale(float Scale);

	// M10 in-app key rebinding: "Change" puts the panel in capture mode; the next key press is the new key.
	virtual bool SupportsKeyboardFocus() const override { return !CapturingAction.IsNone(); }
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
	/** Starts waiting for a key for the action (focus moves to the overlay). */
	void BeginKeyCapture(FName Action);
	/** The key pressed during capture: Escape cancels, anything else is validated and applied. */
	void HandleCapturedKey(const FKey& Key);
	FName GetCapturingAction() const { return CapturingAction; }
	const FString& GetCaptureStatus() const { return CaptureStatus; }

private:
	TSharedRef<SWidget> MakeButton(const FText& Label, TFunction<void()> OnClick, const TAttribute<FText>& ToolTip = FText::GetEmpty());
	/** The current keyboard key of a remappable action, for tooltips and hints (follows rebinding). */
	FText KeyName(FName Action) const;
	TAttribute<FText> KeyTip(const TCHAR* Action, const FText& What = FText::GetEmpty()) const;
	FText GetHintsText() const;
	void EndKeyCapture(const FString& Status);
	TSharedRef<SWidget> MakePanel(TSharedRef<SWidget> Content);
	FSlateFontInfo Font(int32 Size, bool bBold = false) const;

	void RebuildObjectList();
	void RebuildInspector();
	void RebuildSearchResults(const FString& Query);
	void OnSearchCommitted(const FText& Text, ETextCommit::Type CommitType);
	void SelectAndFocus(const FRueObjectId& Id);
	void RebuildLogLists();
	/** M8: eclipses from a year before to three years after the simulation date. */
	void RebuildEventList();
	TSharedRef<SWidget> MakeTab(const FText& Label, int32 Index);
	/** M9: the settings panel (accessibility, quality, display and gravity mode). */
	TSharedRef<SWidget> MakeSettingsPanel();
	/** Applies an edit to a copy of the user settings and stores it (validated, saved, re-applied by the controller). */
	void ChangeSettings(TFunctionRef<void(FRueUserSettings&)> Edit);
	FText GetSettingsText(int32 Row) const;
	EVisibility GetSettingsVisibility() const;
	FText GetMessageText() const;
	FSlateColor GetMessageColor() const;
	EVisibility GetMessageVisibility() const;

	FText GetDateText() const;
	FText GetTimeScaleText() const;
	FText GetRateText() const;
	FText GetSelectionText() const;
	FText GetScaleText() const;
	FText GetSystemText() const;

	TWeakObjectPtr<ARuePlayerController> Controller;
	TSharedPtr<SEditableTextBox> SearchBox;
	TSharedPtr<SVerticalBox> SearchResults;
	TSharedPtr<SVerticalBox> ObjectList;
	TSharedPtr<SVerticalBox> Inspector;
	TSharedPtr<SVerticalBox> BookmarkList;
	TSharedPtr<SVerticalBox> DiscoveryList;
	TSharedPtr<SVerticalBox> EventList;
	/** Simulation time the event list was computed around (NaN = never), and for which catalog. */
	double EventWindowCentreS = TNumericLimits<double>::Lowest();
	uint32 EventCatalogRevision = MAX_uint32;
	TSharedPtr<SWidgetSwitcher> LeftPanel;
	int32 LeftTab = 0;
	uint32 ShownLogRevision = MAX_uint32;

	FSlateColorBrush PanelBrush = FSlateColorBrush(FLinearColor(0.008f, 0.016f, 0.04f, 0.80f));
	FSlateColorBrush ButtonBrush = FSlateColorBrush(FLinearColor(0.04f, 0.09f, 0.19f, 0.95f));

	FRueObjectId InspectorShownId;
	double InspectorRefreshAt = 0.0;
	uint32 ObjectListRevision = MAX_uint32;
	float TextScale = 1.0f;
	FName CapturingAction;
	FString CaptureStatus;
};
