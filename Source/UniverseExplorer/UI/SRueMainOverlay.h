#pragma once

#include "CoreMinimal.h"
#include "Brushes/SlateColorBrush.h"
#include "Core/RueObjectId.h"
#include "Simulation/RueEclipses.h"
#include "Widgets/SCompoundWidget.h"

class ARuePlayerController;
struct FRueSearchResult;
struct FRueUserSettings;
class SEditableTextBox;
class SScrollBox;
class SVerticalBox;
class SWidgetSwitcher;
class SWrapBox;

/** Pure helpers of the main overlay (unit-tested without a game session). */
namespace Rue::Overlay
{
	/** EVENTS rows: "today" within a day of the event, else "in N d" or "N d ago" (recomputed from the clock on every paint). */
	UNIVERSEEXPLORER_API FString RelativeDaysText(double EventSecondsSinceJ2000, double NowSecondsSinceJ2000);
	/**
	 * M10 key capture: true when Key cancels the capture for Action. Escape cancels, except for an action whose default key
	 * is Escape (Deselect): there Escape is taken as the key, which gives the action its default back.
	 */
	UNIVERSEEXPLORER_API bool IsCaptureCancelKey(FName Action, const FKey& Key);
	/**
	 * Width factor of the side panels (OBJECTS, the inspector) and of the search box and its results for a text size: 1 up
	 * to 100 %, then half the text's growth (1.5 at 200 %), so large text keeps room while the view keeps most of the
	 * screen. 1 for a non-finite text size.
	 */
	UNIVERSEEXPLORER_API float SidePanelScale(float TextScale);
	/**
	 * Top of the search results and of the message line (Slate units from the overlay's top), given the top bar's bottom
	 * edge: 64 as at 100 % text, or 4 below the top bar when large text makes it taller.
	 */
	UNIVERSEEXPLORER_API float PopupTop(float TopBarBottom);
	/** Top of the side panels: 92 as at 100 % text, or below the message line (PopupTop plus 28 per unit of text scale). */
	UNIVERSEEXPLORER_API float PanelTop(float PopupTopValue, float TextScale);
	/**
	 * F110: the top bar's line while flying the ship. The flight phase and the speed come before the terrain model, so a line
	 * that does not fit the bar (large text) loses the model to the ellipsis first; the whole line is the tooltip.
	 */
	UNIVERSEEXPLORER_API FString ShipStatusText(const FString& Phase, const FString& NearName, const FString& AltitudeText, const FString& SpeedText,
		bool bAboveTerrain, double GroundElevationM, const FString& GroundModel);
}

/**
 * F112: what the overlay shows that nothing else keeps. The player controller rebuilds the overlay when the text size or
 * the contrast changes and carries this over (SRueMainOverlay::CarryOverUiState), so the change keeps the open tab, the
 * search, a key capture in progress, the settings panel's status line ("All settings restored ...") and where each list was
 * scrolled to.
 */
struct FRueOverlayUiState
{
	/** 0 OBJECTS, 1 BOOKMARKS, 2 LOG, 3 EVENTS. */
	int32 LeftTab = 0;
	FString SearchText;
	/** The action waiting for its new key (none when no capture is in progress) and the settings panel's status line. */
	FName CapturingAction;
	FString CaptureStatus;
	/** Scroll offsets (Slate units at TextScale) of the four left-panel lists, the inspector and the settings panel. */
	float ObjectsScrollOffset = 0.0f;
	float BookmarksScrollOffset = 0.0f;
	float LogScrollOffset = 0.0f;
	float EventsScrollOffset = 0.0f;
	float InspectorScrollOffset = 0.0f;
	float SettingsScrollOffset = 0.0f;
	/** The text scale the offsets were measured at (a restore scales them to its own text size). */
	float TextScale = 1.0f;
};

/**
 * Rows of the object list act like clicks in the 3D view (ARuePlayerController::OnSelect): a click selects, and a second
 * click on the same row within DoubleClickSeconds flies there. An SButton reports a double click as two clicks.
 */
struct FRueListClickTracker
{
	/** The double-click window of clicks in the view (ARuePlayerController::OnSelect). */
	static constexpr double DoubleClickSeconds = 0.35;

	/** Registers a click on Id at NowSeconds; true when it is the second click of a pair on that row (a third click starts a new pair). */
	bool Click(const FRueObjectId& Id, double NowSeconds)
	{
		const bool bSecondClick = bFirstClickPending && Id == LastId && NowSeconds - LastClickSeconds < DoubleClickSeconds;
		bFirstClickPending = !bSecondClick;
		LastId = Id;
		LastClickSeconds = NowSeconds;
		return bSecondClick;
	}

private:
	FRueObjectId LastId;
	double LastClickSeconds = 0.0;
	bool bFirstClickPending = false;
};

/**
 * The EVENTS tab's eclipse search, spread over frames so it never stalls the game thread. Rue::Eclipses::Find runs on
 * fixed chunks of ChunkDays days (chunk k covers [k, k + 1) x ChunkDays days from J2000.0 TDB). It samples whole days,
 * so every chunk shares one grid and a chunk's eclipses do not depend on the window that asked for it: chunks are cached,
 * a moved window searches only its new chunks, and the eclipses of a window are those of one search of it on that grid.
 */
class UNIVERSEEXPLORER_API FRueEclipseSearchCache
{
public:
	/** Days per chunk (a whole number, so every chunk samples the same instants). */
	static constexpr int32 ChunkDays = 16;

	/** Forgets every chunk (call when the eclipse source changes). */
	void Reset() { Chunks.Reset(); }
	/** Searches the earliest chunk of [From, To] (clipped to the source's valid span) not cached yet; false when none is missing. */
	bool SearchNextChunk(const FRueEclipseSource& Source, double FromSecondsSinceJ2000, double ToSecondsSinceJ2000);
	/** Eclipses with a greatest instant in [From, To] (clipped to the valid span) from the cached chunks, in time order. */
	TArray<FRueEclipse> Collect(const FRueEclipseSource& Source, double FromSecondsSinceJ2000, double ToSecondsSinceJ2000) const;
	int32 NumCachedChunks() const { return Chunks.Num(); }

private:
	/** Clips [From, To] to the source's valid span; false when nothing is left. */
	static bool ClipToSource(const FRueEclipseSource& Source, double& FromSecondsSinceJ2000, double& ToSecondsSinceJ2000);

	TMap<int64, TArray<FRueEclipse>> Chunks;
};

/**
 * Main exploration UI (UX_SPECIFICATION.md "Primary layout"), pure Slate so it needs no assets:
 * top bar (search, selection, simulation date), left panel with tabs (objects, bookmarks,
 * discovery log), right inspector, a message line, bottom time / exploration controls with the
 * scale disclaimer, and a hint line.
 * Buttons are not focusable so keyboard shortcuts keep reaching the game. Panels consume left clicks on their background
 * and text, so a click on the UI never selects or flies to a body behind it.
 * Layout at every text size (75-200 %): the panels below the top bar start below it however tall large text makes it, the
 * side panels widen with the text (Rue::Overlay::SidePanelScale), rows of buttons wrap onto further lines, long names end
 * with an ellipsis, and the search results, the settings panel and the developer overlay are drawn above the panels.
 */
class UNIVERSEEXPLORER_API SRueMainOverlay : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SRueMainOverlay) {}
		SLATE_ARGUMENT(TWeakObjectPtr<ARuePlayerController>, Controller)
		/**
		 * M9 accessibility: text scale and high-contrast palette. Fonts, colours and panel widths are fixed at construction:
		 * the controller rebuilds the overlay when they change and carries its UI state over (CarryOverUiState).
		 */
		SLATE_ARGUMENT_DEFAULT(float, TextScale) = 1.0f;
		SLATE_ARGUMENT_DEFAULT(bool, HighContrast) = false;
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

	/** F112: the overlay's own UI state (open tab, search text, key capture, status line, scroll positions). */
	FRueOverlayUiState GetUiState() const;
	/**
	 * F112: shows a state taken from GetUiState: the tab, the search text and its results, the status line, and the scroll
	 * positions scaled from the state's text size to this overlay's (every one, so a default state also scrolls each list
	 * back to its top). The state's key capture is started again, which takes the keyboard focus: call this once the overlay
	 * is in the viewport. A state without one ends a capture in progress here, applying no key.
	 */
	void RestoreUiState(const FRueOverlayUiState& State);
	/**
	 * F112: takes over from the overlay this one replaces (ARuePlayerController::RebuildOverlay, after a text size or
	 * contrast change, once this one is in the viewport): its UI state (RestoreUiState), the EVENTS tab's eclipses (no new
	 * search), the search box's keyboard focus and the bottom rows' wrapping width.
	 */
	void CarryOverUiState(SRueMainOverlay& Previous);
	/** The open left-panel tab: 0 OBJECTS, 1 BOOKMARKS, 2 LOG, 3 EVENTS. */
	int32 GetLeftTab() const { return LeftTab; }
	/** Opens a left-panel tab, as a click on it does (tests and the gallery; out-of-range values are clamped). */
	void SetLeftTab(int32 Tab);
	/** Types Query into the search box with the keyboard focus in it, as a user does: the results open below it. */
	void SearchFor(const FString& Query);
	/**
	 * Layout tests without a player controller, whose state decides otherwise: shows the settings panel (F10), the
	 * developer overlay (F3) and the search results' box with one result named InspectorTitle (with a long detail line),
	 * and fills the inspector's header with InspectorTitle, a long subtitle and every action button a selection can have
	 * (Focus, Deselect, Bookmark, Show orbit, Visit system, Sol).
	 */
	void ShowAllPanelsForTesting(const FString& InspectorTitle);

	// M10 in-app key rebinding: "Change" puts the panel in capture mode; the next key press is the new key.
	virtual bool SupportsKeyboardFocus() const override { return !CapturingAction.IsNone(); }
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
	/** Starts waiting for a key for the action (focus moves to the overlay). */
	void BeginKeyCapture(FName Action);
	/**
	 * A click on the action's key button in the settings panel: starts waiting for a key for it, or cancels when it is
	 * already waiting for one (the way to cancel for Deselect, where Escape is taken as a key).
	 */
	void ClickKeyButton(FName Action);
	/**
	 * The key pressed during capture: Escape cancels (Rue::Overlay::IsCaptureCancelKey; for Deselect, whose default it is,
	 * Escape is applied), anything else is validated and applied. Clicking the action's button again also cancels.
	 */
	void HandleCapturedKey(const FKey& Key);
	FName GetCapturingAction() const { return CapturingAction; }
	const FString& GetCaptureStatus() const { return CaptureStatus; }

	/**
	 * A click on a row of the object list (what the row's button does): it selects, and a second click on the same row
	 * within the double-click time flies there.
	 */
	void ClickListEntry(const FRueObjectId& Id);
	/**
	 * The top bar's camera line: mode, scale band and focus, with the altitude above a body or, for a galaxy-catalog focus
	 * (galaxies, nebulae, clusters, named stars), the distance from the camera to its centre.
	 */
	FText GetSelectionText() const;
	/** How many times the inspector header (title, subtitle, action buttons) was built: only when what it shows changes. */
	uint32 GetInspectorHeaderBuilds() const { return InspectorHeaderBuilds; }

private:
	/** A button with a label that can be live (F74: labels that name a rebindable key follow it). */
	TSharedRef<SWidget> MakeButton(const TAttribute<FText>& Label, TFunction<void()> OnClick, const TAttribute<FText>& ToolTip = FText::GetEmpty());
	/** The current keyboard key of a remappable action, for tooltips and hints (follows rebinding). */
	FText KeyName(FName Action) const;
	TAttribute<FText> KeyTip(const TCHAR* Action, const FText& What = FText::GetEmpty()) const;
	FText GetHintsText() const;
	void EndKeyCapture(const FString& Status);
	/** A panel background around Content; PanelTag names it for the layout tests. */
	TSharedRef<SWidget> MakePanel(TSharedRef<SWidget> Content, FName PanelTag = NAME_None);
	FSlateFontInfo Font(int32 Size, bool bBold = false) const;

	/**
	 * The top bar's bottom edge (Slate units from the overlay's top), from its desired height: the layout reads it during
	 * the layout pass after the top bar was measured, so the panels below follow its height in the same frame.
	 */
	float GetTopBarBottom() const;
	/** Gaps below the top bar to the search results and the message line, and to the side panels (Rue::Overlay::PopupTop, PanelTop). */
	float GetPopupGap() const;
	float GetPanelGap() const;
	/**
	 * The search results are shown while the search box has the keyboard focus, or while the pointer is on them (a press on
	 * a result moves the focus to the game view before its click lands); after a click elsewhere they no longer cover the
	 * panels, and they come back with the focus.
	 */
	EVisibility GetSearchResultsVisibility() const;
	/** F113: the developer overlay (F3) is a panel of the overlay while the UI is shown; the HUD draws it only without the UI. */
	bool IsDeveloperOverlayShown() const;
	FText GetDeveloperOverlayText() const;

	void RebuildObjectList();
	void RebuildInspector();
	/**
	 * The inspector's header: the title and subtitle (both wrap) and the action buttons for what is shown (F106: they wrap
	 * onto further lines inside the inspector, beside its scroll bar, at every text size).
	 */
	void BuildInspectorHeader(const FRueObjectId& Id, const FString& Title, const FString& Subtitle, bool bKnown, bool bVisitable, bool bHome, bool bOrbitLine);
	void RebuildSearchResults(const FString& Query);
	/** One row of the search results: Name and Detail (type, stable ID, parent) wrap within the list; a click selects and flies to Id. */
	void AddSearchResult(const FRueObjectId& Id, const FString& Name, const FString& Detail);
	void OnSearchCommitted(const FText& Text, ETextCommit::Type CommitType);
	/**
	 * Galaxy stars on screen (markers, the focus, the selection) with the names they are shown with: the search box finds
	 * them by their "PS-" name (URueUniverseSubsystem::SearchObjects).
	 */
	TArray<FRueSearchResult> GetShownGalaxyStars() const;
	void SelectAndFocus(const FRueObjectId& Id);
	void RebuildLogLists();
	/**
	 * M8 EVENTS tab: eclipses from a year before to three years after the simulation date, re-centred when the date has
	 * moved 180 days. The search and the ground circumstances run within a small time budget per frame; the previous rows
	 * stay up until the new window is complete.
	 */
	void UpdateEventList();
	void BeginEventWindow(double CentreSecondsSinceJ2000);
	/** The rows of EventEclipses (searched, ground circumstances cached); their relative dates follow the clock. */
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
	FText GetScaleText() const;
	FText GetSystemText() const;

	TWeakObjectPtr<ARuePlayerController> Controller;
	/** The top bar's panel: the panels below it are placed from its height (GetTopBarBottom). */
	TSharedPtr<SWidget> TopBar;
	TSharedPtr<SEditableTextBox> SearchBox;
	TSharedPtr<SVerticalBox> SearchResults;
	TSharedPtr<SVerticalBox> ObjectList;
	/** F112: the scroll boxes whose positions survive a rebuild (GetUiState). */
	TSharedPtr<SScrollBox> ObjectsScroll;
	TSharedPtr<SScrollBox> BookmarksScroll;
	TSharedPtr<SScrollBox> LogScroll;
	TSharedPtr<SScrollBox> EventsScroll;
	TSharedPtr<SScrollBox> InspectorScroll;
	TSharedPtr<SScrollBox> SettingsScroll;
	/** F108: the bottom bar's two rows of buttons, which wrap at the bar's width. */
	TSharedPtr<SWrapBox> TimeControlsRow;
	TSharedPtr<SWrapBox> ExplorationRow;
	/** Width the inspector's action buttons, title and subtitle wrap at (inside its padding and beside its scroll bar), set from the text size. */
	float InspectorActionsWidth = 346.0f;
	/**
	 * Widths (Slate units) set from the text size, for text built after Construct, which wraps at a known width from its first
	 * frame: the content of the left panel and of the inspector without a scroll bar (the widest their lists' text can be),
	 * and the text of a search result inside its button.
	 */
	float LeftContentWidth = 230.0f;
	float InspectorContentWidth = 360.0f;
	float SearchResultTextWidth = 268.0f;
	/** ShowAllPanelsForTesting was called. */
	bool bPanelsShownForTesting = false;
	/** The inspector: the ship panel, the header (title, subtitle, action buttons) and the rows. */
	TSharedPtr<SVerticalBox> Inspector;
	TSharedPtr<SVerticalBox> InspectorShip;
	TSharedPtr<SVerticalBox> InspectorHeader;
	TSharedPtr<SVerticalBox> InspectorRows;
	/**
	 * What the inspector header shows. The header is rebuilt only when this changes, never by the 0.25 s refresh of the live
	 * rows: a button recreated between press and release loses the click, and its hover and tooltip are reset.
	 */
	FString InspectorHeaderKey;
	uint32 InspectorHeaderBuilds = 0;
	TSharedPtr<SVerticalBox> BookmarkList;
	TSharedPtr<SVerticalBox> DiscoveryList;
	TSharedPtr<SVerticalBox> EventList;
	/** Simulation time the event window is centred on (Lowest = never), and the catalog it was searched in. */
	double EventWindowCentreS = TNumericLimits<double>::Lowest();
	uint32 EventCatalogRevision = MAX_uint32;
	/** Eclipse chunks searched so far (kept across windows; reset with the catalog). */
	FRueEclipseSearchCache EventSearch;
	/** True while the window's search or ground circumstances are still being computed, and since when (real time, s). */
	bool bEventWindowPending = false;
	double EventPendingSinceS = 0.0;
	/** The window's eclipses once its search is complete, and how many have their ground circumstances computed. */
	bool bEventEclipsesCollected = false;
	TArray<FRueEclipse> EventEclipses;
	int32 EventGroundsDone = 0;
	FRueListClickTracker ListClicks;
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
